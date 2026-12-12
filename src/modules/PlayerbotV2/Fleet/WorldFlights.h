#pragma once
// World bots that come and go by flight, like players at a flight master (Playerbot.World.FlyInPct / FlyOutPct).
// On live a town's flight master always has people landing and taking off; our residents only ever walked in from out of sight
// and walked out again. With these keys a share of the residents put down near a flight master arrive on a flight from the next
// town (they are first set down at that town's flight master, out of every player's sight, and fly one hop in), and a share of the
// residents that log out near a flight master walk to it and fly one hop out, then log out once out of sight.
// Helpers only: taxi graph lookups (one hop, same continent, both nodes on the bot's side and known to it). World thread only.

#include "DB2Stores.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "SharedDefines.h"
#include <algorithm>
#include <cmath>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Playerbot::V2::Fleet {

// Direct taxi neighbours of each node (a TaxiPath row from -> to).
inline std::vector<uint32> const& TaxiNeighbours(uint32 node)
{
    static std::once_flag s_once;
    static std::unordered_map<uint32, std::vector<uint32>> s_next;
    std::call_once(s_once, []()
    {
        for (TaxiPathEntry const* p : sTaxiPathStore)
            if (p && p->FromTaxiNode && p->ToTaxiNode && p->FromTaxiNode != p->ToTaxiNode)
                s_next[p->FromTaxiNode].push_back(p->ToTaxiNode);
    });
    static std::vector<uint32> const s_none;
    auto const it = s_next.find(node);
    return it == s_next.end() ? s_none : it->second;
}

inline bool TaxiNodeForBot(Player const* bot, TaxiNodesEntry const* n)
{
    if (!n || !n->IsPartOfTaxiNetwork())
        return false;
    bool const side = bot->GetTeam() == ALLIANCE ? n->GetFlags().HasFlag(TaxiNodeFlags::ShowOnAllianceMap)
                                                 : n->GetFlags().HasFlag(TaxiNodeFlags::ShowOnHordeMap);
    return side && bot->m_taxi.IsTaximaskNodeKnown(n->ID);
}

// The bot's side's taxi node within `yards` of (x, y) on map, or 0.
inline uint32 TaxiNodeNear(Player const* bot, uint32 map, float x, float y, float z, float yards)
{
    uint32 const id = sObjectMgr->GetNearestTaxiNode(x, y, z, map, bot->GetTeam());
    TaxiNodesEntry const* n = id ? sTaxiNodesStore.LookupEntry(id) : nullptr;
    if (!n || n->ContinentID != map || !TaxiNodeForBot(bot, n))
        return 0;
    return std::hypot(n->Pos.X - x, n->Pos.Y - y) <= yards ? id : 0;
}

// A random direct neighbour of `node` on the same continent, on the bot's side, known to it and at least min_yards away. 0 if none.
inline uint32 PickTaxiNeighbour(Player const* bot, uint32 node, float min_yards, uint32 roll)
{
    TaxiNodesEntry const* from = sTaxiNodesStore.LookupEntry(node);
    if (!from)
        return 0;
    std::vector<uint32> ok;
    for (uint32 to : TaxiNeighbours(node))
    {
        TaxiNodesEntry const* n = sTaxiNodesStore.LookupEntry(to);
        if (!n || n->ContinentID != from->ContinentID || !TaxiNodeForBot(bot, n))
            continue;
        if (std::hypot(n->Pos.X - from->Pos.X, n->Pos.Y - from->Pos.Y) < min_yards)
            continue;
        ok.push_back(to);
    }
    return ok.empty() ? 0 : ok[roll % ok.size()];
}

} // namespace Playerbot::V2::Fleet
