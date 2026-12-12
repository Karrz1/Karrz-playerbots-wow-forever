// GuideFollower - Polestar leveling guides for the self-bot (Scoon's Polestar patch). See GuideFollower.h.

#include "Bot/Guide/GuideFollower.h"
#include "Bot/Guide/GuideView.h"

#include "DatabaseEnv.h"
#include "DB2Stores.h"
#include "Formulas.h"
#include "GameTime.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "ReputationMgr.h"
#include "SharedDefines.h"
#include "SpawnData.h"
#include "StringFormat.h"
#include "Timer.h"
#include "Chat.h"
#include "Group.h"
#include "Api/BotLanguage.h"
#include "Bot/BotSnapshot.h"
#include "Bot/QuestObjectiveLocations.h"   // QuestItemDropsFrom* (quest targets)
#include "QuestDef.h"
#include "WorldSession.h"
#include "Errors.h"   // rapidjson's RAPIDJSON_ASSERT is WPAssert in this tree
#include <rapidjson/document.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <mutex>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace Playerbot::Guide {

namespace {

enum class GT : uint8 { Accept, Turnin, Work, Goto, Train, GetFp, Fly, SetHome, Abandon, Level, Skip };

enum class CK : uint8 { OnQuest, Complete, TurnedIn, Has, Level, Money, Skill, Knows, Taxi, Zone, Subzone, Rep, Done,
                        Available, Never, Always };

struct Cond
{
    CK kind = CK::Always;
    bool neg = false;
    std::vector<uint32> q;
    uint32 n = 0, item = 0, node = 0, area = 0, skill = 0, spell = 0, faction = 0, standing = 0;
    float frac = 0.f;
    std::string label;
};

struct Filter
{
    uint32 class_mask = 0;            // 0 = any
    std::vector<std::string> races;   // empty = any (ChrRaces ClientFileString)
    uint8 faction = 0;                // 0 any, 1 Alliance, 2 Horde
};

struct Pos { bool ok = false; uint32 map = 0; float x = 0.f, y = 0.f, z = 0.f; bool has_z = false; };

struct Cand { uint32 npc = 0; uint32 class_mask = 0; uint8 faction = 0; Pos pos; };

struct Goal
{
    GT type = GT::Skip;
    std::string t;
    uint32 quest = 0, npc = 0, object = 0, item = 0, count = 0, oi = 0, node = 0, area = 0, level = 0;
    uint32 qlvl = 0;            // quest level (Polestar), for skipping quests gone gray
    bool optional = false;
    Filter only;
    Pos pos;
    std::vector<std::array<float, 3>> spots;   // world, on pos.map
    std::vector<Cand> cand;
};

struct Step
{
    std::string title, label;
    std::vector<Goal> goals;
    std::vector<Cond> when;
    Filter only;
    std::vector<std::pair<Cond, std::string>> skipto;
};

struct GuideDef
{
    std::string id, title;
    uint8 faction = 0;
    std::vector<std::string> races;
    uint32 min_level = 0, max_level = 0;
    std::vector<std::string> next;
    std::vector<Step> steps;
    std::unordered_map<std::string, uint16> labels;
};

struct Progress
{
    bool enabled = false;
    std::string guide;
    uint16 step = 0;
    uint32 gen = 1;
    uint64 done_mask = 0;      // goals of the current step already done
    int cur_goal = -1;
    uint32 goal_since = 0;     // game seconds the current goal became current
    uint32 last_seen = 0;      // game seconds of the last BuildView (a gap pauses the goal timer)
    bool dirty = false;        // step / guide changed since the last save
};

struct EraFrame { uint32 map; float left, right, top, bottom; };

std::mutex g_mx;
bool g_loaded = false, g_ok = false;
std::unordered_map<std::string, GuideDef> g_guides;
std::unordered_map<uint64, Progress> g_prog;

uint32 ClassMask(rapidjson::Value const& arr)
{
    static const std::pair<char const*, uint32> kC[] = { {"WARRIOR", CLASS_WARRIOR}, {"PALADIN", CLASS_PALADIN}, {"HUNTER", CLASS_HUNTER},
        {"ROGUE", CLASS_ROGUE}, {"PRIEST", CLASS_PRIEST}, {"DEATHKNIGHT", CLASS_DEATH_KNIGHT}, {"SHAMAN", CLASS_SHAMAN}, {"MAGE", CLASS_MAGE},
        {"WARLOCK", CLASS_WARLOCK}, {"MONK", CLASS_MONK}, {"DRUID", CLASS_DRUID}, {"DEMONHUNTER", CLASS_DEMON_HUNTER} };
    uint32 m = 0;
    if (!arr.IsArray()) return 0;
    for (auto const& v : arr.GetArray())
        if (v.IsString())
            for (auto const& [n, c] : kC)
                if (std::string_view(v.GetString()) == n) m |= 1u << c;
    return m;
}

uint8 FactionOf(std::string_view s)
{
    if (s == "Alliance" || s == "A") return 1;
    if (s == "Horde" || s == "H") return 2;
    return 0;
}

uint32 U(rapidjson::Value const& o, char const* k)
{
    auto it = o.FindMember(k);
    if (it == o.MemberEnd()) return 0;
    if (it->value.IsUint()) return it->value.GetUint();
    if (it->value.IsInt()) return uint32(std::max(0, it->value.GetInt()));
    if (it->value.IsNumber()) return uint32(std::max(0.0, it->value.GetDouble()));
    return 0;
}

bool F(rapidjson::Value const& o, char const* k, float& out)
{
    auto it = o.FindMember(k);
    if (it == o.MemberEnd() || !it->value.IsNumber()) return false;
    out = float(it->value.GetDouble());
    return true;
}

void ReadFilter(rapidjson::Value const& o, Filter& f)
{
    auto it = o.FindMember("only");
    if (it == o.MemberEnd() || !it->value.IsObject()) return;
    auto const& on = it->value;
    if (on.HasMember("classes")) f.class_mask = ClassMask(on["classes"]);
    if (on.HasMember("races") && on["races"].IsArray())
        for (auto const& r : on["races"].GetArray()) if (r.IsString()) f.races.emplace_back(r.GetString());
    if (on.HasMember("factions") && on["factions"].IsArray() && on["factions"].Size() == 1 && on["factions"][0].IsString())
        f.faction = FactionOf(on["factions"][0].GetString());
}

void ReadConds(rapidjson::Value const& v, std::vector<Cond>& out)
{
    auto one = [&](rapidjson::Value const& c)
    {
        if (!c.IsObject() || !c.HasMember("k") || !c["k"].IsString()) return;
        Cond d;
        std::string_view k = c["k"].GetString();
        d.neg = c.HasMember("neg") && c["neg"].IsBool() && c["neg"].GetBool();
        if (c.HasMember("q"))
        {
            if (c["q"].IsArray()) { for (auto const& x : c["q"].GetArray()) if (x.IsUint()) d.q.push_back(x.GetUint()); }
            else if (c["q"].IsUint()) d.q.push_back(c["q"].GetUint());
        }
        d.n = U(c, "n"); d.item = U(c, "item"); d.node = U(c, "node"); d.area = U(c, "area"); d.skill = U(c, "skillLine");
        d.spell = U(c, "spell"); d.faction = U(c, "faction"); d.standing = U(c, "standing");
        F(c, "frac", d.frac);
        if (c.HasMember("label") && c["label"].IsString()) d.label = c["label"].GetString();
        if (k == "onquest") d.kind = CK::OnQuest;
        else if (k == "complete") d.kind = CK::Complete;
        else if (k == "turnedin") d.kind = CK::TurnedIn;
        else if (k == "has") d.kind = CK::Has;
        else if (k == "level") d.kind = CK::Level;
        else if (k == "money") d.kind = CK::Money;
        else if (k == "skill") d.kind = CK::Skill;
        else if (k == "knows") d.kind = CK::Knows;
        else if (k == "taxi") d.kind = CK::Taxi;
        else if (k == "zone") d.kind = CK::Zone;
        else if (k == "subzone") d.kind = CK::Subzone;
        else if (k == "rep") d.kind = CK::Rep;
        else if (k == "done") d.kind = CK::Done;
        else if (k == "available") d.kind = CK::Available;
        else if (k == "group" || k == "dungeon") d.kind = CK::Never;   // group quests and dungeons are left out solo
        else d.kind = CK::Always;
        out.push_back(std::move(d));
    };
    if (v.IsArray()) { for (auto const& c : v.GetArray()) one(c); }
    else one(v);
}

GT TypeOf(std::string_view t)
{
    if (t == "accept") return GT::Accept;
    if (t == "turnin") return GT::Turnin;
    if (t == "kill" || t == "collect" || t == "use" || t == "interact" || t == "complete" || t == "talk") return GT::Work;
    if (t == "goto" || t == "enter") return GT::Goto;
    if (t == "train") return GT::Train;
    if (t == "getfp") return GT::GetFp;
    if (t == "fly") return GT::Fly;
    if (t == "sethome") return GT::SetHome;
    if (t == "abandon") return GT::Abandon;
    if (t == "level") return GT::Level;
    return GT::Skip;   // note, vendor, buy, auction, die, emote ...
}

// ---- map coordinates ----
std::unordered_map<uint32, EraFrame> g_era;
std::unordered_map<uint32, std::vector<UiMapAssignmentEntry const*>> g_assign;

bool UiToWorld(uint32 ui_map, float xpct, float ypct, bool era, Pos& out)
{
    float const u = xpct / 100.f, v = ypct / 100.f;
    if (era)
    {
        auto it = g_era.find(ui_map);
        if (it == g_era.end()) return false;
        EraFrame const& e = it->second;
        out.map = e.map;
        out.x = e.top + (e.bottom - e.top) * v;
        out.y = e.left + (e.right - e.left) * u;
        out.ok = true;
        return true;
    }
    auto it = g_assign.find(ui_map);
    if (it == g_assign.end()) return false;
    UiMapAssignmentEntry const* best = nullptr;
    float best_area = 0.f;
    for (UiMapAssignmentEntry const* a : it->second)
    {
        if (a->MapID < 0) continue;
        if (u < a->UiMin.X - 1e-4f || u > a->UiMax.X + 1e-4f || v < a->UiMin.Y - 1e-4f || v > a->UiMax.Y + 1e-4f) continue;
        float const area = (a->UiMax.X - a->UiMin.X) * (a->UiMax.Y - a->UiMin.Y);
        if (!best || area < best_area || (area == best_area && a->OrderIndex < best->OrderIndex)) { best = a; best_area = area; }
    }
    if (!best) return false;
    float const ux = best->UiMax.X - best->UiMin.X, uy = best->UiMax.Y - best->UiMin.Y;
    if (ux <= 0.f || uy <= 0.f) return false;
    // Inverse of DB2Manager::GetUiMapPosition (x and y are swapped between world and UI).
    float const rel_y = (best->UiMax.X - u) / ux;
    float const rel_x = (best->UiMax.Y - v) / uy;
    out.map = uint32(best->MapID);
    out.x = best->Region[0].X + rel_x * (best->Region[1].X - best->Region[0].X);
    out.y = best->Region[0].Y + rel_y * (best->Region[1].Y - best->Region[0].Y);
    out.ok = true;
    return true;
}

// Spawns of the guide's npcs / objects, to put a goal on the real spawn (map coords are rounded to 0.01%).
std::unordered_map<uint32, std::vector<std::array<float, 4>>> g_npc_spawns, g_go_spawns;

void SnapToSpawn(std::unordered_map<uint32, std::vector<std::array<float, 4>>> const& idx, uint32 entry, Pos& p, uint32& far_count)
{
    auto it = idx.find(entry);
    if (it == idx.end() || it->second.empty()) return;
    std::array<float, 4> const* best = nullptr;
    float best_d = 0.f;
    for (auto const& s : it->second)
    {
        if (p.ok && uint32(s[0]) != p.map) continue;
        float const d = p.ok ? (s[1] - p.x) * (s[1] - p.x) + (s[2] - p.y) * (s[2] - p.y) : 0.f;
        if (!best || d < best_d) { best = &s; best_d = d; }
    }
    if (!best)
    {
        if (p.ok || it->second.size() != 1) return;
        best = &it->second.front();
    }
    if (p.ok && best_d > 150.f * 150.f) { ++far_count; return; }   // map point and spawn disagree: keep the map point
    p.ok = true; p.map = uint32((*best)[0]); p.x = (*best)[1]; p.y = (*best)[2]; p.z = (*best)[3]; p.has_z = true;
}

// Scoon 2026-11-29: a kill / use goal's hotspots moved onto the nearest real spawn of its npc or object (within 60 y). Polestar's map points
// can sit just off the walkable ground (a slope, a cliff edge): the walk to them found no path (dstpoly 0) and the bot climbed the ridge above
// the Coldridge troll whelps in 50 y straight steps, refused at each cliff ([terrain_walk] refuse:cliff, [path_fail] NoPath). A spawn is
// where the mob stands, on the mesh. A spot with no spawn that close keeps its map point. Returns how many spots moved.
uint32 SnapSpotsToSpawns(std::unordered_map<uint32, std::vector<std::array<float, 4>>> const& idx, uint32 entry, uint32 map,
                         std::vector<std::array<float, 3>>& spots)
{
    auto it = idx.find(entry);
    if (it == idx.end() || it->second.empty()) return 0;
    uint32 moved = 0;
    for (auto& sp : spots)
    {
        std::array<float, 4> const* best = nullptr;
        float best_d = 60.f * 60.f;
        for (auto const& s : it->second)
        {
            if (uint32(s[0]) != map) continue;
            float const d = (s[1] - sp[0]) * (s[1] - sp[0]) + (s[2] - sp[1]) * (s[2] - sp[1]);
            if (d < best_d) { best = &s; best_d = d; }
        }
        if (!best) continue;
        sp = { (*best)[1], (*best)[2], (*best)[3] };
        ++moved;
    }
    return moved;
}

void ReadPos(rapidjson::Value const& o, uint32& cur_map, bool& cur_era, Pos& out)
{
    uint32 m = U(o, "map");
    bool era = o.HasMember("f") && o["f"].IsString() && std::string_view(o["f"].GetString()) == "e";
    if (m) { cur_map = m; cur_era = era; } else { m = cur_map; era = o.HasMember("f") ? era : cur_era; }
    float x = 0.f, y = 0.f;
    if (!m || !F(o, "x", x) || !F(o, "y", y)) return;
    if (!UiToWorld(m, x, y, era, out)) return;
    float z = 0.f;
    if (F(o, "z", z)) { out.z = z; out.has_z = true; }
}

void ParseSpots(char const* packed, uint32 ui_map, bool era, Goal& g)
{
    std::string s(packed);
    size_t start = 0;
    while (start < s.size() && g.spots.size() < 16)
    {
        size_t end = s.find(';', start);
        if (end == std::string::npos) end = s.size();
        std::string part = s.substr(start, end - start);
        start = end + 1;
        float v[3] = { 0.f, 0.f, 0.f };
        bool has[3] = { false, false, false };
        size_t p = 0;
        for (int i = 0; i < 3; ++i)
        {
            size_t c = part.find(',', p);
            std::string tok = part.substr(p, c == std::string::npos ? std::string::npos : c - p);
            if (!tok.empty()) { v[i] = std::strtof(tok.c_str(), nullptr); has[i] = true; }
            if (c == std::string::npos) break;
            p = c + 1;
        }
        if (!has[0] || !has[1]) continue;
        Pos w;
        if (!UiToWorld(ui_map, v[0], v[1], era, w)) continue;
        if (g.pos.ok && w.map != g.pos.map) continue;
        if (!g.pos.ok) { g.pos = w; g.pos.z = has[2] ? v[2] : 0.f; g.pos.has_z = has[2]; }
        g.spots.push_back({ w.x, w.y, has[2] ? v[2] : (g.pos.has_z ? g.pos.z : 0.f) });
    }
}

void SplitList(std::string const& s, std::vector<std::string>& out)
{
    size_t a = 0;
    while (a <= s.size())
    {
        size_t b = s.find(',', a);
        if (b == std::string::npos) b = s.size();
        if (b > a) out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
}

void LoadLocked()
{
    g_loaded = true; g_ok = false;
    g_guides.clear(); g_era.clear(); g_assign.clear(); g_npc_spawns.clear(); g_go_spawns.clear();
    uint32 const t0 = getMSTime();

    for (UiMapAssignmentEntry const* a : sUiMapAssignmentStore)
        g_assign[a->UiMapID].push_back(a);

    if (QueryResult r = WorldDatabase.Query("SELECT ui_map, map, w_left, w_right, w_top, w_bottom FROM scoon_guide_frame"))
        do
        {
            Field* f = r->Fetch();
            g_era[f[0].GetUInt32()] = EraFrame{ f[1].GetUInt32(), f[2].GetFloat(), f[3].GetFloat(), f[4].GetFloat(), f[5].GetFloat() };
        } while (r->NextRow());

    QueryResult gr = WorldDatabase.Query("SELECT guide, title, faction, races, min_level, max_level, next_guides FROM scoon_guide");
    if (!gr)
    {
        TC_LOG_ERROR("playerbot.v2", "[guide] no scoon_guide rows: import scoon_polestar_guides.sql into the world database");
        return;
    }
    do
    {
        Field* f = gr->Fetch();
        GuideDef d;
        d.id = f[0].GetString(); d.title = f[1].GetString(); d.faction = f[2].GetUInt8();
        SplitList(f[3].GetString(), d.races);
        d.min_level = f[4].GetUInt8(); d.max_level = f[5].GetUInt8();
        SplitList(f[6].GetString(), d.next);
        g_guides.emplace(d.id, std::move(d));
    } while (gr->NextRow());

    uint32 steps = 0, goals = 0, nopos = 0, far = 0, resolved = 0;
    // Scoon 2026-11-30: an accept / turn-in goal may name only its quest (the endgame guides, scoon_endgame_guides.sql): its npc or
    // object comes from the quest starter / ender tables, and its spot from that npc's spawn below.
    std::unordered_multimap<uint32, uint32> npc_starters, go_starters;   // quest -> creature / gameobject entry
    for (auto const& [entry, quest] : *sObjectMgr->GetCreatureQuestRelationMapHACK()) npc_starters.emplace(quest, entry);
    for (auto const& [entry, quest] : *sObjectMgr->GetGOQuestRelationMapHACK()) go_starters.emplace(quest, entry);
    std::unordered_map<std::string, std::pair<uint32, bool>> frame_carry;   // last map/era per guide
    if (QueryResult sr = WorldDatabase.Query("SELECT guide, step, title, data FROM scoon_guide_step ORDER BY guide, step"))
        do
        {
            Field* f = sr->Fetch();
            auto git = g_guides.find(f[0].GetString());
            if (git == g_guides.end()) continue;
            GuideDef& gd = git->second;
            rapidjson::Document doc;
            std::string const data = f[3].GetString();
            if (doc.Parse(data.c_str()).HasParseError() || !doc.IsObject()) continue;
            Step st;
            st.title = f[2].GetString();
            if (doc.HasMember("label") && doc["label"].IsString()) st.label = doc["label"].GetString();
            if (doc.HasMember("when")) ReadConds(doc["when"], st.when);
            ReadFilter(doc, st.only);
            if (doc.HasMember("skipto") && doc["skipto"].IsArray())
                for (auto const& sk : doc["skipto"].GetArray())
                    if (sk.IsObject() && sk.HasMember("to") && sk["to"].IsString() && sk.HasMember("when"))
                    {
                        std::vector<Cond> c;
                        ReadConds(sk["when"], c);
                        if (!c.empty()) st.skipto.emplace_back(c.front(), sk["to"].GetString());
                    }
            auto& carry = frame_carry[gd.id];
            if (doc.HasMember("goals") && doc["goals"].IsArray())
                for (auto const& go : doc["goals"].GetArray())
                {
                    if (!go.IsObject() || !go.HasMember("t") || !go["t"].IsString()) continue;
                    Goal g;
                    g.t = go["t"].GetString();
                    g.type = TypeOf(g.t);
                    g.quest = U(go, "quest"); g.npc = U(go, "npc"); g.object = U(go, "object"); g.item = U(go, "item");
                    g.count = U(go, "count"); g.oi = U(go, "oi"); g.node = U(go, "node"); g.area = U(go, "area"); g.level = U(go, "level"); g.qlvl = U(go, "qlvl");
                    g.optional = go.HasMember("optional") && go["optional"].IsBool() && go["optional"].GetBool();
                    if (g.quest && !g.npc && !g.object && (g.type == GT::Accept || g.type == GT::Turnin))
                    {
                        if (g.type == GT::Accept)
                        {
                            if (auto it = npc_starters.find(g.quest); it != npc_starters.end()) g.npc = it->second;
                            else if (auto ig = go_starters.find(g.quest); ig != go_starters.end()) g.object = ig->second;
                        }
                        else
                        {
                            auto nb = sObjectMgr->GetCreatureQuestInvolvedRelationReverseBounds(g.quest);
                            if (nb.begin() != nb.end()) g.npc = nb.begin()->second;
                            else
                            {
                                auto gb = sObjectMgr->GetGOQuestInvolvedRelationReverseBounds(g.quest);
                                if (gb.begin() != gb.end()) g.object = gb.begin()->second;
                            }
                        }
                        if (g.npc || g.object) ++resolved;
                    }
                    ReadFilter(go, g.only);
                    ReadPos(go, carry.first, carry.second, g.pos);
                    if (go.HasMember("spotsPacked") && go["spotsPacked"].IsString() && carry.first)
                        ParseSpots(go["spotsPacked"].GetString(), U(go, "map") ? U(go, "map") : carry.first,
                                   go.HasMember("f") ? (go["f"].IsString() && std::string_view(go["f"].GetString()) == "e") : carry.second, g);
                    if (go.HasMember("cand") && go["cand"].IsArray())
                        for (auto const& c : go["cand"].GetArray())
                        {
                            if (!c.IsObject()) continue;
                            Cand cd;
                            cd.npc = U(c, "npc");
                            if (c.HasMember("classes")) cd.class_mask = ClassMask(c["classes"]);
                            if (c.HasMember("faction") && c["faction"].IsString())
                                cd.faction = std::string_view(c["faction"].GetString()) == "AH" ? 0 : FactionOf(c["faction"].GetString());
                            uint32 cm = 0; bool ce = false;
                            ReadPos(c, cm, ce, cd.pos);
                            g.cand.push_back(std::move(cd));
                        }
                    if (g.npc) g_npc_spawns[g.npc];
                    if (g.object) g_go_spawns[g.object];
                    for (auto const& c : g.cand) if (c.npc) g_npc_spawns[c.npc];
                    st.goals.push_back(std::move(g));
                    ++goals;
                }
            uint16 const idx = uint16(gd.steps.size());
            if (!st.label.empty()) gd.labels.emplace(st.label, idx);
            gd.steps.push_back(std::move(st));
            ++steps;
        } while (sr->NextRow());

    // Real spawns for every npc / object the guides name (one pass over the spawn tables).
    for (auto const& [id, data] : sObjectMgr->GetAllCreatureData())
    {
        auto it = g_npc_spawns.find(data.id);
        if (it != g_npc_spawns.end() && it->second.size() < 64)
            it->second.push_back({ float(data.mapId), data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(), data.spawnPoint.GetPositionZ() });
    }
    for (auto const& [id, data] : sObjectMgr->GetAllGameObjectData())
    {
        auto it = g_go_spawns.find(data.id);
        if (it != g_go_spawns.end() && it->second.size() < 64)
            it->second.push_back({ float(data.mapId), data.spawnPoint.GetPositionX(), data.spawnPoint.GetPositionY(), data.spawnPoint.GetPositionZ() });
    }
    uint32 spots_snapped = 0;
    for (auto& [id, gd] : g_guides)
        for (Step& st : gd.steps)
            for (Goal& g : st.goals)
            {
                if (g.type == GT::Accept || g.type == GT::Turnin || g.type == GT::Train || g.type == GT::GetFp || g.type == GT::SetHome
                    || (g.type == GT::Work && (g.t == "talk" || g.t == "interact")))
                {
                    if (g.npc) SnapToSpawn(g_npc_spawns, g.npc, g.pos, far);
                    else if (g.object) SnapToSpawn(g_go_spawns, g.object, g.pos, far);
                }
                for (Cand& c : g.cand) if (c.npc) SnapToSpawn(g_npc_spawns, c.npc, c.pos, far);
                if (g.type == GT::Work && g.t != "talk" && g.t != "interact" && g.pos.ok && !g.spots.empty())
                {
                    if (g.npc) spots_snapped += SnapSpotsToSpawns(g_npc_spawns, g.npc, g.pos.map, g.spots);
                    else if (g.object) spots_snapped += SnapSpotsToSpawns(g_go_spawns, g.object, g.pos.map, g.spots);
                }
                else if (g.type == GT::Work && g.t != "talk" && g.t != "interact" && g.pos.ok && g.spots.empty())
                {
                    // No hotspots: the one map point goes onto the nearest spawn (SnapToSpawn keeps it when that is over 150 y away).
                    if (g.npc) SnapToSpawn(g_npc_spawns, g.npc, g.pos, far);
                    else if (g.object) SnapToSpawn(g_go_spawns, g.object, g.pos, far);
                }
                if (!g.pos.ok && g.type != GT::Skip && g.type != GT::Level && g.type != GT::Abandon && g.type != GT::Fly
                    && g.type != GT::Train && g.cand.empty())
                    ++nopos;
            }

    g_ok = !g_guides.empty();
    TC_LOG_INFO("playerbot.v2", "[guide] loaded {} guides, {} steps, {} goals ({} era frames, {} ui maps) in {} ms; {} goals without a position, {} map points far from their spawn, {} kill/use hotspots on a spawn, {} quest givers from the quest tables",
                g_guides.size(), steps, goals, g_era.size(), g_assign.size(), GetMSTimeDiffToNow(t0), nopos, far, spots_snapped, resolved);

    if (QueryResult pr = WorldDatabase.Query("SELECT guid, guide, step, enabled FROM scoon_guide_progress"))
        do
        {
            Field* f = pr->Fetch();
            Progress& p = g_prog[f[0].GetUInt64()];
            p.guide = f[1].GetString(); p.step = f[2].GetUInt16(); p.enabled = f[3].GetUInt8() != 0;
        } while (pr->NextRow());
}

void SaveLocked(uint64 guid, Progress const& p)
{
    std::string g = p.guide;
    WorldDatabase.EscapeString(g);
    WorldDatabase.Execute(Trinity::StringFormat("REPLACE INTO scoon_guide_progress (guid, guide, step, enabled) VALUES ({}, '{}', {}, {})",
                                                guid, g, p.step, p.enabled ? 1 : 0).c_str());
}

std::string RaceName(Player const* p)
{
    if (ChrRacesEntry const* r = sChrRacesStore.LookupEntry(p->GetRace()))
        if (r->ClientFileString) return r->ClientFileString;
    return {};
}

uint8 MyFaction(Player const* p) { return p->GetTeam() == ALLIANCE ? 1 : 2; }

bool FilterOk(Player const* p, Filter const& f, std::string const& race)
{
    if (f.class_mask && !(f.class_mask & (1u << p->GetClass()))) return false;
    if (f.faction && f.faction != MyFaction(p)) return false;
    if (!f.races.empty() && std::find(f.races.begin(), f.races.end(), race) == f.races.end()) return false;
    return true;
}

bool CondOk(Player const* p, Cond const& c, GuideDef const& gd, uint16 cur_step)
{
    bool r = true;
    Player* mp = const_cast<Player*>(p);
    switch (c.kind)
    {
        case CK::OnQuest:
            r = false;
            for (uint32 q : c.q) if (p->GetQuestStatus(q) != QUEST_STATUS_NONE && !p->IsQuestRewarded(q)) { r = true; break; }
            break;
        case CK::Complete:
            r = !c.q.empty() && std::all_of(c.q.begin(), c.q.end(), [&](uint32 q) { return p->GetQuestStatus(q) == QUEST_STATUS_COMPLETE || p->IsQuestRewarded(q); });
            break;
        case CK::TurnedIn:
            r = !c.q.empty() && std::all_of(c.q.begin(), c.q.end(), [&](uint32 q) { return p->IsQuestRewarded(q); });
            break;
        case CK::Has: r = p->GetItemCount(c.item, true) >= std::max<uint32>(1, c.n); break;
        case CK::Level:
        {
            uint32 const need = p->GetXPForNextLevel();
            float const lv = float(p->GetLevel()) + (need ? float(p->GetXP()) / float(need) : 0.f);
            r = lv >= float(c.n) + c.frac;
            break;
        }
        case CK::Money: r = p->GetMoney() >= c.n; break;
        case CK::Skill: r = p->HasSkill(c.skill) && p->GetSkillValue(c.skill) >= std::max<uint32>(1, c.n); break;
        case CK::Knows: r = p->HasSpell(c.spell); break;
        case CK::Taxi: r = c.node && mp->m_taxi.IsTaximaskNodeKnown(c.node); break;
        case CK::Zone: r = p->GetZoneId() == c.area; break;
        case CK::Subzone: r = p->GetAreaId() == c.area; break;
        case CK::Rep:
            if (FactionEntry const* fe = sFactionStore.LookupEntry(c.faction)) r = int(p->GetReputationMgr().GetRank(fe)) >= int(c.standing);
            else r = false;
            break;
        case CK::Done:
        {
            auto it = gd.labels.find(c.label);
            r = it != gd.labels.end() && it->second < cur_step;
            break;
        }
        case CK::Available:
            r = false;
            if (!c.q.empty())
                if (Quest const* qt = sObjectMgr->GetQuestTemplate(c.q.front()))
                    r = p->GetQuestStatus(qt->GetQuestId()) == QUEST_STATUS_NONE && !p->IsQuestRewarded(qt->GetQuestId()) && p->CanTakeQuest(qt, false);
            break;
        case CK::Never: r = false; break;
        case CK::Always: default: r = true; break;
    }
    return c.neg ? !r : r;
}

// Goal done by the Player's own state (or skipped as not doable). `marked` = the bot logic reported it done.
bool GoalDone(Player const* p, Goal const& g, bool marked)
{
    if (marked) return true;
    switch (g.type)
    {
        case GT::Accept:
        {
            Quest const* qt = sObjectMgr->GetQuestTemplate(g.quest);
            if (!qt) return true;
            if (p->GetQuestStatus(g.quest) != QUEST_STATUS_NONE || p->IsQuestRewarded(g.quest)) return true;
            if (!g.npc && !g.object) return true;   // started from an item: left to the player
            // Gone gray for this character (no XP worth the walk): skipped, with its kill / turn-in goals (they see the quest
            // missing from the log). Class quests (goal filtered to classes) are always done: they give the class spells and pets.
            if (g.qlvl && !g.only.class_mask && g.qlvl <= Trinity::XP::GetGrayLevel(uint8(p->GetLevel()))) return true;
            return !p->CanTakeQuest(qt, false);
        }
        case GT::Turnin:
            return p->IsQuestRewarded(g.quest) || p->GetQuestStatus(g.quest) == QUEST_STATUS_NONE || p->GetQuestStatus(g.quest) == QUEST_STATUS_FAILED;
        case GT::Work:
        {
            if (!g.quest)
                return !g.item || p->GetItemCount(g.item, false) >= std::max<uint32>(1, g.count);
            QuestStatus const st = p->GetQuestStatus(g.quest);
            if (p->IsQuestRewarded(g.quest) || st == QUEST_STATUS_NONE || st == QUEST_STATUS_COMPLETE || st == QUEST_STATUS_FAILED) return true;
            if (g.oi)
                if (Quest const* qt = sObjectMgr->GetQuestTemplate(g.quest))
                    if (g.oi <= qt->Objectives.size())
                        return p->IsQuestObjectiveComplete(g.quest, qt->Objectives[g.oi - 1].ID);
            return false;
        }
        case GT::Goto:
            if (!g.pos.ok) return true;
            if (p->GetMapId() != g.pos.map) return false;
            return p->GetExactDist2d(g.pos.x, g.pos.y) < 12.f;
        case GT::Train: return false;   // marked by idle:guide_follow at the trainer
        case GT::GetFp: return !g.node || const_cast<Player*>(p)->m_taxi.IsTaximaskNodeKnown(g.node);
        case GT::Fly: return !g.node || !const_cast<Player*>(p)->m_taxi.IsTaximaskNodeKnown(g.node) || p->IsInFlight();
        case GT::SetHome: return g.area && p->m_homebindAreaId == g.area;
        case GT::Abandon: return p->GetQuestStatus(g.quest) == QUEST_STATUS_NONE;
        case GT::Level: return p->GetLevel() >= g.level;
        case GT::Skip: default: return true;
    }
}

uint32 GoalTimeoutSec(GT t)
{
    switch (t)
    {
        case GT::Accept: case GT::Turnin: return 6 * 60;
        case GT::Goto: return 12 * 60;
        case GT::Train: case GT::GetFp: case GT::Fly: case GT::SetHome: return 5 * 60;
        case GT::Work: return 35 * 60;
        case GT::Level: return 120 * 60;
        default: return 60;
    }
}

constexpr uint32 kPickOverLevel = 2;   // PickGuide: a guide whose top level is more than this below the character is outleveled

GuideDef const* PickGuide(Player const* p)
{
    std::string const race = RaceName(p);
    uint8 const fac = MyFaction(p);
    uint32 const lvl = p->GetLevel();
    GuideDef const* best = nullptr;
    int best_score = -1000000;
    for (auto const& [id, gd] : g_guides)
    {
        if (gd.faction && gd.faction != fac) continue;
        if (!gd.races.empty() && std::find(gd.races.begin(), gd.races.end(), race) == gd.races.end()) continue;
        if (gd.min_level > lvl + 1) continue;
        // Strict level cap: a guide the character has outleveled (its top level more than kPickOverLevel below) is never picked; a
        // level 60 was sent back to a starter guide's zone (2026-11-30, a level 60 ran to Durotar). No fitting guide = native questing.
        if (gd.max_level && lvl > gd.max_level + kPickOverLevel) continue;
        int score = gd.max_level >= lvl ? 1000 : -int(lvl - gd.max_level) * 10;
        if (!gd.races.empty()) score += 500;
        score += int(gd.min_level);   // the latest guide this character is in range for
        if (!best || score > best_score) { best = &gd; best_score = score; }
    }
    return best;
}

GuideDef const* NextGuideRaw(Player const* p, GuideDef const& gd)
{
    uint8 const fac = MyFaction(p);
    for (std::string const& n : gd.next)
    {
        auto it = g_guides.find(n);
        if (it != g_guides.end() && (!it->second.faction || it->second.faction == fac)) return &it->second;
    }
    return nullptr;
}

constexpr uint32 kOverLevel = 2;   // a guide whose top level is this far below the character is skipped

// The next guide of the chain the character is not too high for: zones it has outleveled (3x XP) are passed over.
GuideDef const* NextGuide(Player const* p, GuideDef const& gd)
{
    GuideDef const* nx = NextGuideRaw(p, gd);
    for (int hop = 0; nx && hop < 64; ++hop)
    {
        if (!nx->max_level || p->GetLevel() <= nx->max_level + kOverLevel) return nx;
        GuideDef const* after = NextGuideRaw(p, *nx);
        if (!after) return nullptr;   // end of the chain and outleveled too: native questing in a zone that fits the level
        TC_LOG_INFO("playerbot.v2", "[guide] {} (level {}) skips {} (levels {}-{})", p->GetName(), p->GetLevel(), nx->id, nx->min_level, nx->max_level);
        nx = after;
    }
    return nx;
}

void SetStep(uint64 /*guid*/, Progress& pr, uint16 step)
{
    pr.step = step; pr.done_mask = 0; pr.cur_goal = -1; pr.goal_since = 0; ++pr.gen;
    pr.dirty = true;   // saved once at the end of the build (a run of skipped steps is one write)
}

// Saves the progress row when BuildView changed it, whichever way BuildView returns.
struct SaveOnExit
{
    uint64 guid; Progress& pr;
    ~SaveOnExit() { if (pr.dirty) { pr.dirty = false; SaveLocked(guid, pr); } }
};

} // namespace

bool EnsureLoaded()
{
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_loaded) LoadLocked();
    return g_ok;
}

