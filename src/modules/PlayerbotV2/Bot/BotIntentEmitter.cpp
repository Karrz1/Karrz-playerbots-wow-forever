#include "BotIntentEmitter.h"
#include "ClassTables.h"   // IsTankSpec: the tank area-aggro gate
#include <atomic>
#include <mutex>
#include "BotAI.h"
#include "CcDeny.h"
#include "AoeDeny.h"
#include "BotSnapshot.h"
#include "BotSnapshotView.h"
#include "PullDelay.h"
#include "Log.h"
#include "GameTime.h"
#include <unordered_map>
#include <string_view>
#include "SharedDefines.h"
#include "SpellInfo.h"
#include <algorithm>
#include "SpellMgr.h"
#include "Threading/IntentQueue.h"
#include "../Services.h"
#include "../Diagnostics/PerfCounters.h"

namespace Playerbot {

bool BotIntentEmitter::push(Intent i)
{
    if (!queue_) return false;
    if (!queue_->push(std::move(i)))
    {
        // Per-bot ring overflow. The intent is silently dropped — the
        // rotation will re-fire next tick. We track here so SystemStatus
        // surfaces a sustained backlog as a real signal rather than
        // silently degrading bot responsiveness.
        if (Services::Initialized())
            Services::Perf().record_intent_dropped();
        return false;
    }
    return true;
}

// ---- Raid damage-school rule (PveOrder::SchoolHint) ----

namespace {

std::string SchoolNames(uint8 mask)
{
    static char const* const kNames[] = { "physical", "holy", "fire", "nature", "frost", "shadow", "arcane" };
    std::string out;
    for (uint8 b = 0; b < 7; ++b)
    {
        if (!(mask & (1u << b))) continue;
        if (!out.empty()) out += '+';
        out += kNames[b];
    }
    return out.empty() ? std::string("none") : out;
}

char const* SchoolSpellName(SpellInfo const* si)
{
    return si && si->SpellName ? (*si->SpellName)[LOCALE_enUS] : "?";
}

} // namespace

uint8 BotIntentEmitter::SpellSchoolMaskOf(uint32 spell_id, uint8 wand_school_mask)
{
    // sSpellMgr is a read-only store after load; the Classic APL helpers read
    // it from the bot workers the same way (ApClassicHeal.h).
    SpellInfo const* si = spell_id ? sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE) : nullptr;
    if (!si) return 0;
    // Spell::Spell: a wand user's ranged-attack spell deals the wand's school.
    // wand_school_mask is only set for wand users holding a ranged weapon.
    if (wand_school_mask && si->GetAttackType() == RANGED_ATTACK)
        return wand_school_mask;
    return uint8(si->GetSchoolMask() & SPELL_SCHOOL_MASK_ALL);
}

uint8 BotIntentEmitter::LockedSchools(BotSnapshot const& snap)
{
    constexpr uint32 SHADOWFORM = 15473;   // "unable to cast Holy spells while in this form"
    return BotSnapshotView(snap).has_aura(SHADOWFORM) ? uint8(SPELL_SCHOOL_MASK_HOLY) : uint8(0);
}

bool BotIntentEmitter::school_blocked(uint32 spell_id, ObjectGuid target)
{
    if (!school_snap_) return false;
    PveOrder const& po = school_snap_->pve_order;
    // Resolve the unit the spell lands on: the explicit target, or for a
    // target-less harmful single-target spell the bot's selection (what the
    // core falls back to). Self-centred AoE (no explicit unit) is not gated.
    ObjectGuid t = target;
    SpellInfo const* si = nullptr;
    auto info = [&]() -> SpellInfo const*
    {
        if (!si) si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
        return si;
    };
    if (t.IsEmpty())
    {
        if (!info() || !si->NeedsExplicitUnitTarget()) return false;
        t = school_snap_->combat.current_target;
    }
    PveOrder::SchoolHint const* h = po.school_hint_for(t);
    if (!h || !h->avoid_mask) return false;
    // Only harmful spells: buffs, heals and dispels on allies never reach a
    // hinted enemy, and a positive spell carries no damage school.
    if (!info() || si->IsPositive()) return false;
    return (SpellSchoolMaskOf(spell_id, school_snap_->consumables.wand_school_mask) & h->avoid_mask) != 0;
}

void BotIntentEmitter::note_school_cast(uint32 spell_id, ObjectGuid target)
{
    if (!school_snap_ || !ai_) return;
    ObjectGuid const t = target.IsEmpty() ? school_snap_->combat.current_target : target;
    PveOrder::SchoolHint const* h = school_snap_->pve_order.school_hint_for(t);
    if (!h) return;
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si || si->IsPositive()) return;
    BotAI::RaidSchoolState& rs = ai_->raid_school();
    if (rs.log_target == t && rs.log_prefer == h->prefer_mask && rs.log_avoid == h->avoid_mask) return;
    rs.log_target = t;
    rs.log_prefer = h->prefer_mask;
    rs.log_avoid  = h->avoid_mask;
    uint8 const school = SpellSchoolMaskOf(spell_id, school_snap_->consumables.wand_school_mask);
    uint8 const locked = LockedSchools(*school_snap_);
    uint8 const usable_prefer = uint8(h->prefer_mask & ~h->avoid_mask & ~locked);
    std::string pick = SchoolSpellName(si);
    if (h->prefer_mask && !usable_prefer && (h->prefer_mask & ~h->avoid_mask & locked))
        pick += " (" + SchoolNames(uint8(h->prefer_mask & locked)) + " locked out by the bot's form)";
    else if (h->prefer_mask && !(school & usable_prefer))
        pick = "no spell of that school (" + pick + ")";
    TC_LOG_INFO("playerbot.v2", "[raid_school] {} on {}: prefer {} / avoid {} -> {}",
        school_snap_->identity.name, t.ToString(), SchoolNames(h->prefer_mask), SchoolNames(h->avoid_mask), pick);
}

uint8 BotIntentEmitter::pet_hold_mask(ObjectGuid target) const
{
    if (!school_snap_) return 0;
    PveOrder::SchoolHint const* h = school_snap_->pve_order.school_hint_for(target);
    if (!h) return 0;
    uint8 const pet_schools = school_snap_->pet.pet_damage_school_mask
        ? school_snap_->pet.pet_damage_school_mask : uint8(SPELL_SCHOOL_MASK_NORMAL);
    return uint8(h->avoid_mask & pet_schools);
}

bool BotIntentEmitter::hold_pet(ObjectGuid target, uint8 mask)
{
    if (!ai_) return false;
    BotAI::RaidSchoolState& rs = ai_->raid_school();
    if (rs.pet_hold_target == target && rs.pet_hold_mask == mask) return false;
    // Passive first so the follow sticks: a defensive / aggressive pet would
    // re-engage the mob as soon as it hits the pet or its owner.
    bool const passive = emit(HunterPetIntent{PetSetReactStateIntent{0 /*REACT_PASSIVE*/}});
    bool const follow  = emit(HunterPetIntent{PetSetCommandStateIntent{1 /*COMMAND_FOLLOW*/}});
    if (!passive || !follow) return passive || follow;   // retried next tick
    if (rs.pet_hold_target != target || rs.pet_hold_mask != mask)
        TC_LOG_INFO("playerbot.v2", "[raid_school] {} pet {} on {}: holds (avoid {})",
            school_snap_->identity.name, school_snap_->pet.pet_name, target.ToString(), SchoolNames(mask));
    rs.pet_hold_target = target;
    rs.pet_hold_mask   = mask;
    return true;
}

