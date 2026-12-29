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

#include "Unit.h"
#include "DB2Stores.h"
#include "Item.h"
#include "Player.h"
#include "ClassicManaRegen.h"
#include "ClassicStatRates.h"
#include "ClassicSpellValue.h"
#include "Pet.h"
#include "GameTables.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectMgr.h"
#include "SharedDefines.h"
#include "SpellAuras.h"
#include "SpellAuraEffects.h"
#include "World.h"
#include "ClassicPetAttackSpeed.h"
#include <G3D/g3dmath.h>
#include <atomic>
#include <numeric>

inline bool _ModifyUInt32(bool apply, uint32& baseValue, int32& amount)
{
    // If amount is negative, change sign and value of apply.
    if (amount < 0)
    {
        apply = !apply;
        amount = -amount;
    }
    if (apply)
        baseValue += amount;
    else
    {
        // Make sure we do not get uint32 overflow.
        if (amount > int32(baseValue))
            amount = baseValue;
        baseValue -= amount;
    }
    return apply;
}

/*#######################################
########                         ########
########    UNIT STAT SYSTEM     ########
########                         ########
#######################################*/

void Unit::UpdateAllResistances()
{
    for (uint8 i = SPELL_SCHOOL_NORMAL; i < MAX_SPELL_SCHOOL; ++i)
        UpdateResistances(i);
}

void Unit::UpdateDamagePhysical(WeaponAttackType attType)
{
    float minDamage = 0.0f;
    float maxDamage = 0.0f;

    CalculateMinMaxDamage(attType, false, true, minDamage, maxDamage);

    switch (attType)
    {
        case BASE_ATTACK:
        default:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MinDamage), minDamage);
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MaxDamage), maxDamage);
            break;
        case OFF_ATTACK:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MinOffHandDamage), minDamage);
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MaxOffHandDamage), maxDamage);
            break;
        case RANGED_ATTACK:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MinRangedDamage), minDamage);
            SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MaxRangedDamage), maxDamage);
            break;
    }
}

int32 Unit::GetCreatePowerValue(Powers power) const
{
    if (power == POWER_MANA)
        return GetCreateMana();

    if (PowerTypeEntry const* powerType = sDB2Manager.GetPowerTypeEntry(power))
        return powerType->MaxBasePower;

    return 0;
}

/*#######################################
########                         ########
########   PLAYERS STAT SYSTEM   ########
########                         ########
#######################################*/

bool Player::UpdateStats(Stats stat)
{
    // value = (base_value * base_pct) * total_pct + total_value * total_pct
    float value  = GetTotalStatValue(stat);

    SetStat(stat, int32(value));
    UpdateStatBuffMod(stat);

    if (stat == STAT_STAMINA || stat == STAT_INTELLECT || stat == STAT_STRENGTH)
    {
        Pet* pet = GetPet();
        if (pet)
            pet->UpdateStats(stat);
    }

    switch (stat)
    {
        case STAT_AGILITY:
            UpdateAllCritPercentages();
            UpdateDodgePercentage();
            break;
        case STAT_STAMINA:
            UpdateMaxHealth();
            break;
        case STAT_INTELLECT:
            UpdateMaxPower(POWER_MANA);
            UpdateSpellCritChance();
            break;
        default:
            break;
    }

    if (stat == STAT_STRENGTH)
        UpdateAttackPowerAndDamage(false);
    else if (stat == STAT_AGILITY)
    {
        UpdateAttackPowerAndDamage(false);
        UpdateAttackPowerAndDamage(true);
    }
    else if (HasAuraType(SPELL_AURA_598))                   // Classic 1.60: attack power from a percent of a stat (Mental Dexterity, Careful Aim)
    {
        UpdateAttackPowerAndDamage(false);
        UpdateAttackPowerAndDamage(true);
    }

    UpdateArmor();
    UpdateSpellDamageAndHealingBonus();
    UpdatePowerRegen(POWER_MANA);

    // WoW Forever: owner stats feed the pet's hidden scaling aura (agility drives crit/dodge here too)
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
    return true;
}

void Player::ApplySpellPowerBonus(int32 amount, bool apply)
{
    if (HasAuraType(SPELL_AURA_OVERRIDE_SPELL_POWER_BY_AP_PCT))
        return;

    apply = _ModifyUInt32(apply, m_baseSpellPower, amount);

    // For speed just update for client
    ApplyModUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ModHealingDonePos), amount, apply);
    for (int i = SPELL_SCHOOL_HOLY; i < MAX_SPELL_SCHOOL; ++i)
        ApplyModDamageDonePos(SpellSchools(i), amount, apply);

    if (HasAuraType(SPELL_AURA_OVERRIDE_ATTACK_POWER_BY_SP_PCT))
    {
        UpdateAttackPowerAndDamage();
        UpdateAttackPowerAndDamage(true);
    }
}

void Player::UpdateSpellDamageAndHealingBonus()
{
    // SPELL_AURA_OVERRIDE_ATTACK_POWER_BY_SP_PCT together with SPELL_AURA_OVERRIDE_SPELL_POWER_BY_AP_PCT make this and
    // UpdateAttackPowerAndDamage call each other without end
    thread_local bool inSpellDamageUpdate = false;
    if (inSpellDamageUpdate)
        return;
    inSpellDamageUpdate = true;

    // Magic damage modifiers implemented in Unit::SpellDamageBonusDone
    // This information for client side use only
    // Get healing bonus for all schools
    SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ModHealingDonePos), SpellBaseHealingBonusDone(SPELL_SCHOOL_MASK_ALL));
    // Get damage bonus for all schools
    Unit::AuraEffectList const& modDamageAuras = GetAuraEffectsByType(SPELL_AURA_MOD_DAMAGE_DONE);
    for (uint16 i = SPELL_SCHOOL_HOLY; i < MAX_SPELL_SCHOOL; ++i)
    {
        SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ModDamageDoneNeg, i),
            std::accumulate(modDamageAuras.begin(), modDamageAuras.end(), 0, [i](SpellEffectValue negativeMod, AuraEffect const* aurEff)
        {
            if (aurEff->GetAmount() < 0 && aurEff->GetMiscValue() & (1 << i))
                negativeMod += aurEff->GetAmount();
            return negativeMod;
        }));
        SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ModDamageDonePos, i),
            SpellBaseDamageBonusDone(SpellSchoolMask(1 << i)) - m_activePlayerData->ModDamageDoneNeg[i]);
    }

    if (HasAuraType(SPELL_AURA_OVERRIDE_ATTACK_POWER_BY_SP_PCT))
    {
        UpdateAttackPowerAndDamage();
        UpdateAttackPowerAndDamage(true);
    }

    // WoW Forever: demon pets scale off the warlock's spell damage
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();

    inSpellDamageUpdate = false;
}

bool Player::UpdateAllStats()
{
    for (uint8 i = STAT_STRENGTH; i < MAX_STATS; ++i)
    {
        float value = GetTotalStatValue(Stats(i));
        SetStat(Stats(i), int32(value));
        UpdateStatBuffMod(Stats(i));
    }

    UpdateArmor();
    // calls UpdateAttackPowerAndDamage() in UpdateArmor for SPELL_AURA_MOD_ATTACK_POWER_OF_ARMOR
    UpdateAttackPowerAndDamage(true);
    UpdateMaxHealth();

    for (Powers power : GetPowerTypes())
        UpdateMaxPower(power);

    UpdateAllRatings();
    UpdateAllCritPercentages();
    UpdateSpellCritChance();
    UpdateBlockPercentage();
    UpdateParryPercentage();
    UpdateDodgePercentage();
    UpdateSpellDamageAndHealingBonus();
    UpdatePowerRegen(POWER_MANA);
    UpdatePowerRegen(POWER_RAGE);
    UpdatePowerRegen(POWER_ENERGY);
    UpdatePowerRegen(POWER_RUNIC_POWER);
    UpdateExpertise(BASE_ATTACK);
    UpdateExpertise(OFF_ATTACK);
    RecalculateRating(CR_ARMOR_PENETRATION);
    UpdateAllResistances();

    return true;
}

void Player::ApplySpellPenetrationBonus(int32 amount, bool apply)
{
    ApplyModTargetResistance(-amount, apply);
    m_spellPenetrationItemMod += apply ? amount : -amount;
}

void Player::UpdateResistances(uint32 school)
{
    if (school > SPELL_SCHOOL_NORMAL)
    {
        Unit::UpdateResistances(school);

        Pet* pet = GetPet();
        if (pet)
        {
            pet->UpdateResistances(school);
            pet->RecalculateOwnerScalingAuras();
        }
    }
    else
        UpdateArmor();
}

static constexpr uint32 CLASSIC_SPELL_DRUID_ENRAGE = 5229;
static constexpr uint32 CLASSIC_SPELL_DRUID_THICK_HIDE_ARMOR = 9970701;    // serverside: Thick Hide's armor (classic_talents_warlock_druid.cpp)

// Classic 1.60 (WoW Forever): the same for attack power. Every flat attack power reduction on a target counts once, the strongest, and so do a
// wolf's Furious Howl and Battle Shout (wowsims/forever, MIT, tools/database/buffmanifest). Only auras of the sign asked for are read, because
// gains and losses sit in fields of their own.
static float GetSameEffectAttackPowerCorrection(Unit const* unit, bool ranged, bool negative)
{
    AuraType const auraType = ranged ? SPELL_AURA_MOD_RANGED_ATTACK_POWER : SPELL_AURA_MOD_ATTACK_POWER;
    float sum = 0.0f;
    float const total = float(unit->GetTotalAuraModifier(auraType, [&sum, negative](AuraEffect const* aurEff)
    {
        if ((aurEff->GetAmount() < 0) != negative)
            return false;

        sum += float(aurEff->GetAmount());
        return true;
    }));

    return total - sum;
}

// Classic 1.60 (WoW Forever): Faerie Fire, Curse of Recklessness and a pet's Dust Cloud stay on a target together, but only the strongest
// lowers its armor: 505 with Faerie Fire and Curse of Recklessness both at rank 4, as under one of them (wowsims/forever, MIT, docs/evidence
// EV-0256). Every aura adds to the armor when it lands; this gives back what the weaker ones of a "same effect" spell group took.
static float GetSameEffectArmorCorrection(Unit const* unit)
{
    float sum = 0.0f;
    for (AuraEffect const* aurEff : unit->GetAuraEffectsByType(SPELL_AURA_MOD_RESISTANCE))
        if (aurEff->GetMiscValue() & SPELL_SCHOOL_MASK_NORMAL)
            sum += float(aurEff->GetAmount());

    return float(unit->GetTotalAuraModifierByMiscMask(SPELL_AURA_MOD_RESISTANCE, SPELL_SCHOOL_MASK_NORMAL)) - sum;
}