void Reload()
{
    std::lock_guard<std::mutex> lk(g_mx);
    std::unordered_map<uint64, Progress> keep = g_prog;
    LoadLocked();
    for (auto& [g, p] : keep) { p.done_mask = 0; p.cur_goal = -1; ++p.gen; g_prog[g] = p; }
}

namespace
{
struct SelfState
{
    bool roam = false;
    uint8 until_level = 0;
    uint32 until_unix = 0;
    uint32 zone = 0;
    // session
    bool session = false, baseline = false;
    uint32 start_unix = 0;
    uint8 start_level = 0;
    uint32 start_xp = 0;
    uint64 start_money = 0;
    uint32 start_quests = 0;
    uint32 deaths = 0;
    std::vector<uint32> recent_deaths;   // game seconds of the deaths in the last 10 minutes
    bool was_dead = false;
    std::vector<uint32> zones;           // visited, in order
    uint32 bags_full_since = 0;
    uint32 pvp_noted = 0;                // game seconds of the last PvP stop (one per fight)
    // announcements
    uint8 announce = 1;
    std::string announce_key;
    uint32 announce_at = 0;              // game seconds of the last queued line
    std::vector<std::string> announce_queue;
};
std::mutex g_roam_mx;
std::unordered_map<uint64, SelfState> g_self;

std::string ZoneName(uint32 zone)
{
    if (AreaTableEntry const* a = sAreaTableStore.LookupEntry(zone))
        return a->AreaName[LOCALE_enUS];
    return std::to_string(zone);
}
}

