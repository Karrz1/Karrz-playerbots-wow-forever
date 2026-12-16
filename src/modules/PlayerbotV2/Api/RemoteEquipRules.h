// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteEquipRules - the pure part of the panel's equipment comparison (ForeverBots Remote, phase 3): how a candidate item compares
// with what a bot wears in the slot it would go into. The scores come from the bots' own gear scorer (Gear::ScoreItemForBot), the
// same numbers the bots' "equip upgrades" follows; this header only turns them into a verdict. Tested in
// tests/game/ClassicRemoteEquip.cpp; the game side is Session/AddonRemote.cpp (EQUIP_CMP).

#pragma once

#include <cstdint>

namespace Playerbot::V2::RemoteEquip {

enum class Verdict : std::uint8_t
{
    Upgrade,     // clearly better for the bot (or the slot is empty)
    Sidegrade,   // within kSidePct of the worn piece either way
    Downgrade,   // clearly worse
    Later,       // the bot can wear it once it has a few more levels
    Unusable     // class, armour type, proficiency, unique: the game would refuse it
};

constexpr std::int32_t kSidePct = 5;

constexpr char const* VerdictWord(Verdict v)
{
    switch (v)
    {
        case Verdict::Upgrade:   return "upgrade";
        case Verdict::Sidegrade: return "side";
        case Verdict::Downgrade: return "down";
        case Verdict::Later:     return "later";
        default:                 return "unusable";
    }
}

// worn: the score of the piece in the slot (ignored when slot_empty). A worn piece the bot's role scores at nothing or less is
// replaced by anything that scores more.
constexpr Verdict Compare(bool slot_empty, std::int32_t worn, std::int32_t candidate)
{
    if (slot_empty)
        return candidate > 0 ? Verdict::Upgrade : Verdict::Sidegrade;
    if (worn <= 0)
        return candidate > worn ? Verdict::Upgrade : (candidate == worn ? Verdict::Sidegrade : Verdict::Downgrade);
    std::int64_t const c = std::int64_t(candidate) * 100;
    std::int64_t const w = std::int64_t(worn);
    if (c >= w * (100 + kSidePct)) return Verdict::Upgrade;
    if (c <= w * (100 - kSidePct)) return Verdict::Downgrade;
    return Verdict::Sidegrade;
}

// Two slots that take the same kind of item (rings, trinkets, two one-handers): the candidate replaces the weaker one, an empty
// one first. Returns 0 for the first slot, 1 for the second.
constexpr int WeakerOfPair(bool first_empty, std::int32_t first, bool second_empty, std::int32_t second)
{
    if (first_empty) return 0;
    if (second_empty) return 1;
    return second < first ? 1 : 0;
}

} // namespace Playerbot::V2::RemoteEquip
