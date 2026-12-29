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

#include "Pet.h"
#include "CharmInfo.h"
#include "Chat.h"
#include "Common.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DB2Stores.h"
#include "Group.h"
#include "InstanceScript.h"
#include "Log.h"
#include "Map.h"
#include "ObjectMgr.h"
#include "PetFollowPosition.h"
#include "PetPackets.h"
#include "PhasingHandler.h"
#include "Player.h"
#include "QueryHolder.h"
#include "ScriptMgr.h"
#include "Spell.h"
#include "SpellAuraEffects.h"
#include "SpellAuras.h"
#include "SpellHistory.h"
#include "SpellMgr.h"
#include "SpellPackets.h"
#include "Transport.h"
#include "Unit.h"
#include "ClassicPetAttackSpeed.h"
#include "Util.h"
#include "World.h"
#include "WorldSession.h"
#include <algorithm>
#include <sstream>
#include <unordered_set>

// Classic 1.60: a tamed pet needs a quarter of the experience its hunter needs for the same level. The live captures of December 2026 send
// PetNextLevelExperience for pets of every level from 4 to 60, always this quarter (525 at level 4, 27950 at 44, 54350 at 60); it was the
// Wrath of the Lich King 5%.
#define PET_XP_FACTOR 0.25f

Pet::Pet(Player* owner, PetType type) :
    Guardian(nullptr, owner, true), m_removed(false),
    m_petType(type), m_duration(0), m_loading(false), m_groupUpdateMask(0),
    m_petSpecialization(0)
{
    ASSERT(GetOwner());

    m_unitTypeMask |= UNIT_MASK_PET;
    if (type == HUNTER_PET)
        m_unitTypeMask |= UNIT_MASK_HUNTER_PET;

    if (!(m_unitTypeMask & UNIT_MASK_CONTROLABLE_GUARDIAN))
    {
        m_unitTypeMask |= UNIT_MASK_CONTROLABLE_GUARDIAN;
        InitCharmInfo();
    }

    m_name = "Pet";
    m_focusRegenTimer = PET_FOCUS_REGEN_INTERVAL;
}

Pet::~Pet() = default;

void Pet::AddToWorld()
{
    ///- Register the pet for guid lookup
    if (!IsInWorld())
    {
        ///- Register the pet for guid lookup
        GetMap()->GetObjectsStore().Insert<Pet>(this);
        Unit::AddToWorld();
        AIM_Initialize();
        if (ZoneScript* zoneScript = GetZoneScript() ? GetZoneScript() : GetInstanceScript())
            zoneScript->OnCreatureCreate(this);

        sScriptMgr->OnCreatureAddWorld(this);
    }

    // Prevent stuck pets when zoning. Pets default to "follow" when added to world
    // so we'll reset flags and let the AI handle things
    if (GetCharmInfo() && GetCharmInfo()->HasCommandState(COMMAND_FOLLOW))
    {
        GetCharmInfo()->SetIsCommandAttack(false);
        GetCharmInfo()->SetIsCommandFollow(false);
        GetCharmInfo()->SetIsAtStay(false);
        GetCharmInfo()->SetIsFollowing(false);
        GetCharmInfo()->SetIsReturning(false);
    }
}

void Pet::RemoveFromWorld()
{
    ///- Remove the pet from the accessor
    if (IsInWorld())
    {
        ///- Don't call the function for Creature, normal mobs + totems go in a different storage
        Unit::RemoveFromWorld();
        GetMap()->GetObjectsStore().Remove<Pet>(this);

        // Last, after Unit::RemoveFromWorld cleared IsInWorld(). Do not despawn, delete or remove this pet from the
        // hook. Never keep the pointer for later: defer by GUID and look it up again next update.
        sScriptMgr->OnCreatureRemoveWorld(this);
    }
}

std::pair<PetStable::PetInfo const*, PetSaveMode> Pet::GetLoadPetInfo(PetStable const& stable, uint32 petEntry, uint32 petnumber, Optional<PetSaveMode> slot)
{
    if (petnumber)
    {
        // Known petnumber entry
        for (std::size_t activeSlot = 0; activeSlot < stable.ActivePets.size(); ++activeSlot)
            if (stable.ActivePets[activeSlot] && stable.ActivePets[activeSlot]->PetNumber == petnumber)
                return { &stable.ActivePets[activeSlot].value(), PetSaveMode(PET_SAVE_FIRST_ACTIVE_SLOT + activeSlot) };

        for (std::size_t stableSlot = 0; stableSlot < stable.StabledPets.size(); ++stableSlot)
            if (stable.StabledPets[stableSlot] && stable.StabledPets[stableSlot]->PetNumber == petnumber)
                return { &stable.StabledPets[stableSlot].value(), PetSaveMode(PET_SAVE_FIRST_STABLE_SLOT + stableSlot) };

        for (PetStable::PetInfo const& pet : stable.UnslottedPets)
            if (pet.PetNumber == petnumber)
                return { &pet, PET_SAVE_NOT_IN_SLOT };
    }
    else if (slot)
    {
        // Current pet
        if (slot == PET_SAVE_AS_CURRENT)
            if (stable.GetCurrentActivePetIndex() && stable.ActivePets[*stable.GetCurrentActivePetIndex()])
                return { &stable.ActivePets[*stable.GetCurrentActivePetIndex()].value(), PetSaveMode(*stable.GetCurrentActivePetIndex()) };

        if (slot >= PET_SAVE_FIRST_ACTIVE_SLOT && slot < PET_SAVE_LAST_ACTIVE_SLOT)
            if (stable.ActivePets[*slot])
                return { &stable.ActivePets[*slot].value(), *slot };

        if (slot >= PET_SAVE_FIRST_STABLE_SLOT && slot < PET_SAVE_LAST_STABLE_SLOT)
            if (stable.StabledPets[*slot])
                return { &stable.StabledPets[*slot].value(), *slot };
    }
    else if (petEntry)
    {
        // known petEntry entry (unique for summoned pet, but non unique for hunter pet (only from current or not stabled pets)
        // A character can hold more than one unslotted pet of the same entry (an older warlock demon left behind when a load
        // failed once). Take the one saved last, so the demon that learned its grimoire spells comes back after a restart
        // instead of the older copy the database happens to return first.
        PetStable::PetInfo const* newest = nullptr;
        for (PetStable::PetInfo const& pet : stable.UnslottedPets)
            if (pet.CreatureId == petEntry)
                if (!newest || pet.LastSaveTime > newest->LastSaveTime
                    || (pet.LastSaveTime == newest->LastSaveTime && pet.PetNumber > newest->PetNumber))
                    newest = &pet;

        if (newest)
            return { newest, PET_SAVE_NOT_IN_SLOT };
    }
    else
    {
        // Any current or other non-stabled pet (for hunter "call pet")
        if (stable.ActivePets[0])
            return { &stable.ActivePets[0].value(), PET_SAVE_FIRST_ACTIVE_SLOT };

        if (!stable.UnslottedPets.empty())
            return { &stable.UnslottedPets.front(), PET_SAVE_NOT_IN_SLOT };
    }

    return { nullptr, PET_SAVE_AS_DELETED };
}

class PetLoadQueryHolder : public CharacterDatabaseQueryHolder
{
public:
    enum
    {
        DECLINED_NAMES,
        AURAS,
        AURA_EFFECTS,
        SPELLS,
        COOLDOWNS,
        CHARGES,

        MAX
    };

    PetLoadQueryHolder(ObjectGuid::LowType ownerGuid, uint32 petNumber)
    {
        SetSize(MAX);

        CharacterDatabasePreparedStatement* stmt;

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_DECLINED_NAME);
        stmt->setUInt64(0, ownerGuid);
        stmt->setUInt32(1, petNumber);
        SetPreparedQuery(DECLINED_NAMES, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_AURA);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(AURAS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_AURA_EFFECT);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(AURA_EFFECTS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_SPELL);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(SPELLS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_SPELL_COOLDOWN);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(COOLDOWNS, stmt);

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_PET_SPELL_CHARGES);
        stmt->setUInt32(0, petNumber);
        SetPreparedQuery(CHARGES, stmt);
    }
};