void Player::UpdateArmor()
{
    UnitMods unitMod = UNIT_MOD_ARMOR;

    float value = GetFlatModifierValue(unitMod, BASE_VALUE);    // base armor
    value *= GetPctModifierValue(unitMod, BASE_PCT);            // armor percent
    value += GetStat(STAT_AGILITY) * 2.0f;                      // Classic 1.60 (vanilla): 2 armor per agility

    // SPELL_AURA_MOD_ARMOR_PCT_FROM_STAT counts as base armor
    GetTotalAuraModifier(SPELL_AURA_MOD_ARMOR_PCT_FROM_STAT, [this, &value](AuraEffect const* aurEff) {
        int32 miscValue = aurEff->GetMiscValue();
        Stats stat = (miscValue != -2) ? Stats(miscValue) : GetPrimaryStat();
        value += CalculatePct(float(GetStat(stat)), aurEff->GetAmount());
        return true;
    });

    float baseValue = value;

    // Classic 1.60 (WoW Forever): SPELL_AURA_MOD_BONUS_ARMOR_PCT (Bear Form 180%, Dire Bear Form and Moonkin Form 360%) multiplies the
    // armor of the equipped items only; the armor from Agility and from buffs (Mark of the Wild, Devotion Aura) stays whole. Druid logs read
    // 1.8 and 3.6 times the items' armor added and nothing more (wowsims/forever, MIT, docs/evidence EV-0037).
    // Thick Hide's armor is scaled by the form as well: 30 in Cat Form, 84 in Bear Form at rank 1, level 30 (EV-0039).
    float itemArmor = std::max(m_classicItemArmor, 0.0f);
    float thickHideArmor = 0.0f;
    if (AuraEffect const* thickHide = GetAuraEffect(CLASSIC_SPELL_DRUID_THICK_HIDE_ARMOR, EFFECT_0))
        thickHideArmor = std::max(float(thickHide->GetAmount()), 0.0f);
    float const formArmorMultiplier = GetTotalAuraMultiplier(SPELL_AURA_MOD_BONUS_ARMOR_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE);        // bonus armor from auras and items
    value += GetSameEffectArmorCorrection(this);
    value += (itemArmor + thickHideArmor) * (formArmorMultiplier - 1.0f);

    // Classic 1.60 (WoW Forever): Enrage 5229 "reduces base armor by 27% in Bear Form and 16% in Dire Bear Form" (effect 3, a dummy). The
    // game takes the share of the items' armor after the form's multiplier and of the 2 armor per Agility; buff armor, Thick Hide and
    // the level stay whole (wowsims/forever, MIT, docs/evidence EV-0032, EV-0109: 1206 -> 962 = 0.27 x 904; EV-0034 for Dire Bear Form).
    if (HasAura(CLASSIC_SPELL_DRUID_ENRAGE))
    {
        float enragePenalty = 0.0f;
        if (GetShapeshiftForm() == FORM_BEAR_FORM)
            enragePenalty = 0.27f;
        else if (GetShapeshiftForm() == FORM_DIRE_BEAR_FORM)
            enragePenalty = 0.16f;
        value -= enragePenalty * (itemArmor * formArmorMultiplier + GetStat(STAT_AGILITY) * 2.0f);
    }

    value *= GetPctModifierValue(unitMod, TOTAL_PCT);
    value = std::max(value, 0.0f);

    SetArmor(int32(value), int32(value - baseValue));

    Pet* pet = GetPet();
    if (pet)
    {
        pet->UpdateArmor();
        pet->RecalculateOwnerScalingAuras();
    }

    UpdateAttackPowerAndDamage();                           // armor dependent auras update for SPELL_AURA_MOD_ATTACK_POWER_OF_ARMOR
}

float Player::GetHealthBonusFromStamina() const
{
    // Classic 1.60 (vanilla): the first 20 points of stamina give 1 health each, every further point 10; 15 since Blizzard's hotfix of
    // 1 December 2026 ("Stamina now provides 15 health per point (was 10 health per point) of Stamina above 20 points of Stamina")
    float stamina = GetStat(STAT_STAMINA);
    float baseStamina = std::min(20.0f, stamina);
    return baseStamina + std::max(0.0f, stamina - baseStamina) * 15.0f;
}

Stats Player::GetPrimaryStat() const
{
    uint8 primaryStatPriority = [&]() -> uint8
    {
        if (ChrSpecializationEntry const* specialization = GetPrimarySpecializationEntry())
            return specialization->PrimaryStatPriority;

        return sChrClassesStore.AssertEntry(GetClass())->PrimaryStatPriority;
    }();

    if (primaryStatPriority >= 4)
        return STAT_STRENGTH;

    if (primaryStatPriority >= 2)
        return STAT_AGILITY;

    return STAT_INTELLECT;
}

void Player::UpdateMaxHealth()
{
    UnitMods unitMod = UNIT_MOD_HEALTH;

    float value = GetFlatModifierValue(unitMod, BASE_VALUE) + GetCreateHealth();
    value *= GetPctModifierValue(unitMod, BASE_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE) + GetHealthBonusFromStamina();
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    SetMaxHealth((uint32)value);
}

uint32 Player::GetPowerIndex(Powers power) const
{
    return DB2Manager::GetPowerIndexByClass(power, GetClass());
}

ClassPowerTypes Player::GetPowerTypes() const
{
    return DB2Manager::GetPowerTypesByClass(GetClass());
}

void Player::UpdateMaxPower(Powers power)
{
    uint32 powerIndex = GetPowerIndex(power);
    if (powerIndex >= MAX_POWERS_PER_CLASS)
        return;

    UnitMods unitMod = UnitMods(UNIT_MOD_POWER_START + AsUnderlyingType(power));

    float value = GetFlatModifierValue(unitMod, BASE_VALUE) + GetCreatePowerValue(power);
    value *= GetPctModifierValue(unitMod, BASE_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE);
    if (power == POWER_MANA)
        value += GetManaBonusFromIntellect();
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    SetMaxPower(power, (int32)std::lroundf(value));
}

// Classic 1.60 (vanilla): the first 20 points of intellect give 1 mana each, every further point 15 (retail: none)
float Player::GetManaBonusFromIntellect() const
{
    float intellect = GetStat(STAT_INTELLECT);
    float baseIntellect = std::min(20.0f, intellect);
    return baseIntellect + std::max(0.0f, intellect - baseIntellect) * 15.0f;
}

// Classic 1.60 (vanilla, VMaNGOS "Nostalrius: base dodge per class"): base melee crit and dodge of the class
float Player::GetClassicBaseCritAndDodge() const
{
    switch (GetClass())
    {
        case CLASS_DRUID:   return 0.9f;
        case CLASS_MAGE:    return 3.2f;
        case CLASS_PALADIN: return 0.7f;
        case CLASS_PRIEST:  return 3.0f;
        case CLASS_SHAMAN:  return 1.7f;
        case CLASS_WARLOCK: return 2.0f;
        default:            return 0.0f;    // warrior, rogue, hunter
    }
}

// Classic 1.60 (vanilla): dodge / parry / block change by 0.04% per point of defense skill above or below the level maximum
float Player::GetClassicDefenseSkillBonus() const
{
    return (int32(GetSkillValue(SKILL_DEFENSE)) - int32(GetMaxSkillValueForLevel())) * 0.04f;
}

// Classic 1.60: mana per second from spirit, the same for every mana class: Spirit/4 up to 50 Spirit, 6.25 + Spirit/8 above (both
// 12.5 at 50). Measured on the official servers (Blizzard profile API mana_regen of twelve characters, late Nov 2026, collected by
// the wowsims/forever project, evidence EV-0253). The vanilla per-class formulas (Spirit/10 + 7.5 for druid, hunter, paladin and
// warlock, Spirit/10 + 8.5 for shaman, mage and priest Spirit/8 + 6.25 at any Spirit) are not what this game uses.
float Player::OCTRegenMPPerSpirit() const
{
    switch (GetClass())
    {
        case CLASS_MAGE:
        case CLASS_PRIEST:
        case CLASS_SHAMAN:
        case CLASS_DRUID:
        case CLASS_HUNTER:
        case CLASS_PALADIN:
        case CLASS_WARLOCK:
            break;
        default:
            return 0.0f;
    }

    float spirit = GetStat(STAT_SPIRIT);
    return spirit <= 50.0f ? spirit / 4.0f : 6.25f + spirit / 8.0f;
}

// Classic 1.60 (vanilla, VMaNGOS / TrinityCoreClassic): health per 2 second tick from spirit, out of combat
float ClassicOCTRegenHPFromSpirit(uint8 playerClass, float spirit)
{
    float regen;
    switch (playerClass)
    {
        case CLASS_DRUID:
        case CLASS_MAGE:    regen = spirit * 0.11f + 1.0f; break;
        case CLASS_HUNTER:  regen = spirit * 0.43f - 5.5f; break;
        case CLASS_PALADIN: regen = spirit * 0.25f; break;
        case CLASS_PRIEST:  regen = spirit * 0.15f + 1.4f; break;
        case CLASS_ROGUE:   regen = spirit * 0.84f - 13.0f; break;
        case CLASS_SHAMAN:  regen = spirit * 0.28f - 3.6f; break;
        case CLASS_WARLOCK: regen = spirit * 0.12f + 1.5f; break;
        case CLASS_WARRIOR: regen = spirit * 1.26f - 22.6f; break;
        default:            regen = 0.0f; break;
    }
    return std::max(0.0f, regen);
}

float Player::OCTRegenHPPerSpirit() const
{
    // Health a 2 second tick gives from Spirit out of combat, as on the main realm: one rate per point for the first 50 Spirit
    // and one above, by class and level, times the realm's factor (ClassicStatRates.h). The vanilla class formulas gave a low
    // level character two to three times the realm's health (a level 4 human mage, 25 Spirit: 8.9 a tick, the realm 3.3).
    float const first50 = ClassicStatRates::Get(ClassicStatRates::HealthRegenFirst50Spirit, GetClass(), GetLevel());
    if (first50 <= 0.0f)
        return ClassicOCTRegenHPFromSpirit(GetClass(), GetStat(STAT_SPIRIT));

    float const above = ClassicStatRates::Get(ClassicStatRates::HealthRegenAboveSpirit, GetClass(), GetLevel());
    float const spirit = std::max(0.0f, GetStat(STAT_SPIRIT));
    return (std::min(spirit, 50.0f) * first50 + std::max(spirit - 50.0f, 0.0f) * above) * ClassicStatRates::HealthRegenTickFactor;
}