void SetRoam(uint64 guid, bool on)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    SelfState& s = g_self[guid];
    s.roam = on;
    if (!on) { s.until_level = 0; s.until_unix = 0; s.zone = 0; }
}

bool RoamEnabled(uint64 guid)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    auto it = g_self.find(guid);
    return it != g_self.end() && it->second.roam;
}

void SetRoamLimits(uint64 guid, uint8 until_level, uint32 until_unix)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    SelfState& s = g_self[guid];
    if (until_level) s.until_level = until_level;
    if (until_unix) s.until_unix = until_unix;
}

void SetRoamZone(uint64 guid, uint32 zone_id)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    g_self[guid].zone = zone_id;
}

uint32 RoamZone(uint64 guid)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    auto it = g_self.find(guid);
    return it != g_self.end() && it->second.roam ? it->second.zone : 0;
}

std::string RoamLimitsText(uint64 guid)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    auto it = g_self.find(guid);
    if (it == g_self.end()) return {};
    SelfState const& s = it->second;
    std::string out;
    if (s.until_level) out += Trinity::StringFormat("until level {}", uint32(s.until_level));
    if (s.until_unix)
    {
        uint32 const now = uint32(GameTime::GetGameTime());
        uint32 const left = s.until_unix > now ? s.until_unix - now : 0;
        out += Trinity::StringFormat("{}{}h {}m left", out.empty() ? "" : ", ", left / 3600, (left % 3600) / 60);
    }
    if (s.zone) out += (out.empty() ? "zone " : ", zone ") + ZoneName(s.zone);
    return out;
}