bool Pet::LoadPetFromDB(Player* owner, uint32 petEntry, uint32 petnumber, bool current, Optional<PetSaveMode> forcedSlot /*= {}*/)
{
    m_loading = true;

    PetStable* petStable = ASSERT_NOTNULL(owner->GetPetStable());

    ObjectGuid::LowType ownerid = owner->GetGUID().GetCounter();
    std::pair<PetStable::PetInfo const*, PetSaveMode> info = GetLoadPetInfo(*petStable, petEntry, petnumber, forcedSlot);
    PetStable::PetInfo const* petInfo = info.first;
    PetSaveMode slot = info.second;
    if (!petInfo || (slot >= PET_SAVE_FIRST_STABLE_SLOT && slot < PET_SAVE_LAST_STABLE_SLOT))
    {
        m_loading = false;
        return false;
    }

    // Don't try to reload the current pet
    if (petStable->GetCurrentPet() && owner->GetPet() && petStable->GetCurrentPet()->PetNumber == petInfo->PetNumber)
        return false;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(petInfo->CreatedBySpellId, owner->GetMap()->GetDifficultyID());

    bool isTemporarySummon = spellInfo && spellInfo->GetDuration() > 0;
    if (current && isTemporarySummon)
        return false;

    if (petInfo->Type == HUNTER_PET)
    {
        CreatureTemplate const* creatureInfo = sObjectMgr->GetCreatureTemplate(petInfo->CreatureId);
        if (!creatureInfo)
            return false;

        CreatureDifficulty const* creatureDifficulty = creatureInfo->GetDifficulty(DIFFICULTY_NONE);
        if (!creatureDifficulty || !creatureInfo->IsTameable(owner->CanTameExoticPets(), creatureDifficulty))
            return false;
    }

    if (current && owner->IsPetNeedBeTemporaryUnsummoned())
    {
        owner->SetTemporaryUnsummonedPetNumber(petInfo->PetNumber);
        return false;
    }

    owner->SetTemporaryUnsummonedPetNumber(0);

    Map* map = owner->GetMap();
    ObjectGuid::LowType guid = map->GenerateLowGuid<HighGuid::Pet>();

    if (!Create(guid, map, petInfo->CreatureId, petInfo->PetNumber))
        return false;

    PhasingHandler::InheritPhaseShift(this, owner);

    setPetType(petInfo->Type);
    SetFaction(owner->GetFaction());
    SetCreatedBySpell(petInfo->CreatedBySpellId);

    if (IsCritter())
    {
        float px, py, pz;
        owner->GetClosePoint(px, py, pz, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
        Relocate(px, py, pz, owner->GetOrientation());

        if (!IsPositionValid())
        {
            TC_LOG_ERROR("entities.pet", "Pet{} not loaded. Suggested coordinates isn't valid (X: {} Y: {})",
                GetGUID().ToString(), GetPositionX(), GetPositionY());
            return false;
        }

        map->AddToMap(ToCreature());
        return true;
    }

    m_charmInfo->SetPetNumber(petInfo->PetNumber, IsPermanentPetFor(owner));

    SetDisplayId(petInfo->DisplayId, true);
    uint8 petlevel = petInfo->Level;
    ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
    ReplaceAllNpcFlags2(UNIT_NPC_FLAG_2_NONE);
    SetName(petInfo->Name);

    switch (getPetType())
    {
        case SUMMON_PET:
            petlevel = owner->GetLevel();
            ReplaceAllUnitFlags(UNIT_FLAG_PLAYER_CONTROLLED); // this enables popup window (pet dismiss, cancel)
            break;
        case HUNTER_PET:
            SetClass(CLASS_WARRIOR);
            SetGender(GENDER_NONE);
            SetSheath(SHEATH_STATE_MELEE);
            ReplaceAllPetFlags(petInfo->WasRenamed ? UNIT_PET_FLAG_CAN_BE_ABANDONED : (UNIT_PET_FLAG_CAN_BE_RENAMED | UNIT_PET_FLAG_CAN_BE_ABANDONED));
            ReplaceAllUnitFlags(UNIT_FLAG_PLAYER_CONTROLLED); // this enables popup window (pet abandon, cancel)
            break;
        default:
            if (!IsPetGhoul())
                TC_LOG_ERROR("entities.pet", "Pet have incorrect type ({}) for pet loading.", getPetType());
            break;
    }

    SetPetNameTimestamp(uint32(GameTime::GetGameTime()));
    SetCreatorGUID(owner->GetGUID());

    InitStatsForLevel(petlevel);
    SetPetExperience(petInfo->Experience);
    if (HasLoyalty())
        InitLoyalty(petInfo->LoyaltyLevel, petInfo->LoyaltyPoints);

    SynchronizeLevelWithOwner();

    // Set pet's position after setting level, its size depends on it
    float px, py, pz;
    owner->GetClosePoint(px, py, pz, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
    Relocate(px, py, pz, owner->GetOrientation());
    if (!IsPositionValid())
    {
        TC_LOG_ERROR("entities.pet", "Pet {} not loaded. Suggested coordinates isn't valid (X: {} Y: {})",
            GetGUID().ToString(), GetPositionX(), GetPositionY());
        return false;
    }

    SetReactState(petInfo->ReactState);
    SetCanModifyStats(true);

    uint32 savedhealth = petInfo->Health;
    uint32 savedmana = petInfo->Mana;

    // Classic 1.60: hunter pets have no mana; their curmana column keeps the happiness (pets saved before: content).
    // A dead pet gets it too: loaded without it (its corpse had gone, a relog, a mount or a teleport), Revive Pet brought
    // it back at 0 happiness, it lost loyalty every tick and a new pet ran away for good soon after (player report, 5 Nov).
    if (HasHappiness())
    {
        SetMaxPower(POWER_HAPPINESS, HAPPINESS_MAX);
        SetPower(POWER_HAPPINESS, savedmana ? std::min<int32>(savedmana, HAPPINESS_MAX) : HAPPINESS_MAX / 2);
    }

    if (!savedhealth && getPetType() == HUNTER_PET)
        setDeathState(JUST_DIED);

    // Current health and mana are deliberately NOT restored here: SetHealth/SetPower clamp to their
    // maxima, and the maxima only reach their final owner-scaled values through the auras applied
    // while dressing in the load callback. Restoring here clamped both to the unscaled base maxima
    // and silently discarded the rest — the pet entered the world looking injured, then visibly
    // regenerated the difference on every login or teleport. Restoration happens at the end of
    // the load callback instead (all (?) summon pets come with full health when called, but not
    // when they are current).

    // set current pet as current
    // 0-4=current
    // PET_SAVE_NOT_IN_SLOT(-1) = not stable slot (summoning))
    if (slot == PET_SAVE_NOT_IN_SLOT)
    {
        uint32 petInfoNumber = petInfo->PetNumber;
        if (petStable->CurrentPetIndex)
            owner->RemovePet(nullptr, PET_SAVE_NOT_IN_SLOT);

        auto unslottedPetItr = std::find_if(petStable->UnslottedPets.begin(), petStable->UnslottedPets.end(), [&](PetStable::PetInfo const& unslottedPet)
        {
            return unslottedPet.PetNumber == petInfoNumber;
        });
        ASSERT(!petStable->CurrentPetIndex);
        ASSERT(unslottedPetItr != petStable->UnslottedPets.end());

        petStable->SetCurrentUnslottedPetIndex(std::distance(petStable->UnslottedPets.begin(), unslottedPetItr));
    }
    else if (PET_SAVE_FIRST_ACTIVE_SLOT <= slot && slot <= PET_SAVE_LAST_ACTIVE_SLOT)
    {
        auto activePetItr = std::find_if(petStable->ActivePets.begin(), petStable->ActivePets.end(), [&](Optional<PetStable::PetInfo> const& pet)
        {
            return pet && pet->PetNumber == petInfo->PetNumber;
        });
        ASSERT(activePetItr != petStable->ActivePets.end());

        uint32 newPetIndex = std::distance(petStable->ActivePets.begin(), activePetItr);

        // Cancel the previous load while its stable identity still matches the old pet.
        if (petStable->CurrentPetIndex && !owner->GetPetGUID().IsEmpty())
            owner->RemovePet(nullptr, PET_SAVE_NOT_IN_SLOT);

        petStable->SetCurrentActivePetIndex(newPetIndex);
    }

    owner->SetMinion(this, true);

    if (!isTemporarySummon)
        m_charmInfo->LoadPetActionBar(petInfo->ActionBar);

    // The pet is deliberately NOT added to the world here. It enters the world only at the end of the
    // async load below, once auras, spells and passives are all applied: a pet the players can see is
    // always fully dressed, and a load cancelled in flight leaves nothing but a never-visible object
    // for the callback to dispose of.

    //set last used pet number (for use in BG's)
    if (owner->GetTypeId() == TYPEID_PLAYER && isControlled() && !isTemporarySummoned() && (getPetType() == SUMMON_PET || getPetType() == HUNTER_PET))
        owner->ToPlayer()->SetLastPetNumber(petInfo->PetNumber);

    owner->GetSession()->AddQueryHolderCallback(CharacterDatabase.DelayQueryHolder(std::make_shared<PetLoadQueryHolder>(ownerid, petInfo->PetNumber)))
        .AfterComplete([this, owner, session = owner->GetSession(), map, isTemporarySummon, current, savedhealth, savedmana, lastSaveTime = petInfo->LastSaveTime, specializationId = petInfo->SpecializationId, petNumber = petInfo->PetNumber](SQLQueryHolderBase const& holder)
    {
        // The pet is not in the world yet; this pending load owns the object until it is either completed
        // (AddToMap below) or disposed of here. Cancellation or invalidation therefore can never strand a
        // visible half-loaded pet — there is only ever a never-visible object to delete.
        // owner->GetPet() is NOT a usable validity check here: a not-in-world pet is not resolvable
        // through the owner's object lookup (and it is empty while the owner is out of the world anyway).
        bool ownerValid = session->GetPlayer() == owner;
        // A newer load supersedes this one: SetMinion runs synchronously when a load starts, while this
        // callback always runs after the db reply, so by then the guid already points at the newer pet.
        // A superseded load must never enter the world — the owner can only ever have one visible pet,
        // and a second one strands the first as an unlinked zombie that trips the Pet::Update assertion
        // (live server crash, 26 Nov — bot hunter chain-teleports overlapping two resummon loads).
        bool superseded = ownerValid && owner->GetPetGUID() != GetGUID();
        if (!ownerValid || m_removed || owner->GetMap() != map || superseded)
        {
            if (ownerValid)
            {
                char const* reason = superseded ? "superseded by a newer load" : m_removed ? "removed mid-load" : "owner changed map";
                TC_LOG_DEBUG("entities.pet", "Pet load cancelled ({}): pet number {} owner {}", reason, petNumber, owner->GetName());
            }
            else
                TC_LOG_DEBUG("entities.pet", "Pet load cancelled: owner session changed, pet number {} — object disposed", petNumber);

            // The owner's pet guid was assigned synchronously when the load began, before the pet
            // entered the world. Release it so the parked-pet retry can resummon — a dangling guid
            // would block ResummonPetTemporaryUnSummonedIfAny until relog or manual summon. This is
            // RemovePet already detached a cancelled load. Only its callback may delete it.
            if (ownerValid && !m_removed)
                owner->SetMinion(this, false);

            delete this;
            return;
        }

        uint32 timediff = uint32(GameTime::GetGameTime() - lastSaveTime);
        _LoadAuras(holder.GetPreparedResult(PetLoadQueryHolder::AURAS), holder.GetPreparedResult(PetLoadQueryHolder::AURA_EFFECTS), timediff);

        // load action bar, if data broken will fill later by default spells.
        if (!isTemporarySummon)
        {
            _LoadSpells(holder.GetPreparedResult(PetLoadQueryHolder::SPELLS));
            GetSpellHistory()->LoadFromDB<Pet>(holder.GetPreparedResult(PetLoadQueryHolder::COOLDOWNS), holder.GetPreparedResult(PetLoadQueryHolder::CHARGES));
            LearnPetPassives();
            InitLevelupSpellsForLevel();
            // Classic 1.60: a beast tamed before it kept its wild abilities has none (auto attack only); give them now
            if (getPetType() == HUNTER_PET && !KnowsActiveSpell())
                LearnTameSpells();
            if (GetMap()->IsBattleArena())
                RemoveArenaAuras();

            CastPetAuras(current);
        }

        // forever-petscaling diagnostics: the dressing above is the sole source of the scaling auras
        // (they are passive and never round-trip through the database), so verify them right after applying.
        if (!isTemporarySummon && sWorld->getBoolConfig(CONFIG_CLASSIC_PET_GEAR_SCALING))
        {
            uint32 expectedScalingSpell = 0;
            if (getPetType() == HUNTER_PET)
                expectedScalingSpell = SPELL_FOREVER_HUNTER_PET_SCALING;
            else if (getPetType() == SUMMON_PET && owner->GetClass() == CLASS_WARLOCK)
                expectedScalingSpell = SPELL_FOREVER_WARLOCK_PET_SCALING;

            if (expectedScalingSpell && !HasAura(expectedScalingSpell))
            {
                TC_LOG_ERROR("entities.pet", "pet_scaling: pet {} dressed but scaling aura {} missing (number {} entry {} type {})",
                    GetGUID().ToString(), expectedScalingSpell, petNumber, GetEntry(), uint32(getPetType()));
            }
        }

        // Current health and mana are restored only now that dressing is complete: SetHealth/SetPower
        // clamp to their maxima, which have reached their final owner-scaled values through the auras
        // applied above. Restoring earlier (at load start) clamped both to the unscaled base maxima and
        // silently discarded the rest — the pet entered the world looking injured, then visibly
        // regenerated the difference on every login or teleport.
        if (getPetType() == SUMMON_PET && !current)
            SetFullPower(POWER_MANA);
        else if (savedhealth || getPetType() != HUNTER_PET)
        {
            SetHealth(savedhealth);
            if (!HasHappiness())
                SetPower(POWER_MANA, savedmana);
        }

        // Focus is never persisted (the save slots carry health and mana/happiness only), so a
        // focus-using pet would arrive empty and visibly climb on every login or teleport. It is
        // a fast out-of-combat regen resource: the pet arrives combat-ready instead.
        if (GetPowerType() == POWER_FOCUS)
            SetFullPower(POWER_FOCUS);

        // Dressing is complete: only now does the pet enter the world, fully loaded. Players never
        // see a pet without its auras, spells and passives.
        // Classic 1.60: a pet that appears next to its owner on a ship rides the ship, like any summon made there (Map::SummonCreature).
        // Before the map add, so the create packet carries the transport.
        if (TransportBase* transport = owner->GetTransport())
            transport->AddPassenger(this, transport->GetPositionOffsetTo(GetPosition()));

        map->AddToMap(ToCreature());

        TC_LOG_DEBUG("entities.pet", "New Pet has {}", GetGUID().ToString());

        uint16 specId = specializationId;
        if (ChrSpecializationEntry const* petSpec = sChrSpecializationStore.LookupEntry(specId))
            specId = sDB2Manager.GetChrSpecializationByIndex(owner->HasAuraType(SPELL_AURA_OVERRIDE_PET_SPECS) ? PET_SPEC_OVERRIDE_CLASS_INDEX : 0, petSpec->OrderIndex)->ID;

        SetSpecialization(specId);

        // The SetSpecialization function will run these functions if the pet's spec is not 0
        if (!GetSpecialization())
        {
            CleanupActionBar();                                     // remove unknown spells from action bar after load

            owner->PetSpellInitialize();
        }

        SetGroupUpdateFlag(GROUP_UPDATE_PET_FULL);

        TC_LOG_INFO("entities.pet", "Pet loaded for {}: number {} entry {} type {} level {} display {} scale {} spells {} specialization {}", owner->GetName(),
            GetCharmInfo() ? GetCharmInfo()->GetPetNumber() : 0, GetEntry(), uint32(getPetType()), uint32(GetLevel()), GetDisplayId(), GetObjectScale(),
            m_spells.size(), GetSpecialization());

        if (getPetType() == HUNTER_PET)
        {
            if (PreparedQueryResult result = holder.GetPreparedResult(PetLoadQueryHolder::DECLINED_NAMES))
            {
                m_declinedname = std::make_unique<DeclinedName>();
                Field* fields = result->Fetch();
                for (uint8 i = 0; i < MAX_DECLINED_NAME_CASES; ++i)
                    m_declinedname->name[i] = fields[i].GetString();
            }
        }

        if (owner->IsMounted())
            owner->DisablePetControlsOnMount(REACT_PASSIVE, COMMAND_FOLLOW);

        // must be after SetMinion (owner guid check)
        LoadTemplateImmunities(0);
        m_loading = false;

        // Revive Pet was cast while this dead pet was still loading (see Spell::EffectResurrectPet)
        if (m_pendingRevivePct >= 0)
        {
            int32 healthPct = m_pendingRevivePct;
            m_pendingRevivePct = -1;
            if (!IsAlive())
                ReviveFromSpell(owner, healthPct, false);
        }
    });

    return true;
}

void Pet::ReviveFromSpell(Player* owner, int32 healthPct, bool reposition)
{
    // If player did have a pet before reviving, teleport it
    if (reposition)
    {
        // Reposition the pet's corpse before reviving so as not to grab aggro
        // We can use a different, more accurate version of GetClosePoint() since we have a pet
        float x, y, z; // Will be used later to reposition the pet if we have one
        owner->GetClosePoint(x, y, z, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
        NearTeleportTo(x, y, z, owner->GetOrientation());
        Relocate(x, y, z, owner->GetOrientation()); // This is needed so SaveStayPosition() will get the proper coords.
    }

    ReplaceAllDynamicFlags(UNIT_DYNFLAG_NONE);
    RemoveUnitFlag(UNIT_FLAG_SKINNABLE);
    setDeathState(ALIVE);
    ClearUnitState(UNIT_STATE_ALL_ERASABLE);
    SetHealth(CountPctFromMaxHealth(healthPct));

    // Reset things for when the AI to takes over
    if (CharmInfo* ci = GetCharmInfo())
    {
        // In case the pet was at stay, we don't want it running back
        ci->SaveStayPosition();
        ci->SetIsAtStay(ci->HasStayCommand());

        ci->SetIsFollowing(false);
        ci->SetIsCommandAttack(false);
        ci->SetIsCommandFollow(false);
        ci->SetIsReturning(false);
    }

    SavePetToDB(PET_SAVE_AS_CURRENT);
}

void Pet::SavePetToDB(PetSaveMode mode)
{
    if (!GetEntry())
        return;

    // A mid-load save would capture the not-yet-dressed pet: its auras, spells and passives are only
    // applied once the async load completes, and they never round-trip through the database. The rows
    // already in the database are by definition the newest complete state, so saving now can only lose
    // data. Abandons still proceed: deleting is independent of the pet's loaded state.
    if (m_loading && mode != PET_SAVE_AS_DELETED)
        return;

    // save only fully controlled creature
    if (!isControlled())
        return;

    // not save not player pets
    if (!GetOwnerGUID().IsPlayer())
        return;

    Player* owner = GetOwner();

    // not save pet as current if another pet temporary unsummoned
    if (mode == PET_SAVE_AS_CURRENT && owner->GetTemporaryUnsummonedPetNumber() &&
        owner->GetTemporaryUnsummonedPetNumber() != m_charmInfo->GetPetNumber())
    {
        // pet will lost anyway at restore temporary unsummoned
        if (getPetType() == HUNTER_PET)
            return;

        // for warlock case
        mode = PET_SAVE_NOT_IN_SLOT;
    }

    uint32 curhealth = GetHealth();
    uint32 curmana = GetPower(HasHappiness() ? POWER_HAPPINESS : POWER_MANA);    // Classic 1.60: hunter pets save happiness

    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    // save auras before possibly removing them
    _SaveAuras(trans);

    // A warlock demon (any summoned pet) is the current pet through an unslotted index, never an active slot. Saved as the
    // current pet it stays out with its owner, like a hunter pet in its active slot, so it keeps its auras. Every save of
    // the warlock (autosave, level up, a GM command) took all of them off: Soul Link 25228 went with them, so the link broke
    // while the demon was still out (player report), and the demon lost its passives until it was summoned again. A pet put
    // away still loses them when it leaves the map.
    bool const staysOutAsCurrent = mode == PET_SAVE_AS_CURRENT && owner->GetPetStable()->GetCurrentUnslottedPetIndex();

    if (mode == PET_SAVE_AS_CURRENT)
        if (Optional<uint32> activeSlot = owner->GetPetStable()->GetCurrentActivePetIndex())
            mode = PetSaveMode(*activeSlot);

    // stable and not in slot saves
    if (!staysOutAsCurrent && (mode < PET_SAVE_FIRST_ACTIVE_SLOT || mode >= PET_SAVE_LAST_ACTIVE_SLOT))
        RemoveAllAuras();

    _SaveSpells(trans);
    GetSpellHistory()->SaveToDB<Pet>(trans);
    CharacterDatabase.CommitTransaction(trans);

    // current/stable/not_in_slot
    if (mode != PET_SAVE_AS_DELETED)
    {
        // Only the stable's current pet is written back: the stable entry filled below belongs to it. A pet that is not it (a
        // stray or still-loading pet reached from another path) is logged and left unsaved instead of failing an assertion
        // that stopped the whole worldserver.
        PetStable::PetInfo const* stableCurrentPet = owner->GetPetStable()->GetCurrentPet();
        if (!stableCurrentPet || stableCurrentPet->PetNumber != m_charmInfo->GetPetNumber())
        {
            TC_LOG_ERROR("entities.pet", "Pet::SavePetToDB: pet number {} (entry {}) of {} is not the stable's current pet ({}), not saved",
                m_charmInfo->GetPetNumber(), GetEntry(), owner->GetName(), stableCurrentPet ? int64(stableCurrentPet->PetNumber) : int64(-1));
            return;
        }

        ObjectGuid::LowType ownerLowGUID = GetOwnerGUID().GetCounter();
        trans = CharacterDatabase.BeginTransaction();
        // remove current data

        CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_BY_ID);
        stmt->setUInt32(0, m_charmInfo->GetPetNumber());
        trans->Append(stmt);

        // save pet
        std::string actionBar = GenerateActionBarData();

        FillPetInfo(owner->GetPetStable()->GetCurrentPet(), owner->GetTemporaryPetReactState());

        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET);
        stmt->setUInt32(0, m_charmInfo->GetPetNumber());
        stmt->setUInt32(1, GetEntry());
        stmt->setUInt64(2, ownerLowGUID);
        stmt->setUInt32(3, GetNativeDisplayId());
        stmt->setUInt8(4, GetLevel());
        stmt->setUInt32(5, m_unitData->PetExperience);
        stmt->setUInt8(6, owner->GetTemporaryPetReactState().value_or(GetReactState()));
        stmt->setInt16(7, owner->GetPetStable()->GetCurrentActivePetIndex().value_or(PET_SAVE_NOT_IN_SLOT));
        stmt->setString(8, m_name);
        stmt->setUInt8(9, HasPetFlag(UNIT_PET_FLAG_CAN_BE_RENAMED) ? 0 : 1);
        stmt->setUInt32(10, curhealth);
        stmt->setUInt32(11, curmana);
        stmt->setString(12, actionBar);
        stmt->setUInt32(13, GameTime::GetGameTime());
        stmt->setUInt32(14, m_unitData->CreatedBySpell);
        stmt->setUInt8(15, getPetType());
        stmt->setUInt16(16, GetSpecialization());
        trans->Append(stmt);

        // Classic 1.60: hunter pet loyalty (sql/custom/characters 2026_10_12_20)
        if (HasLoyalty())
            trans->PAppend("REPLACE INTO character_pet_loyalty (id, loyalty, loyalty_points) VALUES ({}, {}, {})",
                m_charmInfo->GetPetNumber(), uint32(m_loyaltyLevel), m_loyaltyPoints);

        CharacterDatabase.CommitTransaction(trans);
    }
    // delete
    else
    {
        RemoveAllAuras();
        DeleteFromDB(m_charmInfo->GetPetNumber());
    }
}

void Pet::FillPetInfo(PetStable::PetInfo* petInfo, Optional<ReactStates> forcedReactState /*= {}*/) const
{
    petInfo->PetNumber = m_charmInfo->GetPetNumber();
    petInfo->CreatureId = GetEntry();
    petInfo->DisplayId = GetNativeDisplayId();
    petInfo->Level = GetLevel();
    petInfo->Experience = m_unitData->PetExperience;
    petInfo->ReactState = forcedReactState.value_or(GetReactState());
    petInfo->Name = GetName();
    petInfo->WasRenamed = !HasPetFlag(UNIT_PET_FLAG_CAN_BE_RENAMED);
    petInfo->Health = GetHealth();
    petInfo->Mana = GetPower(HasHappiness() ? POWER_HAPPINESS : POWER_MANA);
    petInfo->ActionBar = GenerateActionBarData();
    petInfo->LastSaveTime = GameTime::GetGameTime();
    petInfo->CreatedBySpellId = m_unitData->CreatedBySpell;
    petInfo->Type = getPetType();
    petInfo->SpecializationId = GetSpecialization();
    petInfo->LoyaltyLevel = m_loyaltyLevel;
    petInfo->LoyaltyPoints = m_loyaltyPoints;
}

void Pet::DeleteFromDB(uint32 petNumber)
{
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();

    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_BY_ID);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_PET_DECLINEDNAME);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURA_EFFECTS);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURAS);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELLS);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_COOLDOWNS);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_CHARGES);
    stmt->setUInt32(0, petNumber);
    trans->Append(stmt);

    trans->PAppend("DELETE FROM character_pet_loyalty WHERE id = {}", petNumber);   // Classic 1.60 hunter pet loyalty

    CharacterDatabase.CommitTransaction(trans);
}

