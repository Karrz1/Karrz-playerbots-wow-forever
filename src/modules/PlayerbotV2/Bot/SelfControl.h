// SelfControl - which parts of a self bot's play the bot logic may take over, and the `.playerbot self` command words.
//
// `.playerbot self on` hands a player's own character to the bot logic. With the features below the player keeps some of it for
// himself: the bot can heal while he moves and fights, or fight and heal while he steers, or pull as a tank while he picks the
// targets. A feature that is off is gated at few, central places, so the bot does not try again and again what it may not do:
//   - at the decision: BotAI::owner_stance() / holding_position() read the features (Combat off = the panel's full Passive, Pull off =
//     Defensive, Move off = Stay), and IdleRuleRegistry::tick skips the rules of a feature that is off (IdleRuleSelfFeatures);
//   - at the emit: BotIntentEmitter::emit drops an intent of a feature that is off (IntentNeed / SpellNeed), as it drops any refused
//     emit, so a rotation falls through to its next rule (a healer with Heal off goes on to its damage spells); "aoe off" uses the
//     existing AoE gate (BotIntentEmitter::aoe_denied), the potion feature the survival item pickers (State_InCombat).
//
// Only self bots carry a mask other than kAll: every other bot keeps kAll and runs exactly as before.
// The mask and the role are kept per character for the server's run (Prefs), so `off` then `on` keeps the player's choice; a
// restart resets them.
//
// Everything in this header is pure (no game objects, no SpellMgr) and tested in tests/game/ClassicSelfControl.cpp. The parts that
// touch the player and the services live in Session/SelfBotController.h/.cpp.
//
// The bit of a feature never changes and a removed feature's bit is never reused: the add-on sends and receives the mask as a
// decimal number (SELF|set|<mask>, SELF_RESP features=<mask>).

#pragma once