bool BotIntentEmitter::pet_attack(ObjectGuid target)
{
    if (uint8 const mask = pet_hold_mask(target))
        return hold_pet(target, mask);   // already held there: nothing pushed
    const bool pushed = emit(PetAttackIntent{target});
    // PetAttack puts the pet on `target`: any hold is over.
    if (pushed && ai_)
    {
        ai_->raid_school().pet_hold_target = ObjectGuid::Empty;
        ai_->raid_school().pet_hold_mask   = 0;
    }
    return pushed;
}

namespace {

// The CcDeny kind of a spell: its rank in the table, else its first rank's, else (a harmful spell only) the crowd-control mechanic its
// effects carry, so a Forever spell id missing from the table still counts.
uint16 SpellCcKind(uint32 spell_id)
{
    if (uint16 const k = CcDeny::KindOfSpell(spell_id))
        return k;
    if (uint32 const first = sSpellMgr->GetFirstSpellInChain(spell_id); first && first != spell_id)
        if (uint16 const k = CcDeny::KindOfSpell(first))
            return k;
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si || si->IsPositive())
        return 0;
    uint64 const m = si->GetAllEffectsMechanicMask();
    auto const has = [m](Mechanics mech) { return (m & (uint64(1) << mech)) != 0; };
    uint16 k = 0;
    if (has(MECHANIC_FEAR) || has(MECHANIC_HORROR) || has(MECHANIC_TURN)) k |= CcDeny::Fear;
    if (has(MECHANIC_POLYMORPH)) k |= CcDeny::Polymorph;
    if (has(MECHANIC_BANISH))    k |= CcDeny::Banish;
    if (has(MECHANIC_SHACKLE))   k |= CcDeny::Shackle;
    if (has(MECHANIC_SAPPED))    k |= CcDeny::Sap;
    if (has(MECHANIC_SLEEP))     k |= CcDeny::Sleep;
    if (has(MECHANIC_CHARM))     k |= CcDeny::Charm;
    return k;
}

} // namespace

bool BotIntentEmitter::cc_denied(uint32 spell_id) const
{
    return school_snap_ && school_snap_->cc_deny && spell_id && (SpellCcKind(spell_id) & school_snap_->cc_deny) != 0;
}

bool BotIntentEmitter::fight_denied(uint32 spell_id, ObjectGuid target, bool pet) const
{
    if (!school_snap_ || (!school_snap_->no_fight && school_snap_->fight_ignore.empty()))
        return false;
    SpellInfo const* si = nullptr;
    if (spell_id)
    {
        si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
        if (!si || si->IsPositive())
            return false;   // heals, buffs, forms, friendly dispels
        if (!target.IsEmpty() && (target == school_snap_->guid || target == school_snap_->pet.pet_guid))
            return false;   // a spell on itself or its own pet (Bloodrage, Life Tap, Dark Pact) hurts no mob
    }
    if (school_snap_->no_fight)
        return true;
    auto const& list = school_snap_->fight_ignore;
    auto const ignored = [&list](ObjectGuid g) { return !g.IsEmpty() && std::find(list.begin(), list.end(), g) != list.end(); };
    if (!target.IsEmpty())
    {
        if (ignored(target))
            return true;
    }
    else if (pet ? ignored(school_snap_->pet.pet_victim)
                 : (ignored(school_snap_->combat.victim) || ignored(school_snap_->combat.current_target)))
        return true;
    if (si && school_snap_->fight_ignore_near)
    {
        uint32 chain = 0;
        for (SpellEffectInfo const& eff : si->GetEffects())
            if (eff.IsEffect() && eff.ChainTargets > 0 && uint32(eff.ChainTargets) > chain)
                chain = uint32(eff.ChainTargets);
        uint32 const first = sSpellMgr->GetFirstSpellInChain(spell_id);
        if (AoeDeny::IsAoe(false, si->IsAffectingArea(), chain, first ? first : spell_id))
            return true;
    }
    return false;
}

bool BotIntentEmitter::self_keeps(char const* what) const
{
    if (!school_snap_ || !school_snap_->self_bot)
        return false;
    static std::mutex s_mutex;
    static std::unordered_map<BotId, uint32> s_last_ms;
    uint32 const now = GameTime::GetGameTimeMS();
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        uint32& last = s_last_ms[bot_id_];
        if (last != 0 && now - last < 60000u)
            return true;
        last = now ? now : 1u;
    }
    char const* rule = ai_ && ai_->last_rule_fired() ? ai_->last_rule_fired() : "?";
    TC_LOG_INFO("playerbot.v2", "[self_keep] bot {} is a self bot: no {} on its own (last rule {})", bot_id_, what, rule);
    return true;
}

SelfControl::Mask BotIntentEmitter::self_features_now() const
{
    return ai_ ? ai_->self_features() : SelfControl::kAll;
}

SelfControl::Mask BotIntentEmitter::self_spell_need(uint32 spell_id, ObjectGuid target, bool pet, bool ground) const
{
    SelfControl::SpellFacts f;
    SpellInfo const* si = spell_id ? sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE) : nullptr;
    if (!si)
        return SelfControl::SpellNeed(f);
    ObjectGuid const me = school_snap_ ? school_snap_->guid : ObjectGuid::Empty;
    ObjectGuid const my_pet = school_snap_ ? school_snap_->pet.pet_guid : ObjectGuid::Empty;
    f.known       = true;
    f.positive    = si->IsPositive();
    f.has_target  = !target.IsEmpty();
    f.on_self     = f.has_target && target == me;
    f.on_pet      = f.has_target && !my_pet.IsEmpty() && target == my_pet;
    f.pet_cast    = pet;
    f.auto_repeat = si->IsAutoRepeatRangedSpell();
    f.raid_group  = school_snap_ && school_snap_->combat.raid_group;
    // Magic / curse vs poison / disease removal, read from a dispel effect's dispel type (also through a periodic triggered spell:
    // Abolish Poison / Disease cure by a spell they trigger).
    auto const note_dispel = [&f](SpellEffectInfo const& eff)
    {
        if (!eff.IsEffect(SPELL_EFFECT_DISPEL))
            return;
        uint32 const type = uint32(eff.MiscValue);
        if (type == DISPEL_MAGIC || type == DISPEL_CURSE)
            f.dispels = true;
        else if (type == DISPEL_POISON || type == DISPEL_DISEASE)
            f.cleanses = true;
    };
    for (SpellEffectInfo const& eff : si->GetEffects())
    {
        if (eff.IsEffect(SPELL_EFFECT_HEAL) || eff.IsEffect(SPELL_EFFECT_HEAL_PCT) || eff.IsEffect(SPELL_EFFECT_HEAL_MAX_HEALTH) ||
            eff.IsAura(SPELL_AURA_PERIODIC_HEAL))
            f.heals = true;
        if (eff.IsEffect(SPELL_EFFECT_RESURRECT) || eff.IsEffect(SPELL_EFFECT_RESURRECT_WITH_AURA))
            f.resurrects = true;
        if (eff.IsEffect(SPELL_EFFECT_SUMMON_PET) || eff.IsEffect(SPELL_EFFECT_RESURRECT_PET))
            f.summons_pet = true;
        if (eff.IsEffect(SPELL_EFFECT_ATTACK_ME) || eff.IsAura(SPELL_AURA_MOD_TAUNT))
            f.taunts = true;
        if (eff.IsAura(SPELL_AURA_PERIODIC_DAMAGE) || eff.IsAura(SPELL_AURA_PERIODIC_DAMAGE_PERCENT) || eff.IsAura(SPELL_AURA_PERIODIC_LEECH))
            f.periodic_damage = true;
        note_dispel(eff);
        if (eff.IsAura(SPELL_AURA_PERIODIC_TRIGGER_SPELL) && eff.TriggerSpell)
            if (SpellInfo const* trig = sSpellMgr->GetSpellInfo(eff.TriggerSpell, DIFFICULTY_NONE))
                for (SpellEffectInfo const& te : trig->GetEffects())
                    note_dispel(te);
    }
    if (!f.positive && !f.on_self && !f.on_pet)
    {
        f.fight = fight_start(target, ground);
        // A harmful spell that needs a unit target but was sent without one goes at the bot's victim: that is the unit the targeting
        // gate checks. Ground spells and area spells around the caster (Thunder Clap, Arcane Explosion) pick no target: not gated.
        ObjectGuid const aim = !target.IsEmpty() ? target
                             : (ground || !school_snap_ || !si->NeedsExplicitUnitTarget()) ? ObjectGuid::Empty
                             : school_snap_->combat.victim;
        f.has_target = !aim.IsEmpty();
        f.on_selection = on_selection(aim);
        for (SpellEffectInfo const& eff : si->GetEffects())
            if (eff.IsEffect(SPELL_EFFECT_INTERRUPT_CAST) || eff.IsAura(SPELL_AURA_MOD_SILENCE))
                f.interrupts = true;
        if (f.interrupts)
            f.target_casting = target_casting(target);
    }
    uint32 const first = sSpellMgr->GetFirstSpellInChain(spell_id);
    f.first_rank = first ? first : spell_id;
    return SelfControl::SpellNeed(f);
}