void Pet::setDeathState(DeathState s)                       // overwrite virtual Creature::setDeathState and Unit::setDeathState
{
    Creature::setDeathState(s);
    if (getDeathState() == CORPSE)
    {
        if (getPetType() == HUNTER_PET)
        {
            // pet corpse non lootable and non skinnable
            ReplaceAllDynamicFlags(UNIT_DYNFLAG_NONE);
            RemoveUnitFlag(UNIT_FLAG_SKINNABLE);

            //SetFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_STUNNED);
        }

        // Classic 1.60: a pet that dies outside PvP loses one whole happiness level
        // (VMaNGOS Pet::SetDeathState). Battlegrounds and arenas are exempt, and because loyalty only
        // reacts to the happiness *level* on its 12 s tick, an exempt death costs no loyalty either.
        // `IsInWorld()` keeps the penalty off the load path: LoadFromDB revives a pet that was saved
        // dead by going through JUST_DIED -> CORPSE, which is not a death that just happened.
        if (HasHappiness() && IsHappinessOn() && IsInWorld() && !GetMap()->IsBattlegroundOrArena())
            ModifyPower(POWER_HAPPINESS, -HAPPINESS_MAX / 3);
    }
    else if (getDeathState() == ALIVE)
    {
        //RemoveFlag(UNIT_FIELD_FLAGS, UNIT_FLAG_STUNNED);
        CastPetAuras(true);
    }
}

void Pet::Update(uint32 diff)
{
    if (m_removed)                                           // pet already removed, just wait in remove queue, no updates
        return;

    if (m_loading)
        return;

    switch (m_deathState)
    {
        case CORPSE:
        {
            if (getPetType() != HUNTER_PET || m_corpseRemoveTime <= GameTime::GetGameTime())
            {
                Remove(PET_SAVE_NOT_IN_SLOT);               //hunters' pets never get removed because of death, NEVER!
                return;
            }
            break;
        }
        case ALIVE:
        {
            // unsummon pet that lost owner
            Player* owner = GetOwner();
            bool const outOfSight = !IsWithinDistInMap(owner, GetMap()->GetVisibilityRange()) && !isPossessed();
            if (outOfSight && isControlled() && owner->GetPetGUID() == GetGUID() && CatchUpWithOwner())
                break;
            // The owner went where the pet could not follow (a boat or zeppelin, a taxi, a teleport): the pet was dismissed for good and
            // a warlock found the Imp gone after the trip (player report, 3 Nov). Put it away like a mount-up does; it comes back once the
            // owner stands on the ground again.
            if (outOfSight && isControlled() && owner->GetPetGUID() == GetGUID() && ParkForOwnerTravel())
                return;
            if (outOfSight || (isControlled() && !owner->GetPetGUID()))
            //if (!owner || (!IsWithinDistInMap(owner, GetMap()->GetVisibilityDistance()) && (owner->GetCharmGUID() && (owner->GetCharmGUID() != GetGUID()))) || (isControlled() && !owner->GetPetGUID()))
            {
                TC_LOG_INFO("entities.pet", "Pet {} ({}) of {} dismissed: {}", GetName(), GetEntry(), owner->GetName(),
                    outOfSight ? "out of its owner's sight" : "owner has no pet");
                Remove(PET_SAVE_NOT_IN_SLOT, true);
                return;
            }

            if (isControlled())
            {
                if (owner->GetPetGUID() != GetGUID())
                {
                    // An owner points at one pet at a time; this one is not it. Remove() below puts it away cleanly, so log it rather
                    // than take the whole server down for a hunter pet (Karrz1/ForeverCore crashed here on 26 Nov after a change to
                    // how pets load; our load path does not do that, but any other way to strand a pet should not crash either).
                    TC_LOG_ERROR("entities.pet", "Pet {} ({}) of {} is not its owner's pet ({}), removed; {}", GetEntry(),
                        getPetType() == HUNTER_PET ? "hunter pet" : "summon", GetOwner()->GetName(), owner->GetPetGUID().ToString(),
                        owner->GetSession()->GetPlayerInfo());
                    Remove(PET_SAVE_NOT_IN_SLOT);
                    return;
                }
            }

            if (m_duration > 0)
            {
                if (uint32(m_duration) > diff)
                    m_duration -= diff;
                else
                {
                    Remove(getPetType() != SUMMON_PET ? PET_SAVE_AS_DELETED : PET_SAVE_NOT_IN_SLOT);
                    return;
                }
            }

            // Classic 1.60: hunter pets slowly lose happiness, 1.5 times as fast in combat (VMaNGOS Pet::LooseHappiness)
            // Rate.PetHappiness.Decay = 0 turns happiness off (the client is told PetHappinessEnabled = false and cannot
            // show it): the pet is held at full, like a bot's pet, so a pet saved or tamed unhappy cannot lose loyalty.
            // Held pets are topped up only when below full: SetPower sends a power update to everyone in sight on every call, and
            // this runs every pet update - ~30 packets a second per hunter pet for nothing (Arthritic Gamer, frame drops with a
            // bot party: one bot hunter's pet sent 16k of them in 10 minutes).
            if (HasHappiness())
            {
                if (!IsHappinessOn())
                {
                    if (GetPower(POWER_HAPPINESS) < HAPPINESS_MAX)
                        SetPower(POWER_HAPPINESS, HAPPINESS_MAX);
                }
                else if (Player const* owner = GetOwner(); owner && owner->GetSession() && owner->GetSession()->IsBot())
                {
                    if (GetPower(POWER_HAPPINESS) < HAPPINESS_MAX)
                        SetPower(POWER_HAPPINESS, HAPPINESS_MAX);
                }
                else if (m_happinessTimer > diff)
                    m_happinessTimer -= diff;
                else
                {
                    m_happinessTimer = HAPPINESS_LOSS_INTERVAL;
                    int32 loss = int32(HAPPINESS_LOSS * (IsInCombat() ? 1.5f : 1.0f) * sWorld->getRate(RATE_PET_HAPPINESS_DECAY));
                    ModifyPower(POWER_HAPPINESS, -loss);
                }
            }

            // Classic 1.60: loyalty every 12 s by happiness: happy +20, content +10, unhappy -20 (VMaNGOS Pet::TickLoyaltyChange)
            if (HasLoyalty())
            {
                if (m_loyaltyTimer > diff)
                    m_loyaltyTimer -= diff;
                else
                {
                    m_loyaltyTimer = LOYALTY_TICK_INTERVAL;
                    int32 change = 0;
                    switch (GetHappinessState())
                    {
                        case HAPPY:   change = 20; break;
                        case CONTENT: change = 10; break;
                        case UNHAPPY: change = -20; break;
                    }
                    if (!ModifyLoyalty(change))
                        return;                             // ran away, removed
                }
            }

            //regenerate focus for hunter pets or energy for deathknight's ghoul
            if (m_focusRegenTimer)
            {
                if (m_focusRegenTimer > diff)
                    m_focusRegenTimer -= diff;
                else
                {
                    switch (GetPowerType())
                    {
                        case POWER_FOCUS:
                            RegenerateFocus();
                            m_focusRegenTimer += PET_FOCUS_REGEN_INTERVAL - diff;
                            if (!m_focusRegenTimer) ++m_focusRegenTimer;

                            // Reset if large diff (lag) causes focus to get 'stuck'
                            if (m_focusRegenTimer > PET_FOCUS_REGEN_INTERVAL)
                                m_focusRegenTimer = PET_FOCUS_REGEN_INTERVAL;

                            break;

                        // in creature::update
                        //case POWER_ENERGY:
                        //    Regenerate(POWER_ENERGY);
                        //    m_regenTimer += CREATURE_REGEN_INTERVAL - diff;
                        //    if (!m_regenTimer) ++m_regenTimer;
                        //    break;
                        default:
                            m_focusRegenTimer = 0;
                            break;
                    }
                }
            }
            break;
        }
        default:
            break;
    }
    Creature::Update(diff);
}

