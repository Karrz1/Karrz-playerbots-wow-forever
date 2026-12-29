/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#include "TileAssembler.h"
#include "BoundingIntervalHierarchy.h"
#include "Duration.h"
#include "IteratorPair.h"
#include "MapTree.h"
#include "Memory.h"
#include "StringConvert.h"
#include "StringFormat.h"
#include "ThreadPool.h"
#include "ToolStatus.h"
#include "VMapDefinitions.h"
#include <boost/filesystem/directory.hpp>
#include <boost/filesystem/operations.hpp>
#include <cmath>
#include <mutex>
#include <set>

template<> struct BoundsTrait<VMAP::ModelSpawn*>
{
    static void getBounds(VMAP::ModelSpawn const* obj, G3D::AABox& out) { out = obj->getBounds(); }
    void operator()(VMAP::ModelSpawn const* obj, G3D::AABox& out) const { getBounds(obj, out); }
};

namespace VMAP
{
    static auto OpenFile(boost::filesystem::path const& p, char const* mode)
    {
        return Trinity::make_unique_ptr_with_deleter<&::fclose>(fopen(p.string().c_str(), mode));
    }

    G3D::Vector3 ModelPosition::transform(G3D::Vector3 const& pIn) const
    {
        G3D::Vector3 out = pIn * iScale;
        out = iRotation * out;
        return out;
    }

    //=================================================================

    TileAssembler::TileAssembler(std::string const& srcDirName, std::string const& destDirName, uint32 threads)
        : iSrcDir(srcDirName), iDestDir(destDirName), iThreads(threads)
    {
    }

    bool TileAssembler::convertWorld2()
    {
        boost::system::error_code ec;
        Trinity::IteratorPair dirBin(boost::filesystem::directory_iterator(iSrcDir / "dir_bin", ec), {});
        if (ec)
        {
            printf("Failed to open input %s/dir_bin: %s\n", iSrcDir.string().c_str(), ec.message().c_str());
            return false;
        }

        if (!boost::filesystem::create_directories(iDestDir, ec))
        {
            boost::system::error_code existsErr;
            if (!boost::filesystem::exists(iDestDir, existsErr))
            {
                printf("Failed to create output directory %s: %s\n", iDestDir.string().c_str(), ec.message().c_str());
                return false;
            }
            // else already exists - this is fine, continue
        }

        uint32 const threads = Trinity::ToolStatus::LimitThreadsByMemory(iThreads, 512 * 1024 * 1024);

        // export Map data
        {
            std::mutex spawnedModelFilesLock;
            Trinity::ThreadPool threadPool(threads);
            for (boost::filesystem::directory_entry const& directoryEntry : dirBin)
            {
                if (!boost::filesystem::is_regular_file(directoryEntry))
                    continue;

                threadPool.PostWork(Trinity::ToolStatus::Guarded([this, file = directoryEntry.path(), &spawnedModelFilesLock]
                {
                    Trinity::ToolStatus::CurrentFile currentFile(file.string());

                    auto dirf = OpenFile(file, "rb");
                    if (!dirf)
                        Trinity::ToolStatus::StopWithError(Trinity::ToolStatus::EXIT_UNEXPECTED, "The list of objects on a map could not be opened");

                    Optional<uint32> mapId = Trinity::StringTo<uint32>(file.filename().string());
                    if (!mapId)
                        Trinity::ToolStatus::StopWithError(Trinity::ToolStatus::EXIT_UNEXPECTED, "The name of this file is not a map number");

                    printf("spawning Map %u\n", *mapId);

                    MapSpawns data;
                    data.MapId = *mapId;
                    if (!readMapSpawns(dirf.get(), &data))
                        Trinity::ToolStatus::StopWithError(Trinity::ToolStatus::EXIT_UNEXPECTED, "The list of objects on a map is damaged. Start again to build it new");

                    if (!convertMap(data))
                        Trinity::ToolStatus::StopWithError(Trinity::ToolStatus::EXIT_UNEXPECTED, "The collision data of a map could not be built");

                    std::scoped_lock lock(spawnedModelFilesLock);
                    spawnedModelFiles.merge(data.SpawnedModelFiles);
                }));
            }

            threadPool.Join();
        }

        // add an object models, listed in temp_gameobject_models file
        exportGameobjectModels();
        // export objects
        printf("\nConverting Model Files\n");
        Trinity::ThreadPool threadPool(threads);
        for (std::string const& spawnedModelFile : spawnedModelFiles)
        {
            threadPool.PostWork(Trinity::ToolStatus::Guarded([&]
            {
                Trinity::ToolStatus::CurrentFile currentFile(spawnedModelFile);
                printf("Converting %s\n", spawnedModelFile.c_str());
                convertRawFile(spawnedModelFile);
            }));
        }

        threadPool.Join();

        Trinity::ToolStatus::PrintSkippedFiles("These objects have no collision. Run Battle.net's Scan and Repair if something is missing in the world.");
        return true;
    }