bool BotIntentEmitter::on_selection(ObjectGuid target) const
{
    if (!school_snap_ || target.IsEmpty())
        return true;   // nothing known, or no unit target (ground spells): not gated
    return target == school_snap_->combat.current_target;
}

bool BotIntentEmitter::target_casting(ObjectGuid target) const
{
    if (!school_snap_)
        return false;
    ObjectGuid const t = !target.IsEmpty() ? target : school_snap_->combat.victim;
    if (t.IsEmpty())
        return false;
    for (NearbyUnit const& u : school_snap_->combat.attackers)
        if (u.guid == t) return u.is_casting;
    for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
        if (u.guid == t) return u.is_casting;
    return false;
}

SelfControl::FightStart BotIntentEmitter::fight_start(ObjectGuid target, bool ground) const
{
    using SelfControl::FightStart;
    if (!school_snap_)
        return FightStart::AttacksMe;   // nothing known: not gated
    bool const in_combat = school_snap_->vitals.in_combat;
    if (ground)
        return in_combat ? FightStart::AttacksMe : FightStart::New;   // an area spell in its own fight, or one that opens a fight
    ObjectGuid const t = !target.IsEmpty() ? target
                       : !school_snap_->combat.victim.IsEmpty() ? school_snap_->combat.victim : school_snap_->combat.current_target;
    if (t.IsEmpty())
        return in_combat ? FightStart::AttacksMe : FightStart::New;
    // The bot's attackers (units that swing at it, and its PvP partners) attack it.
    for (NearbyUnit const& u : school_snap_->combat.attackers)
        if (u.guid == t)
            return FightStart::AttacksMe;
    for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
        if (u.guid == t)
        {
            if (!u.unit_in_combat)
                return FightStart::New;   // a fresh mob, also while the bot fights another one: a pull (no chain pulls with Pull off)
            if (u.victim == school_snap_->guid)
                return FightStart::AttacksMe;   // a caster nuking the bot from range
            return FightStart::Ongoing;
        }
    // Not in sight of the snapshot: out of combat nothing says it fights already; in combat it is taken as the bot's own fight.
    return in_combat ? FightStart::AttacksMe : FightStart::New;
}

bool BotIntentEmitter::aoe_denied(uint32 spell_id) const
{
    // The owner's "aoe off" (snapshot), or a self bot's player who switched the aoe feature off (SelfControl::Aoe), or the area
    // threat of a self bot tank whose player keeps it (SelfControl::AoeAggro).
    if (!school_snap_ || !spell_id)
        return false;
    bool const tank_area_kept = !self_allows(SelfControl::AoeAggro) &&
        IsTankSpec(school_snap_->identity.cls, uint16(school_snap_->identity.spec));
    if (!(school_snap_->aoe_denied || !self_allows(SelfControl::Aoe) || tank_area_kept))
        return false;
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si)
        return false;
    uint32 chain = 0;
    for (SpellEffectInfo const& eff : si->GetEffects())
        if (eff.IsEffect() && eff.ChainTargets > 0 && uint32(eff.ChainTargets) > chain)
            chain = uint32(eff.ChainTargets);
    uint32 const first = sSpellMgr->GetFirstSpellInChain(spell_id);
    return AoeDeny::IsAoe(si->IsPositive(), si->IsAffectingArea(), chain, first ? first : spell_id);
}

bool BotIntentEmitter::heal_locked(uint32 spell_id) const
{
    if (!school_snap_ || !spell_id || (!school_snap_->vitals.heals_locked && !school_snap_->vitals.heal_lock_armed))
        return false;
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si)
        return false;
    // Holy Shock is a dummy whose script heals a friend: a direct heal under Corrupted Mind (Spell::CheckCast). The bot only casts it on
    // friends as a healer, so it is refused whole; the armed paladin's one heal goes out as Holy Light in its turn (EmitHeal).
    bool direct = si->GetFirstRankSpell()->Id == 20473 || spell_id == 20929 || spell_id == 20930, hot = false;
    for (SpellEffectInfo const& eff : si->GetEffects())
    {
        if (eff.IsEffect(SPELL_EFFECT_HEAL) || eff.IsEffect(SPELL_EFFECT_HEAL_PCT) || eff.IsEffect(SPELL_EFFECT_HEAL_MAX_HEALTH))
            direct = true;
        if (eff.IsAura(SPELL_AURA_PERIODIC_HEAL))
            hot = true;
    }
    if (school_snap_->vitals.heals_locked)
        return direct || hot;   // the same test as the core's Corrupted Mind check (Spell::CheckCast)
    if (si->GetFirstRankSpell()->Id == 20473 || spell_id == 20929 || spell_id == 20930)
        return true;            // armed: not outside the healer's turn, which sends Holy Light
    return hot && !direct;
}