bool Pet::CatchUpWithOwner()
{
    Player* owner = GetOwner();
    if (!owner || !owner->IsInWorld() || !owner->IsAlive() || !IsInWorld() || !IsAlive() || m_removed || isPossessed())
        return false;
    if (owner->GetMap() != GetMap() || !InSamePhase(owner) || owner->GetTransport() != GetTransport())
        return false;
    if (owner->IsInFlight() || owner->IsBeingTeleported() || owner->IsPetNeedBeTemporaryUnsummoned())
        return false;
    if (GetCharmInfo() && GetCharmInfo()->HasStayCommand())
        return false;                                       // told to stay there: dismissed as before

    // A fight it was left at stays behind, or the pet would run straight back to it and drop out of sight again.
    CombatStop(true);
    StopMoving();
    float x, y, z;
    owner->GetClosePoint(x, y, z, GetCombatReach(), PET_FOLLOW_DIST, GetFollowAngle());
    NearTeleportTo(x, y, z, owner->GetOrientation());
    TC_LOG_INFO("entities.pet", "Pet {} ({}) of {} fell out of sight, set down next to its owner at ({:.0f},{:.0f},{:.0f})",
        GetName(), GetEntry(), owner->GetName(), x, y, z);
    return true;
}

bool Pet::ParkForOwnerTravel()
{
    Player* owner = GetOwner();
    if (!owner || !owner->IsInWorld() || !owner->IsAlive() || !IsInWorld() || !IsAlive() || m_removed || isPossessed() || isTemporarySummoned())
        return false;
    if (GetCharmInfo() && GetCharmInfo()->HasStayCommand())
        return false;                                       // told to stay there: dismissed as before
    if (owner->GetMap() != GetMap())
        return false;

    TC_LOG_INFO("entities.pet", "Pet {} ({}) of {} could not follow its owner (transport, flight or teleport), put away until the owner is back on the ground",
        GetName(), GetEntry(), owner->GetName());
    owner->ParkPetForTravel();
    return true;
}

void Pet::Remove(PetSaveMode mode, bool returnreagent)
{
    GetOwner()->RemovePet(this, mode, returnreagent);
}

void Pet::GivePetXP(uint32 xp)
{
    if (getPetType() != HUNTER_PET)
        return;

    if (xp < 1)
        return;

    if (!IsAlive())
        return;

    uint8 maxlevel = std::min((uint8)sWorld->getIntConfig(CONFIG_MAX_PLAYER_LEVEL), GetOwner()->GetLevel());
    uint8 petlevel = GetLevel();

    // If pet is detected to be at, or above(?) the players level, don't hand out XP
    if (petlevel >= maxlevel)
       return;

    uint32 nextLvlXP = m_unitData->PetNextLevelExperience;
    uint32 curXP = m_unitData->PetExperience;
    uint32 newXP = curXP + xp;

    // Check how much XP the pet should receive, and hand off have any left from previous levelups
    while (newXP >= nextLvlXP && petlevel < maxlevel)
    {
        // Subtract newXP from amount needed for nextlevel, and give pet the level
        newXP -= nextLvlXP;
        ++petlevel;

        GivePetLevel(petlevel);

        nextLvlXP = m_unitData->PetNextLevelExperience;
    }
    // What is left over stays, also when the pet has just caught up with its hunter (live: pets of their hunter's level stand still at the few
    // points left from that level up)
    SetPetExperience(newXP);
    GetOwner()->UpdateStablePetExperience(m_charmInfo->GetPetNumber(), petlevel, newXP);

    // Classic 1.60: kills that give experience also give loyalty (VMaNGOS Pet::KillLoyaltyBonus)
    if (HasLoyalty())
        KillLoyaltyBonus(petlevel);
}

uint32 Pet::GetHunterPetNextLevelExperience(uint8 level)
{
    return uint32(sObjectMgr->GetXPForLevel(level) * PET_XP_FACTOR);
}

void Pet::GivePetLevel(uint8 level)
{
    if (!level || level == GetLevel())
        return;

    if (getPetType() == HUNTER_PET)
    {
        SetPetExperience(0);
        SetPetNextLevelExperience(GetHunterPetNextLevelExperience(level));
    }

    InitStatsForLevel(level);
    InitLevelupSpellsForLevel();
}

bool Pet::CreateBaseAtCreature(Creature* creature)
{
    ASSERT(creature);

    if (!CreateBaseAtTamed(creature->GetCreatureTemplate(), creature->GetMap()))
        return false;

    Relocate(creature->GetPositionX(), creature->GetPositionY(), creature->GetPositionZ(), creature->GetOrientation());

    if (!IsPositionValid())
    {
        TC_LOG_ERROR("entities.pet", "Pet {} not created base at creature. Suggested coordinates isn't valid (X: {} Y: {})",
            GetGUID().ToString(), GetPositionX(), GetPositionY());
        return false;
    }

    CreatureTemplate const* cinfo = GetCreatureTemplate();
    if (!cinfo)
    {
        TC_LOG_ERROR("entities.pet", "CreateBaseAtCreature() failed, creatureInfo is missing!");
        return false;
    }

    SetDisplayId(creature->GetDisplayId());

    WorldSession const* osess = GetOwner() ? GetOwner()->GetSession() : nullptr;

    // A tamed rare beast (Broken Tooth, Lupos, ...) keeps its own name, every other beast takes its family's name; the hunter may
    // rename either (live since 8.1.5, and so in WoW Forever)
    bool const keepsOwnName = cinfo->Classification == CreatureClassifications::Rare || cinfo->Classification == CreatureClassifications::RareElite;
    CreatureFamilyEntry const* cFamily = keepsOwnName ? nullptr : sCreatureFamilyStore.LookupEntry(cinfo->family);
    if (cFamily)
    {
        LocaleConstant loc = osess ? osess->GetSessionDbcLocale() : DEFAULT_LOCALE;
        SetName(cFamily->Name[loc]);
    }
    else
        SetName(creature->GetNameForLocaleIdx(osess ? osess->GetSessionDbLocaleIndex() : sObjectMgr->GetDBCLocaleIndex()));

    return true;
}

bool Pet::CreateBaseAtCreatureInfo(CreatureTemplate const* cinfo, Unit* owner)
{
    if (!CreateBaseAtTamed(cinfo, owner->GetMap()))
        return false;

    if (CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cinfo->family))
        SetName(cFamily->Name[GetOwner()->GetSession()->GetSessionDbcLocale()]);

    Relocate(owner->GetPositionX(), owner->GetPositionY(), owner->GetPositionZ(), owner->GetOrientation());

    return true;
}

Pet::HappinessState Pet::GetHappinessState() const
{
    int32 happiness = GetPower(POWER_HAPPINESS);
    if (happiness < HAPPINESS_MAX / 3)
        return UNHAPPY;
    if (happiness >= 2 * HAPPINESS_MAX / 3)
        return HAPPY;
    return CONTENT;
}

bool Pet::IsHappinessOn()
{
    return sWorld->getRate(RATE_PET_HAPPINESS_DECAY) > 0.0f;
}

float Pet::GetHappinessDamageMod() const
{
    // With happiness off the pet is held at full; it gets no happy bonus either
    if (!HasHappiness() || !IsHappinessOn())
        return 1.0f;

    switch (GetHappinessState())
    {
        case UNHAPPY: return 0.75f;
        case HAPPY:   return 1.25f;
        default:      return 1.0f;
    }
}

int32 Pet::GetFoodBenefit(uint8 petLevel, uint32 foodLevel)
{
    if (petLevel <= foodLevel + 5)
        return 35000;
    if (petLevel <= foodLevel + 10)
        return 17000;
    if (petLevel <= foodLevel + 14)
        return 8000;
    return 0;
}

// Classic 1.60 hunter pet loyalty: points needed to reach the next level / points a level starts with (VMaNGOS Pet::LevelUpLoyalty /
// LevelStartLoyalty; 100 points per minute while happy)
int32 Pet::GetLoyaltyLevelUpPoints(uint8 loyaltyLevel)
{
    static constexpr std::array<int32, 6> LevelUp = { 5500, 11500, 17000, 23500, 31000, 39500 };
    return LevelUp[std::clamp<uint8>(loyaltyLevel, REBELLIOUS, BEST_FRIEND) - 1];
}

int32 Pet::GetLoyaltyStartPoints(uint8 loyaltyLevel)
{
    static constexpr std::array<int32, 6> Start = { 2000, 4500, 7000, 10000, 13500, 17500 };
    return Start[std::clamp<uint8>(loyaltyLevel, REBELLIOUS, BEST_FRIEND) - 1];
}

void Pet::InitLoyalty(uint8 loyaltyLevel, int32 loyaltyPoints)
{
    m_loyaltyLevel = std::clamp<uint8>(loyaltyLevel, REBELLIOUS, BEST_FRIEND);
    m_loyaltyPoints = std::clamp<int32>(loyaltyPoints, 0, GetLoyaltyLevelUpPoints(m_loyaltyLevel));
    m_loyaltyTimer = LOYALTY_TICK_INTERVAL;
}

bool Pet::ModifyLoyalty(int32 addvalue)
{
    if (!HasLoyalty() || !addvalue)
        return true;

    uint8 loyaltyLevel = m_loyaltyLevel;
    if (loyaltyLevel >= BEST_FRIEND && addvalue + m_loyaltyPoints > GetLoyaltyLevelUpPoints(loyaltyLevel))
        return true;

    m_loyaltyPoints += addvalue;

    if (m_loyaltyPoints < 0)
    {
        if (loyaltyLevel > REBELLIOUS)
        {
            // level down: the pet loses training points (level * 1)
            --loyaltyLevel;
            m_loyaltyPoints = GetLoyaltyStartPoints(loyaltyLevel);
        }
        else
        {
            // vanilla: a Rebellious pet that keeps losing loyalty runs away for good
            m_loyaltyPoints = 0;
            Player* owner = GetOwner();
            TC_LOG_INFO("entities.pet", "Pet {} ({}) of {} ran away: Rebellious and unhappy (happiness {})", GetName(), GetEntry(),
                owner->GetName(), GetPower(POWER_HAPPINESS));
            ChatHandler(owner->GetSession()).SendSysMessage("Your pet has run away");
            Remove(PET_SAVE_AS_DELETED);
            return false;
        }
    }
    else if (m_loyaltyPoints > GetLoyaltyLevelUpPoints(loyaltyLevel))
    {
        // level up: the pet gains training points (level * 1)
        ++loyaltyLevel;
        m_loyaltyPoints = GetLoyaltyStartPoints(loyaltyLevel);
    }

    if (loyaltyLevel != m_loyaltyLevel)
    {
        m_loyaltyLevel = loyaltyLevel;
        UpdateTrainingPoints();
    }

    // the client reads loyalty only from the stable pet values: sent on level changes alone, the points it shows never moved
    // between loyalty levels ("pets do not gain loyalty experience")
    if (Player* owner = GetOwner())
        owner->UpdateStablePetLoyalty(m_charmInfo->GetPetNumber(), m_loyaltyLevel, m_loyaltyPoints);
    return true;
}

void Pet::KillLoyaltyBonus(uint8 level)
{
    if (level > 100)
        return;

    // at lower levels gain is faster, the lower the loyalty the more is gained
    ModifyLoyalty(int32((100 - level) / 10) + (BEST_FRIEND - m_loyaltyLevel));
}

uint32 Pet::GetSpellTrainingPoints(uint32 spellId)
{
    static std::unordered_map<uint32, uint32> const costs = []
    {
        std::unordered_map<uint32, uint32> result;
        if (QueryResult query = WorldDatabase.Query("SELECT SpellId, Points FROM classic_pet_spell_training_points"))
        {
            do
            {
                Field* fields = query->Fetch();
                result[fields[0].GetUInt32()] = fields[1].GetUInt16();
            } while (query->NextRow());
        }
        TC_LOG_INFO("server.loading", ">> Loaded {} Classic pet spell training point costs", result.size());
        return result;
    }();

    auto itr = costs.find(spellId);
    return itr != costs.end() ? itr->second : 0;
}

uint32 Pet::GetTrainingPointsTotal() const
{
    // vanilla: (loyalty level - 1) per pet level, i.e. every pet level gives loyalty - 1 and every loyalty level gives the pet level
    return GetLevel() * (m_loyaltyLevel - 1);
}

uint32 Pet::GetTrainingPointsUsed() const
{
    // a rank costs its full price minus what the lower rank cost, so a chain costs the price of its highest known rank
    std::unordered_map<uint32, uint32> chainCost;
    for (auto const& [spellId, petSpell] : m_spells)
    {
        if (petSpell.state == PETSPELL_REMOVED)
            continue;

        if (uint32 points = GetSpellTrainingPoints(spellId))
        {
            uint32& cost = chainCost[sSpellMgr->GetFirstSpellInChain(spellId)];
            cost = std::max(cost, points);
        }
    }

    uint32 used = 0;
    for (auto const& [chain, cost] : chainCost)
        used += cost;
    return used;
}

void Pet::UpdateTrainingPoints()
{
    if (!HasLoyalty())
        return;

    auto unitData = m_values.ModifyValue(&Unit::m_unitData);
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicTrainingPointsUsed), uint16(std::min<uint32>(GetTrainingPointsUsed(), 0xFFFF)));
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicTrainingPointsTotal), uint16(std::min<uint32>(GetTrainingPointsTotal(), 0xFFFF)));
}

uint32 Pet::GetTrainerTaughtPetSpell(uint32 trainerSpellId)
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(trainerSpellId, DIFFICULTY_NONE);
    if (!spellInfo)
        return 0;

    for (SpellEffectInfo const& effect : spellInfo->GetEffects())
        if (effect.IsEffect(SPELL_EFFECT_LEARN_SPELL) && effect.TriggerSpell && effect.TargetA.GetTarget() == TARGET_UNIT_PET)
            return effect.TriggerSpell;
    return 0;
}

bool Pet::IsTrainerTaughtPetSpell(uint32 petSpellId)
{
    static std::unordered_set<uint32> const taught = []
    {
        std::unordered_set<uint32> result;
        sSpellMgr->ForEachSpellInfo([&](SpellInfo const* spellInfo)
        {
            if (uint32 petSpell = GetTrainerTaughtPetSpell(spellInfo->Id))
                result.insert(petSpell);
        });
        return result;
    }();
    return taught.contains(petSpellId);
}

// "I wish to untrain my pet." on the pet trainer menus: GossipOptionID 96000000 + MenuID (sql/custom/world 2026_10_28_20)
bool Pet::IsPetUntrainGossipOption(int32 gossipOptionId)
{
    return gossipOptionId >= 96000000 && gossipOptionId < 97000000;
}