void SelfSessionStart(Player const* p)
{
    if (!p) return;
    std::lock_guard<std::mutex> lk(g_roam_mx);
    SelfState& s = g_self[p->GetGUID().GetCounter()];
    // Scoon 2026-12-01: `self go` after `self stop` goes on with the same session (its summary counts both), and the announce
    // mode the player picked survives a new session.
    if (s.session) return;
    uint8 const announce = s.announce;
    SelfState fresh;
    s = fresh;
    s.announce = announce;
    s.session = true;
    s.start_unix = uint32(GameTime::GetGameTime());
    s.start_level = uint8(p->GetLevel());
    s.start_xp = p->GetXP();
    s.start_money = p->GetMoney();
    s.start_quests = uint32(p->getRewardedQuests().size());
    s.baseline = true;
    s.zones.push_back(p->GetZoneId());
}

std::string SelfSessionEnd(Player const* p)
{
    if (!p) return {};
    SelfState s;
    {
        std::lock_guard<std::mutex> lk(g_roam_mx);
        auto it = g_self.find(p->GetGUID().GetCounter());
        if (it == g_self.end() || !it->second.session) return {};
        s = it->second;
        g_self.erase(it);
    }
    uint32 const now = uint32(GameTime::GetGameTime());
    uint32 const mins = now > s.start_unix ? (now - s.start_unix) / 60 : 0;
    std::string xp;
    if (uint8(p->GetLevel()) > s.start_level)
        xp = Trinity::StringFormat("level {} -> {}", uint32(s.start_level), uint32(p->GetLevel()));
    else
        xp = Trinity::StringFormat("+{} XP", p->GetXP() >= s.start_xp ? p->GetXP() - s.start_xp : 0);
    int64 const money = int64(p->GetMoney()) - int64(s.start_money);
    uint64 const am = uint64(money < 0 ? -money : money);
    std::string zones;
    for (size_t i = 0; i < s.zones.size() && i < 8; ++i)
        zones += (i ? ", " : "") + ZoneName(s.zones[i]);
    if (s.zones.size() > 8) zones += Trinity::StringFormat(" +{} more", s.zones.size() - 8);
    uint32 const quests_now = uint32(p->getRewardedQuests().size());
    return Trinity::StringFormat("Self-bot session: {}h {}m, {}, {} quests turned in, {} deaths, {}{}g {}s {}c. Zones: {}.",
        mins / 60, mins % 60, xp, quests_now >= s.start_quests ? quests_now - s.start_quests : 0, s.deaths,
        money < 0 ? "-" : "+", am / 10000, (am / 100) % 100, am % 100, zones.empty() ? "-" : zones);
}