void Player::UpdateAttackPowerAndDamage(bool ranged)
{
    float val2 = 0.0f;
    float level = float(GetLevel());

    AttackPowerModIndex unitMod = ranged ? AttackPowerModIndex::Ranged : AttackPowerModIndex::Melee;

    if (!HasAuraType(SPELL_AURA_OVERRIDE_ATTACK_POWER_BY_SP_PCT))
    {
        // Classic 1.60: vanilla attack power per class (VMaNGOS / TrinityCoreClassic), not the retail ChrClasses ratios
        float strength = GetStat(STAT_STRENGTH);
        float agility = GetStat(STAT_AGILITY);
        if (!ranged)
        {
            switch (GetClass())
            {
                case CLASS_WARRIOR:
                case CLASS_PALADIN:
                    val2 = level * 3.0f + strength * 2.0f - 20.0f;
                    break;
                case CLASS_ROGUE:
                case CLASS_HUNTER:
                    val2 = level * 2.0f + strength + agility - 20.0f;
                    break;
                case CLASS_SHAMAN:
                    val2 = level * 2.0f + strength * 2.0f - 20.0f;
                    break;
                case CLASS_DRUID:
                    val2 = strength * 2.0f - 20.0f;
                    if (GetShapeshiftForm() == FORM_CAT_FORM)
                        val2 += agility;
                    break;
                default:    // mage, priest, warlock
                    val2 = strength - 10.0f;
                    break;
            }
        }
        else
        {
            switch (GetClass())
            {
                // Live Forever (hunter create blocks, levels 34-47, no buffs): ranged attack power is exactly 2 per level plus 2 per
                // Agility minus 20 (level 40 with 221 Agility: 502); 1 per Agility minus 10 gave 291
                case CLASS_HUNTER:
                    val2 = level * 2.0f + agility * 2.0f - 20.0f;
                    break;
                // Live Forever (EG Link character_stats, 340 rogue panes of levels 1 to 29): 1 per level plus 2 per Agility minus 20
                case CLASS_ROGUE:
                    val2 = level + agility * 2.0f - 20.0f;
                    break;
                case CLASS_WARRIOR:     // not read on the realm: vanilla
                    val2 = level + agility - 10.0f;
                    break;
                // Live Forever: every pane of a mage, priest, warlock, paladin, shaman and druid (about 7,500) shows no ranged attack
                // power, neither from Agility nor a base
                default:
                    val2 = 0.0f;
                    break;
            }
        }
        val2 = std::max(val2, 0.0f);

        // Classic 1.60 aura 598: attack power equal to a percent of a stat, misc value = stat. Talents Mental Dexterity 415140
        // (shaman) and Careful Aim 1223984 (hunter) give 50/100/150% of Intellect by rank. Cat Form (Passive) 3025 carries it
        // too (100% of Agility), but the druid formula above already adds Agility in Cat Form, so it is skipped here.
        for (AuraEffect const* aurEff : GetAuraEffectsByType(SPELL_AURA_598))
        {
            if (aurEff->GetId() == 3025)
                continue;

            int32 stat = aurEff->GetMiscValue();
            if (stat >= STAT_STRENGTH && stat < MAX_STATS)
                val2 += CalculatePct(GetStat(Stats(stat)), aurEff->GetAmount());
        }
    }
    else
    {
        int32 minSpellPower = m_activePlayerData->ModHealingDonePos;
        for (int i = SPELL_SCHOOL_HOLY; i < MAX_SPELL_SCHOOL; ++i)
            minSpellPower = std::min(minSpellPower, m_activePlayerData->ModDamageDonePos[i]);

        val2 = CalculatePct(float(minSpellPower), *m_activePlayerData->OverrideAPBySpellPowerPercent);
    }

    float baseAttackPower       = val2;
    float attackPowerModPos     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatPositive) + GetSameEffectAttackPowerCorrection(this, ranged, false);
    float attackPowerModNeg     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatNegative) + GetSameEffectAttackPowerCorrection(this, ranged, true);
    float attackPowerMultiplier = GetAttackPowerModifierValue(unitMod, AttackPowerModType::Pct) - 1.0f;

    if (ranged)
    {
        SetRangedAttackPower(int32(baseAttackPower));
        SetRangedAttackPowerModPos(int32(attackPowerModPos));
        SetRangedAttackPowerModNeg(int32(attackPowerModNeg));
        SetRangedAttackPowerMultiplier(attackPowerMultiplier);
    }
    else
    {
        SetAttackPower(int32(baseAttackPower));
        SetAttackPowerModPos(int32(attackPowerModPos));
        SetAttackPowerModNeg(int32(attackPowerModNeg));
        SetAttackPowerMultiplier(attackPowerMultiplier);
    }

    Pet* pet = GetPet();                                //update pet's AP
    Guardian* guardian = GetGuardianPet();
    //automatically update weapon damage after attack power modification
    if (ranged)
    {
        UpdateDamagePhysical(RANGED_ATTACK);
        if (pet && pet->IsHunterPet()) // At ranged attack change for hunter pet
            pet->UpdateAttackPowerAndDamage();

        // WoW Forever: a hawk's attack power follows its hunter's while it is out (wowsims/forever, MIT, docs/evidence EV-0073)
        for (Unit* controlled : m_Controlled)
            if (controlled->GetEntry() == PET_HUNTER_HAWK && controlled->HasUnitTypeMask(UNIT_MASK_GUARDIAN))
                controlled->UpdateAttackPowerAndDamage();
    }
    else
    {
        UpdateDamagePhysical(BASE_ATTACK);
        if (Item* offhand = GetWeaponForAttack(OFF_ATTACK, true))
            if (CanDualWield() || offhand->GetTemplate()->HasFlag(ITEM_FLAG3_ALWAYS_ALLOW_DUAL_WIELD))
                UpdateDamagePhysical(OFF_ATTACK);

        if (HasAuraType(SPELL_AURA_OVERRIDE_SPELL_POWER_BY_AP_PCT))
            UpdateSpellDamageAndHealingBonus();

        if (pet && pet->IsPetGhoul()) // At melee attack power change for DK pet
            pet->UpdateAttackPowerAndDamage();

        if (guardian && guardian->IsSpiritWolf()) // At melee attack power change for Shaman feral spirit
            guardian->UpdateAttackPowerAndDamage();
    }

    // WoW Forever: the pet scaling aura reads max(melee, ranged) AP, so either branch moving matters
    if (pet)
        pet->RecalculateOwnerScalingAuras();
}

// Classic 1.60 (WoW Forever): Seal of the Crusader (21082, 20162, 20305 - 20308): "The Paladin also attacks 40% faster, but deals less damage
// with each attack." The client data only has the 40% faster attacks (SPELL_AURA_MOD_ATTACKSPEED, which refreshes the main hand damage when
// it comes and goes). On live the main hand's weapon damage, attack power's share included, falls by the same 1.4: white hits deal 1/1.4
// (wowsims/forever, MIT, docs/evidence EV-0062) and so does Holy Strike's weapon part, while the strike's flat roll stays whole (EV-0273).
// Returns the factor on the weapon damage of attType, 1 without the seal (issue #623).
static float ClassicSealOfTheCrusaderWeaponDamageFactor(Unit const* unit, WeaponAttackType attType)
{
    if (attType != BASE_ATTACK)
        return 1.0f;

    float factor = 1.0f;
    for (AuraEffect const* speed : unit->GetAuraEffectsByType(SPELL_AURA_MOD_ATTACKSPEED))
    {
        switch (speed->GetId())
        {
            case 21082: case 20162: case 20305: case 20306: case 20307: case 20308:
                if (speed->GetAmount() > 0.0)
                    factor *= float(100.0 / (100.0 + speed->GetAmount()));
                break;
            default:
                break;
        }
    }
    return factor;
}

void Player::CalculateMinMaxDamage(WeaponAttackType attType, bool normalized, bool addTotalPct, float& minDamage, float& maxDamage) const
{
    UnitMods unitMod;

    switch (attType)
    {
        case BASE_ATTACK:
        default:
            unitMod = UNIT_MOD_DAMAGE_MAINHAND;
            break;
        case OFF_ATTACK:
            unitMod = UNIT_MOD_DAMAGE_OFFHAND;
            break;
        case RANGED_ATTACK:
            unitMod = UNIT_MOD_DAMAGE_RANGED;
            break;
    }

    float attackPowerMod = std::max(GetAPMultiplier(attType, normalized), 0.25f);

    // Classic 1.60: vanilla 14 attack power per 1 damage per second (retail 3.5 made a level 1 hunter hit for 37)
    float baseValue  = GetFlatModifierValue(unitMod, BASE_VALUE) + GetTotalAttackPowerValue(attType, false) / 14.0f * attackPowerMod;
    float basePct    = GetPctModifierValue(unitMod, BASE_PCT);
    float totalValue = GetFlatModifierValue(unitMod, TOTAL_VALUE);
    float totalPct   = addTotalPct ? GetPctModifierValue(unitMod, TOTAL_PCT) : 1.0f;

    float weaponMinDamage = GetWeaponDamageRange(attType, MINDAMAGE);
    float weaponMaxDamage = GetWeaponDamageRange(attType, MAXDAMAGE);

    // Classic 1.60 (vanilla, VMaNGOS): bows, guns and crossbows add the chosen ammo's damage per second times the weapon speed
    if (attType == RANGED_ATTACK && NeedsAmmo())
    {
        if (ItemTemplate const* ammo = sObjectMgr->GetItemTemplate(GetAmmoId()))
        {
            if (ItemDamageAmmoEntry const* ammoDamage = sItemDamageAmmoStore.LookupEntry(ammo->GetBaseItemLevel()))
            {
                uint32 quality = std::min<uint32>(ammo->GetQuality(), ammoDamage->Quality.size() - 1);
                float ammoBonus = ammoDamage->Quality[quality] * attackPowerMod;
                weaponMinDamage += ammoBonus;
                weaponMaxDamage += ammoBonus;
            }
        }
    }

    float versaDmgMod = 1.0f;

    AddPct(versaDmgMod, GetRatingBonusValue(CR_VERSATILITY_DAMAGE_DONE) + float(GetTotalAuraModifier(SPELL_AURA_MOD_VERSATILITY)));

    SpellShapeshiftFormEntry const* shapeshift = sSpellShapeshiftFormStore.LookupEntry(GetShapeshiftForm());
    if (shapeshift && shapeshift->CombatRoundTime)
    {
        // Classic 1.60 (WoW Forever): the paw takes the main-hand weapon's damage table DPS (the item's own damage range and speed left out)
        // times the form's swing time (1 s Cat, 2.5 s Bear and Dire Bear), spread by the form's DamageVariance (0.4: +-20%), the low end
        // rounded down and the high end to nearest, at least 1; with no weapon it is 1 - 1 (wowsims/forever, MIT, sim/druid/forms.go,
        // docs/evidence EV-0041). A 60 DPS staff gives a cat 48 - 72 before attack power. Vanilla (VMaNGOS) ignored the weapon and used
        // level * 0.85 .. level * 1.25 times the form's speed. Scaling the weapon's own range kept a staff's full swing damage in every
        // cat hit (druid 156: about 350 per white swing against 91 from attack power).
        float const formSpeed = shapeshift->CombatRoundTime / 1000.0f;
        float const halfVariance = shapeshift->DamageVariance * 0.5f;
        weaponMinDamage = 1.0f;
        weaponMaxDamage = 1.0f;
        if (Item const* weapon = GetUseableItemByPos(INVENTORY_SLOT_BAG_0, EQUIPMENT_SLOT_MAINHAND))
        {
            float const mean = weapon->GetClassicWeaponDPS(this) * formSpeed;   // a reduced caster weapon's share included (EV-0097)
            weaponMinDamage = std::max(1.0f, std::floor(mean * (1.0f - halfVariance)));
            weaponMaxDamage = std::max(1.0f, std::round(mean * (1.0f + halfVariance)));
        }
    }
    else if (!CanUseAttackType(attType)) // check if player not in form but still can't use (disarm case)
    {
        // cannot use ranged/off attack, set values to 0
        if (attType != BASE_ATTACK)
        {
            minDamage = 0;
            maxDamage = 0;
            return;
        }
        weaponMinDamage = BASE_MINDAMAGE;
        weaponMaxDamage = BASE_MAXDAMAGE;
    }

    // Seal of the Crusader: less damage with each faster attack, on the weapon damage and attack power's share (see above)
    float const sealFactor = ClassicSealOfTheCrusaderWeaponDamageFactor(this, attType);

    minDamage = ((weaponMinDamage + baseValue) * sealFactor * basePct + totalValue) * totalPct * versaDmgMod;
    maxDamage = ((weaponMaxDamage + baseValue) * sealFactor * basePct + totalValue) * totalPct * versaDmgMod;
}

