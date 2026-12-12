// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
//
// CreatorProfessions.h: the professions a player may pick for a new companion in the Creator, free of game types so the
// rules are unit tested (tests/game/ClassicBotCreatorRules.cpp). Two primary professions at most; the secondary ones
// (Cooking, Fishing and, on a Classic realm, First Aid) every bot gets anyway from the setup pipeline (DoLearnProfessions).
//
// Wire form (CREATOR_CREATE_REQ, last field): the skill line ids joined by '.', e.g. "186.164"; empty = automatic (the
// class pairing of the setup pipeline). CREATOR_OPTIONS_RESP lists the choosable ones the same way.
#pragma once

#include "Define.h"

#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

namespace Playerbot::V2::Creator
{

// One primary profession: its skill line, the Apprentice spell that teaches it, the tool it needs in the bags (0 = none)
// and one starter recipe so the first station visit really casts (0 = none).
struct PrimaryProfession
{
    uint16 skill;
    uint32 apprentice;
    uint32 tool;
    uint32 starterRecipe;
    bool   gathering;
    bool   classic;     // exists on a Classic (vanilla) realm
};

// The skill line ids are the client's (SkillLine.db2), the spells the vanilla Apprentice ranks the setup pipeline uses.
inline constexpr PrimaryProfession kPrimaryProfessions[] = {
    { 171, 2259,  0,    0,    false, true  },   // Alchemy
    { 164, 2018,  5956, 2660, false, true  },   // Blacksmithing   (Blacksmith Hammer, Rough Sharpening Stone)
    { 333, 7411,  0,    0,    false, true  },   // Enchanting
    { 202, 4036,  6219, 3918, false, true  },   // Engineering     (Arclight Spanner, Rough Blasting Powder)
    { 182, 2366,  0,    0,    true,  true  },   // Herbalism
    { 165, 2108,  0,    0,    false, true  },   // Leatherworking
    { 186, 2580,  2901, 2657, true,  true  },   // Mining          (Mining Pick, Smelt Copper)
    { 393, 8613,  7005, 0,    true,  true  },   // Skinning        (Skinning Knife)
    { 197, 3908,  0,    2963, false, true  },   // Tailoring       (Bolt of Linen Cloth)
    { 755, 25229, 0,    0,    false, false },   // Jewelcrafting   (not on a Classic realm)
    { 773, 45357, 0,    0,    false, false },   // Inscription     (not on a Classic realm)
};

inline constexpr size_t kMaxPrimaryProfessions = 2;

inline PrimaryProfession const* FindPrimaryProfession(uint16 skill)
{
    for (PrimaryProfession const& p : kPrimaryProfessions)
        if (p.skill == skill)
            return &p;
    return nullptr;
}

// The professions the realm offers, in table order.
inline std::vector<uint16> ChoosableProfessions(bool classicRealm)
{
    std::vector<uint16> out;
    for (PrimaryProfession const& p : kPrimaryProfessions)
        if (p.classic || !classicRealm)
            out.push_back(p.skill);
    return out;
}

// "186.164" -> {186, 164}. False on anything that is not a list of positive numbers (empty text = empty list, true).
inline bool ParseProfessionList(std::string_view text, std::vector<uint16>& out)
{
    out.clear();
    if (text.empty())
        return true;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t const dot = text.find('.', start);
        std::string_view const part = text.substr(start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
        if (part.empty() || part.size() > 5)
            return false;
        uint32 v = 0;
        for (char c : part)
        {
            if (c < '0' || c > '9')
                return false;
            v = v * 10 + uint32(c - '0');
        }
        if (v == 0 || v > 0xFFFF)
            return false;
        out.push_back(uint16(v));
        if (dot == std::string_view::npos)
            break;
        start = dot + 1;
    }
    return true;
}

// The player's choice is valid for this realm. An empty list is valid: the class pairing of the setup pipeline applies.
inline bool ProfessionChoiceValid(std::vector<uint16> const& chosen, bool classicRealm)
{
    if (chosen.size() > kMaxPrimaryProfessions)
        return false;
    for (std::size_t i = 0; i < chosen.size(); ++i)
    {
        PrimaryProfession const* p = FindPrimaryProfession(chosen[i]);
        if (!p || (classicRealm && !p->classic))
            return false;
        for (std::size_t j = 0; j < i; ++j)
            if (chosen[j] == chosen[i])
                return false;
    }
    return true;
}

} // namespace Playerbot::V2::Creator