void SelfTick(Player* p)
{
    if (!p || !p->GetSession() || p->GetSession()->IsBot()) return;
    uint64 const guid = p->GetGUID().GetCounter();
    uint32 const now = uint32(GameTime::GetGameTime());
    std::string stop;
    {
        std::lock_guard<std::mutex> lk(g_roam_mx);
        SelfState& s = g_self[guid];
        if (!s.session)
        {
            // Turned on another way (the add-on's self toggle): the session starts here, questing still off.
            s.session = true;
            s.start_unix = now;
            s.start_level = uint8(p->GetLevel());
            s.start_xp = p->GetXP();
            s.start_money = p->GetMoney();
            s.start_quests = uint32(p->getRewardedQuests().size());
            s.baseline = true;
            s.zones.assign(1, p->GetZoneId());
        }
        // counters
        bool const dead = p->isDead();
        if (dead && !s.was_dead)
        {
            ++s.deaths;
            s.recent_deaths.push_back(now);
        }
        s.was_dead = dead;
        s.recent_deaths.erase(std::remove_if(s.recent_deaths.begin(), s.recent_deaths.end(),
            [&](uint32 t) { return now - t > 600; }), s.recent_deaths.end());
        uint32 const zone = p->GetZoneId();
        if (zone && (s.zones.empty() || s.zones.back() != zone) &&
            std::find(s.zones.begin(), s.zones.end(), zone) == s.zones.end() && s.zones.size() < 64)
            s.zones.push_back(zone);
        bool const bags_full = p->GetFreeInventorySlotCount() == 0;
        if (!bags_full) s.bags_full_since = 0;
        else if (!s.bags_full_since) s.bags_full_since = now;

        // guards: only while it plays on its own (questing or a guide)
        bool const questing = s.roam || IsEnabled(guid);
        if (questing)
        {
            Unit* pvp_attacker = nullptr;
            for (Unit* a : p->getAttackers())
                if (a && a != p && a->GetTypeId() == TYPEID_PLAYER && a->ToPlayer()->GetSession() && !a->ToPlayer()->GetSession()->IsBot())
                { pvp_attacker = a; break; }
            if (s.until_level && p->GetLevel() >= s.until_level)
                stop = Trinity::StringFormat("reached level {}", uint32(s.until_level));
            else if (s.until_unix && now >= s.until_unix)
                stop = "time is up";
            else if (s.recent_deaths.size() >= 3)
                stop = "died 3 times in 10 minutes";
            else if (s.bags_full_since && now - s.bags_full_since >= 600)
                stop = "bags have been full for 10 minutes";
            else if (pvp_attacker && now - s.pvp_noted > 120)
            {
                s.pvp_noted = now;
                stop = Trinity::StringFormat("attacked by player {} (PvP guard: it fights back, then holds)", pvp_attacker->GetName());
            }
            if (!stop.empty())
            {
                s.roam = false;
                s.until_level = 0; s.until_unix = 0; s.zone = 0;
                s.recent_deaths.clear();
                s.bags_full_since = 0;
            }
        }
    }
    // Queued announcements (SelfAnnounce runs on a bot worker; chat goes out here, on the world thread).
    std::vector<std::string> lines;
    uint8 mode = 0;
    {
        std::lock_guard<std::mutex> lk(g_roam_mx);
        auto it = g_self.find(guid);
        if (it != g_self.end())
        {
            lines.swap(it->second.announce_queue);
            mode = it->second.announce;
        }
    }
    for (std::string const& line : lines)
    {
        Group* grp = p->GetGroup();
        if (mode == 2 && grp)
            ::Playerbot::BotLanguage::GroupChat(p, grp, grp->IsLeader(p->GetGUID()) ? CHAT_MSG_PARTY_LEADER : CHAT_MSG_PARTY, line,
                                                grp->GetMemberGroup(p->GetGUID()));
        else if (mode)
            ChatHandler(p->GetSession()).SendSysMessage("Self-bot doing: " + line);
    }
    if (stop.empty()) return;
    bool const had_guide = IsEnabled(guid);
    if (had_guide) Disable(p);
    TC_LOG_INFO("playerbot.v2", "[self_stop] {} questing off: {}", p->GetName(), stop);
    ChatHandler(p->GetSession()).SendSysMessage(Trinity::StringFormat(
        "Self-bot: questing stopped - {}. It fights and follows only now. `.playerbot self quest on`{} to go on.",
        stop, had_guide ? " or `.playerbot self guide on`" : ""));
}