void Player::UpdateBlockPercentage()
{
    // No block
    float value = 0.0f;
    if (CanBlock())
    {
        // Base value
        value = 5.0f;
        // Classic 1.60: 0.04% per point of defense skill above / below the level maximum
        value += GetClassicDefenseSkillBonus();
        // Increase from SPELL_AURA_MOD_BLOCK_PERCENT aura
        value += GetTotalAuraModifier(SPELL_AURA_MOD_BLOCK_PERCENT);
        // Increase from rating
        value += GetRatingBonusValue(CR_BLOCK);

        if (sWorld->getBoolConfig(CONFIG_STATS_LIMITS_ENABLE))
             value = value > sWorld->getFloatConfig(CONFIG_STATS_LIMITS_BLOCK) ? sWorld->getFloatConfig(CONFIG_STATS_LIMITS_BLOCK) : value;
    }
    SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::BlockPercentage), value);
}

void Player::UpdateCritPercentage(WeaponAttackType attType)
{
    auto applyCritLimit = [](float value)
    {
        if (sWorld->getBoolConfig(CONFIG_STATS_LIMITS_ENABLE))
            value = value > sWorld->getFloatConfig(CONFIG_STATS_LIMITS_CRIT) ? sWorld->getFloatConfig(CONFIG_STATS_LIMITS_CRIT) : value;
        return value;
    };

    switch (attType)
    {
        case OFF_ATTACK:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::OffhandCritPercentage),
                applyCritLimit(GetBaseModValue(OFFHAND_CRIT_PERCENTAGE, FLAT_MOD) + GetBaseModValue(OFFHAND_CRIT_PERCENTAGE, PCT_MOD) + GetRatingBonusValue(CR_CRIT_MELEE)));
            break;
        case RANGED_ATTACK:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::RangedCritPercentage),
                applyCritLimit(GetBaseModValue(RANGED_CRIT_PERCENTAGE, FLAT_MOD) + GetBaseModValue(RANGED_CRIT_PERCENTAGE, PCT_MOD) + GetRatingBonusValue(CR_CRIT_RANGED)));
            break;
        case BASE_ATTACK:
        default:
            SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::CritPercentage),
                applyCritLimit(GetBaseModValue(CRIT_PERCENTAGE, FLAT_MOD) + GetBaseModValue(CRIT_PERCENTAGE, PCT_MOD) + GetRatingBonusValue(CR_CRIT_MELEE)));
            break;
    }

    // WoW Forever: pets inherit the higher melee/ranged crit
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateAllCritPercentages()
{
    // Classic 1.60 (vanilla, VMaNGOS): base melee crit of the class + crit from agility (retail: flat 5%)
    float value = GetClassicBaseCritAndDodge() + GetMeleeCritFromAgility();

    SetBaseModPctValue(CRIT_PERCENTAGE, value);
    SetBaseModPctValue(OFFHAND_CRIT_PERCENTAGE, value);
    SetBaseModPctValue(RANGED_CRIT_PERCENTAGE, value);

    UpdateCritPercentage(BASE_ATTACK);
    UpdateCritPercentage(OFF_ATTACK);
    UpdateCritPercentage(RANGED_ATTACK);
}

void Player::UpdateMastery()
{
    if (!CanUseMastery())
    {
        SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::Mastery), 0.0f);
        return;
    }

    float value = GetTotalAuraModifier(SPELL_AURA_MASTERY);
    value += GetRatingBonusValue(CR_MASTERY);
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::Mastery), value);

    ChrSpecializationEntry const* chrSpec = GetPrimarySpecializationEntry();
    if (!chrSpec)
        return;

    for (auto const& [_, aura] : GetOwnedAuras())
        if (aura->GetCasterGUID() == GetGUID() && aura->GetSpellInfo()->HasAttribute(SPELL_ATTR8_MASTERY_AFFECTS_POINTS))
            for (AuraEffect* auraEff : aura->GetAuraEffects())
                if (G3D::fuzzyNe(auraEff->GetSpellEffectInfo().BonusCoefficient, 0.0f))
                    auraEff->RecalculateAmount(this);
}

void Player::UpdateVersatilityDamageDone()
{
    // No proof that CR_VERSATILITY_DAMAGE_DONE is allways = ActivePlayerData::Versatility
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::Versatility), m_activePlayerData->CombatRatings[CR_VERSATILITY_DAMAGE_DONE]);

    if (GetClass() == CLASS_HUNTER)
        UpdateDamagePhysical(RANGED_ATTACK);
    else
        UpdateDamagePhysical(BASE_ATTACK);
}

void Player::UpdateHealingDonePercentMod()
{
    float value = 1.0f;

    AddPct(value, GetRatingBonusValue(CR_VERSATILITY_HEALING_DONE) + GetTotalAuraModifier(SPELL_AURA_MOD_VERSATILITY));

    for (AuraEffect const* auraEffect : GetAuraEffectsByType(SPELL_AURA_MOD_HEALING_DONE_PERCENT))
        AddPct(value, auraEffect->GetAmount());

    for (uint32 i = 0; i < MAX_SPELL_SCHOOL; ++i)
        SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ModHealingDonePercent, i), value);
}

float const m_diminishing_k[MAX_CLASSES] =
{
    0.9560f,  // Warrior
    0.9560f,  // Paladin
    0.9880f,  // Hunter
    0.9880f,  // Rogue
    0.9830f,  // Priest
    0.9560f,  // DK
    0.9880f,  // Shaman
    0.9830f,  // Mage
    0.9830f,  // Warlock
    0.9830f,  // Monk
    0.9720f,  // Druid
    0.9830f,  // Demon Hunter
    0.9880f,  // Evoker
    1.0f,     // Adventurer
    1.0f,     // Traveler
};

// helper function
float CalculateDiminishingReturns(float const (&capArray)[MAX_CLASSES], uint8 playerClass, float nonDiminishValue, float diminishValue)
{
    //  1     1     k              cx
    // --- = --- + --- <=> x' = --------
    //  x'    c     x            x + ck

    // where:
    // k  is m_diminishing_k for that class
    // c  is capArray for that class
    // x  is chance before DR (diminishValue)
    // x' is chance after DR (our result)

    uint32 const classIdx = playerClass - 1;

    float const k = m_diminishing_k[classIdx];
    float const c = capArray[classIdx];

    float result = c * diminishValue / (diminishValue + c * k);
    result += nonDiminishValue;
    return result;
}

constexpr float parry_cap[MAX_CLASSES] =
{
    65.631440f,     // Warrior
    65.631440f,     // Paladin
    145.560408f,    // Hunter
    145.560408f,    // Rogue
    0.0f,           // Priest
    65.631440f,     // DK
    145.560408f,    // Shaman
    0.0f,           // Mage
    0.0f,           // Warlock
    90.6425f,       // Monk
    0.0f,           // Druid
    65.631440f,     // Demon Hunter
    0.0f,           // Evoker
    0.0f,           // Adventurer
    0.0f,           // Traveler
};

void Player::UpdateParryPercentage()
{
    // No parry
    float value = 0.0f;
    uint32 pclass = GetClass() - 1;
    if (CanParry() && parry_cap[pclass] > 0.0f)
    {
        float nondiminishing  = 5.0f;
        // Classic 1.60: 0.04% per point of defense skill above / below the level maximum
        nondiminishing += GetClassicDefenseSkillBonus();
        // Parry from rating
        float diminishing = GetRatingBonusValue(CR_PARRY);
        // Parry from SPELL_AURA_MOD_PARRY_PERCENT aura
        nondiminishing += GetTotalAuraModifier(SPELL_AURA_MOD_PARRY_PERCENT);

        // apply diminishing formula to diminishing parry chance
        value = CalculateDiminishingReturns(parry_cap, GetClass(), nondiminishing, diminishing);

        if (sWorld->getBoolConfig(CONFIG_STATS_LIMITS_ENABLE))
             value = value > sWorld->getFloatConfig(CONFIG_STATS_LIMITS_PARRY) ? sWorld->getFloatConfig(CONFIG_STATS_LIMITS_PARRY) : value;

    }
    SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::ParryPercentage), value);
}

constexpr float dodge_cap[MAX_CLASSES] =
{
    65.631440f,     // Warrior
    65.631440f,     // Paladin
    145.560408f,    // Hunter
    145.560408f,    // Rogue
    150.375940f,    // Priest
    65.631440f,     // DK
    145.560408f,    // Shaman
    150.375940f,    // Mage
    150.375940f,    // Warlock
    145.560408f,    // Monk
    116.890707f,    // Druid
    145.560408f,    // Demon Hunter
    145.560408f,    // Evoker
    0.0f,           // Adventurer
    0.0f,           // Traveler
};