#include "BotTypes.h"
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace Playerbot::SelfControl {

using Mask = uint32_t;

enum Feature : Mask
{
    Combat     = 1u << 0,    // damage rotation: harmful spells, attacks, the pet's attack
    Heal       = 1u << 1,    // heal spells on anyone (also on itself)
    Pull       = 1u << 2,    // starting a fight: attacking a mob that is not in combat while the bot is not either (tank pull, grind)
    Move       = 1u << 3,    // walking, following, jumping, mounting, flight paths, hearthstone and the bot's unstuck teleports
    Npc        = 1u << 4,    // talking to NPCs and using objects: quests, vendors, trainers, bank, mail, auction house, flight masters
    Loot       = 1u << 5,    // looting corpses and rolling on drops
    AutoAttack = 1u << 6,    // the melee swing, Auto Shot and wand Shoot
    Engage     = 1u << 7,    // joining a fight others are in: attacking a mob that fights but does not attack the bot
    Aoe        = 1u << 8,    // spells that hit more than one enemy (as the owner's "aoe off", AoeDeny.h)
    Taunt      = 1u << 9,    // taunts (Taunt, Growl, Mocking Blow, Challenging Shout / Roar)
    Resurrect  = 1u << 10,   // resurrecting the dead
    Dispel     = 1u << 11,   // removing magic and curses from friends
    Cleanse    = 1u << 12,   // removing poisons and diseases from friends
    Pet        = 1u << 13,   // the pet: its attack and spells, calling, healing (Mend Pet), feeding, stable and taming
    Buff       = 1u << 14,   // buffs on others, and the out-of-combat buff rounds (own buffs too)
    Potion     = 1u << 15,   // healing potions and healthstones in an emergency, the raid's resistance potions
    Recovery   = 1u << 16,   // eating, drinking and bandaging after a fight
    Targeting  = 1u << 17,   // picking its own targets; off: attacks and harmful spells only at the player's selected target
    Facing     = 1u << 18,   // turning the character (to a target, and before a cast)
    AutoDefense = 1u << 19,  // defensive cooldowns (kDefensiveCooldowns: Shield Wall, Evasion, Ice Block, Divine Shield ...)
    Interrupt  = 1u << 20,   // interrupting and silencing a casting enemy (Pummel, Kick, Counterspell, Earth Shock on a caster ...)
    Cooldowns  = 1u << 21,   // offensive and healing cooldowns (kOffensiveCooldowns: Recklessness, Arcane Power, Rapid Fire ...)
    HealSelf   = 1u << 22,   // heals on itself
    HealGroup  = 1u << 23,   // heals on others while in a party (not a raid group)
    HealRaid   = 1u << 24,   // heals on others while in a raid group
    ManaManagement = 1u << 25,   // the healer's mana saving: smaller ranks and no top-ups when low (ApClassicHeal PlanManaPct)
    Threat     = 1u << 26,   // threat awareness: a DPS holds back while the tank builds threat (BotSnapshotView::threat_hold)
    Aggro      = 1u << 27,   // tank: picks up mobs on other members (loose attackers, threat spread)
    AoeAggro   = 1u << 28,   // tank: area threat (Thunder Clap, Consecration, Swipe, Challenging Shout / Roar)
    Dot        = 1u << 29,   // damage over time spells (Rend, Corruption, Shadow Word: Pain, Serpent Sting ...)
    Avoidance  = 1u << 30,   // stepping out of hostile damaging ground zones (Rain of Fire, poison clouds, void zones, traps)
    AutoEquip  = 1u << 31,   // changing the character's gear: item-level upgrades, bigger bags, resistance gear, the Onyxia cloak.
                             // OFF by default for a self bot (kSelfDefault): a player's own gear is his; talents are never touched.
};

// Every feature that exists. A bit that is not in here is cleared wherever a mask comes in (command, add-on, profile).
constexpr Mask kAll = Combat | Heal | Pull | Move | Npc | Loot | AutoAttack | Engage | Aoe | Taunt | Resurrect | Dispel | Cleanse |
                      Pet | Buff | Potion | Recovery | Targeting | Facing | AutoDefense | Interrupt | Cooldowns | HealSelf | HealGroup |
                      HealRaid | ManaManagement | Threat | Aggro | AoeAggro | Dot | Avoidance | AutoEquip;

// What a self bot starts with and `reset` / the modes give: everything but changing the player's gear. Ordinary bots keep kAll.
constexpr Mask kSelfDefault = kAll & ~Mask(AutoEquip);

// The groups of `.playerbot self status <group>` (the specification's command sections).
enum class FeatureGroup : uint8_t { General, Combat, Tank, Healer, Dps };

struct FeatureName { Feature bit; char const* name; char const* label; FeatureGroup group; };
inline constexpr FeatureName kFeatures[] = {
    { Move,       "move",         "movement",               FeatureGroup::General },
    { AutoAttack, "autoattack",   "auto attack",            FeatureGroup::General },
    { Buff,       "autobuff",     "buffs",                  FeatureGroup::General },
    { Potion,     "autopotion",   "potions",                FeatureGroup::General },
    { Recovery,   "autorecovery", "eating and drinking",    FeatureGroup::General },
    { Loot,       "loot",         "looting",                FeatureGroup::General },
    { Npc,        "npc",          "quests, NPCs, town life", FeatureGroup::General },
    { Targeting,  "targeting",    "picking targets",        FeatureGroup::General },
    { Facing,     "facing",       "turning to the target",  FeatureGroup::General },
    { AutoDefense, "autodefense", "defensive cooldowns",    FeatureGroup::General },
    { Interrupt,  "interrupt",    "interrupts",             FeatureGroup::General },
    { Avoidance,  "avoidance",    "leaving hazard zones",   FeatureGroup::General },
    { AutoEquip,  "autoequip",    "gear changes",           FeatureGroup::General },
    { Combat,     "combat",       "combat rotation",        FeatureGroup::Combat  },
    { Pull,       "pull",         "pulling",                FeatureGroup::Combat  },
    { Engage,     "engage",       "joining fights",         FeatureGroup::Combat  },
    { Aoe,        "aoe",          "area spells",            FeatureGroup::Combat  },
    { Cooldowns,  "cooldowns",    "offensive cooldowns",    FeatureGroup::Combat  },
    { Threat,     "threat",       "threat awareness",       FeatureGroup::Combat  },
    { Taunt,      "taunt",        "taunts",                 FeatureGroup::Tank    },
    { Aggro,      "aggro",        "picking up loose mobs",  FeatureGroup::Tank    },
    { AoeAggro,   "aoeaggro",     "area threat",            FeatureGroup::Tank    },
    { Heal,       "heal",         "heals",                  FeatureGroup::Healer  },
    { Resurrect,  "resurrect",    "resurrection",           FeatureGroup::Healer  },
    { Dispel,     "dispel",       "magic and curses",       FeatureGroup::Healer  },
    { Cleanse,    "cleanse",      "poisons and diseases",   FeatureGroup::Healer  },
    { HealSelf,   "healself",     "heals on itself",        FeatureGroup::Healer  },
    { HealGroup,  "healgroup",    "heals in a party",       FeatureGroup::Healer  },
    { HealRaid,   "healraid",     "heals in a raid",        FeatureGroup::Healer  },
    { ManaManagement, "manamanagement", "mana saving",      FeatureGroup::Healer  },
    { Pet,        "pet",          "pet",                    FeatureGroup::Dps     },
    { Dot,        "dotmanagement", "damage over time",      FeatureGroup::Dps     },
};

inline char const* NameOf(Feature f)
{
    for (FeatureName const& n : kFeatures)
        if (n.bit == f) return n.name;
    return "?";
}

// A feature by its name or a common alias, lower case; 0 = unknown. "all" gives every feature. The specification's command names
// (movement, autoloot, rotation ...) are aliases of the features they switch.
inline Mask ParseFeature(std::string_view w)
{
    if (w == "all")                                                     return kAll;
    if (w == "combat" || w == "fight" || w == "dps" || w == "rotation") return Combat;
    if (w == "heal" || w == "heals" || w == "healing")                  return Heal;
    if (w == "pull" || w == "pulling")                                  return Pull;
    if (w == "move" || w == "movement" || w == "walk" || w == "follow") return Move;
    // "quest" is not an alias: `.playerbot self quest on|off` is the self bot's questing switch (scoon, cs_playerbot_v2 HandleSelfQuesting).
    if (w == "npc" || w == "npcs" || w == "interact")                  return Npc;
    if (w == "loot" || w == "looting" || w == "autoloot")               return Loot;
    if (w == "autoattack" || w == "attack" || w == "melee")             return AutoAttack;
    if (w == "engage" || w == "assist")                                 return Engage;
    if (w == "aoe" || w == "multitarget")                               return Aoe;
    if (w == "taunt" || w == "taunts")                                  return Taunt;
    if (w == "resurrect" || w == "resurrection" || w == "rez" || w == "res") return Resurrect;
    if (w == "dispel" || w == "decurse")                                return Dispel;
    if (w == "cleanse" || w == "cure")                                  return Cleanse;
    if (w == "pet" || w == "pets")                                      return Pet;
    if (w == "autobuff" || w == "buff" || w == "buffs")                 return Buff;
    if (w == "autopotion" || w == "potion" || w == "potions")           return Potion;
    if (w == "autorecovery" || w == "recovery" || w == "rest")          return Recovery;
    if (w == "targeting" || w == "target" || w == "autotarget")         return Targeting;
    if (w == "facing" || w == "face")                                   return Facing;
    if (w == "autodefense" || w == "defense" || w == "defensive" || w == "defensives") return AutoDefense;
    if (w == "interrupt" || w == "interrupts" || w == "kick")           return Interrupt;
    if (w == "cooldowns" || w == "cooldown" || w == "cds" || w == "burst") return Cooldowns;
    if (w == "healself")                                                return HealSelf;
    if (w == "healgroup" || w == "healparty")                           return HealGroup;
    if (w == "healraid")                                                return HealRaid;
    if (w == "manamanagement" || w == "mana" || w == "manasaving")     return ManaManagement;
    if (w == "threat")                                                  return Threat;
    if (w == "aggro")                                                   return Aggro;
    if (w == "aoeaggro")                                                return AoeAggro;
    if (w == "dotmanagement" || w == "dot" || w == "dots")              return Dot;
    if (w == "avoidance" || w == "avoid")                               return Avoidance;
    if (w == "autoequip" || w == "equip" || w == "gear")                return AutoEquip;
    return 0;
}

// Command names of the specification that have no effect yet. They are refused with this reason instead of being registered as a
// switch that does nothing; each one moves to ParseFeature when its phase gives it an effect.
inline char const* NotYet(std::string_view w)
{
    if (w == "singletarget")
        return "not supported: every rotation needs its single-target spells; use aoe off for single target only";
    return nullptr;
}

// Only bits of features that exist.
constexpr Mask Sanitize(Mask m) { return m & kAll; }

// "move=on autoattack=on ..." for the status line and the add-on; with a group only that group's features.
inline std::string Describe(Mask mask, FeatureGroup const* only = nullptr)
{
    std::string out;
    for (FeatureName const& f : kFeatures)
    {
        if (only && f.group != *only) continue;
        if (!out.empty()) out += ' ';
        out += f.name;
        out += (mask & f.bit) ? "=on" : "=off";
    }
    return out;
}

// Features that are on but can do nothing because another is off. Each of these is an attack, which Combat off forbids.
inline std::vector<std::string> Warnings(Mask mask)
{
    std::vector<std::string> w;
    if (!(mask & Heal))
        for (Feature f : { HealSelf, HealGroup, HealRaid })
            if (mask & f)
                w.push_back(std::string(NameOf(f)) + " is on but heal is off: it does nothing");
    if (!(mask & Combat))
        for (Feature f : { Pull, Engage, AutoAttack, Aoe, Taunt, Interrupt, Dot, Aggro, AoeAggro })
            if (mask & f)
                w.push_back(std::string(NameOf(f)) + " is on but combat is off: it does nothing");
    return w;
}

// ---- Modes ----
// AUTO: everything (the full bot life). COMBAT: the CombatBot - fights, moves, pulls, loots and recovers, but no quests, NPCs or town
// life (the npc feature off). RAID: the RaidBot - as combat, and it starts no fight of its own (pull off): it joins the group's
// fights and follows the raid layer's assignments (marks, interrupt and heal slots, boss tactics). CUSTOM: the player's own mix;
// any feature change makes the mode custom.
enum class SelfMode : uint8_t { Auto = 0, Combat, Custom, Raid };

inline char const* ModeName(SelfMode m)
{
    switch (m)
    {
        case SelfMode::Combat: return "combat";
        case SelfMode::Custom: return "custom";
        case SelfMode::Raid:   return "raid";
        default:               return "auto";
    }
}

constexpr Mask kCombatMode = kSelfDefault & ~Mask(Npc);
constexpr Mask kRaidMode   = kSelfDefault & ~Mask(Npc | Pull);

// The features a mode switches to; Custom keeps the player's mix.
inline Mask ModeMask(SelfMode m, Mask current)
{
    switch (m)
    {
        case SelfMode::Auto:   return kSelfDefault;
        case SelfMode::Combat: return kCombatMode;
        case SelfMode::Raid:   return kRaidMode;
        default:               return current;
    }
}

// ---- Roles ----
// AUTO keeps the role the talents give (Classic::EffectiveSpecId); the others pin it as the owner's `setrole` does for a bot.
enum class SelfRole : uint8_t { Auto = 0, Tank, Healer, Dps };

inline char const* RoleName(SelfRole r)
{
    switch (r)
    {
        case SelfRole::Tank:   return "tank";
        case SelfRole::Healer: return "healer";
        case SelfRole::Dps:    return "dps";
        default:               return "auto";
    }
}

// The roles a Classic class can play (the classic rotations registered in Combat/Apl/Apl_Classic_*.cpp). Class ids as in
// SharedDefines.h: 1 warrior, 2 paladin, 3 hunter, 4 rogue, 5 priest, 7 shaman, 8 mage, 9 warlock, 11 druid.
inline bool ClassCanRole(uint8_t cls, SelfRole r)
{
    bool const classic = cls == 1 || cls == 2 || cls == 3 || cls == 4 || cls == 5 || cls == 7 || cls == 8 || cls == 9 || cls == 11;
    switch (r)
    {
        case SelfRole::Auto:
        case SelfRole::Dps:    return classic;
        case SelfRole::Tank:   return cls == 1 || cls == 2 || cls == 11;
        case SelfRole::Healer: return cls == 2 || cls == 5 || cls == 7 || cls == 11;
    }
    return false;
}

// ---- The player's choice per character, kept across `off` / `on` (and relogs) until the server restarts ----
class Prefs
{
public:
    static Prefs& Instance() { static Prefs p; return p; }

    Mask Get(BotId id) const
    {
        std::lock_guard lk(mtx_);
        auto it = entries_.find(id);
        return it == entries_.end() ? kSelfDefault : it->second.mask;
    }
    void Set(BotId id, Mask mask)
    {
        std::lock_guard lk(mtx_);
        entries_[id].mask = Sanitize(mask);
        Tidy(id);
    }
    SelfRole GetRole(BotId id) const
    {
        std::lock_guard lk(mtx_);
        auto it = entries_.find(id);
        return it == entries_.end() ? SelfRole::Auto : it->second.role;
    }
    void SetRole(BotId id, SelfRole r)
    {
        std::lock_guard lk(mtx_);
        entries_[id].role = r;
        Tidy(id);
    }
    SelfMode GetMode(BotId id) const
    {
        std::lock_guard lk(mtx_);
        auto it = entries_.find(id);
        return it == entries_.end() ? SelfMode::Auto : it->second.mode;
    }
    void SetMode(BotId id, SelfMode m)
    {
        std::lock_guard lk(mtx_);
        entries_[id].mode = m;
        Tidy(id);
    }
    // Every feature on and mode auto; the role stays (it is not a feature).
    void Reset(BotId id)
    {
        std::lock_guard lk(mtx_);
        auto it = entries_.find(id);
        if (it == entries_.end()) return;
        it->second.mask = kSelfDefault;
        it->second.mode = SelfMode::Auto;
        Tidy(id);
    }

private:
    struct Entry { Mask mask = kSelfDefault; SelfRole role = SelfRole::Auto; SelfMode mode = SelfMode::Auto; };
    void Tidy(BotId id)   // the default needs no entry
    {
        auto it = entries_.find(id);
        if (it != entries_.end() && it->second.mask == kSelfDefault && it->second.role == SelfRole::Auto && it->second.mode == SelfMode::Auto)
            entries_.erase(it);
    }
    mutable std::mutex mtx_;
    std::unordered_map<BotId, Entry> entries_;
};

// ---- Gates ----

// How an attack on a target stands to the fight (BotIntentEmitter::fight_start reads it from the snapshot).
enum class FightStart : uint8_t
{
    AttacksMe,   // the target attacks the bot (its victim is the bot, or it is one of the bot's attackers): defending itself
    Ongoing,     // the target fights, but not the bot (the group's or someone else's fight): engaging
    New,         // neither the bot nor the target is in combat: pulling
};

inline Mask FightNeed(FightStart f)
{
    return f == FightStart::New ? Mask(Pull) : f == FightStart::Ongoing ? Mask(Engage) : Mask(0);
}

// What BotIntentEmitter::self_spell_need reads from SpellInfo and the snapshot.
struct SpellFacts
{
    bool known       = false;   // the spell exists (no SpellInfo: nothing is gated)
    bool positive    = false;   // SpellInfo::IsPositive
    bool heals       = false;   // a heal effect or a periodic heal aura
    bool resurrects  = false;   // a resurrection effect (not the pet's)
    bool dispels     = false;   // removes magic or a curse (directly or by a periodic triggered spell)
    bool cleanses    = false;   // removes a poison or a disease
    bool summons_pet = false;   // calls, summons or revives the pet
    bool taunts      = false;   // forces the target to attack the caster (effect Attack Me or a taunt aura)
    bool auto_repeat = false;   // Auto Shot, Shoot
    bool on_self     = false;   // aimed at the bot itself
    bool on_pet      = false;   // aimed at its own pet
    bool has_target  = false;   // a unit target is named
    bool pet_cast    = false;   // the pet casts it
    FightStart fight = FightStart::AttacksMe;   // harmful spells: how the target stands to the fight
    bool interrupts  = false;   // an interrupt effect or a silence aura
    bool target_casting = false;   // the target is casting right now (NearbyUnit::is_casting)
    bool on_selection = true;   // the target is the player's own selected target (or the spell has no unit target)
    uint32_t first_rank = 0;    // the spell's first rank (SpellMgr::GetFirstSpellInChain), for the cooldown lists
    bool periodic_damage = false;   // a periodic damage aura (a DoT)
    bool raid_group  = false;   // the bot is in a raid group (heals on others then need HealRaid, else HealGroup)
};

// The cooldowns the Classic rotations use (Combat/Apl/Apl_Classic_*.cpp constants, vanilla rank-1 ids). A test checks every id here
// is one of those constants, so no id is made up. A spell on one of the lists needs its feature on top of what its kind needs.
inline constexpr uint32_t kDefensiveCooldowns[] = {
    871,     // Shield Wall
    12975,   // Last Stand
    5277,    // Evasion
    11958,   // Ice Block
    11426,   // Ice Barrier
    642,     // Divine Shield
    498,     // Divine Protection
    22812,   // Barkskin
    22842,   // Frenzied Regeneration
    13908,   // Desperate Prayer
};
inline constexpr uint32_t kOffensiveCooldowns[] = {
    1719,    // Recklessness
    12328,   // Death Wish
    12042,   // Arcane Power
    12043,   // Presence of Mind
    11129,   // Combustion
    12472,   // Cold Snap
    13750,   // Adrenaline Rush
    13877,   // Blade Flurry
    14177,   // Cold Blood
    3045,    // Rapid Fire
    19574,   // Bestial Wrath
    10060,   // Power Infusion
    14751,   // Inner Focus
    16166,   // Elemental Mastery
    16188,   // Nature's Swiftness (shaman)
    17116,   // Nature's Swiftness (druid)
    29166,   // Innervate
    740,     // Tranquility
};

inline Mask CooldownNeed(uint32_t first_rank)
{
    if (!first_rank)
        return 0;
    for (uint32_t id : kDefensiveCooldowns)
        if (id == first_rank) return AutoDefense;
    for (uint32_t id : kOffensiveCooldowns)
        if (id == first_rank) return Cooldowns;
    return 0;
}

// The features a cast needs.
//   friendly: the pet's own spell -> Pet; resurrection -> Resurrect; on its own pet or calling it -> Pet; a heal -> Heal; magic /
//             curse removal -> Dispel (a spell that removes both kinds, as Cleanse, counts as Dispel); poison / disease removal ->
//             Cleanse; anything else on another unit -> Buff; on itself (forms, stances, self buffs) -> nothing.
//   harmful:  Combat, plus Pull / Engage by the fight, AutoAttack for Auto Shot and Shoot, Taunt for taunts, Pet for the pet's own
//             spells; on itself or its pet (Life Tap, Bloodrage, Dark Pact) -> nothing.
//   both:     a spell on the cooldown lists also needs AutoDefense / Cooldowns.
//   harmful:  also Interrupt for an interrupt or silence at a casting target, Targeting for a target the player has not selected.
inline Mask SpellKindNeed(SpellFacts const& f)
{
    if (f.positive)
    {
        if (f.pet_cast)                  return Pet;
        if (f.resurrects)                return Resurrect;
        if (f.on_pet || f.summons_pet)   return Pet;
        if (f.heals)
            return Mask(Heal | (f.on_self || !f.has_target ? HealSelf : f.raid_group ? HealRaid : HealGroup));
        if (f.dispels)                   return Dispel;
        if (f.cleanses)                  return Cleanse;
        return f.has_target && !f.on_self ? Mask(Buff) : Mask(0);
    }
    if (f.on_self || f.on_pet)
        return 0;
    Mask need = Combat | FightNeed(f.fight);
    if (f.auto_repeat) need |= AutoAttack;
    if (f.taunts)      need |= Taunt;
    if (f.pet_cast)    need |= Pet;
    if (f.interrupts && f.target_casting) need |= Interrupt;
    if (f.has_target && !f.on_selection)  need |= Targeting;
    if (f.periodic_damage)                need |= Dot;
    return need;
}

inline Mask SpellNeed(SpellFacts const& f)
{
    if (!f.known)
        return 0;
    return SpellKindNeed(f) | CooldownNeed(f.first_rank);
}

// The intent families BotIntentEmitter::self_denied sorts every intent kind into.
enum class IntentKind : uint8_t { Other, Move, Travel, Npc, Loot, Attack, PetAttack, PetManage, Face, Equip, Spell };

// What an intent of that family needs; attacks add Pull / Engage by the fight and Targeting when the target is not the player's
// selection, spells come from SpellNeed.
inline Mask IntentNeed(IntentKind k, FightStart fight, bool on_selection = true)
{
    Mask const pick = on_selection ? Mask(0) : Mask(Targeting);
    switch (k)
    {
        case IntentKind::Move:      return Move;
        case IntentKind::Travel:    return Mask(Move | Npc);   // flight master: walks there and talks to him
        case IntentKind::Npc:       return Npc;
        case IntentKind::Loot:      return Loot;
        case IntentKind::Attack:    return Mask(Combat | AutoAttack | FightNeed(fight) | pick);
        case IntentKind::PetAttack: return Mask(Combat | Pet | FightNeed(fight) | pick);
        case IntentKind::PetManage: return Pet;
        case IntentKind::Face:      return Facing;
        case IntentKind::Equip:     return AutoEquip;
        default:                    return 0;
    }
}

// Is an intent that needs `need` allowed under `have`?
constexpr bool Allows(Mask have, Mask need) { return (have & need) == need; }

// ---- The `.playerbot self` command words (pure parse; the handler in cs_playerbot_v2.cpp carries it out) ----
enum class Verb : uint8_t { Status, On, Off, Help, Reset, Set, Only, Role, Mode, Profile, Invalid };

enum class ProfileAction : uint8_t { List, Save, Load, Delete };

// A profile name: 1-24 characters a-z, 0-9, '_' or '-' (already lower case from SplitWords). Kept short and plain so it is safe in
// SQL, in the add-on wire and in a chat line.
inline bool ValidProfileName(std::string_view n)
{
    if (n.empty() || n.size() > 24)
        return false;
    for (char c : n)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'))
            return false;
    return true;
}

struct Command
{
    Verb        verb = Verb::Invalid;
    Mask        on   = 0;              // Set: features to turn on; On/Only: the features named (0 = none named)
    Mask        off  = 0;              // Set: features to turn off
    bool        has_group = false;     // Status: only this group
    FeatureGroup group = FeatureGroup::General;
    SelfRole    role = SelfRole::Auto; // Role
    SelfMode    mode = SelfMode::Auto; // Mode (also preset solo / dungeon / raid)
    bool        raid_status = false;   // Status: `status raid` (group and raid awareness)
    ProfileAction profile = ProfileAction::List;   // Profile
    std::string name;                  // Profile: the profile name
    std::string error;                 // Invalid: what is wrong, for the reply
};

// Lower-case words, split at space, comma and tab; "single target" is one word (the specification writes it with a blank).
inline std::vector<std::string> SplitWords(std::string_view arg)
{
    std::vector<std::string> words;
    std::string w;
    for (char c : arg)
    {
        if (c == ' ' || c == ',' || c == '\t')
        {
            if (!w.empty()) words.push_back(std::move(w));
            w.clear();
        }
        else
            w += (c >= 'A' && c <= 'Z') ? char(c + 32) : c;
    }
    if (!w.empty()) words.push_back(std::move(w));
    for (size_t i = 0; i + 1 < words.size(); ++i)
        if (words[i] == "single" && words[i + 1] == "target")
        {
            words[i] = "singletarget";
            words.erase(words.begin() + std::ptrdiff_t(i + 1));
        }
    return words;
}

// Forms understood:
//   (empty) | status [general|combat|tank|healer|dps]      help      reset
//   on [<feature> ...]          off
//   set <feature> on|off [<feature> on|off ...]
//   only <feature> [<feature> ...]
//   <feature> on|off [<feature> on|off ...]    (the short form of set: `.playerbot self loot off`)
//   role auto|tank|healer|dps
//   mode auto|combat|raid|custom          preset solo|dungeon|raid   (solo = auto, dungeon = combat, raid = raid)
//   status raid
//   profile list | profile save|load|delete <name>
inline Command Parse(std::string_view arg)
{
    std::vector<std::string> const words = SplitWords(arg);
    Command c;
    auto const fail = [&c](std::string msg) { c.verb = Verb::Invalid; c.error = std::move(msg); return c; };
    auto const unknown = [](std::string const& w)
    {
        if (char const* why = NotYet(w))
        {
            std::string const reason = why;
            if (reason.starts_with("not supported"))
                return "'" + w + "' is " + reason;
            return "'" + w + "' is not available yet (" + reason + ")";
        }
        return "unknown feature '" + w + "'";
    };
    auto const features_from = [&](size_t from, Mask& out) -> bool
    {
        out = 0;
        for (size_t i = from; i < words.size(); ++i)
        {
            Mask const f = ParseFeature(words[i]);
            if (!f) { c.error = unknown(words[i]); return false; }
            out |= f;
        }
        return true;
    };
    auto const pairs_from = [&](size_t from) -> bool
    {
        if (words.size() <= from || (words.size() - from) % 2 != 0)
        {
            c.error = words.size() > from && NotYet(words[from]) ? unknown(words[from]) : std::string("expected <feature> on|off");
            return false;
        }
        for (size_t i = from; i + 1 < words.size(); i += 2)
        {
            Mask const f = ParseFeature(words[i]);
            std::string const& v = words[i + 1];
            if (!f) { c.error = unknown(words[i]); return false; }
            if (v == "on")       { c.on |= f; c.off &= ~f; }
            else if (v == "off") { c.off |= f; c.on &= ~f; }
            else { c.error = "'" + v + "' is not on or off"; return false; }
        }
        return true;
    };

    if (words.empty()) { c.verb = Verb::Status; return c; }
    std::string const& w0 = words[0];
    if (w0 == "status")
    {
        if (words.size() == 1) { c.verb = Verb::Status; return c; }
        if (words.size() > 2) return fail("expected status [general|combat|tank|healer|dps]");
        std::string const& g = words[1];
        c.has_group = true;
        if (g == "general")      c.group = FeatureGroup::General;
        else if (g == "combat")  c.group = FeatureGroup::Combat;
        else if (g == "tank")    c.group = FeatureGroup::Tank;
        else if (g == "healer")  c.group = FeatureGroup::Healer;
        else if (g == "dps")     c.group = FeatureGroup::Dps;
        else if (g == "raid")    { c.raid_status = true; c.has_group = false; }
        else                     return fail("unknown status group '" + g + "'");
        c.verb = Verb::Status;
        return c;
    }
    if (w0 == "help" && words.size() == 1)  { c.verb = Verb::Help;  return c; }
    if (w0 == "reset" && words.size() == 1) { c.verb = Verb::Reset; return c; }
    if (w0 == "off" && words.size() == 1)   { c.verb = Verb::Off;   return c; }
    if (w0 == "role")
    {
        if (words.size() != 2) return fail("expected role auto|tank|healer|dps");
        std::string const& r = words[1];
        if (r == "auto")                         c.role = SelfRole::Auto;
        else if (r == "tank")                    c.role = SelfRole::Tank;
        else if (r == "healer" || r == "heal")   c.role = SelfRole::Healer;
        else if (r == "dps" || r == "damage")    c.role = SelfRole::Dps;
        else if (r == "hybrid")                  return fail("'role hybrid' is not available: no Classic rotation mixes roles");
        else                                     return fail("unknown role '" + r + "'");
        c.verb = Verb::Role;
        return c;
    }
    if (w0 == "mode")
    {
        if (words.size() != 2) return fail("expected mode auto|combat|raid|custom");
        std::string const& m = words[1];
        if (m == "auto")                   c.mode = SelfMode::Auto;
        else if (m == "combat")            c.mode = SelfMode::Combat;
        else if (m == "raid")              c.mode = SelfMode::Raid;
        else if (m == "custom")            c.mode = SelfMode::Custom;
        else                               return fail("unknown mode '" + m + "'");
        c.verb = Verb::Mode;
        return c;
    }
    if (w0 == "preset")
    {
        if (words.size() != 2) return fail("expected preset solo|dungeon|raid");
        std::string const& p = words[1];
        if (p == "solo")                   c.mode = SelfMode::Auto;
        else if (p == "dungeon")           c.mode = SelfMode::Combat;
        else if (p == "raid")              c.mode = SelfMode::Raid;
        else                               return fail("unknown preset '" + p + "'");
        c.verb = Verb::Mode;
        return c;
    }
    if (w0 == "profile")
    {
        if (words.size() == 2 && words[1] == "list") { c.verb = Verb::Profile; c.profile = ProfileAction::List; return c; }
        if (words.size() != 3) return fail("expected profile list | profile save|load|delete <name>");
        std::string const& a = words[1];
        if (a == "save")        c.profile = ProfileAction::Save;
        else if (a == "load")   c.profile = ProfileAction::Load;
        else if (a == "delete") c.profile = ProfileAction::Delete;
        else                    return fail("unknown profile action '" + a + "'");
        if (!ValidProfileName(words[2]))
            return fail("a profile name is 1-24 letters, digits, '_' or '-'");
        c.name = words[2];
        c.verb = Verb::Profile;
        return c;
    }
    if (w0 == "on")
    {
        if (!features_from(1, c.on)) return fail(c.error);
        c.verb = Verb::On;
        return c;
    }
    if (w0 == "only")
    {
        if (words.size() < 2) return fail("expected at least one feature");
        if (!features_from(1, c.on)) return fail(c.error);
        c.verb = Verb::Only;
        return c;
    }
    if (w0 == "set")
    {
        if (!pairs_from(1)) return fail(c.error);
        c.verb = Verb::Set;
        return c;
    }
    if (ParseFeature(w0) || NotYet(w0))
    {
        if (!pairs_from(0)) return fail(c.error);
        c.verb = Verb::Set;
        return c;
    }
    return fail("unknown command '" + w0 + "'");
}

// The new mask a Set / Only / On command leaves; Reset gives kAll, the others keep `current`.
inline Mask Apply(Command const& c, Mask current)
{
    switch (c.verb)
    {
        case Verb::Set:   return Sanitize((current | c.on) & ~c.off);
        case Verb::Only:  return Sanitize(c.on);
        case Verb::On:    return c.on ? Sanitize(c.on) : current;
        case Verb::Reset: return kSelfDefault;
        case Verb::Mode:  return ModeMask(c.mode, current);
        default:          return current;
    }
}

// The mode a command leaves: a feature change makes it custom, reset makes it auto, a mode command sets it.
inline SelfMode ModeAfter(Command const& c, SelfMode current)
{
    switch (c.verb)
    {
        case Verb::Set:
        case Verb::Only:  return SelfMode::Custom;
        case Verb::On:    return c.on ? SelfMode::Custom : current;
        case Verb::Reset: return SelfMode::Auto;
        case Verb::Mode:  return c.mode;
        default:          return current;
    }
}

// ---- Profiles: what is stored (playerbot_v2_squad_preset.payload_json, preset_name "self:<name>") ----
// "self1;features=<mask>;role=<role>;mode=<mode>". Decode validates every part: an unknown version, a missing or broken field, a
// role the class cannot play or a mode name it does not know make the whole profile invalid, so a damaged row never half-applies.
struct ProfileData { Mask features = kAll; SelfRole role = SelfRole::Auto; SelfMode mode = SelfMode::Auto; };

inline std::string EncodeProfile(ProfileData const& d)
{
    return std::string("self1;features=") + std::to_string(unsigned(Sanitize(d.features))) + ";role=" + RoleName(d.role) +
           ";mode=" + ModeName(d.mode);
}

inline bool DecodeProfile(std::string_view text, uint8_t cls, ProfileData& out)
{
    ProfileData d;
    bool has_features = false, has_role = false, has_mode = false;
    size_t pos = 0;
    bool first = true;
    while (pos <= text.size())
    {
        size_t end = text.find(';', pos);
        if (end == std::string_view::npos) end = text.size();
        std::string_view const part = text.substr(pos, end - pos);
        pos = end + 1;
        if (first)
        {
            if (part != "self1") return false;
            first = false;
            continue;
        }
        size_t const eq = part.find('=');
        if (eq == std::string_view::npos) return false;
        std::string_view const key = part.substr(0, eq), val = part.substr(eq + 1);
        if (key == "features")
        {
            if (val.empty() || val.size() > 10) return false;
            uint64_t v = 0;
            for (char ch : val)
            {
                if (ch < '0' || ch > '9') return false;
                v = v * 10 + uint64_t(ch - '0');
            }
            if (v > 0xFFFFFFFFull) return false;
            d.features = Sanitize(Mask(v));
            has_features = true;
        }
        else if (key == "role")
        {
            if (val == "auto") d.role = SelfRole::Auto;
            else if (val == "tank") d.role = SelfRole::Tank;
            else if (val == "healer") d.role = SelfRole::Healer;
            else if (val == "dps") d.role = SelfRole::Dps;
            else return false;
            if (!ClassCanRole(cls, d.role)) return false;
            has_role = true;
        }
        else if (key == "mode")
        {
            if (val == "auto") d.mode = SelfMode::Auto;
            else if (val == "combat") d.mode = SelfMode::Combat;
            else if (val == "raid") d.mode = SelfMode::Raid;
            else if (val == "custom") d.mode = SelfMode::Custom;
            else return false;
            has_mode = true;
        }
        else
            return false;
        if (end == text.size()) break;
    }
    if (first || !has_features || !has_role || !has_mode)
        return false;
    out = d;
    return true;
}

// ---- Idle rules: the features a rule needs, by its name ----
// IdleRuleRegistry::tick skips the rule while one of them is off. 0 = the rule runs whatever the mask (survival, rest, group invites,
// upkeep the bot does where it stands).
inline Mask IdleRuleSelfFeatures(std::string_view name)
{
    auto const starts = [&name](std::string_view p) { return name.starts_with(p); };
    Mask need = 0;
    // Talking to an NPC or using an object.
    if (starts("idle:vendor_visit") || starts("idle:legacy_vendor_dispatch") || starts("idle:critical_repair") ||
        starts("idle:walk_to_known_vendor") || starts("idle:walk_vendor_") || starts("idle:trainer") ||
        starts("idle:quest_accept") || starts("idle:quest_auto_accept") || starts("idle:quest_turnin") ||
        starts("idle:walk_to_quest_ender") || starts("idle:wq_") || starts("idle:bank_") || starts("idle:guild_bank_") ||
        starts("idle:mail") || starts("idle:walk_to_known_mailbox") || starts("idle:walk_mailbox_") || starts("idle:ah_") ||
        starts("idle:rpg_ah_trip") || starts("idle:rpg_talk") || starts("idle:homebind") || starts("idle:walk_to_innkeeper") ||
        starts("idle:walk_innkeeper_") || starts("idle:taxi_discover") || starts("idle:look_at_npc") || starts("idle:capital_bag_run") ||
        starts("idle:town_errand") || starts("idle:loot_chest") || starts("idle:craft_order_") || starts("idle:pet_swap_from_stable") ||
        // 0.1.40: questing, shopping and the trips to an NPC (each one ends at an NPC or a quest object)
        starts("idle:quest_") || starts("idle:companion_quest_") || starts("idle:resolve_junk_quests") || starts("idle:buy_") ||
        starts("idle:repair") || starts("idle:proactive_repair_route") || starts("idle:dungeon_self_repair") ||
        starts("idle:vendor_sell_trash") || starts("idle:travel_to_vendor") || starts("idle:travel_to_trainer") ||
        starts("idle:learn_recipe") || starts("idle:fly_to_taxi") || starts("idle:taxi_flight") || starts("idle:wait_for_flightmaster") ||
        // Town life and errands without a fight (the CombatBot mode switches npc off): roaming towns and hubs, wandering, gathering,
        // crafting, guild charters, the world event.
        starts("idle:rpg_") || starts("idle:town_linger") || starts("idle:travel_to_hub") || starts("idle:walk_to_known_hub") ||
        starts("idle:wander") || starts("idle:gather") || starts("idle:craft_") || starts("idle:mill") || starts("idle:prospect") ||
        starts("idle:disenchant") || starts("idle:guild_charter") || starts("idle:scourge_invasion"))
        need |= Npc;
    // Looting and skinning.
    if (starts("idle:loot_") || starts("idle:skin_corpse"))
        need |= Loot;
    // Healing out of combat.
    if (starts("idle:kind_heal") || starts("idle:ooc_heal") || starts("idle:dungeon_ooc_heal"))
        need |= Heal;
    // Buffs out of combat (own and on others). Stances, forms, auras and weapon coatings are part of the rotation and stay.
    if (starts("idle:kind_buff") || starts("idle:always_buff") || starts("idle:self_buff") || starts("idle:bg_self_buff") ||
        starts("idle:classic_blessings") || starts("idle:classic_raid_buffs") || starts("idle:classic_fear_ward"))
        need |= Buff;
    // Resurrecting the dead.
    if (starts("idle:kind_rez") || starts("idle:ooc_rez") || starts("idle:dungeon_ooc_rez"))
        need |= Resurrect;
    // Eating, drinking and bandaging after a fight.
    if (starts("idle:ooc_eat_food") || starts("idle:ooc_bandage") || starts("idle:cannibalize") || starts("idle:bg_ooc_eat_drink") ||
        starts("idle:dungeon_healer_drink"))
        need |= Recovery;
    // Potions in and out of combat (the combat survival item is gated in State_InCombat MaybeUseSurvivalItem).
    if (starts("idle:ic_potion") || starts("idle:ooc_potion"))
        need |= Potion;
    // Changing the gear: upgrades, bags, the raid's resistance gear and Onyxia cloak (equip intents are gated at the emit too).
    if (starts("idle:auto_equip") || starts("idle:equip_upgrade") || starts("idle:equip_bag_upgrade") ||
        starts("idle:dungeon_auto_equip") || starts("idle:classic_resist_gear") || starts("idle:classic_onyxia_cloak"))
        need |= AutoEquip;
    // Stepping out of hazards (the in-combat ground-zone step-out is gated in State_Idle RaidHazardStepOut / AreaAttackStepOut).
    if (starts("idle:flee_hazard") || starts("idle:dungeon_step_out_dangerous_aura") || starts("idle:dungeon_spread_on_self_aura") ||
        starts("idle:phase_aware_spread") || starts("idle:arena_avoid_hazard"))
        need |= Avoidance;
    // The pet: calling, healing, recalling, assisting, swapping and taming.
    if (starts("idle:pet") || starts("idle:assist_pet") || starts("idle:bg_pet") || starts("idle:tame_beast"))
        need |= Pet;
    // Seeking out a fight.
    if (starts("idle:grind_roam") || starts("idle:pursue_quest_pull_threat") || starts("idle:world_pvp_ambush") ||
        starts("idle:town_duel") || starts("idle:gate_duel") || starts("idle:gate_challenge") ||
        starts("idle:sight_pull") || starts("idle:tank_pull_next") || starts("idle:engage_nearby_mob"))
        need |= Pull;
    // Every rule that walks the bot somewhere. Most errands above walk too, so with Move off they stop as well.
    if (starts("idle:walk_") || starts("idle:wander") || starts("idle:pursue_quest_") || starts("idle:far_same_map_travel") ||
        starts("idle:rejoin_") || starts("idle:ride_with_owner") || starts("idle:transport_ride") || starts("idle:soak_") ||
        starts("idle:party_follow") || starts("idle:move_to_corpse") || starts("idle:rpg_") || starts("idle:town_linger") ||
        starts("idle:bag_hearth") || starts("idle:swim_stuck") || starts("idle:leave_") || starts("idle:water_escape") ||
        starts("idle:dungeon_quest_approach") || starts("idle:bg_jit_staging") || starts("idle:gathering") || starts("idle:gather") ||
        starts("idle:inn_rest") || starts("idle:vendor_visit") || starts("idle:quest_accept_approach") ||
        starts("idle:quest_auto_accept_approach") || starts("idle:critical_repair_approach") || starts("idle:critical_repair_walk") ||
        starts("idle:capital_bag_run") || starts("idle:town_errand") ||
        // 0.1.40: long trips (travel planner, mounts, hearth, portals, ships)
        starts("idle:travel_plan_") || starts("idle:travel_to_") || starts("idle:mount_for_travel") ||
        starts("idle:hearth_to_distant_goal") || starts("idle:alt_hearth_to_distant_goal") || starts("idle:use_portal") ||
        starts("idle:board_transport") || starts("idle:cast_self_teleport") || starts("idle:use_areatrigger_teleport") ||
        starts("idle:fly_to_taxi"))
        need |= Move;
    return need;
}

} // namespace Playerbot::SelfControl