    bool TileAssembler::convertMap(MapSpawns& data) const
    {
        float constexpr invTileSize = 1.0f / 533.33333f;

        // build global map tree
        std::vector<ModelSpawn*> mapSpawns;
        mapSpawns.reserve(data.UniqueEntries.size());
        printf("Calculating model bounds for map %u...\n", data.MapId);
        for (auto& [spawnId, spawn] : data.UniqueEntries)
        {
            // M2 models don't have a bound set in WDT/ADT placement data, they're not used for LoS but are needed for pathfinding
            if (!(spawn.flags & MOD_HAS_BOUND))
                if (!calculateTransformedBound(spawn))
                    continue;

            // a damaged file can place an object anywhere, the loop below would go over every tile up to there
            float constexpr maxCoordinate = 1000000.0f;
            auto isValid = [](G3D::Vector3 const& corner)
            {
                // written so that a value that is not a number fails too
                return std::fabs(corner.x) <= maxCoordinate && std::fabs(corner.y) <= maxCoordinate && std::fabs(corner.z) <= maxCoordinate;
            };
            if (!isValid(spawn.iBound.low()) || !isValid(spawn.iBound.high()))
            {
                Trinity::ToolStatus::SkipFile(Trinity::StringFormat("{} on map {}", spawn.name, data.MapId), "its position is not valid");
                continue;
            }

            mapSpawns.push_back(&spawn);

            std::map<uint32, std::set<uint32>>& tileEntries = (spawn.flags & MOD_PARENT_SPAWN) ? data.ParentTileEntries : data.TileEntries;

            G3D::AABox const& bounds = spawn.iBound;
            G3D::Vector2int16 low(int16(bounds.low().x * invTileSize), int16(bounds.low().y * invTileSize));
            G3D::Vector2int16 high(int16(bounds.high().x * invTileSize), int16(bounds.high().y * invTileSize));
            for (int x = low.x; x <= high.x; ++x)
                for (int y = low.y; y <= high.y; ++y)
                    tileEntries[StaticMapTree::packTileID(x, y)].insert(spawnId);
        }

        printf("Creating map tree for map %u...\n", data.MapId);
        BIH pTree;

        try
        {
            pTree.build(mapSpawns, BoundsTrait<ModelSpawn*>());
        }
        catch (std::exception& e)
        {
            printf(R"(Exception "%s" when calling pTree.build)", e.what());
            return false;
        }

        std::unordered_map<uint32, uint32> modelNodeIdx;
        for (uint32 i = 0; i < mapSpawns.size(); ++i)
            modelNodeIdx.try_emplace(mapSpawns[i]->ID, i);

        boost::filesystem::path mapDestDir = iDestDir / Trinity::StringFormat("{:04}", data.MapId);

        boost::system::error_code ec;
        boost::filesystem::create_directory(mapDestDir, ec);

        // write map tree file
        boost::filesystem::path mapfilename = mapDestDir / Trinity::StringFormat("{:04}.vmtree", data.MapId);
        {
            Trinity::ToolStatus::OutputFile mapfile(mapfilename.string());

            //general info
            fwrite(VMAP_MAGIC, 1, 8, mapfile.get());
            // Nodes
            fwrite("NODE", 4, 1, mapfile.get());
            pTree.writeToFile(mapfile.get());
        }

        // <====

        // write map tile files, similar to ADT files, only with extra BIH tree node info
        for (auto const& [tileId, spawns] : data.TileEntries)
        {
            uint32 x, y;
            StaticMapTree::unpackTileID(tileId, x, y);
            Trinity::ToolStatus::OutputFile tileFile((mapDestDir / Trinity::StringFormat("{:04}_{:02}_{:02}.vmtile", data.MapId, x, y)).string());
            Trinity::ToolStatus::OutputFile tileSpawnIndicesFile((mapDestDir / Trinity::StringFormat("{:04}_{:02}_{:02}.vmtileidx", data.MapId, x, y)).string());
            {
                std::set<uint32> const& parentTileEntries = data.ParentTileEntries[tileId];

                uint32 nSpawns = spawns.size() + parentTileEntries.size();

                // file header
                if (fwrite(VMAP_MAGIC, 1, 8, tileFile.get()) != 8)
                    return false;
                if (fwrite(VMAP_MAGIC, 1, 8, tileSpawnIndicesFile.get()) != 8)
                    return false;

                // write number of tile spawns
                if (fwrite(&nSpawns, sizeof(uint32), 1, tileFile.get()) != 1)
                    return false;
                if (fwrite(&nSpawns, sizeof(uint32), 1, tileSpawnIndicesFile.get()) != 1)
                    return false;

                // write tile spawns
                for (uint32 spawnId : spawns)
                {
                    if (!ModelSpawn::writeToFile(tileFile.get(), data.UniqueEntries[spawnId]))
                        return false;
                    if (fwrite(&modelNodeIdx[spawnId], sizeof(uint32), 1, tileSpawnIndicesFile.get()) != 1)
                        return false;
                }

                for (uint32 spawnId : parentTileEntries)
                {
                    if (!ModelSpawn::writeToFile(tileFile.get(), data.UniqueEntries[spawnId]))
                        return false;
                    if (fwrite(&modelNodeIdx[spawnId], sizeof(uint32), 1, tileSpawnIndicesFile.get()) != 1)
                        return false;
                }
            }
        }

        for (auto const& [tileId, spawns] : data.ParentTileEntries)
        {
            if (data.TileEntries.contains(tileId))
                continue;

            uint32 x, y;
            StaticMapTree::unpackTileID(tileId, x, y);
            Trinity::ToolStatus::OutputFile tileSpawnIndicesFile((mapDestDir / Trinity::StringFormat("{:04}_{:02}_{:02}.vmtileidx", data.MapId, x, y)).string());
            {
                uint32 nSpawns = spawns.size();

                // file header
                if (fwrite(VMAP_MAGIC, 1, 8, tileSpawnIndicesFile.get()) != 8)
                    return false;

                // write number of tile spawns
                if (fwrite(&nSpawns, sizeof(uint32), 1, tileSpawnIndicesFile.get()) != 1)
                    return false;

                // write tile spawns
                for (uint32 spawnId : spawns)
                    if (fwrite(&modelNodeIdx[spawnId], sizeof(uint32), 1, tileSpawnIndicesFile.get()) != 1)
                        return false;
            }
        }

        return true;
    }