bool BotIntentEmitter::keep_out_denied(uint32 spell_id, ObjectGuid target, bool pet, float const* point) const
{
    if (!school_snap_)
        return false;
    RaidOrder const& o = school_snap_->raid_order;
    if (!o.active || o.keep_out.empty())
        return false;
    SpellInfo const* si = spell_id ? sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE) : nullptr;
    if (spell_id && (!si || si->IsPositive()))
        return false;   // heals, buffs, the pet's own Dash or Phase Shift
    auto const reaches = [&o](float x, float y, float margin)
    {
        for (RaidOrder::KeepOutCircle const& c : o.keep_out)
            if (std::hypot(x - c.x, y - c.y) < c.r + margin)
                return true;
        return false;
    };
    // Only the snapshot's units are placed: an enemy the bot cannot see is not judged here (the brain's pet_recall still holds).
    auto const find = [this](ObjectGuid g) -> NearbyUnit const*
    {
        if (g.IsEmpty())
            return nullptr;
        for (NearbyUnit const& u : school_snap_->combat.attackers)
            if (u.guid == g)
                return &u;
        for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
            if (u.guid == g)
                return &u;
        return nullptr;
    };
    if (pet)
    {
        if (o.pet_recall)
            return true;
        NearbyUnit const* u = find(target.IsEmpty() ? school_snap_->pet.pet_victim : target);
        return u && reaches(u->x, u->y, RaidOrder::kPetMargin);
    }
    if (!si)
        return false;   // the bot's own swing or shot: its moves already end outside the circles
    float radius = 0.0f;
    uint32 chain = 0;
    for (SpellEffectInfo const& eff : si->GetEffects())
    {
        if (!eff.IsEffect())
            continue;
        if (eff.HasRadius(SpellTargetIndex::TargetA))
            radius = std::max(radius, eff.CalcRadius(nullptr, SpellTargetIndex::TargetA).Max);
        if (eff.HasRadius(SpellTargetIndex::TargetB))
            radius = std::max(radius, eff.CalcRadius(nullptr, SpellTargetIndex::TargetB).Max);
        if (eff.ChainTargets > 0)
            chain = std::max(chain, uint32(eff.ChainTargets));
    }
    bool const area = si->IsAffectingArea() || si->IsTargetingArea() || chain > 1;
    if (!area)
        return false;
    if (radius <= 0.0f)
        radius = RaidOrder::kAoeMargin;   // a channel that triggers its area pulses (Rain of Fire, Blizzard), or a chain's jumps
    float x = school_snap_->position.x;
    float y = school_snap_->position.y;
    if (point)
    {
        x = point[0];
        y = point[1];
    }
    else
    {
        ObjectGuid const t = !target.IsEmpty() ? target : si->NeedsExplicitUnitTarget() ? school_snap_->combat.victim : ObjectGuid::Empty;
        if (!t.IsEmpty() && t != school_snap_->guid)
        {
            NearbyUnit const* u = find(t);
            if (!u)
                return false;
            x = u->x;
            y = u->y;
        }
    }
    return reaches(x, y, radius);
}

bool BotIntentEmitter::heal_denied(uint32 spell_id, ObjectGuid target) const
{
    if (!school_snap_ || school_snap_->heal_only.empty() || !spell_id || target.IsEmpty() || target == school_snap_->guid)
        return false;
    auto const& only = school_snap_->heal_only;
    if (std::find(only.begin(), only.end(), target) != only.end())
        return false;
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si || !si->IsPositive())
        return false;
    for (SpellEffectInfo const& eff : si->GetEffects())
    {
        if (eff.IsEffect(SPELL_EFFECT_HEAL) || eff.IsEffect(SPELL_EFFECT_HEAL_PCT))
            return true;
        if (eff.IsAura(SPELL_AURA_PERIODIC_HEAL) || eff.IsAura(SPELL_AURA_SCHOOL_ABSORB))
            return true;
    }
    return false;
}

bool BotIntentEmitter::pet_cast(uint32 spell_id, ObjectGuid target)
{
    if (owner_denied(spell_id))
        return false;
    if (school_snap_)
    {
        SpellInfo const* si = spell_id ? sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE) : nullptr;
        ObjectGuid t = target;
        if (t.IsEmpty() && si && si->NeedsExplicitUnitTarget())
            t = school_snap_->pet.pet_victim;
        if (si && !si->IsPositive())
            if (PveOrder::SchoolHint const* h = school_snap_->pve_order.school_hint_for(t))
                if ((si->GetSchoolMask() & h->avoid_mask) != 0)
                    return false;
    }
    return emit(PetCastSpellIntent{spell_id, target});
}

bool BotIntentEmitter::sync_school_hold(ObjectGuid victim)
{
    if (!school_snap_ || !ai_) return false;
    bool pushed_pet = false;
    // The pet: held off a hinted mob it is fighting (its own pick, an assist
    // or an earlier PetAttack); sent back to the victim once that hint clears.
    {
        PetState const& pet = school_snap_->pet;
        BotAI::RaidSchoolState& rs = ai_->raid_school();
        if (pet.pet_guid.IsEmpty() || !pet.pet_alive)
        {
            rs.pet_hold_target = ObjectGuid::Empty;   // a new pet starts unheld
            rs.pet_hold_mask   = 0;
        }
        else if (uint8 const mask = pet.pet_victim.IsEmpty() ? uint8(0) : pet_hold_mask(pet.pet_victim))
            pushed_pet = hold_pet(pet.pet_victim, mask);
        else if (!rs.pet_hold_target.IsEmpty() && pet_hold_mask(rs.pet_hold_target) == 0)
        {
            // The held target's hint cleared (or it died and left the
            // hints): send the pet back in on the victim, or, with no
            // victim, back to the passive stance a pet gets on summon.
            ObjectGuid const back = rs.pet_hold_target;
            if (!victim.IsEmpty() && pet_hold_mask(victim) == 0)
                pushed_pet = pet_attack(victim);
            else
            {
                pushed_pet = emit(HunterPetIntent{PetSetReactStateIntent{0 /*REACT_PASSIVE*/}});
                if (pushed_pet)
                {
                    rs.pet_hold_target = ObjectGuid::Empty;
                    rs.pet_hold_mask   = 0;
                }
            }
            if (pushed_pet)
                TC_LOG_INFO("playerbot.v2", "[raid_school] {} pet {} on {}: hold over",
                    school_snap_->identity.name, pet.pet_name, back.ToString());
        }
    }
    if (victim.IsEmpty()) return pushed_pet;
    PveOrder::SchoolHint const* h = school_snap_->pve_order.school_hint_for(victim);
    uint8 const white = uint8(SPELL_SCHOOL_MASK_NORMAL | school_snap_->consumables.wand_school_mask);
    uint8 const want = h ? uint8(h->avoid_mask & white) : uint8(0);
    BotAI::RaidSchoolState const& rs = ai_->raid_school();
    if (rs.hold_target == victim && rs.hold_mask == want) return false;
    // A victim with nothing to hold and no hold of ours on it: the engage
    // that set it already left the swing as normal.
    if (rs.hold_target != victim && want == 0)
    {
        ai_->raid_school().hold_target = victim;
        ai_->raid_school().hold_mask   = 0;
        return false;
    }
    return start_attack(victim);
}

// [victim_trace] One line each time a rule starts the attack on another target than the bot's victim, or stops it, while the bot is in
// combat: the source line that emitted it, the victim it had and the last rule. A bear tank in Ragefire Chasm switched between two mobs and
// dropped the swing about five times a second for five seconds (botfix-1206 AFTER, Nimbra: "attacks Molten Elemental", "attacks
// Earthborer", "stops attacking Earthborer" in every 0.2 s), and nothing in the log said which rules did it: [attack_start] is paced per
// target, and most stop paths write nothing. Paced per bot, line, kind and target (3 s), so a flip-flop shows each of its sides.
void BotIntentEmitter::trace_victim(char const* what, ObjectGuid target, std::source_location const& where) const
{
    if (!ai_ || !school_snap_ || !school_snap_->vitals.in_combat)
        return;
    ObjectGuid const victim = school_snap_->combat.victim;
    if (target == victim)
        return;
    std::string_view file = where.file_name();
    if (size_t const slash = file.find_last_of("/\\"); slash != std::string_view::npos)
        file.remove_prefix(slash + 1);
    uint32 const now = school_snap_->published_at_ms;
    uint64_t const key = (school_snap_->guid.GetCounter() << 32) ^ (uint64_t(where.line()) << 8) ^ (uint64_t(what[1]) << 4) ^
                         (target.GetCounter() * 0x9E3779B97F4A7C15ull);
    {
        static std::mutex sMutex;
        static std::unordered_map<uint64_t, uint32> sLast;
        std::lock_guard<std::mutex> lock(sMutex);
        if (sLast.size() > 8192)
            sLast.clear();
        uint32& last = sLast[key];
        if (last && now - last < 3000u)
            return;
        last = now ? now : 1u;
    }
    auto entry_of = [this](ObjectGuid g) -> uint32
    {
        if (g.IsEmpty())
            return 0u;
        for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
            if (u.guid == g)
                return u.entry;
        return g.GetEntry();
    };
    TC_LOG_INFO("playerbot.v2", "[victim_trace] {} {} {} (entry {}) from {}:{}; victim {} (entry {}); last rule {}",
                school_snap_->identity.name, what, target.IsEmpty() ? std::string("-") : target.ToString(), entry_of(target), file, where.line(),
                victim.IsEmpty() ? std::string("none") : victim.ToString(), entry_of(victim), ai_->last_rule_fired() ? ai_->last_rule_fired() : "none");
}