bool Pet::KnowsSpellOrHigherRank(uint32 spellId) const
{
    if (HasSpell(spellId))
        return true;

    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo || !spellInfo->IsRanked())
        return false;

    for (auto const& [knownId, petSpell] : m_spells)
    {
        if (petSpell.state == PETSPELL_REMOVED)
            continue;
        if (SpellInfo const* known = sSpellMgr->GetSpellInfo(knownId, DIFFICULTY_NONE))
            if (known->IsDifferentRankOf(spellInfo) && known->IsHighRankOf(spellInfo))
                return true;
    }
    return false;
}

uint32 Pet::UntrainTrainerSpells()
{
    std::vector<uint32> spells;
    for (auto const& [spellId, petSpell] : m_spells)
        if (petSpell.state != PETSPELL_REMOVED && IsTrainerTaughtPetSpell(spellId))
            spells.push_back(spellId);

    if (spells.empty())
        return 0;

    unlearnSpells(spells, false, true);
    InitLevelupSpellsForLevel();                            // gives back the family spells its level grants (Growl) if a trained rank replaced them
    if (Player* owner = GetOwner())
        owner->PetSpellInitialize();
    return uint32(spells.size());
}

std::vector<uint32> const* Pet::GetTameSpells(uint32 creatureEntry)
{
    static std::unordered_map<uint32, std::vector<uint32>> const spells = []
    {
        std::unordered_map<uint32, std::vector<uint32>> result;
        if (QueryResult query = WorldDatabase.Query("SELECT CreatureEntry, SpellId FROM classic_pet_tame_spell ORDER BY CreatureEntry, SpellId"))
        {
            do
            {
                Field* fields = query->Fetch();
                uint32 spellId = fields[1].GetUInt32();
                if (!sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE))
                {
                    TC_LOG_ERROR("sql.sql", "Table `classic_pet_tame_spell` has unknown spell {} for creature {}, skipped.", spellId, fields[0].GetUInt32());
                    continue;
                }
                result[fields[0].GetUInt32()].push_back(spellId);
            } while (query->NextRow());
        }
        TC_LOG_INFO("server.loading", ">> Loaded the abilities of {} Classic tameable beasts", result.size());
        return result;
    }();

    auto itr = spells.find(creatureEntry);
    return itr != spells.end() ? &itr->second : nullptr;
}

uint32 Pet::GetBeastTrainingTeachSpell(uint32 petSpellId)
{
    // the hunter's Beast Training ranks (skill line 261, e.g. 17254 Bite Rank 1) each have a Learn Spell effect on the pet
    static constexpr uint32 SKILL_LINE_BEAST_TRAINING = 261;
    static std::unordered_map<uint32, uint32> const teachSpells = []
    {
        std::unordered_map<uint32, uint32> result;
        sSpellMgr->ForEachSpellInfo([&](SpellInfo const* spellInfo)
        {
            if (spellInfo->Difficulty != DIFFICULTY_NONE)
                return;
            if (uint32 petSpell = GetTrainerTaughtPetSpell(spellInfo->Id))
                if (IsPartOfSkillLine(SKILL_LINE_BEAST_TRAINING, spellInfo->Id))
                    result.emplace(petSpell, spellInfo->Id);
        });
        return result;
    }();

    auto itr = teachSpells.find(petSpellId);
    return itr != teachSpells.end() ? itr->second : 0;
}

void Pet::LearnTameSpells()
{
    if (getPetType() != HUNTER_PET)
        return;

    std::vector<uint32> const* spells = GetTameSpells(GetEntry());
    if (!spells)
        return;

    for (uint32 spellId : *spells)
        if (!KnowsSpellOrHigherRank(spellId))
            learnSpell(spellId);                            // replaces a lower rank of it
}

bool Pet::KnowsActiveSpell() const
{
    for (auto const& [spellId, petSpell] : m_spells)
    {
        if (petSpell.state == PETSPELL_REMOVED)
            continue;
        if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE))
            if (!spellInfo->IsPassive())
                return true;
    }
    return false;
}

void Pet::CheckLearning(uint32 spellId)
{
    if (getPetType() != HUNTER_PET)
        return;

    Player* owner = GetOwner();
    if (!owner)
        return;

    // only what the beast knew in the wild teaches its hunter; ranks the hunter taught it are known already
    std::vector<uint32> const* tameSpells = GetTameSpells(GetEntry());
    if (!tameSpells || std::find(tameSpells->begin(), tameSpells->end(), spellId) == tameSpells->end())
        return;

    uint32 teachSpell = GetBeastTrainingTeachSpell(spellId);
    if (!teachSpell || owner->HasSpell(teachSpell))
        return;

    if (!roll_chance(10))
        return;

    owner->LearnSpell(teachSpell, false);
    TC_LOG_DEBUG("entities.pet", "Pet::CheckLearning: {} learned Beast Training spell {} from its pet {} (entry {}) using spell {}",
        owner->GetName(), teachSpell, GetGUID().ToString(), GetEntry(), spellId);
}

bool Pet::CreateBaseAtTamed(CreatureTemplate const* cinfo, Map* map)
{
    TC_LOG_DEBUG("entities.pet", "Pet::CreateBaseForTamed");
    if (!Create(map->GenerateLowGuid<HighGuid::Pet>(), map, cinfo->Entry, sObjectMgr->GeneratePetNumber()))
        return false;

    SetPetNameTimestamp(0);
    SetPetExperience(0);
    SetPetNextLevelExperience(GetHunterPetNextLevelExperience(GetLevel()));
    ReplaceAllNpcFlags(UNIT_NPC_FLAG_NONE);
    ReplaceAllNpcFlags2(UNIT_NPC_FLAG_2_NONE);

    if (cinfo->type == CREATURE_TYPE_BEAST)
    {
        SetClass(CLASS_WARRIOR);
        SetGender(GENDER_NONE);
        SetPowerType(POWER_FOCUS);
        SetSheath(SHEATH_STATE_MELEE);
        ReplaceAllPetFlags(UNIT_PET_FLAG_CAN_BE_RENAMED | UNIT_PET_FLAG_CAN_BE_ABANDONED);
        // Classic 1.60: a freshly tamed beast is Rebellious (vanilla)
        m_loyaltyLevel = REBELLIOUS;
        m_loyaltyPoints = LOYALTY_TAMED;
    }

    return true;
}

void Pet::SendNewlyTamed(bool playPingFx /*= true*/) const
{
    WorldPackets::Pet::PetNewlyTamed petNewlyTamed;
    petNewlyTamed.UnitGUID = GetGUID();
    petNewlyTamed.PlayPingFX = playPingFx;
    SendMessageToSet(petNewlyTamed.Write(), true);
}

/// @todo Move stat mods code to pet passive auras
// WoW Forever: a tamed pet's and a demon's own swing, before attack power, is a share of the damage a warrior creature of its level deals in the
// same 2 sec (creature_classic_classlevelstats, the 24.69 a second of level 30 and 60.45 of level 60 the shares were read against), each kind
// with its own roll. Read off live pet sheets and combat logs (wowsims/forever, MIT, docs/evidence EV-0071 tamed pet, EV-0075 Imp and Sayaad,
// EV-0076 Voidwalker, EV-0078; the Felhunter's from the same project's pet model, not read in game). The Imp's log gives no roll of its own and
// takes the Sayaad's. A Voidwalker's whole swing, attack power included, is halved on live, a Felhunter's is 80%.
void Guardian::InitForeverPetWeapon(uint8 petlevel)
{
    ClassicCreatureClassLevelStats const* creatureStats = sObjectMgr->GetCreatureClassicClassLevelStats(petlevel, CLASS_WARRIOR);
    if (!creatureStats || creatureStats->MeleeDamage <= 0.0f)
        return;

    float share = 0.7f;
    float roll = 0.2f;
    float swingPct = 1.0f;
    if (!IsHunterPet())
    {
        roll = 0.215f;
        if (IsPetImp())
            share = 0.513f;
        else if (IsPetSayaad())
            share = 0.698f;
        else if (IsPetVoidwalker())
        {
            share = 0.494f;
            roll = 0.264f;
            swingPct = 0.5f;
        }
        else if (IsPetFelhunter())
        {
            share = 0.691f;
            roll = 0.162f;
            swingPct = 0.8f;
        }
        else
            return;
    }

    float const average = creatureStats->MeleeDamage * share;
    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, average * (1.0f - roll));
    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, average * (1.0f + roll));
    SetStatPctModifier(UNIT_MOD_DAMAGE_MAINHAND, BASE_PCT, swingPct);
}

