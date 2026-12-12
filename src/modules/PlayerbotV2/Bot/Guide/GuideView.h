// GuideView - what the Polestar guide follower wants this bot to do now (Scoon's Polestar patch).
// Built on the world thread by Guide::BuildView (GuideFollower.cpp) from the character's guide progress; read by
// idle:guide_follow (GuideRules.cpp), the quest-offer scan and the objective picker (BotSnapshotBuilder.cpp).
#pragma once

#include "Define.h"
#include <algorithm>
#include <array>
#include <vector>

namespace Playerbot {

enum class GuideAct : uint8
{
    None = 0,
    Accept,     // take `quest` from npc/object at the goal spot
    Turnin,     // hand in `quest` at npc/object
    Work,       // kill / collect / use / interact / complete / talk on `quest`: walk to the spots, native questing does the rest
    Goto,       // walk to the spot
    Train,      // class trainer `npc` at the spot: learn everything
    GetFp,      // flight master `npc` at the spot: learn the node
    Fly,        // take a flight to taxi `node` from the nearest flight master
    SetHome,    // innkeeper `npc`: bind hearthstone
    Abandon,    // drop `quest`
    Grind,      // reach a level: native questing / grinding until then
};

struct GuideView
{
    bool     active = false;          // a guide drives this bot
    bool     allow_native = false;    // native quest picking is allowed (grind steps, guide finished)
    GuideAct act = GuideAct::None;
    uint32   quest = 0, npc = 0, object = 0, item = 0, node = 0;
    bool     has_pos = false;
    uint32   map = 0;
    float    x = 0.f, y = 0.f, z = 0.f;
    uint32   gen = 0;                 // progress generation (bumps on every step change)
    uint16   step = 0;
    uint8    goal = 0;
    std::vector<uint32> offer_ok;     // quests the guide takes now (sorted)
    std::vector<uint32> focus;        // quests the picker should prefer (sorted)
    std::vector<std::array<float, 3>> spots;   // hotspots for Work goals (same map)

    bool OfferAllowed(uint32 q) const { return allow_native || std::binary_search(offer_ok.begin(), offer_ok.end(), q); }
    bool IsFocus(uint32 q) const { return std::binary_search(focus.begin(), focus.end(), q); }

    void reset()
    {
        active = false; allow_native = false; act = GuideAct::None;
        quest = npc = object = item = node = 0;
        has_pos = false; map = 0; x = y = z = 0.f;
        gen = 0; step = 0; goal = 0;
        offer_ok.clear(); focus.clear(); spots.clear();
    }
};

} // namespace Playerbot