void SetAnnounce(uint64 guid, uint8 mode)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    SelfState& s = g_self[guid];
    s.announce = mode;
    s.announce_key.clear();
}

uint8 AnnounceMode(uint64 guid)
{
    std::lock_guard<std::mutex> lk(g_roam_mx);
    auto it = g_self.find(guid);
    return it != g_self.end() ? it->second.announce : 1;
}

namespace
{
std::string QuestTitle(uint32 q)
{
    if (Quest const* qt = sObjectMgr->GetQuestTemplate(q))
        return "\"" + qt->GetLogTitle() + "\"";
    return Trinity::StringFormat("quest {}", q);
}

// What a fired rule means, as a short line and a key (the line is said only when the key changes).
bool DescribeRule(BotSnapshot const& s, std::string const& rule, std::string& key, std::string& text)
{
    auto has = [&](char const* part) { return rule.find(part) != std::string::npos; };
    GuideView const& gv = s.guide;
    // Scoon 2026-12-01: the guide's rule reports the act it fired (idle:guide_accept, guide_turnin, guide_work_kill, ...), not
    // idle:guide_follow, so match any guide_ name: no guide step was ever announced.
    if (has("guide_") && gv.active)
    {
        key = Trinity::StringFormat("g:{}:{}:{}", gv.gen, gv.step, uint32(gv.goal));
        switch (gv.act)
        {
            case GuideAct::Accept: text = "picking up " + QuestTitle(gv.quest); break;
            case GuideAct::Turnin: text = "turning in " + QuestTitle(gv.quest); break;
            case GuideAct::Work:   text = "working on " + QuestTitle(gv.quest); break;
            case GuideAct::Goto:   text = Trinity::StringFormat("guide step {}: heading to the next stop", gv.step + 1); break;
            case GuideAct::Train:  text = "visiting the class trainer"; break;
            case GuideAct::GetFp:  text = "learning the flight path here"; break;
            case GuideAct::Fly:    text = "taking a flight"; break;
            case GuideAct::SetHome: text = "setting my hearthstone here"; break;
            case GuideAct::Abandon: text = "dropping " + QuestTitle(gv.quest); break;
            case GuideAct::Grind:  text = "grinding to the next level"; break;
            default: return false;
        }
        return true;
    }
    if (has("vendor") || has("critical_repair") || has("bags_full") || has("capital_bag_run"))
    { key = "vendor"; text = "going to a vendor to sell and repair"; return true; }
    if (has("mail")) { key = "mail"; text = "checking the mailbox"; return true; }
    if (has("homebind") || has("innkeeper_rebind")) { key = "inn"; text = "setting my hearthstone at the inn"; return true; }
    if (has("taxi")) { key = "taxi"; text = "learning a flight path"; return true; }
    if (has("transport_ride")) { key = "boat"; text = "riding a boat / zeppelin"; return true; }
    if (has("gather")) { key = "gather"; text = "gathering"; return true; }
    if (has("trainer")) { key = "trainer"; text = "visiting the class trainer"; return true; }
    if (has("autoact") || has("quest") || has("walk_") || has("travel") || has("wander") || has("hub") || has("relocat"))
    {
        auto const& ql = s.quest_log;
        if (ql.objective_is_relocation)
        {
            key = "reloc:" + s.self_dest;
            text = s.self_dest.empty() ? std::string("travelling to a zone that fits my level") : "travelling to " + s.self_dest + " to quest";
            return true;
        }
        if (ql.current_quest_id)
        {
            bool const turnin = has("turnin");
            key = Trinity::StringFormat("q:{}:{}", ql.current_quest_id, turnin ? 1 : 0);
            text = (turnin ? "turning in " : "working on ") + QuestTitle(ql.current_quest_id);
            return true;
        }
        if (has("hub") || has("wander"))
        { key = "hub"; text = "looking for quests nearby"; return true; }
    }
    return false;
}
}