bool BotIntentEmitter::stop_attack(bool clear_ghost_combat, std::source_location where)
{
    bool const pushed = emit(StopAttackIntent{clear_ghost_combat});
    if (pushed && school_snap_ && !school_snap_->combat.victim.IsEmpty())
        trace_victim("stops", ObjectGuid::Empty, where);
    return pushed;
}

bool BotIntentEmitter::start_attack(ObjectGuid target, std::source_location where)
{
    // Per-target lockout against the StartAttack ServerRefused loop. See
    // BotAI::kStartAttackLockoutMs. The lockout is set by the executor
    // when the API call returns ServerRefused (Player::Attack failed —
    // typically immune / phased / faction-locked target). Inside the
    // window the rule's emit becomes a silent no-op; outside, one retry
    // is allowed in case the underlying condition cleared.
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->start_attack_recently_refused(target.GetCounter(), now_ms))
            return false;
    }
    // The damage dealers' wait after their tank's pull (Bot/PullDelay.h): every engage path starts its attack here, so the wait
    // holds whichever rule picked the mob (af76 dev run: the rogue opened 0.1 s after the tank by a path that never asked the hold).
    if (ai_ && school_snap_ && PartyPullDelayHolds(*ai_, BotSnapshotView{ *school_snap_ }, target))
        return false;
    // An enemy the raid brain forbids this bot is attacked by no rule: the raid layer's own steps honour the list, and so must the
    // rotations and the combat state's own target picks, or the bot swings at it between two raid passes and the next pass drops it
    // again. naxx_horsemen af43: resting spare tanks had Mograine forbidden and still opened on him ("attack_start ... last_rule
    // raid:move"), then "raid:drop_target", over and over, so his marks went round every spare and no swap could be made (2 in 444 s).
    // The enemy the order itself names to kill (a fight script's focus, a soak or kill target) is the exception: the brain's generic
    // pass may list it (the order is laid over it later in the pass), and the named one wins, as it did before this check. naxx_gluth
    // af45: after Decimate every DPS had a 5% chow as its script focus and none hit one (0 "raid:script_focus" starts, against 3 of 3 r11
    // runs where the DPS killed them that way); he ate 13 chows, 22% -> 84%, and the raid wiped.
    if (school_snap_ && school_snap_->raid_order.active)
    {
        RaidOrder const& ro = school_snap_->raid_order;
        bool const named = (ro.script_names_target() && target == ro.script_focus) || target == ro.attack_target;
        if (!named && std::find(ro.forbidden_targets.begin(), ro.forbidden_targets.end(), target) != ro.forbidden_targets.end())
            return false;
    }
    // A mob the led melee bot's chase leash keeps it from walking after (BotAI::chase_leashed): the gap-close would drop it again on the
    // next tick, so no rule opens on it. It comes to the group, or the group goes to it.
    if (ai_ && school_snap_ && ai_->chase_leashed(target, school_snap_->published_at_ms))
    {
        static std::mutex sLeashLogMutex;
        static std::unordered_map<uint64_t, uint32_t> sLeashLog;
        uint32_t const now = school_snap_->published_at_ms;
        uint64_t const key = (school_snap_->guid.GetCounter() << 24) ^ target.GetCounter();
        bool log_now = false;
        {
            std::lock_guard<std::mutex> lock(sLeashLogMutex);
            if (sLeashLog.size() > 4096)
                sLeashLog.clear();
            uint32_t& last = sLeashLog[key];
            if (!last || now - last > 5000u)
            {
                last = now ? now : 1u;
                log_now = true;
            }
        }
        if (log_now)
        {
            std::string_view file = where.file_name();
            if (size_t const slash = file.find_last_of("/\\"); slash != std::string_view::npos)
                file.remove_prefix(slash + 1);
            TC_LOG_INFO("playerbot.v2", "[companion_leash] {} does not open on {}: beyond the chase leash of the player it follows (from {}:{})",
                        school_snap_->identity.name, target.ToString(), file, where.line());
        }
        return false;
    }
    // A mob the bot's chase found no path to (BotAI::chase_unreachable, two NoPath builds in a row, kept 10 s) is no target for any
    // rule, as the group fight pick already treats it: the tank's threat rules (pick up a loose mob, Taunt) took it straight back, the
    // pick left it for a mob it could reach on the next tick, and the tank swung at the two in turn five times a second.
    // rookery r3 (13 Dec): a whelp on a raised nest and a Rage Talon Flamescale beside the tank, 15 s of flip-flop, the whelp left at
    // 9 hp and evaded. A mob within melee reach is hitting the bot there and is fought: no walk is needed.
    if (ai_ && school_snap_ && ai_->chase_unreachable(target, school_snap_->published_at_ms))
    {
        constexpr float kNoPathMeleeYd = 5.0f;
        NearbyUnit const* tu = nullptr;
        for (NearbyUnit const& u : school_snap_->combat.attackers)
            if (u.guid == target) { tu = &u; break; }
        if (!tu)
            for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
                if (u.guid == target) { tu = &u; break; }
        float const dx = tu ? tu->x - school_snap_->position.x : 0.f, dy = tu ? tu->y - school_snap_->position.y : 0.f;
        float const dz = tu ? tu->z - school_snap_->position.z : 0.f;
        float const reach = kNoPathMeleeYd + (tu ? tu->combat_reach : 0.f);
        if (!tu || dx * dx + dy * dy + dz * dz > reach * reach)
        {
            static std::mutex sNoPathLogMutex;
            static std::unordered_map<uint64_t, uint32_t> sNoPathLog;
            uint32_t const now = school_snap_->published_at_ms;
            uint64_t const key = (school_snap_->guid.GetCounter() << 24) ^ target.GetCounter();
            bool log_now = false;
            {
                std::lock_guard<std::mutex> lock(sNoPathLogMutex);
                if (sNoPathLog.size() > 4096)
                    sNoPathLog.clear();
                uint32_t& last = sNoPathLog[key];
                if (!last || now - last > 5000u)
                {
                    last = now ? now : 1u;
                    log_now = true;
                }
            }
            if (log_now)
            {
                std::string_view file = where.file_name();
                if (size_t const slash = file.find_last_of("/\\"); slash != std::string_view::npos)
                    file.remove_prefix(slash + 1);
                TC_LOG_INFO("playerbot.v2", "[chase_nopath] {} does not open on {}: its chase found no path there (from {}:{}, last rule {})",
                            school_snap_->identity.name, target.ToString(), file, where.line(),
                            ai_->last_rule_fired() ? ai_->last_rule_fired() : "?");
            }
            return false;
        }
    }
    uint8 avoid = 0;
    if (school_snap_)
        if (PveOrder::SchoolHint const* h = school_snap_->pve_order.school_hint_for(target))
            avoid = h->avoid_mask;
    // A mob immune to every school (a banished add, a bubbled boss) is no target: nothing the bot swings or casts reaches it, and the
    // swing only pins the bot to it (MC Garr 2026-10-10: 202 "holding melee / Auto Shot" starts in 40 s on banished Firesworn while the raid
    // focus stood loose). The refusal leaves the bot targetless, which hands it the raid order's fallback target.
    if ((avoid & 0x7Fu) == 0x7Fu)
    {
        if (ai_ && school_snap_)
        {
            BotAI::RaidSchoolState& rs = ai_->raid_school();
            // Once a minute per bot and mob: the bot flips between the immune mob and its fallback target every tick (Rag's submerge,
            // MC 2026-10-12: 3807 lines in one fight), and the first line already says why (the [raid_school_why] line names the aura).
            // start_attack runs on the bot workers, so the pacing map is locked and bounded.
            static std::mutex sLoggedMutex;
            static std::unordered_map<uint64_t, uint32_t> sLogged;
            uint64_t const lkey = (school_snap_->guid.GetCounter() << 24) ^ target.GetCounter();
            uint32_t const lnow = school_snap_->published_at_ms;
            bool log_now = false;
            if (rs.hold_target != target)
            {
                std::lock_guard<std::mutex> lock(sLoggedMutex);
                if (sLogged.size() > 4096)
                    sLogged.clear();
                uint32_t& lat = sLogged[lkey];
                if (!lat || lnow - lat > 60000)
                {
                    lat = lnow;
                    log_now = true;
                }
            }
            if (log_now)
            {
                TC_LOG_INFO("playerbot.v2", "[raid_school] {} on {}: immune to every school -> not attacking it",
                    school_snap_->identity.name, target.ToString());
            }
            rs.hold_target = target;
            rs.hold_mask   = 0;
        }
        return false;
    }
    // Outside the raid's school hints the same holds for any mob the snapshot sees taking no damage of any school
    // (NearbyUnit::damage_immune): the warded Blackthorne Pact in Hyjal, a bubbled or banished mob. Every engage path starts its
    // attack here (grind, quest kill, pull, the combat state's own picks), so no rule opens on one. Hyjal, dev 2026-12-06: bots
    // attacked the same warded cultist over and over (one bot 17 times) and died, 54 deaths in 15 minutes.
    if (school_snap_)
    {
        auto immune_in = [&](std::vector<NearbyUnit> const& units)
        {
            return std::any_of(units.begin(), units.end(), [&](NearbyUnit const& u) { return u.guid == target && u.damage_immune; });
        };
        if (immune_in(school_snap_->combat.attackers) || immune_in(school_snap_->combat.nearby_enemies))
        {
            static std::mutex sImmuneLogMutex;
            static std::unordered_map<uint64_t, uint32_t> sImmuneLog;
            uint64_t const ikey = (school_snap_->guid.GetCounter() << 24) ^ target.GetCounter();
            uint32_t const inow = school_snap_->published_at_ms;
            bool log_now = false;
            {
                std::lock_guard<std::mutex> lock(sImmuneLogMutex);
                if (sImmuneLog.size() > 4096)
                    sImmuneLog.clear();
                uint32_t& at = sImmuneLog[ikey];
                if (!at || inow - at > 60000u)
                {
                    at = inow ? inow : 1u;
                    log_now = true;
                }
            }
            if (log_now)
                TC_LOG_INFO("playerbot.v2", "[damage_immune] {} on {}: it takes no damage of any school -> not attacking it (last rule {})",
                    school_snap_->identity.name, target.ToString(), ai_ && ai_->last_rule_fired() ? ai_->last_rule_fired() : "?");
            return false;
        }
    }
    const bool pushed = emit(StartAttackIntent{target, avoid});
    if (pushed)
        trace_victim("starts", target, where);
    if (pushed && ai_ && school_snap_)
    {
        static std::mutex sOpenLogMutex;
        static std::unordered_map<uint64_t, uint32_t> sOpenLog;
        uint32_t const onow = school_snap_->published_at_ms;
        uint64_t const okey = (school_snap_->guid.GetCounter() << 24) ^ target.GetCounter();
        bool open_log = false;
        {
            std::lock_guard<std::mutex> lock(sOpenLogMutex);
            if (sOpenLog.size() > 4096)
                sOpenLog.clear();
            uint32_t& last = sOpenLog[okey];
            if (!last || onow - last > 10000u)
            {
                last = onow;
                open_log = true;
            }
        }
        if (open_log)
        {
            int in_combat = -1, victim_kind = -1;
            for (NearbyUnit const& u : school_snap_->combat.nearby_enemies)
                if (u.guid == target) { in_combat = u.unit_in_combat ? 1 : 0; victim_kind = int(u.victim_kind); break; }
            TC_LOG_INFO("playerbot.v2", "[attack_start] {} attacks {} stance {} last_rule {} mob in_combat {} victim_kind {}",
                        school_snap_->identity.name, target.ToString(), int(ai_->owner_stance()), ai_->last_rule_fired() ? ai_->last_rule_fired() : "none", in_combat, victim_kind);
            ai_->note_attack_start_logged(target);
        }
    }
    if (pushed && ai_ && school_snap_)
    {
        BotAI::RaidSchoolState& rs = ai_->raid_school();
        uint8 const white = uint8(SPELL_SCHOOL_MASK_NORMAL | school_snap_->consumables.wand_school_mask);
        uint8 const held  = uint8(avoid & white);
        if (held && (rs.hold_target != target || rs.hold_mask != held))
            TC_LOG_INFO("playerbot.v2", "[raid_school] {} on {}: avoid {} -> holding melee / Auto Shot / wand",
                school_snap_->identity.name, target.ToString(), SchoolNames(avoid));
        rs.hold_target = target;
        rs.hold_mask   = held;
    }
    return pushed;
}