    bool TileAssembler::readMapSpawns(FILE* dirf, MapSpawns* data)
    {
        while (!feof(dirf))
        {
            // read Flags, NameSet, UniqueId, Pos, Rot, Scale, Bound_lo, Bound_hi, name
            ModelSpawn spawn;
            if (!ModelSpawn::readFromFile(dirf, spawn))
            {
                if (feof(dirf))
                    break;

                return false;
            }

            data->UniqueEntries.emplace(spawn.ID, spawn);
            data->SpawnedModelFiles.insert(spawn.name);
        }

        return true;
    }

    bool TileAssembler::calculateTransformedBound(ModelSpawn &spawn) const
    {
        boost::filesystem::path modelFilename = iSrcDir / spawn.name;

        ModelPosition modelPosition;
        modelPosition.iDir = spawn.iRot;
        modelPosition.iScale = spawn.iScale;
        modelPosition.init();

        WorldModel_Raw raw_model;
        if (!raw_model.Read(modelFilename))
            return false;

        uint32 groups = raw_model.groupsArray.size();
        if (!groups)
        {
            Trinity::ToolStatus::SkipFile(spawn.name, "it has no geometry");
            return false;
        }

        if (groups != 1)
            printf("Warning: '%s' does not seem to be a M2 model!\n", modelFilename.string().c_str());

        G3D::AABox rotated_bounds = G3D::AABox::empty();
        for (int i = 0; i < 8; ++i)
            rotated_bounds.merge(modelPosition.transform(raw_model.groupsArray[0].bounds.corner(i)));

        spawn.iBound = rotated_bounds + spawn.iPos;
        spawn.flags |= MOD_HAS_BOUND;
        return true;
    }

#pragma pack(push, 1)
    struct WMOLiquidHeader
    {
        int xverts, yverts, xtiles, ytiles;
        float pos_x;
        float pos_y;
        float pos_z;
        short material;
    };
#pragma pack(pop)
    //=================================================================
    bool TileAssembler::convertRawFile(const std::string& pModelFilename) const
    {
        bool success = true;

        WorldModel_Raw raw_model;
        if (!raw_model.Read(iSrcDir / pModelFilename))
            return false;

        // write WorldModel
        WorldModel model;
        model.setFlags(raw_model.Flags);
        model.setRootWmoID(raw_model.RootWMOID);
        if (!raw_model.groupsArray.empty())
        {
            std::vector<GroupModel> groupsArray;

            uint32 groups = raw_model.groupsArray.size();
            for (uint32 g = 0; g < groups; ++g)
            {
                GroupModel_Raw& raw_group = raw_model.groupsArray[g];
                groupsArray.push_back(GroupModel(raw_group.mogpflags, raw_group.GroupWMOID, raw_group.bounds));
                groupsArray.back().setMeshData(std::move(raw_group.vertexArray), std::move(raw_group.triangles));
                groupsArray.back().setLiquidData(raw_group.liquid.release());
            }

            model.setGroupModels(groupsArray);
        }

        std::string const modelFile = (iDestDir / (pModelFilename + ".vmo")).string();
        success = model.writeFile(modelFile);
        if (!success)
            Trinity::ToolStatus::StopWriteFailed(modelFile);

        // Road-aware mmaps Phase 2: relocate the .road sidecar from the
        // extractor's raw output (Buildings/<file>.road) into the
        // assembled output (vmaps/<file>.vmo.road), where the runtime's
        // WorldModel::readFile expects it. Absence is normal — most WMOs
        // have no road materials and thus no sidecar.
        if (success)
        {
            boost::filesystem::path srcSidecar = iSrcDir / (pModelFilename + ".road");
            boost::system::error_code sidecarEc;
            if (boost::filesystem::exists(srcSidecar, sidecarEc))
            {
                boost::filesystem::path destSidecar = iDestDir / (pModelFilename + ".vmo.road");
                boost::filesystem::copy_file(srcSidecar, destSidecar,
                    boost::filesystem::copy_options::overwrite_existing, sidecarEc);
                if (sidecarEc)
                    Trinity::ToolStatus::StopWriteFailed(destSidecar.string());
            }
        }

        //std::cout << "readRawFile2: '" << pModelFilename << "' tris: " << nElements << " nodes: " << nNodes << std::endl;
        return success;
    }