void Player::UpdateDodgePercentage()
{
    float diminishing = 0.0f, nondiminishing = 0.0f;
    GetDodgeFromAgility(diminishing, nondiminishing);
    // The Agility tooltip's dodge: live sends the dodge from Agility as a fraction (a level 60 rogue with 209 Agility: 0.1442, the
    // 14.42% our rate gives; hunters 0.10-0.15, sniffs 2026-12-01 to 12-11). Never set before, so the tooltip said +0% (GitHub #60).
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::DodgePercentageFromAttribute),
        nondiminishing / 100.0f);
    // Classic 1.60 (vanilla, VMaNGOS): base dodge of the class
    nondiminishing += GetClassicBaseCritAndDodge();
    // Classic 1.60: 0.04% per point of defense skill above / below the level maximum
    nondiminishing += GetClassicDefenseSkillBonus();
    // Dodge from SPELL_AURA_MOD_DODGE_PERCENT aura
    nondiminishing += GetTotalAuraModifier(SPELL_AURA_MOD_DODGE_PERCENT);
    // Dodge from rating
    diminishing += GetRatingBonusValue(CR_DODGE);

    // apply diminishing formula to diminishing dodge chance
    float value = CalculateDiminishingReturns(dodge_cap, GetClass(), nondiminishing, diminishing);

    if (sWorld->getBoolConfig(CONFIG_STATS_LIMITS_ENABLE))
         value = value > sWorld->getFloatConfig(CONFIG_STATS_LIMITS_DODGE) ? sWorld->getFloatConfig(CONFIG_STATS_LIMITS_DODGE) : value;

    SetUpdateFieldStatValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::DodgePercentage), value);

    // WoW Forever: the hunter scaling aura carries a dodge slot
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateSpellCritChance()
{
    // Classic 1.60 (vanilla): base spell crit of the class + crit from intellect (retail: flat 5%)
    float crit = GetSpellCritFromIntellect();
    // Increase crit from SPELL_AURA_MOD_SPELL_CRIT_CHANCE
    crit += GetTotalAuraModifier(SPELL_AURA_MOD_SPELL_CRIT_CHANCE);
    // Increase crit from SPELL_AURA_MOD_CRIT_PCT
    crit += GetTotalAuraModifier(SPELL_AURA_MOD_CRIT_PCT);
    // Increase crit from spell crit ratings
    crit += GetRatingBonusValue(CR_CRIT_SPELL);

    // Store crit value
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::SpellCritPercentage), crit);

    // WoW Forever: the warlock scaling aura carries a spell crit slot
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateCorruption()
{
    float effectiveCorruption = GetRatingBonusValue(CR_CORRUPTION) - GetRatingBonusValue(CR_CORRUPTION_RESISTANCE);
    for (CorruptionEffectsEntry const* corruptionEffect : sCorruptionEffectsStore)
    {
        if ((CorruptionEffectsFlag(corruptionEffect->Flags) & CorruptionEffectsFlag::Disabled) != CorruptionEffectsFlag::None)
            continue;

        if (effectiveCorruption < corruptionEffect->MinCorruption)
        {
            RemoveAura(corruptionEffect->Aura);
            continue;
        }

        if (!ConditionMgr::IsPlayerMeetingCondition(this, corruptionEffect->PlayerConditionID))
        {
            RemoveAura(corruptionEffect->Aura);
            continue;
        }

        CastSpell(this, corruptionEffect->Aura, true);
    }
}

void Player::UpdateArmorPenetration(int32 amount)
{
    // Store Rating Value
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::CombatRatings, CR_ARMOR_PENETRATION), amount);
}

// Classic 1.60 (vanilla): players have no innate hit bonus (retail gives 7.5% melee / ranged and 15% spell hit), hit comes from
// +hit auras and gear only
// Classic 1.60: the +hit auras (SPELL_AURA_MOD_HIT_CHANCE: Precision, Surefooted, gear) count in Unit::MeleeSpellMissChance, not here.
// The character sheet reads UiHitModifier (GetHitModifier), UiRangedHitModifier (GetRangedHitModifier) and UiSpellHitModifier, which
// nothing set: it showed no hit with Precision and Surefooted (player reports). The sheet shows GetCombatRatingBonus(CR_HIT_*), which
// the client works out from CombatRatings itself, plus these modifiers, so they carry the +hit auras only, never the rating: live
// sends a level 60 rogue with 17 hit rating (CombatRatings 5-7) and Precision modifiers 3, 3, 0, 3 (sniffs 2026-12-02 to 12-11), and
// with the rating in them too the sheet showed gear hit twice (GitHub #60: Beastslayer's Trident 1.6% shown as 3.2%).
void Player::UpdateMeleeHitChances()
{
    m_modMeleeHitChance = GetRatingBonusValue(CR_HIT_MELEE);
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::UiHitModifier),
        GetTotalAuraModifier(SPELL_AURA_MOD_HIT_CHANCE));

    // WoW Forever: pets inherit owner hit through the scaling aura
    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateRangedHitChances()
{
    m_modRangedHitChance = GetRatingBonusValue(CR_HIT_RANGED);
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::UiRangedHitModifier),
        GetTotalAuraModifier(SPELL_AURA_MOD_HIT_CHANCE));

    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateSpellHitChances()
{
    float spellHitFromAuras = GetTotalAuraModifier(SPELL_AURA_MOD_SPELL_HIT_CHANCE);
    m_modSpellHitChance = spellHitFromAuras + GetRatingBonusValue(CR_HIT_SPELL);
    SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::UiSpellHitModifier), spellHitFromAuras);

    if (Pet* pet = GetPet())
        pet->RecalculateOwnerScalingAuras();
}

void Player::UpdateExpertise(WeaponAttackType attack)
{
    if (attack == RANGED_ATTACK)
        return;

    int32 expertise = int32(GetRatingBonusValue(CR_EXPERTISE));

    Item const* weapon = GetWeaponForAttack(attack, true);
    expertise += GetTotalAuraModifier(SPELL_AURA_MOD_EXPERTISE, [weapon](AuraEffect const* aurEff) -> bool
    {
        return aurEff->GetSpellInfo()->IsItemFitToSpellRequirements(weapon);
    });

    if (expertise < 0)
        expertise = 0;

    switch (attack)
    {
        case BASE_ATTACK:
            SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::MainhandExpertise), expertise);
            break;
        case OFF_ATTACK:
            SetUpdateFieldValue(m_values.ModifyValue(&Player::m_activePlayerData).ModifyValue(&UF::ActivePlayerData::OffhandExpertise), expertise);
            break;
        default:
            break;
    }
}

void Player::ApplyManaRegenBonus(int32 amount, bool apply)
{
    _ModifyUInt32(apply, m_baseManaRegen, amount);
    UpdatePowerRegen(POWER_MANA);
}

void Player::ApplyHealthRegenBonus(int32 amount, bool apply)
{
    _ModifyUInt32(apply, m_baseHealthRegen, amount);
}

static constexpr std::array<Optional<Rates>, MAX_POWERS> PowerRegenInfo =
{
    RATE_POWER_MANA,                         // POWER_MANA
    RATE_POWER_RAGE_LOSS,                    // POWER_RAGE
    RATE_POWER_FOCUS,                        // POWER_FOCUS
    RATE_POWER_ENERGY,                       // POWER_ENERGY
    RATE_POWER_COMBO_POINTS_LOSS,            // POWER_COMBO_POINTS
    std::nullopt,                            // POWER_RUNES
    RATE_POWER_RUNIC_POWER_LOSS,             // POWER_RUNIC_POWER
    RATE_POWER_SOUL_SHARDS,                  // POWER_SOUL_SHARDS
    RATE_POWER_LUNAR_POWER,                  // POWER_LUNAR_POWER
    RATE_POWER_HOLY_POWER,                   // POWER_HOLY_POWER
    std::nullopt,                            // POWER_ALTERNATE_POWER
    RATE_POWER_MAELSTROM,                    // POWER_MAELSTROM
    RATE_POWER_CHI,                          // POWER_CHI
    RATE_POWER_INSANITY,                     // POWER_INSANITY
    std::nullopt,                            // POWER_BURNING_EMBERS, Obsolete
    std::nullopt,                            // POWER_DEMONIC_FURY, Obsolete
    RATE_POWER_ARCANE_CHARGES,               // POWER_ARCANE_CHARGES
    RATE_POWER_FURY,                         // POWER_FURY
    RATE_POWER_PAIN,                         // POWER_PAIN
    RATE_POWER_ESSENCE,                      // POWER_ESSENCE
    std::nullopt,                            // POWER_RUNE_BLOOD
    std::nullopt,                            // POWER_RUNE_FROST
    std::nullopt,                            // POWER_RUNE_UNHOLY
    std::nullopt,                            // POWER_ALTERNATE_QUEST
    std::nullopt,                            // POWER_ALTERNATE_ENCOUNTER
    std::nullopt,                            // POWER_ALTERNATE_MOUNT
};