void SelfAnnounce(BotSnapshot const& s, std::string const& rule)
{
    if (!s.self_bot || s.vitals.in_combat) return;
    std::string key, text;
    if (!DescribeRule(s, rule, key, text)) return;
    uint64 const guid = s.guid.GetCounter();
    uint32 const now = uint32(GameTime::GetGameTime());
    std::lock_guard<std::mutex> lk(g_roam_mx);
    auto it = g_self.find(guid);
    if (it == g_self.end() || !it->second.session || !it->second.announce) return;
    SelfState& st = it->second;
    if (key == st.announce_key) return;
    if (now - st.announce_at < 5 && !st.announce_queue.empty()) return;   // a burst of rule changes: the first line stands
    st.announce_key = key;
    st.announce_at = now;
    if (st.announce_queue.size() >= 3) st.announce_queue.erase(st.announce_queue.begin());
    st.announce_queue.push_back(text);
}

bool IsQuestTargetMob(BotSnapshot const& s, uint32 creature_entry)
{
    if (!creature_entry) return false;
    for (auto const& q : s.quest_log.quests)
    {
        if (q.state == 1 || q.unachievable) continue;
        for (auto const& o : q.objectives)
        {
            if (o.amount > 0 && o.progress >= o.amount) continue;
            if (o.type == QUEST_OBJECTIVE_MONSTER)
            {
                if (uint32(o.object_id) == creature_entry) return true;
                for (uint32 a : o.credit_alias_entries)
                    if (a == creature_entry) return true;
            }
            else if (o.type == QUEST_OBJECTIVE_ITEM && o.object_id > 0)
            {
                uint32 const item = uint32(o.object_id);
                if (QuestItemDropsFromCreature(item, creature_entry)) return true;
                if (std::vector<uint32> const* drops = sObjectMgr->GetCreatureQuestItemList(creature_entry, DIFFICULTY_NONE))
                    if (std::find(drops->begin(), drops->end(), item) != drops->end()) return true;
            }
        }
    }
    return false;
}

bool IsQuestTargetObject(BotSnapshot const& s, uint32 go_entry)
{
    if (!go_entry) return false;
    for (auto const& q : s.quest_log.quests)
    {
        if (q.state == 1 || q.unachievable) continue;
        for (auto const& o : q.objectives)
        {
            if (o.amount > 0 && o.progress >= o.amount) continue;
            if (o.type == QUEST_OBJECTIVE_GAMEOBJECT && uint32(o.object_id) == go_entry) return true;
            if (o.type == QUEST_OBJECTIVE_ITEM && o.object_id > 0)
            {
                uint32 const item = uint32(o.object_id);
                if (QuestItemDropsFromGameObject(item, go_entry)) return true;
                if (std::vector<uint32> const* drops = sObjectMgr->GetGameObjectQuestItemList(go_entry))
                    if (std::find(drops->begin(), drops->end(), item) != drops->end()) return true;
            }
        }
    }
    return false;
}

bool IsEnabled(uint64 guid)
{
    std::lock_guard<std::mutex> lk(g_mx);
    auto it = g_prog.find(guid);
    return it != g_prog.end() && it->second.enabled;
}

void BuildView(Player const* p, GuideView& out)
{
    out.reset();
    if (!p) return;
    uint64 const guid = p->GetGUID().GetCounter();
    std::lock_guard<std::mutex> lk(g_mx);
    if (!g_loaded) LoadLocked();   // first snapshot after start: guides + saved progress (one-time, ~1 s)
    if (!g_ok) return;
    auto pit = g_prog.find(guid);
    if (pit == g_prog.end() || !pit->second.enabled) return;
    Progress& pr = pit->second;
    SaveOnExit save_on_exit{ guid, pr };
    {
        uint32 const t = uint32(GameTime::GetGameTime());
        if (pr.last_seen && t - pr.last_seen > 30 && pr.goal_since) pr.goal_since += t - pr.last_seen;   // self-bot was off: pause
        pr.last_seen = t;
    }

    auto git = g_guides.find(pr.guide);
    if (git == g_guides.end())
    {
        GuideDef const* pick = PickGuide(p);
        if (!pick) { out.active = true; out.allow_native = true; return; }
        pr.guide = pick->id;
        SetStep(guid, pr, 0);
        git = g_guides.find(pr.guide);
    }
    std::string const race = RaceName(p);
    uint32 const now = uint32(GameTime::GetGameTime());

    GuideDef const* gd = &git->second;
    Step const* st = nullptr;
    int goal_idx = -1;
    for (int guard = 0; guard < 400; ++guard)
    {
        if (pr.step >= gd->steps.size())
        {
            GuideDef const* nx = NextGuide(p, *gd);
            if (!nx)
            {
                out.active = true; out.allow_native = true;   // route finished: native questing
                return;
            }
            TC_LOG_INFO("playerbot.v2", "[guide] {} finished {} -> {}", p->GetName(), gd->id, nx->id);
            pr.guide = nx->id;
            gd = nx;
            SetStep(guid, pr, 0);
            continue;
        }
        // Outleveled the zone mid-guide (3x XP): on to the guide of the chain that fits the level.
        if (gd->max_level && p->GetLevel() > gd->max_level + kOverLevel + 2)
        {
            GuideDef const* nx = NextGuide(p, *gd);
            if (!nx)
            {
                // Strict level cap: the chain has no guide left for this level. The guide that fits the race and level, else native
                // questing (its hubs are level-capped too) - never the outleveled zone's steps.
                GuideDef const* pick = PickGuide(p);
                if (pick && pick != gd)
                    nx = pick;
                else
                {
                    TC_LOG_INFO("playerbot.v2", "[guide] {} (level {}) outleveled {} (levels {}-{}) and no guide fits: native questing",
                                p->GetName(), p->GetLevel(), gd->id, gd->min_level, gd->max_level);
                    out.active = true; out.allow_native = true;
                    return;
                }
            }
            TC_LOG_INFO("playerbot.v2", "[guide] {} (level {}) outleveled {} (levels {}-{}) at step {} -> {}", p->GetName(), p->GetLevel(),
                        gd->id, gd->min_level, gd->max_level, pr.step + 1, nx->id);
            pr.guide = nx->id;
            gd = nx;
            SetStep(guid, pr, 0);
            continue;
        }
        Step const& s = gd->steps[pr.step];
        bool applies = FilterOk(p, s.only, race);
        if (applies)
            for (Cond const& c : s.when)
                if (!CondOk(p, c, *gd, pr.step)) { applies = false; break; }
        if (!applies) { SetStep(guid, pr, uint16(pr.step + 1)); continue; }
        bool jumped = false;
        for (auto const& [c, to] : s.skipto)
            if (CondOk(p, c, *gd, pr.step))
            {
                auto lt = gd->labels.find(to);
                if (lt != gd->labels.end() && lt->second > pr.step) { SetStep(guid, pr, lt->second); jumped = true; }
                break;
            }
        if (jumped) continue;
        goal_idx = -1;
        for (size_t i = 0; i < s.goals.size() && i < 64; ++i)
        {
            Goal const& g = s.goals[i];
            uint64 const bit = uint64(1) << i;
            if (pr.done_mask & bit) continue;
            if (g.optional || !FilterOk(p, g.only, race) || GoalDone(p, g, false)) { pr.done_mask |= bit; continue; }
            goal_idx = int(i);
            break;
        }
        if (goal_idx < 0) { SetStep(guid, pr, uint16(pr.step + 1)); continue; }
        // A goal the character has been on for too long is given up (mob gone, npc missing on this server, unreachable spot).
        if (pr.cur_goal != goal_idx) { pr.cur_goal = goal_idx; pr.goal_since = now; }
        else if (now - pr.goal_since > GoalTimeoutSec(s.goals[goal_idx].type))
        {
            Goal const& g = s.goals[goal_idx];
            TC_LOG_INFO("playerbot.v2", "[guide] {} gave up {} step {} goal {} ({} quest {} npc {}) after {} s",
                        p->GetName(), gd->id, pr.step, goal_idx, g.t, g.quest, g.npc, now - pr.goal_since);
            pr.done_mask |= uint64(1) << goal_idx;
            pr.cur_goal = -1;
            continue;
        }
        st = &s;
        break;
    }
    if (!st || goal_idx < 0) { out.active = true; out.allow_native = true; return; }

    Goal const& g = st->goals[goal_idx];
    out.active = true;
    out.gen = pr.gen; out.step = pr.step; out.goal = uint8(goal_idx);
    out.quest = g.quest; out.npc = g.npc; out.object = g.object; out.item = g.item; out.node = g.node;
    Pos pos = g.pos;
    switch (g.type)
    {
        case GT::Accept: out.act = GuideAct::Accept; break;
        case GT::Turnin:
            // Not complete yet: work on it.
            out.act = p->GetQuestStatus(g.quest) == QUEST_STATUS_INCOMPLETE ? GuideAct::Work : GuideAct::Turnin;
            if (out.act == GuideAct::Work) pos.ok = false;
            break;
        case GT::Work: out.act = GuideAct::Work; break;
        case GT::Goto: out.act = GuideAct::Goto; break;
        case GT::Train:
        {
            out.act = GuideAct::Train;
            Cand const* best = nullptr;
            float bd = 0.f;
            for (Cand const& c : g.cand)
            {
                if (c.class_mask && !(c.class_mask & (1u << p->GetClass()))) continue;
                if (c.faction && c.faction != MyFaction(p)) continue;
                if (!c.pos.ok) continue;
                float const d = c.pos.map == p->GetMapId() ? p->GetExactDist2dSq(c.pos.x, c.pos.y) : 1e12f;
                if (!best || d < bd) { best = &c; bd = d; }
            }
            if (!best) { pr.done_mask |= uint64(1) << goal_idx; out.act = GuideAct::None; break; }
            out.npc = best->npc; pos = best->pos;
            break;
        }
        case GT::GetFp: out.act = GuideAct::GetFp; break;
        case GT::Fly: out.act = GuideAct::Fly; pos.ok = false; break;
        case GT::SetHome: out.act = GuideAct::SetHome; break;
        case GT::Abandon: out.act = GuideAct::Abandon; pos.ok = false; break;
        case GT::Level: out.act = GuideAct::Grind; out.allow_native = true; pos.ok = false; break;
        default: out.act = GuideAct::None; break;
    }
    if (pos.ok)
    {
        out.has_pos = true; out.map = pos.map; out.x = pos.x; out.y = pos.y; out.z = pos.z;
        if (!pos.has_z)
        {
            out.z = p->GetPositionZ();
            if (pos.map == p->GetMapId() && p->GetMap() && p->GetExactDist2d(pos.x, pos.y) < 500.f)
            {
                float const h = p->GetMap()->GetHeight(p->GetPhaseShift(), pos.x, pos.y, p->GetPositionZ() + 100.f, true, 300.f);
                if (h > INVALID_HEIGHT) out.z = h;
            }
        }
    }
    if (out.act == GuideAct::Work)
        for (auto const& sp : g.spots)
            if (g.pos.map == p->GetMapId()) out.spots.push_back(sp);

    // Quests the native accept rules may take: the guide's accepts from here to 15 steps on, for this character.
    for (size_t si = pr.step; si < gd->steps.size() && si < size_t(pr.step) + 15; ++si)
    {
        Step const& s = gd->steps[si];
        if (!FilterOk(p, s.only, race)) continue;
        for (Goal const& og : s.goals)
            if (og.type == GT::Accept && og.quest && FilterOk(p, og.only, race)) out.offer_ok.push_back(og.quest);
    }
    // Quests the objective picker prefers: what this step works on or hands in.
    for (Goal const& og : st->goals)
        if (og.quest && (og.type == GT::Work || og.type == GT::Turnin) && FilterOk(p, og.only, race)) out.focus.push_back(og.quest);
    std::sort(out.offer_ok.begin(), out.offer_ok.end());
    out.offer_ok.erase(std::unique(out.offer_ok.begin(), out.offer_ok.end()), out.offer_ok.end());
    std::sort(out.focus.begin(), out.focus.end());
    out.focus.erase(std::unique(out.focus.begin(), out.focus.end()), out.focus.end());
}