    void TileAssembler::exportGameobjectModels()
    {
        auto model_list = OpenFile(iSrcDir / "temp_gameobject_models", "rb");
        if (!model_list)
        {
            Trinity::ToolStatus::SkipFile("temp_gameobject_models", "it is missing, game objects have no collision");
            return;
        }

        char ident[8];
        if (fread(ident, 1, 8, model_list.get()) != 8 || memcmp(ident, VMAP::RAW_VMAP_MAGIC, 8) != 0)
        {
            Trinity::ToolStatus::SkipFile("temp_gameobject_models", "it does not start like a model list, game objects have no collision");
            return;
        }

        Trinity::ToolStatus::OutputFile model_list_copy((iDestDir / GAMEOBJECT_MODELS).string());

        fwrite(VMAP::VMAP_MAGIC, 1, 8, model_list_copy.get());

        uint32 name_length, displayId;
        char buff[500];
        while (true)
        {
            if (fread(&displayId, sizeof(uint32), 1, model_list.get()) != 1)
                break;

            if (fread(&name_length, sizeof(uint32), 1, model_list.get()) != 1
                || name_length >= sizeof(buff)
                || fread(&buff, sizeof(char), name_length, model_list.get()) != name_length)
            {
                Trinity::ToolStatus::SkipFile("temp_gameobject_models", "it ends in the middle of an entry");
                break;
            }

            std::string model_name(buff, name_length);

            WorldModel_Raw raw_model;
            if (!raw_model.Read(iSrcDir / model_name))
                continue;

            spawnedModelFiles.insert(model_name);
            G3D::AABox bounds = G3D::AABox::empty();
            for (GroupModel_Raw const& groupModel : raw_model.groupsArray)
                for (G3D::Vector3 const& vertice : groupModel.vertexArray)
                    bounds.merge(vertice);

            if (bounds.isEmpty())
            {
                printf("\nModel %s has empty bounding box\n", model_name.c_str());
                continue;
            }

            if (!bounds.isFinite())
            {
                printf("\nModel %s has invalid bounding box\n", model_name.c_str());
                continue;
            }

            fwrite(&displayId, sizeof(uint32), 1, model_list_copy.get());
            fwrite(&name_length, sizeof(uint32), 1, model_list_copy.get());
            fwrite(&buff, sizeof(char), name_length, model_list_copy.get());
            fwrite(&bounds.low(), sizeof(G3D::Vector3), 1, model_list_copy.get());
            fwrite(&bounds.high(), sizeof(G3D::Vector3), 1, model_list_copy.get());
        }
    }

// temporary use defines to simplify read/check code (close file and return at fail)
#define READ_OR_RETURN(V, S) if (fread((V), (S), 1, rf) != 1) do { \
                                printf("%s readfail, op = %s\n", __FUNCTION__, #V); return false; } while(false)
#define CMP_OR_RETURN(V, S)  if (strcmp((V), (S)) != 0)       do { \
                                printf("%s cmpfail, %s!=%s\n", __FUNCTION__, V, S);return false; } while(false)

// a number of values that can't be in what is left of the file is damage, not something to allocate memory for
#define COUNT_OR_RETURN(N, S) if (uint64(N) * (S) > fileSize - std::min<uint64>(ftell(rf), fileSize)) do { \
                                printf("%s countfail, %s = %llu\n", __FUNCTION__, #N, static_cast<unsigned long long>(N)); return false; } while(false)

    bool GroupModel_Raw::Read(FILE* rf, uint64 fileSize)
    {
        char blockId[5];
        blockId[4] = 0;
        int blocksize;

        READ_OR_RETURN(&mogpflags, sizeof(uint32));
        READ_OR_RETURN(&GroupWMOID, sizeof(uint32));

        G3D::Vector3 vec1, vec2;
        READ_OR_RETURN(&vec1, sizeof(G3D::Vector3));

        READ_OR_RETURN(&vec2, sizeof(G3D::Vector3));
        bounds.set(vec1, vec2);

        READ_OR_RETURN(&liquidflags, sizeof(uint32));

        // will this ever be used? what is it good for anyway??
        uint32 branches;
        READ_OR_RETURN(&blockId, 4);
        CMP_OR_RETURN(blockId, "GRP ");
        READ_OR_RETURN(&blocksize, sizeof(int));
        READ_OR_RETURN(&branches, sizeof(uint32));
        for (uint32 b = 0; b < branches; ++b)
        {
            uint32 indexes;
            // indexes for each branch (not used jet)
            READ_OR_RETURN(&indexes, sizeof(uint32));
        }

        // ---- indexes
        READ_OR_RETURN(&blockId, 4);
        CMP_OR_RETURN(blockId, "INDX");
        READ_OR_RETURN(&blocksize, sizeof(int));
        uint32 nindexes;
        READ_OR_RETURN(&nindexes, sizeof(uint32));
        COUNT_OR_RETURN(nindexes, sizeof(uint32));
        if (nindexes % 3)
        {
            printf("%s: %u is not a number of triangle corners\n", __FUNCTION__, nindexes);
            return false;
        }

        if (nindexes > 0)
        {
            std::unique_ptr<uint32[]> indexarray = std::make_unique<uint32[]>(nindexes);
            READ_OR_RETURN(indexarray.get(), nindexes * sizeof(uint32));
            triangles.reserve(nindexes / 3);
            for (uint32 i = 0; i < nindexes; i += 3)
                triangles.push_back({ .idx0 = indexarray[i], .idx1 = indexarray[i + 1], .idx2 = indexarray[i + 2] });
        }

        // ---- vectors
        READ_OR_RETURN(&blockId, 4);
        CMP_OR_RETURN(blockId, "VERT");
        READ_OR_RETURN(&blocksize, sizeof(int));
        uint32 nvectors;
        READ_OR_RETURN(&nvectors, sizeof(uint32));

        COUNT_OR_RETURN(nvectors, sizeof(float) * 3);
        for (MeshTriangle const& triangle : triangles)
        {
            if (triangle.idx0 >= nvectors || triangle.idx1 >= nvectors || triangle.idx2 >= nvectors)
            {
                printf("%s: a triangle uses a vertex that is not there\n", __FUNCTION__);
                return false;
            }
        }

        if (nvectors > 0)
        {
            std::unique_ptr<float[]> vectorarray = std::make_unique<float[]>(nvectors * 3);
            READ_OR_RETURN(vectorarray.get(), nvectors * sizeof(float) * 3);
            for (uint32 i = 0; i < nvectors; ++i)
                vertexArray.push_back(G3D::Vector3(&vectorarray[3 * i]));
        }
        // ----- liquid
        liquid = nullptr;
        if (liquidflags & 3)
        {
            READ_OR_RETURN(&blockId, 4);
            CMP_OR_RETURN(blockId, "LIQU");
            READ_OR_RETURN(&blocksize, sizeof(int));
            uint32 liquidType;
            READ_OR_RETURN(&liquidType, sizeof(uint32));
            if (liquidflags & 1)
            {
                WMOLiquidHeader hlq;
                READ_OR_RETURN(&hlq, sizeof(WMOLiquidHeader));
                constexpr int32 maxTiles = 4096;
                if (hlq.xtiles < 0 || hlq.ytiles < 0 || hlq.xtiles > maxTiles || hlq.ytiles > maxTiles
                    || hlq.xverts < 0 || hlq.yverts < 0 || hlq.xverts > maxTiles + 1 || hlq.yverts > maxTiles + 1
                    || hlq.xverts * hlq.yverts > (hlq.xtiles + 1) * (hlq.ytiles + 1))
                {
                    printf("%s: the size of the liquid is not valid\n", __FUNCTION__);
                    return false;
                }
                liquid.reset(new WmoLiquid(hlq.xtiles, hlq.ytiles, G3D::Vector3(hlq.pos_x, hlq.pos_y, hlq.pos_z), liquidType));
                uint32 size = hlq.xverts * hlq.yverts;
                READ_OR_RETURN(liquid->GetHeightStorage(), size * sizeof(float));
                size = hlq.xtiles * hlq.ytiles;
                READ_OR_RETURN(liquid->GetFlagsStorage(), size);
            }
            else
            {
                liquid.reset(new WmoLiquid(0, 0, G3D::Vector3::zero(), liquidType));
                liquid->GetHeightStorage()[0] = bounds.high().z;
            }
        }

        return true;
    }

    bool WorldModel_Raw::Read(boost::filesystem::path const& path)
    {
        auto file = OpenFile(path, "rb");
        if (!file)
        {
            Trinity::ToolStatus::SkipFile(path.string(), "this converted model is missing");
            return false;
        }

        boost::system::error_code error;
        uint64 const fileSize = boost::filesystem::file_size(path, error);
        if (error || !Read(file.get(), fileSize))
        {
            Trinity::ToolStatus::SkipFile(path.string(), "this converted model is not complete");
            return false;
        }

        return true;
    }

    bool WorldModel_Raw::Read(FILE* rf, uint64 fileSize)
    {
        char ident[9];
        ident[8] = '\0';

        READ_OR_RETURN(&ident, 8);
        CMP_OR_RETURN(ident, RAW_VMAP_MAGIC);

        // we have to read one int. This is needed during the export and we have to skip it here
        uint32 tempNVectors;
        READ_OR_RETURN(&tempNVectors, sizeof(tempNVectors));

        uint32 groups;
        READ_OR_RETURN(&groups, sizeof(uint32));
        READ_OR_RETURN(&RootWMOID, sizeof(uint32));
        READ_OR_RETURN(&Flags, sizeof(Flags));

        COUNT_OR_RETURN(groups, 13 * sizeof(uint32));    // the smallest group is larger than this
        groupsArray.resize(groups);
        bool succeed = true;
        for (uint32 g = 0; g < groups && succeed; ++g)
            succeed = groupsArray[g].Read(rf, fileSize);

        return succeed;
    }

    // drop of temporary use defines
    #undef READ_OR_RETURN
    #undef READ_OR_RETURN_WITH_DELETE
    #undef CMP_OR_RETURN
    #undef COUNT_OR_RETURN
}