bool BotIntentEmitter::move_already_emitted(float x, float y, float z) const
{
    return ai_ && ai_->move_to_recently_emitted(x, y, z, GameTime::GetGameTimeMS());
}

bool BotIntentEmitter::move_to(float x, float y, float z, bool run, bool direct, bool drop, bool follow_drop, float max_walk)
{
    // A self bot whose player walks himself (SelfControl::Move off): no move, and none of the dedup / refusal bookkeeping below,
    // which would mark a reachable spot as refused.
    if (ai_ && !ai_->self_allows(SelfControl::Move))
        return false;
    // A self bot whose client has just been handed a corpse's loot window stands still for a few seconds while the client takes it.
    // The bot opens the party loot window and leaves it to the client (PlayerbotAPI::LootCorpse); walking off at once made the
    // client's item requests come too late and the server refused them as too far (loot error 4): selfbot-loot r5 on GM Island
    // (2026-12-02), 14 copper taken, the item refused, the bot already 30 y away. Only for a few seconds: a window the player leaves
    // open (an item left on it) held the bot for good, and it never walked to the next corpse (selfbot-loot r6, kill 2). The client
    // closes the window itself once the character walks out of reach. In combat it moves as before.
    if (school_snap_ && !school_snap_->self_loot_window.IsEmpty() && !school_snap_->vitals.in_combat)
    {
        constexpr uint32 kSelfLootHoldMs = 5000u;
        struct Hold { ObjectGuid window; uint32 since_ms = 0; uint32 logged_ms = 0; };
        static std::mutex s_mutex;
        static std::unordered_map<BotId, Hold> s_holds;
        uint32 const now = GameTime::GetGameTimeMS();
        bool hold = false, log_it = false;
        {
            std::lock_guard<std::mutex> lock(s_mutex);
            Hold& h = s_holds[bot_id_];
            if (h.window != school_snap_->self_loot_window)
            {
                h.window = school_snap_->self_loot_window;
                h.since_ms = now;
                h.logged_ms = 0;
            }
            hold = now - h.since_ms < kSelfLootHoldMs;
            if (hold && h.logged_ms == 0)
            {
                h.logged_ms = now ? now : 1u;
                log_it = true;
            }
        }
        if (log_it)
            TC_LOG_INFO("playerbot.v2", "[self_loot_hold] bot {} holds still up to {} ms: its client has the loot window of {} open (last rule {})",
                        bot_id_, kSelfLootHoldMs, school_snap_->self_loot_window.ToString(),
                        ai_ && ai_->last_rule_fired() ? ai_->last_rule_fired() : "?");
        if (hold)
            return false;
    }
    // A move to the far end of a committed nav-link crossing (DungeonNavLinkHop: a DB traversal link across a real navmesh split)
    // IS that crossing, whichever rule emits it, so it goes as the straight no-pathfind spline. The hop hands its far end back to
    // its caller as the next step, and the callers emit it as a plain move_to: State_InGroup's rejoin of the tank did, and the
    // pathed move toward the far side of the split came back Incomplete 0.9 y on, the bot stopped, and DungeonHonorCross's direct
    // re-assert of the same point 3 y away was then swallowed by the dedup below. WC wc_full af67 (24 Nov): the tank crossed
    // Serpentis' cliff link 1, the four behind it hopped at (-292,-2,-57.7) and stood 8 y short of (-289.1,3.2,-64.0), walked
    // back, the tank was relocated back to them and the group stalled under the ledge.
    if (ai_ && !direct && !drop && ai_->dungeon_cross_direct() && ai_->dungeon_cross_active(GameTime::GetGameTimeMS()))
    {
        const float cdx = x - ai_->dungeon_cross_x(), cdy = y - ai_->dungeon_cross_y(), cdz = z - ai_->dungeon_cross_z();
        if (cdx * cdx + cdy * cdy + cdz * cdz <= 1.0f)
            direct = true;
    }
    // Per-bot dedup: skip if the previous move_to went to ~the same XYZ
    // within the lockout window. See BotAI::kMoveToEmitLockoutMs / the long
    // comment on note_move_to_emitted for the rationale (spline thrash,
    // Detour mid-curve reset, visible stutter). Applies to direct moves too
    // (a committed link crossing re-asserts the same exit every tick; the
    // dedup holds the running straight spline instead of restarting it).
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->move_to_recently_emitted(x, y, z, now_ms))
        {
            // Why a move_to returned false (pull back "refused" on flat ground, Deadmines 2026-10-15): the dedup, not the navmesh.
            // Per bot: one global throttle was used up by the 300+ dedups of background bots, and the squad's lines never showed.
            // Once a minute per bot: at once a second it was 76,000 lines an hour on a 500-bot run (stress2fix 12-09).
            if (ai_->dedup_log_due(now_ms, 60000u))
                TC_LOG_INFO("playerbot.v2",
                    "[move_to_refused] bot={} dst=({:.1f},{:.1f},{:.1f}) direct={} reason=dedup: a move to within 3 y was emitted in the last 1.5 s",
                    ai_->bot_id(), x, y, z, direct ? 1 : 0);
            return false;
        }
        // REFUSAL GUARD (emitter-level on purpose). PlayerbotAPI::move_to
        // keeps a per-destination path-fail backoff: one failed pathfind
        // poisons that dst, every later move_to to ~it returns Locked
        // WITHOUT issuing a spline, and a rule that re-selects the same dst
        // re-arms the backoff forever -> permanent freeze over a VALID
        // navmesh (live: RFK/Gnomeregan/Shadow Labyrinth/Arcatraz/Stonecore;
        // headless probes of those corridors come back COMPLETE).
        // The first cut of this fix guarded 12 rule-level step sites and the
        // route leapfrog scan — and the live acceptance test showed ZERO
        // [step_refused] lines, because the route follower's COMMITTED steer
        // emits through its own path and bypassed all of them. Placing the
        // check HERE is the robust placement: every caller funnels through
        // this one function, so no emit path can bypass it. Returning false
        // is exactly what an emitter-deduped call already returns, so callers
        // that test the result take their existing "not emitted" branch and
        // fall through to their next candidate.
        // Bounded: entries live only kMoveRefusedTtlMs (6s), so a dst that
        // merely had a transient failure becomes selectable again.
        if (!direct && !drop && ai_->move_refused_recently(x, y, z, now_ms))
        {
            static uint32 s_refused_dbg_ms = 0;
            if (now_ms - s_refused_dbg_ms > 2000u)
            {
                s_refused_dbg_ms = now_ms;
                TC_LOG_INFO("playerbot.v2",
                    "[emit_refused] bot={} dst=({:.1f},{:.1f},{:.1f}) "
                    "(recently refused; caller must pick another target)",
                    ai_->bot_id(), x, y, z);
            }
            return false;
        }
        const bool pushed = emit(MoveToIntent{x, y, z, run, direct, drop, follow_drop, max_walk});
        if (pushed)
            ai_->note_move_to_emitted(x, y, z, now_ms);
        else
        {
            if (ai_->dedup_log_due(now_ms, 60000u))
                TC_LOG_INFO("playerbot.v2",
                    "[move_to_refused] bot={} dst=({:.1f},{:.1f},{:.1f}) direct={} reason=intent queue refused the push",
                    ai_->bot_id(), x, y, z, direct ? 1 : 0);
        }
        return pushed;
    }
    return emit(MoveToIntent{x, y, z, run, direct, drop, follow_drop, max_walk});
}