bool Guardian::InitStatsForLevel(uint8 petlevel)
{
    CreatureTemplate const* cinfo = GetCreatureTemplate();
    ASSERT(cinfo);

    SetLevel(petlevel);

    //Determine pet type
    PetType petType = MAX_PET_TYPE;
    if (IsPet() && GetOwner()->GetTypeId() == TYPEID_PLAYER)
    {
        if (GetOwner()->GetClass() == CLASS_WARLOCK
            || GetOwner()->GetClass() == CLASS_SHAMAN        // Fire Elemental
            || GetOwner()->GetClass() == CLASS_DEATH_KNIGHT) // Risen Ghoul
        {
            petType = SUMMON_PET;
        }
        else if (GetOwner()->GetClass() == CLASS_HUNTER)
        {
            petType = HUNTER_PET;
            m_unitTypeMask |= UNIT_MASK_HUNTER_PET;
        }
        else
        {
            TC_LOG_ERROR("entities.pet", "Unknown type pet {} is summoned by player class {}",
                           GetEntry(), GetOwner()->GetClass());
        }
    }

    uint32 creature_ID = (petType == HUNTER_PET) ? 1 : cinfo->Entry;

    SetMeleeDamageSchool(SpellSchools(cinfo->dmgschool));

    SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(petlevel * 50));

    // Classic 1.60: a hunter pet swings at 2.0 sec and keeps the speed it had in the wild through its Faster / Slower Attack passive
    // (ClassicPetAttackSpeed.h, learned in LearnPetPassives); other pets keep their creature's attack speed
    uint32 const attackTime = petType == HUNTER_PET ? ClassicPetAttackSpeed::BaseAttackTimeMs
                            : cinfo->BaseAttackTime ? cinfo->BaseAttackTime : BASE_ATTACK_TIME;
    SetBaseAttackTime(BASE_ATTACK, attackTime);
    SetBaseAttackTime(OFF_ATTACK, attackTime);
    SetBaseAttackTime(RANGED_ATTACK, cinfo->RangeAttackTime ? cinfo->RangeAttackTime : BASE_ATTACK_TIME);

    //scale
    SetObjectScale(GetNativeObjectScale());

    // Resistance
    // Hunters pet should not inherit resistances from creature_template, they have separate auras for that
    if (!IsHunterPet())
        for (uint8 i = SPELL_SCHOOL_HOLY; i < MAX_SPELL_SCHOOL; ++i)
            SetStatFlatModifier(UnitMods(UNIT_MOD_RESISTANCE_START + i), BASE_VALUE, float(cinfo->resistance[i]));

    Powers powerType = CalculateDisplayPowerType();

    // Health, Mana or Power, Armor
    PetLevelInfo const* pInfo = sObjectMgr->GetPetLevelInfo(creature_ID, petlevel);
    if (pInfo)                                      // exist in DB
    {
        SetCreateHealth(pInfo->health);
        SetCreateMana(pInfo->mana);

        SetStatPctModifier(UnitMods(UNIT_MOD_POWER_START + AsUnderlyingType(powerType)), BASE_PCT, 1.0f);

        if (pInfo->armor > 0)
            SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(pInfo->armor));

        for (uint8 stat = 0; stat < MAX_STATS; ++stat)
            SetCreateStat(Stats(stat), float(pInfo->stats[stat]));
    }
    else                                            // not exist in DB, use some default fake data
    {
        // remove elite bonuses included in DB values
        CreatureBaseStats const* stats = sObjectMgr->GetCreatureBaseStats(petlevel, cinfo->unit_class);
        if (!m_Properties) // pet loaded from DB
            ApplyLevelScaling(GetOwner()->m_unitData->ContentTuningID, GetOwner()->m_unitData->ScalingLevelDelta);

        CreatureDifficulty const* creatureDifficulty = GetCreatureDifficulty();
        SetCreateHealth(std::max(sDB2Manager.EvaluateExpectedStat(ExpectedStatType::CreatureHealth, petlevel, creatureDifficulty->GetHealthScalingExpansion(), m_unitData->ContentTuningID, Classes(cinfo->unit_class), 0) * creatureDifficulty->HealthModifier * GetHealthMod(cinfo->Classification), 1.0f));
        SetCreateMana(stats->BaseMana);
        SetCreateStat(STAT_STRENGTH, 22);
        SetCreateStat(STAT_AGILITY, 22);
        SetCreateStat(STAT_STAMINA, 25);
        SetCreateStat(STAT_INTELLECT, 28);
    }

    // WoW Forever hotfix 8 Dec 2026: hunter pets and warlock demons have 25% more base health (Pet::FOREVER_PET_HEALTH_MOD)
    if (petType == HUNTER_PET || (petType == SUMMON_PET && GetOwner()->GetClass() == CLASS_WARLOCK))
        SetCreateHealth(std::max(1u, uint32(GetCreateHealth() * Pet::FOREVER_PET_HEALTH_MOD + 0.5f)));

    // Power
    SetPowerType(powerType, true, true);

    // Damage
    SetBonusDamage(0);
    switch (petType)
    {
        case SUMMON_PET:
        {
            // Classic 1.60 (vanilla): no bonus damage from the warlock's fire or shadow damage (The Burning Crusade)
            SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
            SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
            if (IsWarlockPet())
                InitForeverPetWeapon(petlevel);

            //SetStatFlatModifier(UNIT_MOD_ATTACK_POWER, BASE_VALUE, float(cinfo->attackpower));
            break;
        }
        case HUNTER_PET:
        {
            ToPet()->SetPetNextLevelExperience(Pet::GetHunterPetNextLevelExperience(petlevel));
            //these formula may not be correct; however, it is designed to be close to what it should be
            //this makes dps 0.5 of pets level
            SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
            //damage range is then petlevel / 2
            SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
            //damage is increased afterwards as strength and pet scaling modify attack power
            InitForeverPetWeapon(petlevel);
            break;
        }
        default:
        {
            switch (GetEntry())
            {
                case 510: // mage Water Elemental
                {
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FROST) * 0.33f));
                    break;
                }
                case 1964: //force of nature
                {
                    if (!pInfo)
                        SetCreateHealth(30 + 30*petlevel);
                    float bonusDmg = GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_NATURE) * 0.15f;
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 2.5f - (petlevel / 2) + bonusDmg));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 2.5f + (petlevel / 2) + bonusDmg));
                    break;
                }
                case 15352: //earth elemental 36213
                {
                    if (!pInfo)
                        SetCreateHealth(100 + 120*petlevel);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
                    break;
                }
                case 15438: //fire elemental
                {
                    if (!pInfo)
                    {
                        SetCreateHealth(40*petlevel);
                        SetCreateMana(28 + 10*petlevel);
                    }
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FIRE) * 0.5f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel * 4 - petlevel));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel * 4 + petlevel));
                    break;
                }
                case 19668: // Shadowfiend
                {
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 10*petlevel);
                        SetCreateHealth(28 + 30*petlevel);
                    }
                    int32 bonus_dmg = int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_SHADOW)* 0.3f);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float((petlevel * 4 - petlevel) + bonus_dmg));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float((petlevel * 4 + petlevel) + bonus_dmg));

                    break;
                }
                case 19833: //Snake Trap - Venomous Snake
                {
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float((petlevel / 2) - 25));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float((petlevel / 2) - 18));
                    break;
                }
                case 19921: //Snake Trap - Viper
                {
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel / 2 - 10));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel / 2));
                    break;
                }
                case 29264: // Feral Spirit
                {
                    if (!pInfo)
                        SetCreateHealth(30*petlevel);

                    // wolf attack speed is 1.5s
                    SetBaseAttackTime(BASE_ATTACK, cinfo->BaseAttackTime);

                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float((petlevel * 4 - petlevel)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float((petlevel * 4 + petlevel)));

                    SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(GetOwner()->GetArmor()) * 0.35f);  // Bonus Armor (35% of player armor)
                    SetStatFlatModifier(UNIT_MOD_STAT_STAMINA, BASE_VALUE, float(GetOwner()->GetStat(STAT_STAMINA)) * 0.3f);  // Bonus Stamina (30% of player stamina)
                    if (!HasAura(58877))//prevent apply twice for the 2 wolves
                        AddAura(58877, this);//Spirit Hunt, passive, Spirit Wolves' attacks heal them and their master for 150% of damage done.
                    break;
                }
                case 31216: // Mirror Image
                {
                    SetBonusDamage(int32(GetOwner()->SpellBaseDamageBonusDone(SPELL_SCHOOL_MASK_FROST) * 0.33f));
                    SetDisplayId(GetOwner()->GetDisplayId());
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 30*petlevel);
                        SetCreateHealth(28 + 10*petlevel);
                    }
                    break;
                }
                case 27829: // Ebon Gargoyle
                {
                    if (!pInfo)
                    {
                        SetCreateMana(28 + 10*petlevel);
                        SetCreateHealth(28 + 30*petlevel);
                    }
                    SetBonusDamage(int32(GetOwner()->GetTotalAttackPowerValue(BASE_ATTACK) * 0.5f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel + (petlevel / 4)));
                    break;
                }
                case PET_HUNTER_HAWK: // Classic 1.60 (WoW Forever) Summon Hawk
                {
                    // Live combat logs (wowsims/forever, MIT, docs/evidence EV-0073): the hawk's own roll is 0.153 of the creature damage per
                    // second for its level over a 2.5 sec swing, 22% either side of it, with Unleashed Fury 5/5 and Focused Fire 2/2 in it
                    // (taken out here, they go on top for the hunter who has them); the attack power part comes on top in
                    // Guardian::UpdateDamagePhysical. It swings every 2.5 sec with its hunter's ranged haste (UpdateHunterHawkAttackTime).
                    // It has no armor of its own (EV-0074): Guardian::UpdateArmor gives it 30% of its hunter's.
                    // The creature damage is the one the logs were read against: a 2 sec swing of the level's warrior row.
                    ClassicCreatureClassLevelStats const* creatureStats = sObjectMgr->GetCreatureClassicClassLevelStats(petlevel, CLASS_WARRIOR);
                    float const damagePerSecond = creatureStats && creatureStats->MeleeDamage > 0.0f ? creatureStats->MeleeDamage / 2.0f : GetBaseDamageForLevel(petlevel);
                    float const roll = damagePerSecond * 0.153f * 2.5f / HUNTER_HAWK_LOG_TALENT_MULTIPLIER;
                    SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, 0.0f);
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, roll * 0.78f);
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, roll * 1.22f);
                    UpdateHunterHawkAttackTime();
                    break;
                }
                case 28017: // Bloodworms
                {
                    SetCreateHealth(4 * petlevel);
                    SetBonusDamage(int32(GetOwner()->GetTotalAttackPowerValue(BASE_ATTACK) * 0.006f));
                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, float(petlevel - 30 - (petlevel / 4)));
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, float(petlevel - 30 + (petlevel / 4)));
                    break;
                }
                default:
                {
                    /* ToDo: Check what 5f5d2028 broke/fixed and how much of Creature::UpdateLevelDependantStats()
                     * should be copied here (or moved to another method or if that function should be called here
                     * or not just for this default case)
                     */
                    float basedamage = GetBaseDamageForLevel(petlevel);

                    float weaponBaseMinDamage = basedamage;
                    float weaponBaseMaxDamage = basedamage * 1.5f;

                    SetBaseWeaponDamage(BASE_ATTACK, MINDAMAGE, weaponBaseMinDamage);
                    SetBaseWeaponDamage(BASE_ATTACK, MAXDAMAGE, weaponBaseMaxDamage);
                    break;
                }
            }
            break;
        }
    }

    // Classic 1.60 (vanilla): a creature's own pet or guardian has the stats of a vanilla creature of its level, class level stats times its own
    // multipliers (VMaNGOS Pet::InitStatsForLevel), not the client's damage per second up to 1.5 times over; health, mana and armor of a
    // pet_levelstats row win. Its health is the create health alone (no flat health left from the level it was created at).
    if (!IsPet() && !GetOwner()->IsCharmedOwnedByPlayerOrPlayer() && sObjectMgr->GetCreatureClassicStats(cinfo->Entry)
        && sObjectMgr->GetCreatureClassicClassLevelStats(petlevel, cinfo->unit_class))
    {
        UpdateLevelDependantStats();
        SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, 0.0f);
        if (pInfo)
        {
            SetCreateHealth(std::max(1u, uint32(pInfo->health * GetHealthMod(cinfo->Classification))));
            SetCreateMana(pInfo->mana);
            if (pInfo->armor > 0)
                SetStatFlatModifier(UNIT_MOD_ARMOR, BASE_VALUE, float(pInfo->armor));
        }
    }
    // A player's guardian has its create health alone too: Creature::UpdateLevelDependantStats left the health of the level it was created at in
    // the flat modifier, and Guardian::UpdateMaxHealth adds the two up.
    else if (!IsPet() && GetOwner()->IsCharmedOwnedByPlayerOrPlayer())
        SetStatFlatModifier(UNIT_MOD_HEALTH, BASE_VALUE, 0.0f);

    UpdateAllStats();

    SetFullHealth();
    SetFullPower(POWER_MANA);
    return true;
}

bool Pet::HaveInDiet(ItemTemplate const* item) const
{
    if (!item->FoodType || item->FoodType > 32)   // one bit of CreatureFamily.PetFoodMask per type
        return false;

    CreatureTemplate const* cInfo = GetCreatureTemplate();
    if (!cInfo)
        return false;

    CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cInfo->family);
    if (!cFamily)
        return false;

    uint32 diet = cFamily->PetFoodMask;
    uint32 FoodMask = 1u << (item->FoodType - 1);
    return (diet & FoodMask) != 0;
}

void Pet::_LoadSpells(PreparedQueryResult result)
{
    if (result)
    {
        do
        {
            Field* fields = result->Fetch();

            addSpell(fields[0].GetUInt32(), ActiveStates(fields[1].GetUInt8()), PETSPELL_UNCHANGED);
        }
        while (result->NextRow());
    }
}

void Pet::_SaveSpells(CharacterDatabaseTransaction trans)
{
    for (PetSpellMap::iterator itr = m_spells.begin(), next = m_spells.begin(); itr != m_spells.end(); itr = next)
    {
        ++next;

        // prevent saving family passives to DB
        if (itr->second.type == PETSPELL_FAMILY)
            continue;

        CharacterDatabasePreparedStatement* stmt;

        switch (itr->second.state)
        {
            case PETSPELL_REMOVED:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_BY_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                trans->Append(stmt);

                m_spells.erase(itr);
                continue;
            case PETSPELL_CHANGED:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_SPELL_BY_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                trans->Append(stmt);

                stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                stmt->setUInt8(2, itr->second.active);
                trans->Append(stmt);

                break;
            case PETSPELL_NEW:
                stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_SPELL);
                stmt->setUInt32(0, m_charmInfo->GetPetNumber());
                stmt->setUInt32(1, itr->first);
                stmt->setUInt8(2, itr->second.active);
                trans->Append(stmt);
                break;
            case PETSPELL_UNCHANGED:
                continue;
        }
        itr->second.state = PETSPELL_UNCHANGED;
    }
}

void Pet::_LoadAuras(PreparedQueryResult auraResult, PreparedQueryResult effectResult, uint32 timediff)
{
    TC_LOG_DEBUG("entities.pet", "Loading auras for pet {}", GetGUID().ToString());

    ObjectGuid casterGuid, itemGuid;
    std::map<AuraKey, AuraLoadEffectInfo> effectInfo;

    /*
                    0      1           2            3       4           5
    SELECT casterGuid, spell, effectMask, effectIndex, amount, baseAmount FROM pet_aura_effect WHERE guid = ?
    */
    if (effectResult)
    {
        do
        {
            Field* fields = effectResult->Fetch();
            uint32 effectIndex = fields[3].GetUInt8();
            if (effectIndex < MAX_SPELL_EFFECTS)
            {
                std::span<uint8 const> rawGuidBytes = fields[0].GetBinaryView();
                if (rawGuidBytes.size() != ObjectGuid::BytesSize)
                    continue;

                casterGuid.SetRawValue(rawGuidBytes);
                if (casterGuid.IsEmpty())
                    casterGuid = GetGUID();

                AuraKey key{ casterGuid, itemGuid, fields[1].GetUInt32(), fields[2].GetUInt32() };
                AuraLoadEffectInfo& info = effectInfo[key];
                info.Amounts[effectIndex] = fields[4].GetDouble();
                info.BaseAmounts[effectIndex] = fields[5].GetDouble();
            }
        } while (effectResult->NextRow());
    }

    /*
                    0      1           2                3           4           5            6           7              8
    SELECT casterGuid, spell, effectMask, recalculateMask, difficulty, stackCount, maxDuration, remainTime, remainCharges FROM pet_aura WHERE guid = ?
    */
    if (auraResult)
    {
        do
        {
            Field* fields = auraResult->Fetch();
            // NULL guid stored - pet is the caster of the spell - see Pet::_SaveAuras
            std::span<uint8 const> rawGuidBytes = fields[0].GetBinaryView();
            if (rawGuidBytes.size() != ObjectGuid::BytesSize)
                continue;

            casterGuid.SetRawValue(rawGuidBytes);
            if (casterGuid.IsEmpty())
                casterGuid = GetGUID();

            AuraKey key{ casterGuid, itemGuid, fields[1].GetUInt32(), fields[2].GetUInt32() };
            uint32 recalculateMask = fields[3].GetUInt32();
            Difficulty difficulty = Difficulty(fields[4].GetUInt8());
            uint8 stackCount = fields[5].GetUInt8();
            int32 maxDuration = fields[6].GetInt32();
            int32 remainTime = fields[7].GetInt32();
            uint8 remainCharges = fields[8].GetUInt8();

            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(key.SpellId, difficulty);
            if (!spellInfo)
            {
                TC_LOG_ERROR("entities.pet", "Pet::_LoadAuras: Unknown aura (spellid {}), ignore.", key.SpellId);
                continue;
            }

            if (difficulty != DIFFICULTY_NONE && !sDifficultyStore.LookupEntry(difficulty))
            {
                TC_LOG_ERROR("entities.pet", "Pet::_LoadAuras: Unknown difficulty {} (spellid {}), ignore.", uint32(difficulty), key.SpellId);
                continue;
            }

            // negative effects should continue counting down after logout
            if (remainTime != -1 && (!spellInfo->IsPositive() || spellInfo->HasAttribute(SPELL_ATTR4_AURA_EXPIRES_OFFLINE)))
            {
                if (remainTime/IN_MILLISECONDS <= int32(timediff))
                    continue;

                remainTime -= timediff*IN_MILLISECONDS;
            }

            // prevent wrong values of remainCharges
            if (spellInfo->ProcCharges)
            {
                // we have no control over the order of applying auras and modifiers allow auras
                // to have more charges than value in SpellInfo
                if (remainCharges <= 0/* || remainCharges > spellproto->procCharges*/)
                    remainCharges = spellInfo->ProcCharges;
            }
            else
                remainCharges = 0;

            AuraLoadEffectInfo& info = effectInfo[key];
            ObjectGuid castId = ObjectGuid::Create<HighGuid::Cast>(SPELL_CAST_SOURCE_NORMAL, GetMapId(), spellInfo->Id, GetMap()->GenerateLowGuid<HighGuid::Cast>());
            AuraCreateInfo createInfo(castId, spellInfo, difficulty, key.EffectMask, this);
            createInfo
                .SetCasterGUID(casterGuid)
                .SetBaseAmount(info.BaseAmounts.data())
                .SetStackAmount(stackCount);

            if (Aura* aura = Aura::TryCreate(createInfo))
            {
                if (!aura->CanBeSaved())
                {
                    aura->Remove();
                    continue;
                }

                aura->SetLoadedState(maxDuration, remainTime, remainCharges, recalculateMask, info.Amounts.data());
                aura->ApplyForTargets();
                TC_LOG_DEBUG("entities.pet", "Added aura spellid {}, effectmask {}", spellInfo->Id, key.EffectMask);
            }
        }
        while (auraResult->NextRow());
    }
}