void Player::UpdatePowerRegen(Powers power)
{
    uint32 powerIndex = GetPowerIndex(power);
    if (powerIndex >= MAX_POWERS_PER_CLASS)
        return;

    // TODO: updating haste should update UnitData::PowerRegenFlatModifier for certain power types
    PowerTypeEntry const* powerType = sDB2Manager.GetPowerTypeEntry(power);
    if (!powerType)
        return;

    float result_regen              = powerType->RegenPeace;  // Out-of-combat / without last mana use effect
    float result_regen_interrupted  = powerType->RegenCombat; // In combat / with last mana use effect
    float pct_modifier              = 1.f;                    // Config rate or any other modifiers
    float flat_modifier             = 0.f;                    // other modifiers

    if (std::ranges::any_of(GetAuraEffectsByType(SPELL_AURA_PREVENT_REGENERATE_POWER),
        [powerMask = 1 << power](AuraEffect const* preventRegen) { return (preventRegen->GetMiscValue() & powerMask) != 0; }))
    {
        SetUpdateFieldValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::PowerRegenFlatModifier, powerIndex), -powerType->RegenPeace);
        SetUpdateFieldValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::PowerRegenInterruptedFlatModifier, powerIndex), -powerType->RegenCombat);
        return;
    }

    switch (power)
    {
        case POWER_MANA:
        {
            // Classic 1.60 (vanilla): mana per second from spirit, nothing while casting (5 second rule) except the share of
            // SPELL_AURA_MOD_MANA_REGEN_INTERRUPT (retail: 1% of base mana per second, in and out of combat)
            float spiritRegen           = OCTRegenMPPerSpirit() * GetTotalAuraMultiplier(SPELL_AURA_MOD_MANA_REGEN_PCT);
            int32 regenWhileCasting     = std::min<int32>(100, int32(GetTotalAuraModifier(SPELL_AURA_MOD_MANA_REGEN_INTERRUPT)));

            result_regen                = spiritRegen;
            result_regen_interrupted    = CalculatePct(spiritRegen, regenWhileCasting);
            break;
        }
        case POWER_RUNES:
        {
            float base_regen            = float(1 * IN_MILLISECONDS) / float(GetRuneBaseCooldown());

            result_regen                = base_regen;
            result_regen_interrupted    = base_regen;
            break;
        }
        default:
            break;
    }

    if (PowerRegenInfo[AsUnderlyingType(power)])
        pct_modifier *= sWorld->getRate(*PowerRegenInfo[AsUnderlyingType(power)]); // Config rate

    float const regenPercentAuras = GetTotalAuraMultiplierByMiscValue(SPELL_AURA_MOD_POWER_REGEN_PERCENT, AsUnderlyingType(power));
    pct_modifier                *= regenPercentAuras;
    flat_modifier               += GetTotalAuraModifierByMiscValue(SPELL_AURA_MOD_POWER_REGEN, AsUnderlyingType(power)) / 5.f;
    // Classic 1.60: the item stat "Restores X mana per 5 sec." (ITEM_MOD_MANA_REGENERATION, gathered by ApplyManaRegenBonus) was
    // collected but never used, so every item whose MP5 is a stat (Worgenbane Talisman, Gizlock's Hypertech Buckler, Rosewine Circle,
    // Band of Rumination, ...) gave no mana (Discord, dumpins 12-01). Like the MP5 auras it ticks while casting too.
    if (power == POWER_MANA)
        flat_modifier           += float(m_baseManaRegen) / 5.f;
    // Classic 1.60 (WoW Forever): Innervate's +400% (SPELL_AURA_MOD_POWER_REGEN_PERCENT) multiplies MP5 as well as the Spirit regen: the
    // regen under it reads 5 x (Spirit regen + MP5) on 31 of 31 ledger lines, 10 of 10 with MP5 up. Periodic energize auras (Blessing of
    // Wisdom, Mana Spring) are not regen and tick the same under it (wowsims/forever, MIT, docs/evidence EV-0114).
    if (power == POWER_MANA)
        flat_modifier           *= regenPercentAuras;

    result_regen                *= pct_modifier;
    result_regen_interrupted    *= pct_modifier;

    result_regen                += flat_modifier;
    result_regen_interrupted    += flat_modifier;

    // Unit fields contain an offset relative to the base power regeneration.
    result_regen                -= powerType->RegenPeace;
    result_regen_interrupted    -= powerType->RegenCombat;

    SetUpdateFieldValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::PowerRegenFlatModifier, powerIndex), result_regen);
    SetUpdateFieldValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::PowerRegenInterruptedFlatModifier, powerIndex), result_regen_interrupted);

    // WoW Forever: the warlock scaling aura carries a mana regen slot
    if (power == POWER_MANA)
        if (Pet* pet = GetPet())
            pet->RecalculateOwnerScalingAuras();
}

float Player::GetPowerRegen(Powers power) const
{
    uint32 powerIndex = GetPowerIndex(power);
    if (powerIndex >= MAX_POWERS_PER_CLASS)
        return 0.f;

    PowerTypeEntry const* powerType = sDB2Manager.GetPowerTypeEntry(power);
    if (!powerType)
        return 0.f;

    if (power == POWER_MANA)
    {
        // Classic 1.60 (vanilla): five second rule (ClassicManaRegen.h). The window starts when mana is paid (Spell::TakePower), the
        // interrupted rate is the share of SPELL_AURA_MOD_MANA_REGEN_INTERRUPT (not zero), and combat does not interrupt the regeneration.
        // Leaving combat does not start the window, so it has a timestamp of its own.
        int64 const msSinceManaSpent = std::chrono::duration_cast<Milliseconds>(GameTime::Now() - m_manaSpentTimestamp).count();
        bool const manaInterrupted = ClassicManaRegen::IsInterrupted(msSinceManaSpent, HasAuraType(SPELL_AURA_INTERRUPT_REGEN));
        return manaInterrupted ? powerType->RegenCombat + m_unitData->PowerRegenInterruptedFlatModifier[powerIndex]
                               : powerType->RegenPeace + m_unitData->PowerRegenFlatModifier[powerIndex];
    }

    if (powerType->GetFlags().HasFlag(PowerTypeFlags::UseRegenInterrupt) && m_regenInterruptTimestamp + Milliseconds(powerType->RegenInterruptTimeMS) >= GameTime::Now())
        return 0.f;

    bool interrupted =  HasAuraType(SPELL_AURA_INTERRUPT_REGEN) ||
                        (powerType->GetFlags().HasFlag(PowerTypeFlags::UseRegenInterrupt) && m_regenInterruptTimestamp + Milliseconds(powerType->RegenInterruptTimeMS) >= GameTime::Now()) ||
                        IsInCombat();

    float regen = interrupted ? powerType->RegenCombat + m_unitData->PowerRegenInterruptedFlatModifier[powerIndex] : powerType->RegenPeace + m_unitData->PowerRegenFlatModifier[powerIndex];

    // Classic 1.60 (vanilla): combo points are only built by abilities and are never regenerated. A warrior in a damage_parity run held 1-5 of them
    // with no dodge (a point every ~2 s, the regeneration tick), which made Overpower free; the client's own PowerType row for combo points or a
    // flat regeneration modifier gives a positive rate, so it is logged once and not applied.
    if (power == POWER_COMBO_POINTS && regen > 0.f)
    {
        static std::atomic<bool> logged{ false };
        if (!logged.exchange(true))
            TC_LOG_ERROR("scripts.classic", "Combo point regeneration {:.2f}/s ignored for class {}: PowerType RegenPeace {:.2f}, RegenCombat {:.2f}, flat {:.2f}, interrupted flat {:.2f}",
                regen, GetClass(), powerType->RegenPeace, powerType->RegenCombat, float(m_unitData->PowerRegenFlatModifier[powerIndex]),
                float(m_unitData->PowerRegenInterruptedFlatModifier[powerIndex]));
        return 0.f;
    }

    return regen;
}

void Player::_ApplyAllStatBonuses()
{
    SetCanModifyStats(false);

    _ApplyAllAuraStatMods();
    _ApplyAllItemMods();
    ApplyAllAzeriteItemMods(true);

    SetCanModifyStats(true);

    UpdateAllStats();
}

void Player::_RemoveAllStatBonuses()
{
    SetCanModifyStats(false);

    ApplyAllAzeriteItemMods(false);
    _RemoveAllItemMods();
    _RemoveAllAuraStatMods();

    SetCanModifyStats(true);

    UpdateAllStats();
}

/*#######################################
########                         ########
########    MOBS STAT SYSTEM     ########
########                         ########
#######################################*/

int32 Creature::GetCreatePowerValue(Powers power) const
{
    // Classic 1.60: hunter pet happiness, 0..1000000
    if (power == POWER_HAPPINESS)
        return IsPet() && ToPet()->HasHappiness() ? Pet::HAPPINESS_MAX : 0;

    if (PowerTypeEntry const* powerType = sDB2Manager.GetPowerTypeEntry(power))
        if (!powerType->GetFlags().HasFlag(PowerTypeFlags::IsUsedByNPCs))
            return 0;

    return Unit::GetCreatePowerValue(power);
}

bool Creature::UpdateStats(Stats /*stat*/)
{
    return true;
}

bool Creature::UpdateAllStats()
{
    UpdateMaxHealth();
    UpdateAttackPowerAndDamage();
    UpdateAttackPowerAndDamage(true);

    for (Powers power : GetPowerTypes())
        UpdateMaxPower(power);

    UpdateAllResistances();

    return true;
}

void Creature::UpdateArmor()
{
    float baseValue = GetFlatModifierValue(UNIT_MOD_ARMOR, BASE_VALUE);
    float value = GetTotalAuraModValue(UNIT_MOD_ARMOR) + GetSameEffectArmorCorrection(this) * GetPctModifierValue(UNIT_MOD_ARMOR, TOTAL_PCT);
    // The total, as Player::UpdateArmor does: GetArmor() (damage reduction) reads this field, and with only the base in it a creature's Sunder Armor,
    // Expose Armor and other armor auras never lowered the armor its damage taken is reduced by (damage_parity: Expose Armor on the dummy, armor unchanged).
    SetArmor(int32(value), int32(value - baseValue));
}

void Creature::UpdateMaxHealth()
{
    float value = GetTotalAuraModValue(UNIT_MOD_HEALTH);
    SetMaxHealth(uint32(value));
}

uint32 Creature::GetPowerIndex(Powers power) const
{
    if (power == GetPowerType())
        return 0;
    switch (power)
    {
        case POWER_COMBO_POINTS:
            return 2;
        case POWER_ALTERNATE_POWER:
            return 1;
        case POWER_ALTERNATE_QUEST:
            return 3;
        case POWER_ALTERNATE_ENCOUNTER:
            return 4;
        case POWER_ALTERNATE_MOUNT:
            return 5;
        case POWER_HAPPINESS:           // Classic 1.60: hunter pets only, power slot 6 (sniffs of the official beta)
            if (IsPet() && ToPet()->getPetType() == HUNTER_PET)
                return 6;
            break;
        default:
            break;
    }
    return MAX_POWERS_PER_CLASS;
}

ClassPowerTypes Creature::GetPowerTypes() const
{
    return
    {
        .PowerType =
        {
            GetPowerType(),
            POWER_ALTERNATE_POWER,
            POWER_COMBO_POINTS,
            POWER_ALTERNATE_QUEST,
            POWER_ALTERNATE_ENCOUNTER,
            POWER_ALTERNATE_MOUNT
        },
        .PowerTypeCount = 6
    };
}

void Creature::UpdateMaxPower(Powers power)
{
    if (GetPowerIndex(power) >= MAX_POWERS_PER_CLASS)
        return;

    UnitMods unitMod = UnitMods(UNIT_MOD_POWER_START + AsUnderlyingType(power));

    float value = GetFlatModifierValue(unitMod, BASE_VALUE) + GetCreatePowerValue(power);
    value *= GetPctModifierValue(unitMod, BASE_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE);
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    SetMaxPower(power, (int32)std::lroundf(value));
}