// The global cooldown a cast of this spell starts, in ms (0 = off the GCD: stances,
// racials, item-less instants the data puts outside it). Read from the spell data.
static uint32 GcdLengthMs(uint32 spell_id)
{
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    if (!si || si->StartRecoveryTime <= 0)
        return 0;
    return uint32(si->StartRecoveryTime);
}

void BotIntentEmitter::hold_casts_for_mana_item()
{
    if (ai_)
        ai_->note_mana_break(GameTime::GetGameTimeMS());
}

void BotIntentEmitter::end_mana_break()
{
    if (ai_)
        ai_->clear_mana_break();
}

// A spell with a cast time: the kind a running cast of the same bot would have to finish first.
static bool HasCastTime(uint32 spell_id)
{
    SpellInfo const* si = sSpellMgr->GetSpellInfo(spell_id, DIFFICULTY_NONE);
    return si && si->CalcCastTime() > 0;
}

namespace
{
// Cat, Bear, Dire Bear, Moonkin, Travel and Aquatic Form.
bool IsDruidShapeshiftSpell(uint32 spell_id)
{
    switch (spell_id)
    {
        case 768: case 5487: case 9634: case 24858: case 783: case 1066:
            return true;
        default:
            return false;
    }
}
}

bool BotIntentEmitter::cast_imbue(uint32 spell_id, ObjectGuid item_guid)
{
    if (!ai_)
        return emit(CastSpellOnItemIntent{spell_id, item_guid});
    uint32 const now_ms = GameTime::GetGameTimeMS();
    if (ai_->action_recently_tried(BotAI::ActionKind::ClassUpkeep, spell_id, now_ms))
        return false;
    bool const pushed = emit(CastSpellOnItemIntent{spell_id, item_guid});
    if (pushed)
        ai_->note_action_retry(BotAI::ActionKind::ClassUpkeep, spell_id, now_ms);
    return pushed;
}

