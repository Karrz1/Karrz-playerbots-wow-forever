// World bots that quest (Playerbot.World.Questing = 1): what a resident does with its quest log when the spawner puts it down
// next to a player, and the numbers the [world_quest] line reports.
//
// A pool bot keeps its quest log between sessions, so a resident placed in Elwynn may still hold quests from Darkshore or from
// ten levels ago. On the 8-9 Dec questing run (questworld-1208) world bots held 4.6 quests each and handed in none in two hours:
// the quest picker took the Darkshore objective as a goal (a cross-map goal counts as "something to do"), so the bot never looked
// for the hub beside it, and a grey quest kept a slot without ever giving XP. A real player in that spot would have dropped them
// or gone home; our resident has to stay round the player it was placed for. So on placement it drops:
//   - a grey quest that is not finished (no XP left in it, and the hub picker already skips grey offers),
//   - a quest whose turn-in NPC stands on another continent (finished or not): it cannot hand it in from here.
// Class and profession quests, auto-pushed feature quests and quests with no known turn-in spawn are kept.
// World thread only (live Player).

#pragma once

#include "Define.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "QuestDef.h"
#include "Bot/QuestDoable.h"
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Playerbot::V2::Fleet {

struct QuestTidyResult
{
    uint32 grey = 0;
    uint32 other_map = 0;
};

// Maps each creature / gameobject template entry has a spawn on (built once, spawn data never changes at runtime).
inline std::vector<uint32> const& SpawnMapsOfEntry(uint32 entry, bool gameobject)
{
    static std::once_flag s_once;
    static std::unordered_map<uint32, std::vector<uint32>> s_creature, s_go;
    std::call_once(s_once, []()
    {
        auto add = [](std::unordered_map<uint32, std::vector<uint32>>& to, uint32 id, uint32 map)
        {
            std::vector<uint32>& v = to[id];
            for (uint32 m : v) if (m == map) return;
            v.push_back(map);
        };
        for (auto const& [spawn_id, cd] : sObjectMgr->GetAllCreatureData()) add(s_creature, cd.id, cd.mapId);
        for (auto const& [spawn_id, gd] : sObjectMgr->GetAllGameObjectData()) add(s_go, gd.id, gd.mapId);
    });
    static std::vector<uint32> const s_none;
    auto const& idx = gameobject ? s_go : s_creature;
    auto const it = idx.find(entry);
    return it == idx.end() ? s_none : it->second;
}

// 1 = a turn-in NPC/object of the quest spawns on map, 0 = turn-ins spawn only on other maps, -1 = no spawned turn-in known.
inline int32 QuestEnderOnMap(uint32 quest_id, uint32 map)
{
    bool any = false;
    for (auto const& [qid, entry] : sObjectMgr->GetCreatureQuestInvolvedRelationReverseBounds(quest_id))
        for (uint32 m : SpawnMapsOfEntry(entry, false)) { any = true; if (m == map) return 1; }
    for (auto const& [qid, entry] : sObjectMgr->GetGOQuestInvolvedRelationReverseBounds(quest_id))
        for (uint32 m : SpawnMapsOfEntry(entry, true)) { any = true; if (m == map) return 1; }
    return any ? 0 : -1;
}

// Drops the quests a resident placed on `map` can do nothing with (see the note at the top). Returns what it dropped.
inline QuestTidyResult TidyWorldQuestLog(Player* bot, uint32 map)
{
    QuestTidyResult r;
    if (!bot || bot->GetGroup())
        return r;
    std::vector<std::pair<uint32, bool>> drop;   // quest, grey
    for (uint16 slot = 0; slot < MAX_QUEST_LOG_SIZE; ++slot)
    {
        uint32 const qid = bot->GetQuestSlotQuestId(slot);
        if (!qid) continue;
        Quest const* q = sObjectMgr->GetQuestTemplate(qid);
        if (!q || q->IsAutoPush() || q->GetZoneOrSort() < 0)   // feature quests come back at login; class / profession quests stay
            continue;
        QuestStatus const st = bot->GetQuestStatus(qid);
        if (st != QUEST_STATUS_COMPLETE && ::Playerbot::QuestGreyForSoloBot(bot, q))
        {
            drop.emplace_back(qid, true);
            continue;
        }
        if (QuestEnderOnMap(qid, map) == 0)
            drop.emplace_back(qid, false);
    }
    for (auto const& [qid, grey] : drop)
    {
        bot->RemoveActiveQuest(qid, /*update*/ true);
        bot->TakeQuestSourceItem(qid, true);
        ++(grey ? r.grey : r.other_map);
    }
    return r;
}

} // namespace Playerbot::V2::Fleet