void Creature::UpdateAttackPowerAndDamage(bool ranged)
{
    AttackPowerModIndex unitMod = ranged ? AttackPowerModIndex::Ranged : AttackPowerModIndex::Melee;

    float baseAttackPower       = ranged ? m_baseRangedAttackPower : m_baseAttackPower;
    float attackPowerModPos     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatPositive) + GetSameEffectAttackPowerCorrection(this, ranged, false);
    float attackPowerModNeg     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatNegative) + GetSameEffectAttackPowerCorrection(this, ranged, true);
    float attackPowerMultiplier = GetAttackPowerModifierValue(unitMod, AttackPowerModType::Pct) - 1.0f;

    if (ranged)
    {
        SetRangedAttackPower(int32(baseAttackPower));
        SetRangedAttackPowerModPos(int32(attackPowerModPos));
        SetRangedAttackPowerModNeg(int32(attackPowerModNeg));
        SetRangedAttackPowerMultiplier(attackPowerMultiplier);
    }
    else
    {
        SetAttackPower(int32(baseAttackPower));
        SetAttackPowerModPos(int32(attackPowerModPos));
        SetAttackPowerModNeg(int32(attackPowerModNeg));
        SetAttackPowerMultiplier(attackPowerMultiplier);
    }

    // automatically update weapon damage after attack power modification
    if (ranged)
        UpdateDamagePhysical(RANGED_ATTACK);
    else
    {
        UpdateDamagePhysical(BASE_ATTACK);
        UpdateDamagePhysical(OFF_ATTACK);
    }
}

void Creature::CalculateMinMaxDamage(WeaponAttackType attType, bool normalized, bool addTotalPct, float& minDamage, float& maxDamage) const
{
    float variance = 1.0f;
    UnitMods unitMod;
    switch (attType)
    {
        case BASE_ATTACK:
        default:
            variance = GetCreatureTemplate()->BaseVariance;
            unitMod = UNIT_MOD_DAMAGE_MAINHAND;
            break;
        case OFF_ATTACK:
            variance = GetCreatureTemplate()->BaseVariance;
            unitMod = UNIT_MOD_DAMAGE_OFFHAND;
            break;
        case RANGED_ATTACK:
            variance = GetCreatureTemplate()->RangeVariance;
            unitMod = UNIT_MOD_DAMAGE_RANGED;
            break;
    }

    if (attType == OFF_ATTACK && !haveOffhandWeapon())
    {
        minDamage = 0.0f;
        maxDamage = 0.0f;
        return;
    }

    float weaponMinDamage = GetWeaponDamageRange(attType, MINDAMAGE);
    float weaponMaxDamage = GetWeaponDamageRange(attType, MAXDAMAGE);

    if (!CanUseAttackType(attType)) // disarm case
    {
        weaponMinDamage = 0.0f;
        weaponMaxDamage = 0.0f;
    }

    float attackPower      = GetTotalAttackPowerValue(attType, false);
    float attackSpeedMulti = GetAPMultiplier(attType, normalized);
    // Classic 1.60 (vanilla): the base damage already holds the creature's own attack power; only attack power changes from
    // auras (Battle Shout, Demoralizing Shout...) count, at the vanilla 14 attack power per 1 damage per second
    float baseAttackPower  = attType == RANGED_ATTACK ? m_baseRangedAttackPower : m_baseAttackPower;
    float baseValue        = GetFlatModifierValue(unitMod, BASE_VALUE) + ((attackPower - baseAttackPower) / 14.0f) * variance;
    float basePct          = GetPctModifierValue(unitMod, BASE_PCT) * attackSpeedMulti;
    float totalValue       = GetFlatModifierValue(unitMod, TOTAL_VALUE);
    float totalPct         = addTotalPct ? GetPctModifierValue(unitMod, TOTAL_PCT) : 1.0f;
    float dmgMultiplier    = GetCreatureDifficulty()->DamageModifier; // = DamageModifier * GetDamageMod(rank);

    // Classic 1.60 (vanilla): the VMaNGOS hit of the creature, per hit whatever its swing time (the client's damage per second table and the
    // old damage modifiers are 0-60% off per creature, and scale the hit with the swing). A spawn with its own level
    // (creature_classic_level_spawn) is not at the vanilla level that hit belongs to: it hits for its class and level below.
    if (attType != RANGED_ATTACK && !IsPet() && !IsGuardian() && !sObjectMgr->GetCreatureClassicSpawnLevel(GetSpawnId()))
        if (ObjectMgr::CreatureClassicMelee const* classic = sObjectMgr->GetCreatureClassicMelee(GetEntry()); classic && classic->DamageMax > 0.0f)
        {
            float const mainHand = CanUseAttackType(attType) ? 1.0f : 0.0f;
            float const auraAttackPower = attackPower - baseAttackPower;
            float const swingMs = float(GetBaseAttackTime(attType));
            float const flat = GetFlatModifierValue(unitMod, BASE_VALUE);
            float const pct = GetPctModifierValue(unitMod, BASE_PCT);
            minDamage = ClassicSpellValue::CreatureClassicHit(classic->DamageMin * mainHand, auraAttackPower, variance, swingMs, flat, pct, totalValue, totalPct);
            maxDamage = ClassicSpellValue::CreatureClassicHit(classic->DamageMax * mainHand, auraAttackPower, variance, swingMs, flat, pct, totalValue, totalPct);
            return;
        }

    // Classic 1.60: vanilla creatures (creature_classic_stats) hit for their per-hit weapon damage, which already holds their
    // damage multiplier (Creature::UpdateLevelDependantStats); only attack power changes from auras scale with attack time
    if (!IsPet() && sObjectMgr->GetCreatureClassicStats(GetEntry()))
    {
        baseValue     = GetFlatModifierValue(unitMod, BASE_VALUE) + ((attackPower - baseAttackPower) / 14.0f) * attackSpeedMulti;
        basePct       = GetPctModifierValue(unitMod, BASE_PCT);
        dmgMultiplier = 1.0f;
    }

    minDamage = ((weaponMinDamage + baseValue) * dmgMultiplier * basePct + totalValue) * totalPct;
    maxDamage = ((weaponMaxDamage + baseValue) * dmgMultiplier * basePct + totalValue) * totalPct;
}

/*#######################################
########                         ########
########    PETS STAT SYSTEM     ########
########                         ########
#######################################*/

#define ENTRY_IMP               416
#define ENTRY_VOIDWALKER        1860
#define ENTRY_SUCCUBUS          1863
#define ENTRY_INCUBUS           185317  // WoW Forever: Summon Incubus 713, the Sayaad as the Succubus
#define ENTRY_FELHUNTER         417
#define ENTRY_FELGUARD          17252
#define ENTRY_WATER_ELEMENTAL   510
#define ENTRY_TREANT            1964
#define ENTRY_FIRE_ELEMENTAL    15438
#define ENTRY_GHOUL             26125
#define ENTRY_BLOODWORM         28017

bool Guardian::UpdateStats(Stats stat)
{
    // value = ((base_value * base_pct) + total_value) * total_pct
    float value  = GetTotalStatValue(stat);
    UpdateStatBuffMod(stat);
    float ownersBonus = 0.0f;

    Unit* owner = GetOwner();
    // Handle Death Knight Glyphs and Talents
    float mod = 0.75f;
    if (IsPetGhoul() && (stat == STAT_STAMINA || stat == STAT_STRENGTH))
    {
        if (stat == STAT_STAMINA)
            mod = 0.3f; // Default Owner's Stamina scale
        else
            mod = 0.7f; // Default Owner's Strength scale

        ownersBonus = float(owner->GetStat(stat)) * mod;
        value += ownersBonus;
    }
    // Classic 1.60 (vanilla): pets get no share of their owner's stamina or intellect (that came with The Burning Crusade)
/*
    else if (stat == STAT_STRENGTH)
    {
        if (IsPetGhoul())
            value += float(owner->GetStat(stat)) * 0.3f;
    }
*/

    SetStat(stat, int32(value));
    m_statFromOwner[stat] = ownersBonus;
    UpdateStatBuffMod(stat);

    switch (stat)
    {
        case STAT_STRENGTH:         UpdateAttackPowerAndDamage();        break;
        case STAT_AGILITY:          UpdateArmor();                       break;
        case STAT_STAMINA:          UpdateMaxHealth();                   break;
        case STAT_INTELLECT:        UpdateMaxPower(POWER_MANA);          break;
        default:
            break;
    }

    return true;
}

bool Guardian::UpdateAllStats()
{
    UpdateMaxHealth();

    for (uint8 i = STAT_STRENGTH; i < MAX_STATS; ++i)
        UpdateStats(Stats(i));

    for (Powers power : GetPowerTypes())
        UpdateMaxPower(power);

    UpdateAllResistances();

    return true;
}

void Guardian::UpdateResistances(uint32 school)
{
    if (school > SPELL_SCHOOL_NORMAL)
    {
        UnitMods unitMod = UnitMods(UNIT_MOD_RESISTANCE_START + school);

        // Same math as Unit::UpdateResistances: the full total must land in the main resistance field - it is what
        // combat reads and what the character sheet displays. Writing only BASE_VALUE there shunted every flat/pct
        // contribution (trained resistance ranks, owner-scaling pass-through) into the unread bonus field.
        float value = GetFlatModifierValue(unitMod, BASE_VALUE);
        value *= GetPctModifierValue(unitMod, BASE_PCT);

        float baseValue = value;

        value += GetFlatModifierValue(unitMod, TOTAL_VALUE);
        value *= GetPctModifierValue(unitMod, TOTAL_PCT);

        // Classic 1.60 (vanilla): pets do not inherit their owner's resistances

        SetResistance(SpellSchools(school), int32(value));
        SetBonusResistanceMod(SpellSchools(school), int32(value - baseValue));
    }
    else
        UpdateArmor();
}

void Guardian::UpdateArmor()
{
    UnitMods unitMod = UNIT_MOD_ARMOR;

    // Same math as Player::UpdateArmor and Creature::UpdateArmor: the full total must land in the main armor field - it is
    // what GetArmor() (combat damage reduction) reads and what the character sheet displays. Writing only BASE_VALUE there
    // shunted every TOTAL_VALUE contribution (trained Natural Armor ranks, owner-scaling pass-through) into the unread
    // bonus field.
    float value = GetFlatModifierValue(unitMod, BASE_VALUE);
    value *= GetPctModifierValue(unitMod, BASE_PCT);

    float baseValue = value;

    value += GetFlatModifierValue(unitMod, TOTAL_VALUE);
    value += GetSameEffectArmorCorrection(this);
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    // Classic 1.60 (vanilla): pets do not inherit their owner's armor. WoW Forever's Summon Hawk takes 30% of its hunter's (wowsims/forever,
    // MIT, docs/evidence EV-0074).
    if (IsHunterHawk())
        if (Unit const* owner = GetOwner())
            value += owner->GetArmor() * 0.3f;

    SetArmor(int32(value), int32(value - baseValue));
}