bool BotIntentEmitter::cast(uint32 spell_id, ObjectGuid target)
{
    if (ai_ && ai_->mana_break_active(GameTime::GetGameTimeMS()) && HasCastTime(spell_id))
        return false;
    // Optimistic per-spell emit dedup. The snapshot's spell_cooldowns
    // table reflects server-side cooldowns one world-tick after the cast
    // lands; in the ~200-1000ms gap, the bot worker may re-tick on the
    // same stale snapshot, see "is_ready=true" for a spell whose cast
    // just landed, and re-emit. Server rejects with SPELL_FAILED_NOT_READY
    // (91) — every rejection logs to Server.log and burns one intent slot.
    //
    // Solution: track per-spell emit timestamps in BotAI; drop duplicate
    // emits within kCastEmitLockoutMs (~1.5s, > snapshot cadence). The
    // next snapshot's real cooldown table picks up before the lockout
    // expires, so the bot logic never sees a "ready" window the server disagrees
    // with.
    //
    // Skipped when ai_ is null (test harness etc.) — the dedup is
    // strictly an optimization; correctness comes from the snapshot CDs.
    // Raid school rule: an avoided school at a hinted enemy is not sent.
    if (school_blocked(spell_id, target))
        return false;
    // The owner said no to this kind of crowd control ("@warlock no fear"), or to area spells ("aoe off"), or keeps this healer on
    // named players ("focus heal").
    if (owner_denied(spell_id) || heal_denied(spell_id, target) || heal_locked(spell_id))
        return false;
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->cast_recently_emitted(spell_id, now_ms))
            return false;
        // A bot that has just clicked a battleground flag or banner left its druid form to do it (API::use_game_object); the
        // rotation's form rule shifted it straight back in and the next click left it again (WSG 2026-10-21: a dire bear druid
        // "leaves form 8" three times in 7 s at a dropped flag and never took it).
        if (IsDruidShapeshiftSpell(spell_id) && ai_->action_recently_tried(BotAI::ActionKind::BgFormHold, 0, now_ms))
            return false;
        uint32 const gcd_ms = GcdLengthMs(spell_id);
        if (gcd_ms && ai_->gcd_recently_started(now_ms))
            return false;
        const bool pushed = emit(CastSpellIntent{spell_id, target});
        if (pushed)
        {
            ai_->note_cast_emitted(spell_id, now_ms);
            if (gcd_ms) ai_->note_gcd_started(now_ms, gcd_ms);
            note_school_cast(spell_id, target);
        }
        return pushed;
    }
    return emit(CastSpellIntent{spell_id, target});
}

bool BotIntentEmitter::cast_rank(uint32 spell_id, ObjectGuid target)
{
    if (ai_ && ai_->mana_break_active(GameTime::GetGameTimeMS()) && HasCastTime(spell_id))
        return false;
    // Same raid school gate, crowd-control orders and per-spell emit dedup as cast(); ranks have their own ids.
    if (school_blocked(spell_id, target) || owner_denied(spell_id) || heal_denied(spell_id, target) || heal_locked(spell_id))
        return false;
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->cast_recently_emitted(spell_id, now_ms))
            return false;
        // A bot that has just clicked a battleground flag or banner left its druid form to do it (API::use_game_object); the
        // rotation's form rule shifted it straight back in and the next click left it again (WSG 2026-10-21: a dire bear druid
        // "leaves form 8" three times in 7 s at a dropped flag and never took it).
        if (IsDruidShapeshiftSpell(spell_id) && ai_->action_recently_tried(BotAI::ActionKind::BgFormHold, 0, now_ms))
            return false;
        uint32 const gcd_ms = GcdLengthMs(spell_id);
        if (gcd_ms && ai_->gcd_recently_started(now_ms))
            return false;
        const bool pushed = emit(CastSpellIntent{spell_id, target, true});
        if (pushed)
        {
            ai_->note_cast_emitted(spell_id, now_ms);
            if (gcd_ms) ai_->note_gcd_started(now_ms, gcd_ms);
            note_school_cast(spell_id, target);
        }
        return pushed;
    }
    return emit(CastSpellIntent{spell_id, target, true});
}

bool BotIntentEmitter::ah_buyout(ObjectGuid auctioneer, uint32 auction_id, uint64 price)
{
    // Per-auction_id dedup so the buy-side economy rule can fire every tick
    // it wants the listing without double-spending: one buyout emit per
    // auction per 30s window. Inside the window the emit is a silent no-op;
    // once the executor settles (Result::Ok) the snapshot's on-demand AH
    // scan drops the consumed listing so the rule naturally stops re-emitting.
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->action_recently_tried(BotAI::ActionKind::AhBuyout, auction_id, now_ms))
            return false;
        const bool pushed = emit(EconomyIntent{EconomyOp::AhBuyout{auctioneer, auction_id, price}});
        if (pushed)
            ai_->note_action_retry(BotAI::ActionKind::AhBuyout, auction_id, now_ms);
        return pushed;
    }
    return emit(EconomyIntent{EconomyOp::AhBuyout{auctioneer, auction_id, price}});
}

bool BotIntentEmitter::ah_bid(ObjectGuid auctioneer, uint32 auction_id, uint64 bid)
{
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->action_recently_tried(BotAI::ActionKind::AhBid, auction_id, now_ms))
            return false;
        const bool pushed = emit(EconomyIntent{EconomyOp::AhBid{auctioneer, auction_id, bid}});
        if (pushed)
            ai_->note_action_retry(BotAI::ActionKind::AhBid, auction_id, now_ms);
        return pushed;
    }
    return emit(EconomyIntent{EconomyOp::AhBid{auctioneer, auction_id, bid}});
}

bool BotIntentEmitter::ah_buy_commodity(ObjectGuid auctioneer, uint32 item_entry,
                                        uint32 quantity, uint64 max_total)
{
    // Per-item_entry dedup (AhBuyCommodity 30s). Unlike AhBuyout/AhBid the key
    // is the reagent ENTRY, not an auction_id: commodity listings collapse into
    // one bucket, so the buy-side rule wants one purchase per wanted reagent per
    // 30s window. Inside the window the emit is a silent no-op; once the
    // executor settles (Result::Ok) the on-demand AH scan re-derives the bot's
    // remaining shortfall so the rule naturally stops re-emitting for a topped-
    // up reagent.
    if (ai_)
    {
        const uint32 now_ms = GameTime::GetGameTimeMS();
        if (ai_->action_recently_tried(BotAI::ActionKind::AhBuyCommodity, item_entry, now_ms))
            return false;
        const bool pushed = emit(EconomyIntent{EconomyOp::AhBuyCommodity{auctioneer, item_entry, quantity, max_total}});
        if (pushed)
            ai_->note_action_retry(BotAI::ActionKind::AhBuyCommodity, item_entry, now_ms);
        return pushed;
    }
    return emit(EconomyIntent{EconomyOp::AhBuyCommodity{auctioneer, item_entry, quantity, max_total}});
}

} // namespace Playerbot