void MarkGoalDone(uint64 guid, uint32 gen, uint16 step, uint8 goal)
{
    std::lock_guard<std::mutex> lk(g_mx);
    auto it = g_prog.find(guid);
    if (it == g_prog.end() || it->second.gen != gen || it->second.step != step || goal >= 64) return;
    it->second.done_mask |= uint64(1) << goal;
}

std::string Enable(Player* p, std::string const& guide_id)
{
    if (!EnsureLoaded()) return "Guide tables are missing: import scoon_polestar_guides.sql into the world database, then `.playerbot self guide reload`.";
    std::lock_guard<std::mutex> lk(g_mx);
    uint64 const guid = p->GetGUID().GetCounter();
    Progress& pr = g_prog[guid];
    if (!guide_id.empty())
    {
        if (!g_guides.count(guide_id)) return "No guide called " + guide_id + ".";
        if (pr.guide != guide_id) { pr.guide = guide_id; pr.step = 0; }
    }
    else if (pr.guide.empty() || !g_guides.count(pr.guide) ||
             (g_guides[pr.guide].max_level && p->GetLevel() > g_guides[pr.guide].max_level + kPickOverLevel))
    {
        // No saved guide, or the saved one is outleveled (strict level cap): the guide for the race and level.
        GuideDef const* pick = PickGuide(p);
        if (!pick) return Trinity::StringFormat("No leveling guide fits level {}. Use `.playerbot self quest on` for questing in level-fitting zones.", p->GetLevel());
        pr.guide = pick->id; pr.step = 0;
    }
    pr.enabled = true;
    pr.done_mask = 0; pr.cur_goal = -1; ++pr.gen;
    SaveLocked(guid, pr);
    GuideDef const& gd = g_guides[pr.guide];
    return Trinity::StringFormat("Guide ON: {} (levels {}-{}), step {}/{}.", gd.id, gd.min_level, gd.max_level, pr.step + 1, gd.steps.size());
}

std::string Disable(Player* p)
{
    std::lock_guard<std::mutex> lk(g_mx);
    uint64 const guid = p->GetGUID().GetCounter();
    auto it = g_prog.find(guid);
    if (it == g_prog.end() || !it->second.enabled) return "Guide is off.";
    it->second.enabled = false;
    SaveLocked(guid, it->second);
    return "Guide OFF (progress kept; `.playerbot self guide on` resumes).";
}

std::string Skip(Player* p)
{
    std::lock_guard<std::mutex> lk(g_mx);
    uint64 const guid = p->GetGUID().GetCounter();
    auto it = g_prog.find(guid);
    if (it == g_prog.end() || !it->second.enabled) return "Guide is off.";
    Progress& pr = it->second;
    auto git = g_guides.find(pr.guide);
    if (git == g_guides.end()) return "No guide picked yet.";
    if (pr.cur_goal >= 0)
    {
        int const g = pr.cur_goal;
        pr.done_mask |= uint64(1) << g;
        pr.cur_goal = -1;
        return Trinity::StringFormat("Skipped goal {} of step {}.", g + 1, pr.step + 1);
    }
    SetStep(guid, pr, uint16(pr.step + 1));
    pr.dirty = false;
    SaveLocked(guid, pr);
    return Trinity::StringFormat("Skipped to step {}.", pr.step + 1);
}

std::string Status(Player const* p)
{
    GuideView v;
    BuildView(p, v);
    std::lock_guard<std::mutex> lk(g_mx);
    uint64 const guid = p->GetGUID().GetCounter();
    auto it = g_prog.find(guid);
    if (it == g_prog.end() || !it->second.enabled) return "Guide is off. `.playerbot self guide on` picks the guide for your race and level.";
    Progress const& pr = it->second;
    auto git = g_guides.find(pr.guide);
    if (git == g_guides.end()) return "Guide on, none fits this character (native questing).";
    GuideDef const& gd = git->second;
    std::string line = Trinity::StringFormat("Guide {} step {}/{}", gd.id, pr.step + 1, gd.steps.size());
    if (pr.step < gd.steps.size())
    {
        Step const& s = gd.steps[pr.step];
        line += " \"" + s.title + "\"";
        if (pr.cur_goal >= 0 && size_t(pr.cur_goal) < s.goals.size())
        {
            Goal const& g = s.goals[pr.cur_goal];
            line += Trinity::StringFormat(" | goal {}/{}: {} quest {} npc {}", pr.cur_goal + 1, s.goals.size(), g.t, g.quest, v.npc ? v.npc : g.npc);
            if (v.has_pos)
                line += Trinity::StringFormat(" at map {} ({:.0f}, {:.0f}, {:.0f}), {:.0f} y away", v.map, v.x, v.y, v.z,
                                              v.map == p->GetMapId() ? p->GetExactDist2d(v.x, v.y) : -1.f);
        }
    }
    else
        line += " (finished: native questing)";
    if (v.allow_native) line += " [native questing]";
    return line;
}

} // namespace Playerbot::Guide