void Guardian::UpdateMaxHealth()
{
    UnitMods unitMod = UNIT_MOD_HEALTH;
    float stamina = GetStat(STAT_STAMINA) - GetCreateStat(STAT_STAMINA);

    float multiplicator;
    switch (GetEntry())
    {
        case ENTRY_IMP:         multiplicator = 8.4f;   break;
        case ENTRY_VOIDWALKER:  multiplicator = 11.0f;  break;
        case ENTRY_SUCCUBUS:
        case ENTRY_INCUBUS:     multiplicator = 9.1f;   break;
        case ENTRY_FELHUNTER:   multiplicator = 9.5f;   break;
        case ENTRY_FELGUARD:    multiplicator = 11.0f;  break;
        case ENTRY_BLOODWORM:   multiplicator = 1.0f;   break;
        default:                multiplicator = 10.0f;  break;
    }

    float value = GetFlatModifierValue(unitMod, BASE_VALUE) + GetCreateHealth();
    value *= GetPctModifierValue(unitMod, BASE_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE) + stamina * multiplicator;
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    SetMaxHealth((uint32)value);
}

void Guardian::UpdateMaxPower(Powers power)
{
    if (GetPowerIndex(power) >= MAX_POWERS_PER_CLASS)
        return;

    UnitMods unitMod = UnitMods(UNIT_MOD_POWER_START + AsUnderlyingType(power));

    float value = GetFlatModifierValue(unitMod, BASE_VALUE) + GetCreatePowerValue(power);
    value *= GetPctModifierValue(unitMod, BASE_PCT);
    value += GetFlatModifierValue(unitMod, TOTAL_VALUE);
    value *= GetPctModifierValue(unitMod, TOTAL_PCT);

    SetMaxPower(power, int32(value));
}

void Guardian::UpdateAttackPowerAndDamage(bool ranged)
{
    if (ranged)
        return;

    float val = 0.0f;
    float bonusAP = 0.0f;
    AttackPowerModIndex unitMod = AttackPowerModIndex::Melee;

    if (GetEntry() == ENTRY_IMP)                                   // imp's attack power
        val = GetStat(STAT_STRENGTH) - 10.0f;
    else if (IsHunterHawk())                                       // Classic 1.60: the hawk has no attack power of its own
        val = 0.0f;
    else
        val = 2 * GetStat(STAT_STRENGTH) - 20.0f;

    Player* owner = GetOwner() ? GetOwner()->ToPlayer() : nullptr;
    if (owner)
    {
        if (IsHunterPet())                      // Classic 1.60 (vanilla): hunter pets get nothing from their owner's attack power
        {
        }
        // Classic 1.60 (WoW Forever) Summon Hawk: 80% of the hunter's attack power as the combat log shows it, the ranged attack power plus
        // 14 a point of the main hand's damage per second (7 with no main hand) (wowsims/forever, MIT, docs/evidence EV-0073)
        else if (IsHunterHawk())
        {
            float weaponPart = 7.0f;
            if (Item const* mainHand = owner->GetWeaponForAttack(BASE_ATTACK, true))
                weaponPart = 14.0f * mainHand->GetTemplate()->GetDPS(mainHand->GetItemLevel(owner));
            bonusAP = (owner->GetTotalAttackPowerValue(RANGED_ATTACK) + weaponPart) * HUNTER_HAWK_ATTACK_POWER_SHARE;
        }
        else if (IsPetGhoul()) //ghouls benefit from deathknight's attack power (may be summon pet or not)
        {
            bonusAP = owner->GetTotalAttackPowerValue(BASE_ATTACK) * 0.22f;
            SetBonusDamage(int32(owner->GetTotalAttackPowerValue(BASE_ATTACK) * 0.1287f));
        }
        else if (IsSpiritWolf()) //wolf benefit from shaman's attack power
        {
            float dmg_multiplier = 0.31f;
            bonusAP = owner->GetTotalAttackPowerValue(BASE_ATTACK) * dmg_multiplier;
            SetBonusDamage(int32(owner->GetTotalAttackPowerValue(BASE_ATTACK) * dmg_multiplier));
        }
        // Classic 1.60 (vanilla): demons get nothing from their warlock's fire or shadow damage
        else if (IsPet())
        {
        }
        //water elementals benefit from mage's frost damage
        else if (GetEntry() == ENTRY_WATER_ELEMENTAL)
        {
            int32 frost = owner->m_activePlayerData->ModDamageDonePos[SPELL_SCHOOL_FROST] - owner->m_activePlayerData->ModDamageDoneNeg[SPELL_SCHOOL_FROST];
            if (frost < 0)
                frost = 0;
            SetBonusDamage(int32(frost * 0.4f));
        }
    }

    float base_attPower      = val + bonusAP;
    float attPowerModPos     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatPositive) + GetSameEffectAttackPowerCorrection(this, false, false);
    float attPowerModNeg     = GetAttackPowerModifierValue(unitMod, AttackPowerModType::FlatNegative) + GetSameEffectAttackPowerCorrection(this, false, true);
    float attPowerMultiplier = GetAttackPowerModifierValue(unitMod, AttackPowerModType::Pct) - 1.0f;

    SetAttackPower(int32(base_attPower));
    SetAttackPowerModPos(int32(attPowerModPos));
    SetAttackPowerModNeg(int32(attPowerModNeg));
    SetAttackPowerMultiplier(attPowerMultiplier);

    //automatically update weapon damage after attack power modification
    UpdateDamagePhysical(BASE_ATTACK);
}

void Guardian::UpdateDamagePhysical(WeaponAttackType attType)
{
    if (attType > BASE_ATTACK)
        return;

    float bonusDamage = 0.0f;
    if (Player* playerOwner = m_owner->ToPlayer())
    {
        //force of nature
        if (GetEntry() == ENTRY_TREANT)
        {
            int32 spellDmg = playerOwner->m_activePlayerData->ModDamageDonePos[SPELL_SCHOOL_NATURE] - playerOwner->m_activePlayerData->ModDamageDoneNeg[SPELL_SCHOOL_NATURE];
            if (spellDmg > 0)
                bonusDamage = spellDmg * 0.09f;
        }
        //greater fire elemental
        else if (GetEntry() == ENTRY_FIRE_ELEMENTAL)
        {
            int32 spellDmg = playerOwner->m_activePlayerData->ModDamageDonePos[SPELL_SCHOOL_FIRE] - playerOwner->m_activePlayerData->ModDamageDoneNeg[SPELL_SCHOOL_FIRE];
            if (spellDmg > 0)
                bonusDamage = spellDmg * 0.4f;
        }
    }

    UnitMods unitMod = UNIT_MOD_DAMAGE_MAINHAND;

    float att_speed = float(GetBaseAttackTime(BASE_ATTACK))/1000.0f;
    // Classic 1.60: a hunter pet swings at 2.0 sec and its Faster / Slower Attack passive gives it its wild speed. Attack power counts per
    // second of that speed, as when the beast had it as its own swing time (vanilla: a pet's attack power is worth the same damage per
    // second at any speed); the haste of Frenzy and other auras still adds damage per second.
    if (IsHunterPet())
        if (ClassicPetAttackSpeed::Step const* step = ClassicPetAttackSpeed::ForWildAttackTime(GetCreatureTemplate()->BaseAttackTime))
            att_speed = ClassicPetAttackSpeed::SwingMs(step->pct) / 1000.0f;

    // Classic 1.60: vanilla 14 attack power per 1 damage per second. WoW Forever's Summon Hawk takes 112 attack power a point of damage per
    // second over a fixed 2.5 sec, whatever its haste: 60 until Blizzard's hotfix of 4 December 2026 cut it on the server (wowsims/forever,
    // MIT, docs/evidence EV-0073, 1,421 hits after the hotfix), read with Unleashed Fury 5/5 and Focused Fire 2/2 in the hit (taken out here).
    float const apPerDps = IsHunterHawk() ? HUNTER_HAWK_ATTACK_POWER_PER_DPS : 14.0f;
    if (IsHunterHawk())
        att_speed = HUNTER_HAWK_SWING_SECONDS;
    float base_value  = GetFlatModifierValue(unitMod, BASE_VALUE) + GetTotalAttackPowerValue(attType, false) / apPerDps * att_speed + bonusDamage;
    float base_pct    = GetPctModifierValue(unitMod, BASE_PCT);
    float total_value = GetFlatModifierValue(unitMod, TOTAL_VALUE);
    float total_pct   = GetPctModifierValue(unitMod, TOTAL_PCT);

    float weapon_mindamage = GetWeaponDamageRange(BASE_ATTACK, MINDAMAGE);
    float weapon_maxdamage = GetWeaponDamageRange(BASE_ATTACK, MAXDAMAGE);

    float mindamage = ((base_value + weapon_mindamage) * base_pct + total_value) * total_pct;
    float maxdamage = ((base_value + weapon_maxdamage) * base_pct + total_value) * total_pct;

    SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MinDamage), mindamage);
    SetUpdateFieldStatValue(m_values.ModifyValue(&Unit::m_unitData).ModifyValue(&UF::UnitData::MaxDamage), maxdamage);
}

// WoW Forever's Summon Hawk: 2.5 sec, sped up by the hunter's ranged haste for as long as it lasts: the quiver, Quick Shots and Rapid Fire.
// The haste of Berserking (the racial) and of the world buffs, which counts for every attack of the hunter, does not reach the hawk
// (wowsims/forever, MIT, docs/evidence EV-0302: 34 and 38 windows at a ratio of 1.000)
void Guardian::UpdateHunterHawkAttackTime()
{
    float haste = 1.0f;
    if (Player const* hunter = m_owner->ToPlayer())
    {
        haste *= hunter->GetTotalAuraMultiplier(SPELL_AURA_MOD_RANGED_HASTE, [](AuraEffect const* aurEff)
        {
            return aurEff->GetId() != 20554;                // Berserking
        });
        haste *= hunter->GetTotalAuraMultiplier(SPELL_AURA_557); // quivers and ammo pouches
    }

    SetBaseAttackTime(BASE_ATTACK, std::max<uint32>(100, uint32(HUNTER_HAWK_SWING_SECONDS * float(IN_MILLISECONDS) / std::max(haste, 0.1f))));
}

void Guardian::SetBonusDamage(int32 damage)
{
    // Classic 1.60 has no PetSpellPower field (its bit is the owner's ranged hit, UF::ActivePlayerData::UiRangedHitModifier)
    m_bonusSpellDamage = damage;
}