void Pet::_SaveAuras(CharacterDatabaseTransaction trans)
{
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURA_EFFECTS);
    stmt->setUInt32(0, m_charmInfo->GetPetNumber());
    trans->Append(stmt);

    stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_PET_AURAS);
    stmt->setUInt32(0, m_charmInfo->GetPetNumber());
    trans->Append(stmt);

    uint8 index;
    for (AuraMap::const_iterator itr = m_ownedAuras.begin(); itr != m_ownedAuras.end(); ++itr)
    {
        // check if the aura has to be saved
        if (!itr->second->CanBeSaved() || IsPetAura(itr->second))
            continue;

        Aura* aura = itr->second;
        uint32 recalculateMask = 0;
        AuraKey key = aura->GenerateKey(recalculateMask);

        // don't save guid of caster in case we are caster of the spell - guid for pet is generated every pet load, so it won't match saved guid anyways
        if (key.Caster == GetGUID())
            key.Caster.Clear();

        index = 0;
        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_AURA);
        stmt->setUInt32(index++, m_charmInfo->GetPetNumber());
        stmt->setBinary(index++, key.Caster.GetRawValue());
        stmt->setUInt32(index++, key.SpellId);
        stmt->setUInt32(index++, key.EffectMask);
        stmt->setUInt32(index++, recalculateMask);
        stmt->setUInt8(index++, aura->GetCastDifficulty());
        stmt->setUInt8(index++, aura->GetStackAmount());
        stmt->setInt32(index++, aura->GetMaxDuration());
        stmt->setInt32(index++, aura->GetDuration());
        stmt->setUInt8(index++, aura->GetCharges());
        trans->Append(stmt);

        for (AuraEffect const* effect : aura->GetAuraEffects())
        {
            index = 0;
            stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_PET_AURA_EFFECT);
            stmt->setUInt32(index++, m_charmInfo->GetPetNumber());
            stmt->setBinary(index++, key.Caster.GetRawValue());
            stmt->setUInt32(index++, key.SpellId);
            stmt->setUInt32(index++, key.EffectMask);
            stmt->setUInt8(index++, effect->GetEffIndex());
            stmt->setDouble(index++, effect->GetAmount());
            stmt->setDouble(index++, effect->GetBaseAmount());
            trans->Append(stmt);
        }
    }
}

bool Pet::addSpell(uint32 spellId, ActiveStates active /*= ACT_DECIDE*/, PetSpellState state /*= PETSPELL_NEW*/, PetSpellType type /*= PETSPELL_NORMAL*/)
{
    SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
    if (!spellInfo)
    {
        // do pet spell book cleanup
        if (state == PETSPELL_UNCHANGED)                    // spell load case
        {
            TC_LOG_ERROR("entities.pet", "Pet::addSpell: Non-existed in SpellStore spell #{} request, deleting for all pets in `pet_spell`.", spellId);

            CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_INVALID_PET_SPELL);

            stmt->setUInt32(0, spellId);

            CharacterDatabase.Execute(stmt);
        }
        else
            TC_LOG_ERROR("entities.pet", "Pet::addSpell: Non-existed in SpellStore spell #{} request.", spellId);

        return false;
    }

    PetSpellMap::iterator itr = m_spells.find(spellId);
    if (itr != m_spells.end())
    {
        if (itr->second.state == PETSPELL_REMOVED)
            state = PETSPELL_CHANGED;
        else
        {
            if (state == PETSPELL_UNCHANGED && itr->second.state != PETSPELL_UNCHANGED)
            {
                // can be in case spell loading but learned at some previous spell loading
                itr->second.state = PETSPELL_UNCHANGED;

                if (active == ACT_ENABLED)
                    ToggleAutocast(spellInfo, true);
                else if (active == ACT_DISABLED)
                    ToggleAutocast(spellInfo, false);
            }

            return false;
        }
    }

    PetSpell newspell;
    newspell.state = state;
    newspell.type = type;

    if (active == ACT_DECIDE)                               // active was not used before, so we save it's autocast/passive state here
    {
        if (!spellInfo->IsAutocastable())
            newspell.active = ACT_PASSIVE;
        else if (spellInfo->IsAutocastEnabledByDefault())
            newspell.active = ACT_ENABLED;
        else
            newspell.active = ACT_DISABLED;
    }
    else
        newspell.active = active;

    // talent: unlearn all other talent ranks (high and low)
    if (spellInfo->IsRanked())
    {
        for (PetSpellMap::const_iterator itr2 = m_spells.begin(); itr2 != m_spells.end(); ++itr2)
        {
            if (itr2->second.state == PETSPELL_REMOVED)
                continue;

            SpellInfo const* oldRankSpellInfo = sSpellMgr->GetSpellInfo(itr2->first, DIFFICULTY_NONE);

            if (!oldRankSpellInfo)
                continue;

            if (spellInfo->IsDifferentRankOf(oldRankSpellInfo))
            {
                // replace by new high rank
                if (spellInfo->IsHighRankOf(oldRankSpellInfo))
                {
                    newspell.active = itr2->second.active;

                    if (newspell.active == ACT_ENABLED)
                        ToggleAutocast(oldRankSpellInfo, false);

                    unlearnSpell(itr2->first, false, false);
                    break;
                }
                // ignore new lesser rank
                else
                    return false;
            }
        }
    }

    m_spells[spellId] = newspell;

    if (spellInfo->IsPassive() && (!spellInfo->CasterAuraState || HasAuraState(AuraStateType(spellInfo->CasterAuraState))))
    {
        // Classic 1.60: the hunter pet passives Faster / Slower Attack (ClassicPetAttackSpeed.h) name "the caster's pet"
        // (TARGET_UNIT_PET) as their target. Cast by the pet that target is the pet's own pet, which it has none of, so the cast
        // found no target and the pet kept its 2.0 sec swing (GitHub #42). Learned by the pet, the pet is the one they are for.
        bool const targetsCasterPet = std::any_of(spellInfo->GetEffects().begin(), spellInfo->GetEffects().end(),
            [](SpellEffectInfo const& effect) { return effect.IsAura() && effect.TargetA.GetTarget() == TARGET_UNIT_PET; });
        if (targetsCasterPet)
            AddAura(spellId, this);
        else
            CastSpell(this, spellId, true);
    }
    else
        m_charmInfo->AddSpellToActionBar(spellInfo);

    if (newspell.active == ACT_ENABLED)
        ToggleAutocast(spellInfo, true);

    return true;
}

bool Pet::learnSpell(uint32 spell_id)
{
    // prevent duplicated entires in spell book
    if (!addSpell(spell_id))
        return false;

    if (!m_loading)
    {
        WorldPackets::Pet::PetLearnedSpells packet;
        packet.Spells.push_back(spell_id);
        GetOwner()->SendDirectMessage(packet.Write());
        GetOwner()->PetSpellInitialize();
        UpdateTrainingPoints();
    }
    return true;
}

void Pet::learnSpells(std::vector<uint32> const& spellIds)
{
    WorldPackets::Pet::PetLearnedSpells packet;

    for (uint32 spell : spellIds)
    {
        if (!addSpell(spell))
            continue;

        packet.Spells.push_back(spell);
    }

    if (!m_loading)
        if (Player* o = GetOwner())
            if (WorldSession* sess = o->GetSession())
                sess->SendPacket(packet.Write());
}

void Pet::InitLevelupSpellsForLevel()
{
    uint8 level = GetLevel();

    if (PetLevelupSpellSet const* levelupSpells = GetCreatureTemplate()->family ? sSpellMgr->GetPetLevelupSpellList(GetCreatureTemplate()->family) : nullptr)
    {
        // PetLevelupSpellSet ordered by levels, process in reversed order
        for (PetLevelupSpellSet::const_reverse_iterator itr = levelupSpells->rbegin(); itr != levelupSpells->rend(); ++itr)
        {
            // will called first if level down
            if (itr->first > level)
                unlearnSpell(itr->second, true);                 // will learn prev rank if any
            // will called if level up
            else
                learnSpell(itr->second);                        // will unlearn prev rank if any
        }
    }

    // default spells (can be not learned if pet level (as owner level decrease result for example) less first possible in normal game)
    if (PetDefaultSpellsEntry const* defSpells = sSpellMgr->GetPetDefaultSpellsEntry(int32(GetEntry())))
    {
        for (uint32 spellId : defSpells->spellid)
        {
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(spellId, DIFFICULTY_NONE);
            if (!spellInfo)
                continue;

            // will called first if level down
            if (spellInfo->SpellLevel > level)
                unlearnSpell(spellInfo->Id, true);
            // will called if level up
            else
                learnSpell(spellInfo->Id);
        }
    }

    // Classic 1.60: training points follow the pet level and its known abilities
    UpdateTrainingPoints();
}

bool Pet::unlearnSpell(uint32 spell_id, bool learn_prev, bool clear_ab)
{
    if (removeSpell(spell_id, learn_prev, clear_ab))
    {
        if (!m_loading)
        {
            WorldPackets::Pet::PetUnlearnedSpells packet;
            packet.Spells.push_back(spell_id);
            GetOwner()->SendDirectMessage(packet.Write());
            UpdateTrainingPoints();
        }
        return true;
    }
    return false;
}

void Pet::unlearnSpells(std::vector<uint32> const& spellIds, bool learn_prev, bool clear_ab)
{
    WorldPackets::Pet::PetUnlearnedSpells packet;

    for (uint32 spell : spellIds)
    {
        if (!removeSpell(spell, learn_prev, clear_ab))
            continue;

        packet.Spells.push_back(spell);
    }

    if (!m_loading)
    {
        if (Player* o = GetOwner())
            if (WorldSession* sess = o->GetSession())
                sess->SendPacket(packet.Write());

        UpdateTrainingPoints();
    }
}

bool Pet::removeSpell(uint32 spell_id, bool learn_prev, bool clear_ab)
{
    PetSpellMap::iterator itr = m_spells.find(spell_id);
    if (itr == m_spells.end())
        return false;

    if (itr->second.state == PETSPELL_REMOVED)
        return false;

    if (itr->second.state == PETSPELL_NEW)
        m_spells.erase(itr);
    else
        itr->second.state = PETSPELL_REMOVED;

    RemoveAurasDueToSpell(spell_id);

    if (learn_prev)
    {
        if (uint32 prev_id = sSpellMgr->GetPrevSpellInChain (spell_id))
            learnSpell(prev_id);
        else
            learn_prev = false;
    }

    // if remove last rank or non-ranked then update action bar at server and client if need
    if (clear_ab && !learn_prev && m_charmInfo->RemoveSpellFromActionBar(spell_id))
    {
        if (!m_loading)
            GetOwner()->PetSpellInitialize(); // need update action bar for last removed rank
    }

    return true;
}

void Pet::CleanupActionBar()
{
    for (uint8 i = 0; i < MAX_UNIT_ACTION_BAR_INDEX; ++i)
        if (UnitActionBarEntry const* ab = m_charmInfo->GetActionBarEntry(i))
            if (ab->GetAction() && ab->IsActionBarForSpell())
            {
                if (!HasSpell(ab->GetAction()))
                    m_charmInfo->SetActionBar(i, 0, ACT_PASSIVE);
                else if (ab->GetType() == ACT_ENABLED)
                {
                    if (SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(ab->GetAction(), DIFFICULTY_NONE))
                        ToggleAutocast(spellInfo, true);
                }
            }
}

void Pet::InitPetCreateSpells()
{
    m_charmInfo->InitPetActionBar();
    m_spells.clear();

    LearnPetPassives();
    InitLevelupSpellsForLevel();

    CastPetAuras(false);
}

void Pet::ToggleAutocast(SpellInfo const* spellInfo, bool apply)
{
    ASSERT(spellInfo);

    if (!spellInfo->IsAutocastable())
        return;

    PetSpellMap::iterator itr = m_spells.find(spellInfo->Id);
    if (itr == m_spells.end())
        return;

    auto autospellItr = std::find(m_autospells.begin(), m_autospells.end(), spellInfo->Id);

    if (apply)
    {
        if (autospellItr == m_autospells.end())
        {
            m_autospells.push_back(spellInfo->Id);

            if (itr->second.active != ACT_ENABLED)
            {
                itr->second.active = ACT_ENABLED;
                if (itr->second.state != PETSPELL_NEW)
                    itr->second.state = PETSPELL_CHANGED;
            }
        }
    }
    else
    {
        if (autospellItr != m_autospells.end())
        {
            m_autospells.erase(autospellItr);

            if (itr->second.active != ACT_DISABLED)
            {
                itr->second.active = ACT_DISABLED;
                if (itr->second.state != PETSPELL_NEW)
                    itr->second.state = PETSPELL_CHANGED;
            }
        }
    }
}

bool Pet::IsPermanentPetFor(Player* owner) const
{
    switch (getPetType())
    {
        case SUMMON_PET:
            switch (owner->GetClass())
            {
                case CLASS_WARLOCK:
                    return GetCreatureTemplate()->type == CREATURE_TYPE_DEMON;
                case CLASS_DEATH_KNIGHT:
                    return GetCreatureTemplate()->type == CREATURE_TYPE_UNDEAD;
                case CLASS_MAGE:
                    return GetCreatureTemplate()->type == CREATURE_TYPE_ELEMENTAL;
                default:
                    return false;
            }
        case HUNTER_PET:
            return true;
        default:
            return false;
    }
}

bool Pet::Create(ObjectGuid::LowType guidlow, Map* map, uint32 Entry, uint32 /*petId*/)
{
    ASSERT(map);
    SetMap(map);

    // TODO: counter should be constructed as (summon_count << 32) | petNumber
    _Create(ObjectGuid::Create<HighGuid::Pet>(map->GetId(), Entry, guidlow));

    m_originalEntry = Entry;

    if (!InitEntry(Entry))
        return false;

    // Force regen flag for player pets, just like we do for players themselves
    SetUnitFlag2(UNIT_FLAG2_REGENERATE_POWER);
    SetSheath(SHEATH_STATE_MELEE);

    GetThreatManager().Initialize();

    return true;
}

// WoW Forever: focus comes back at 10 a second in and out of combat (PowerType.db2 RegenPeace / RegenCombat of the 1.60.1 client; vanilla gave 24
// every 4 seconds), raised by Bestial Discipline through the pet's focus passive (19589) and by the hunter's own ranged haste (Quick Shots,
// Rapid Fire, Berserking) but not by the quiver's (wowsims/forever, MIT, docs/evidence EV-0072, 263,724 pairs of casts)
void Pet::RegenerateFocus()
{
    if (!HasUnitFlag2(UNIT_FLAG2_REGENERATE_POWER) || GetPower(POWER_FOCUS) >= GetMaxPower(POWER_FOCUS))
    {
        m_focusRegenFraction = 0.0f;
        return;
    }

    float amount = 10.0f * sWorld->getRate(RATE_POWER_FOCUS);
    amount *= GetTotalAuraMultiplierByMiscValue(SPELL_AURA_MOD_POWER_REGEN_PERCENT, POWER_FOCUS);
    if (Player const* owner = GetOwner())
        amount *= owner->GetTotalAuraMultiplier(SPELL_AURA_MOD_RANGED_HASTE);
    amount += GetTotalAuraModifierByMiscValue(SPELL_AURA_MOD_POWER_REGEN, POWER_FOCUS) / 5.0f;

    m_focusRegenFraction += amount * PET_FOCUS_REGEN_INTERVAL / float(IN_MILLISECONDS);
    int32 const whole = int32(m_focusRegenFraction);
    m_focusRegenFraction -= whole;
    ModifyPower(POWER_FOCUS, whole);
}

bool Pet::HasSpell(uint32 spell) const
{
    PetSpellMap::const_iterator itr = m_spells.find(spell);
    return itr != m_spells.end() && itr->second.state != PETSPELL_REMOVED;
}

// Get all passive spells in our skill line
void Pet::LearnPetPassives()
{
    CreatureTemplate const* cInfo = GetCreatureTemplate();
    if (!cInfo)
        return;

    CreatureFamilyEntry const* cFamily = sCreatureFamilyStore.LookupEntry(cInfo->family);
    if (!cFamily)
        return;

    PetFamilySpellsStore::const_iterator petStore = sPetFamilySpellsStore.find(cInfo->family);
    if (petStore != sPetFamilySpellsStore.end())
    {
        // For general hunter pets skill 270
        // Passive 01~10, Passive 00 (20782, not used), Ferocious Inspiration (34457)
        // Scale 01~03 (34902~34904, bonus from owner, not used)
        for (uint32 spellId : petStore->second)
            addSpell(spellId, ACT_DECIDE, PETSPELL_NEW, PETSPELL_FAMILY);
    }

    // Classic 1.60: the passive that gives a hunter pet (2.0 sec swing) the attack speed its beast has in the wild
    if (getPetType() == HUNTER_PET)
        if (ClassicPetAttackSpeed::Step const* step = ClassicPetAttackSpeed::ForWildAttackTime(cInfo->BaseAttackTime))
            addSpell(step->spellId, ACT_DECIDE, PETSPELL_NEW, PETSPELL_FAMILY);

    // WoW Forever: permanent pets scale off their owner's gear through a hidden owner-power-scaling aura
    // (see Pet::ScalingSpells in Pet.h). Official gates it behind warlock demons and every hunter pet family;
    // guardians and temporary summons keep their own scaling and get neither aura.
    if (sWorld->getBoolConfig(CONFIG_CLASSIC_PET_GEAR_SCALING))
    {
        if (getPetType() == HUNTER_PET)
            addSpell(SPELL_FOREVER_HUNTER_PET_SCALING, ACT_DECIDE, PETSPELL_NEW, PETSPELL_FAMILY);
        else if (getPetType() == SUMMON_PET && GetOwner() && GetOwner()->GetClass() == CLASS_WARLOCK)
            addSpell(SPELL_FOREVER_WARLOCK_PET_SCALING, ACT_DECIDE, PETSPELL_NEW, PETSPELL_FAMILY);
        else
            return;

        // 415431 is hidden but not passive (Attr0 0x40190 lacks SPELL_ATTR0_PASSIVE), so
        // addSpell would only file it on the action bar — cast it to get the aura applied
        CastSpell(this, SPELL_FOREVER_PET_AVOIDANCE, true);
    }
}

void Pet::RecalculateOwnerScalingAuras()
{
    for (uint32 spellId : { SPELL_FOREVER_HUNTER_PET_SCALING, SPELL_FOREVER_WARLOCK_PET_SCALING })
        if (Aura* aura = GetAura(spellId))
            aura->RecalculateAmountOfEffects();
}

// The crit, own hit bonus and spell damage on the pet's character sheet, which the client only shows from UnitData. The recorded live fields of a
// hunter's pet carry no spell damage
void Pet::UpdateOwnerSheetFields()
{
    AuraEffect const* hit = nullptr;
    AuraEffect const* spellDamage = nullptr;
    if (Aura const* scaling = GetAura(SPELL_FOREVER_HUNTER_PET_SCALING))
        hit = scaling->GetEffect(EFFECT_9);
    else if (Aura const* demonScaling = GetAura(SPELL_FOREVER_WARLOCK_PET_SCALING))
    {
        hit = demonScaling->GetEffect(EFFECT_9);
        spellDamage = demonScaling->GetEffect(EFFECT_2);
    }

    float const ownHit = GetTotalAuraModifier(SPELL_AURA_MOD_HIT_CHANCE) - (hit ? float(hit->GetAmount()) : 0.0f);
    auto unitData = m_values.ModifyValue(&Unit::m_unitData);
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicPetSpellBonusDamage), spellDamage ? spellDamage->GetAmountAsInt() : 0);
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicPetHitChanceModifier), ownHit);
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicPetCritPercentage), GetUnitCriticalChanceDone(BASE_ATTACK));
    SetUpdateFieldValue(unitData.ModifyValue(&UF::UnitData::ClassicPetSpellCritPercentage), m_baseSpellCritChance);
}

void Pet::CastPetAuras(bool current)
{
    Player* owner = GetOwner();

    if (!IsPermanentPetFor(owner))
        return;

    for (auto itr = owner->m_petAuras.begin(); itr != owner->m_petAuras.end();)
    {
        PetAura const* pa = *itr;
        ++itr;

        if (!current && pa->IsRemovedOnChangePet())
            owner->RemovePetAura(pa);
        else
            CastPetAura(pa);
    }
}

void Pet::CastPetAura(PetAura const* aura)
{
    uint32 auraId = aura->GetAura(GetEntry());
    if (!auraId)
        return;

    CastSpellExtraArgs args;
    args.TriggerFlags = TRIGGERED_FULL_MASK;

    if (auraId == 35696)                                      // Demonic Knowledge
        args.AddSpellMod(SPELLVALUE_BASE_POINT0, CalculatePct(aura->GetDamage(), GetStat(STAT_STAMINA) + GetStat(STAT_INTELLECT)));

    CastSpell(this, auraId, args);
}

bool Pet::IsPetAura(Aura const* aura)
{
    Player* owner = GetOwner();

    // if the owner has that pet aura, return true
    for (PetAura const* petAura : owner->m_petAuras)
        if (petAura->GetAura(GetEntry()) == aura->GetId())
            return true;

    return false;
}

void Pet::learnSpellHighRank(uint32 spellid)
{
    learnSpell(spellid);

    if (uint32 next = sSpellMgr->GetNextSpellInChain(spellid))
        learnSpellHighRank(next);
}

void Pet::SynchronizeLevelWithOwner()
{
    Player* owner = GetOwner();

    switch (getPetType())
    {
        // always same level
        case SUMMON_PET:
            GivePetLevel(owner->GetLevel());
            break;
        // Classic 1.60 (vanilla): a tamed pet has its own level, it grows with its own experience and is never above its hunter. In three live
        // captures 146 of 188 pets of hunters below level 60 were behind their hunter (most by 1 level, one by 14), none ahead.
        // Bots are given their levels, so their pets still follow them.
        case HUNTER_PET:
            if (GetLevel() > owner->GetLevel() || owner->GetSession()->IsBot())
                GivePetLevel(owner->GetLevel());
            break;
        default:
            break;
    }
}

Player* Pet::GetOwner() const
{
    return Minion::GetOwner()->ToPlayer();
}

float Pet::GetFollowAngle() const
{
    return PetFollowPosition::FollowAngle(getPetType(), Guardian::GetFollowAngle());
}

float Pet::GetNativeObjectScale() const
{
    // Classic 1.60: no family size by level for hunter pets. The retail rule (CreatureFamily MinScale at MinScaleLevel up to MaxScale at
    // MaxScaleLevel) made low level pets small (Discord 12-10: a level 11 Mazzranache, tallstrider). Live sends ObjectScale 1 for every
    // hunter pet: 1,098 pet create blocks in 37 live captures (families 1-7, 9, 11, 12, 20, 21, 25-27, 319, levels 7-60), all 1.0.

    // a template without a scale would give the pet ObjectScale 0, which the client asserts on ("scale > FLT_EPSILON") when it draws the pet
    float const scale = Guardian::GetNativeObjectScale();
    if (!(scale > 0.01f))
    {
        TC_LOG_ERROR("entities.pet", "Pet::GetNativeObjectScale: creature {} has scale {}, using 1", GetEntry(), scale);
        return 1.0f;
    }

    return scale;
}

void Pet::SetDisplayId(uint32 modelId, bool setNative /*= false*/)
{
    Guardian::SetDisplayId(modelId, setNative);

    if (!isControlled())
        return;

    SetGroupUpdateFlag(GROUP_UPDATE_FLAG_PET_MODEL_ID);
}

void Pet::SetGroupUpdateFlag(uint32 flag)
{
    if (GetOwner()->GetGroup())
    {
        m_groupUpdateMask |= flag;
        GetOwner()->SetGroupUpdateFlag(GROUP_UPDATE_FLAG_PET);
    }
}

void Pet::ResetGroupUpdateFlag()
{
    m_groupUpdateMask = GROUP_UPDATE_FLAG_PET_NONE;
    if (GetOwner()->GetGroup())
        GetOwner()->RemoveGroupUpdateFlag(GROUP_UPDATE_FLAG_PET);
}

void Pet::LearnSpecializationSpells()
{
    std::vector<uint32> learnedSpells;

    if (std::vector<SpecializationSpellsEntry const*> const* specSpells = sDB2Manager.GetSpecializationSpells(m_petSpecialization))
    {
        for (size_t j = 0; j < specSpells->size(); ++j)
        {
            SpecializationSpellsEntry const* specSpell = specSpells->at(j);
            SpellInfo const* spellInfo = sSpellMgr->GetSpellInfo(specSpell->SpellID, DIFFICULTY_NONE);
            if (!spellInfo || spellInfo->SpellLevel > GetLevel())
                continue;

            learnedSpells.push_back(specSpell->SpellID);
        }
    }

    learnSpells(learnedSpells);
}

void Pet::RemoveSpecializationSpells(bool clearActionBar)
{
    std::vector<uint32> unlearnedSpells;

    for (uint32 i = 0; i < MAX_SPECIALIZATIONS; ++i)
    {
        if (ChrSpecializationEntry const* specialization = sDB2Manager.GetChrSpecializationByIndex(0, i))
        {
            if (std::vector<SpecializationSpellsEntry const*> const* specSpells = sDB2Manager.GetSpecializationSpells(specialization->ID))
            {
                for (size_t j = 0; j < specSpells->size(); ++j)
                {
                    SpecializationSpellsEntry const* specSpell = specSpells->at(j);
                    unlearnedSpells.push_back(specSpell->SpellID);
                }
            }
        }

        if (ChrSpecializationEntry const* specialization = sDB2Manager.GetChrSpecializationByIndex(PET_SPEC_OVERRIDE_CLASS_INDEX, i))
        {
            if (std::vector<SpecializationSpellsEntry const*> const* specSpells = sDB2Manager.GetSpecializationSpells(specialization->ID))
            {
                for (size_t j = 0; j < specSpells->size(); ++j)
                {
                    SpecializationSpellsEntry const* specSpell = specSpells->at(j);
                    unlearnedSpells.push_back(specSpell->SpellID);
                }
            }
        }
    }

    unlearnSpells(unlearnedSpells, true, clearActionBar);
}

void Pet::SetSpecialization(uint16 spec)
{
    if (m_petSpecialization == spec)
        return;

    // remove all the old spec's specalization spells, set the new spec, then add the new spec's spells
    // clearActionBars is false because we'll be updating the pet actionbar later so we don't have to do it now
    RemoveSpecializationSpells(false);
    if (!sChrSpecializationStore.LookupEntry(spec))
    {
        m_petSpecialization = 0;
        return;
    }

    m_petSpecialization = spec;
    LearnSpecializationSpells();

    // resend SMSG_PET_SPELLS_MESSAGE to remove old specialization spells from the pet action bar
    CleanupActionBar();
    GetOwner()->PetSpellInitialize();

    WorldPackets::Pet::SetPetSpecialization setPetSpecialization;
    setPetSpecialization.SpecID = m_petSpecialization;
    if (Player* o = GetOwner())
        if (WorldSession* sess = o->GetSession())
            sess->SendPacket(setPetSpecialization.Write());
}

std::string Pet::GenerateActionBarData() const
{
    std::ostringstream ss;

    for (uint32 i = ACTION_BAR_INDEX_START; i < ACTION_BAR_INDEX_END; ++i)
    {
        ss << uint32(m_charmInfo->GetActionBarEntry(i)->GetType()) << ' '
           << uint32(m_charmInfo->GetActionBarEntry(i)->GetAction()) << ' ';
    }

    return ss.str();
}

std::string Pet::GetDebugInfo() const
{
    std::stringstream sstr;
    sstr << Guardian::GetDebugInfo() << "\n"
        << std::boolalpha
        << "PetType: " << std::to_string(getPetType()) << " "
        << "PetNumber: " << m_charmInfo->GetPetNumber();
    return sstr.str();
}
