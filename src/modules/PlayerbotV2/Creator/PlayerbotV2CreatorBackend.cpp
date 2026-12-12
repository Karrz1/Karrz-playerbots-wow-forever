// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
#include "PlayerbotV2CreatorBackend.h"

#include "../Fleet/BotAccountMgr.h"
#include "../Fleet/BotCharacterFactory.h"
#include "../Fleet/BotIdentityRegistry.h"
#include "../Fleet/BotPopulationManager.h"
#include "../Fleet/OwnerRegistry.h"
#include "../HireHooks.h"
#include "../Services.h"
#include "../Session/BotSessionMgr.h"

#include "CharacterCache.h"
#include "DatabaseEnv.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"

namespace Playerbot::V2::Creator
{

uint32 PlayerbotV2CreatorBackend::Capabilities() const
{
    return CapCreateCompanion | CapRenameCompanion | CapSurname | CapUpdateAppearance | CapOwnedCompanions | CapCreationOptions
         | CapTransfer;
}

bool PlayerbotV2CreatorBackend::Ready() const
{
    return ::Playerbot::Services::Initialized();
}

bool PlayerbotV2CreatorBackend::CreateCompanion(WorldSession* ownerSession, uint32 ownerAccount, uint64 ownerCharacter,
    CreateSpec const& spec, std::function<void(bool stored)> onStored, ObjectGuid& guid, Error& error, std::string& why)
{
    BotCharacterFactory::CreateOptions options;
    options.customization = spec.look;
    options.professions = spec.professions;
    options.nameFromPool = false;   // typed by the player: never bound to or released into BotNamePool
    options.onCommitted = std::move(onStored);

    BotCharacterFactory::Result const r =
        BotCharacterFactory::Create(ownerSession, spec.name, spec.race, spec.cls, spec.gender, spec.surname, options);
    if (!r.ok)
    {
        error = r.poolExhausted ? Error::PoolLimitReached : Error::CreationFailed;
        why = r.reason;
        return false;
    }
    guid = r.guid;

    // Ownership and the chosen role are registered at once (the registry writes immediately), so the companion is the
    // owner's even when the owner logs out before the character row is confirmed.
    BotId const id = guid.GetCounter();
    ::Playerbot::Services::Owners().SetOwner(id, ownerAccount, ownerCharacter);
    ::Playerbot::Services::Owners().SetDeclaredRole(id, ::Playerbot::Role(spec.role));
    if (spec.spec)
        ::Playerbot::Services::Owners().SetStoredSpec(id, spec.spec);
    return true;
}

void PlayerbotV2CreatorBackend::ForgetFailedCompanion(ObjectGuid guid, std::string const& name, uint32 botAccount)
{
    BotId const id = guid.GetCounter();
    ::Playerbot::Services::Owners().ClearOwner(id);
    ::Playerbot::Services::Lifecycle().unmark_as_bot(id);
    if (botAccount)
        ::Playerbot::Services::Accounts().note_character_removed(botAccount);
    sCharacterCache->DeleteCharacterCacheEntry(guid, name);
}

bool PlayerbotV2CreatorBackend::CallCompanion(Player* owner, ObjectGuid guid, uint8 role, std::string& why)
{
    ::Playerbot::Services::Population().QueueCompanionSetup(guid.GetCounter(), owner->GetGUID().GetCounter(), role);
    auto const login = ::Playerbot::Services::SessionMgr().LoginBot(guid);
    if (!login.ok)
    {
        why = login.reason;
        return false;
    }
    return true;
}

bool PlayerbotV2CreatorBackend::Describe(ObjectGuid guid, CompanionInfo& out) const
{
    CharacterCacheEntry const* entry = sCharacterCache->GetCharacterCacheByGuid(guid);
    if (!entry)
        return false;
    BotId const id = guid.GetCounter();
    OwnerBinding const owner = ::Playerbot::Services::Owners().GetOwner(id);
    out.guid = guid;
    out.name = entry->Name;
    out.surname = entry->Surname;
    out.race = entry->Race;
    out.cls = entry->Class;
    out.gender = uint8(entry->Sex);
    out.level = entry->Level;
    out.ownerAccount = owner.account_id;
    out.ownerCharacter = owner.player_guid;
    out.persistent = ::Playerbot::Services::Lifecycle().is_bot(id) && ::Playerbot::Services::Accounts().is_pool_account(entry->AccountId);
    out.loaned = Fleet::Hiring().IsLoaned(id);
    out.hired = Fleet::Hiring().IsHired(id);
    out.online = ObjectAccessor::FindConnectedPlayer(guid) != nullptr || ::Playerbot::Services::SessionMgr().IsHeadless(guid);
    return true;
}

std::vector<ObjectGuid> PlayerbotV2CreatorBackend::OwnedCompanions(uint32 account) const
{
    std::vector<ObjectGuid> out;
    for (BotId id : ::Playerbot::Services::Owners().BotsOwnedBy(account))
        if (::Playerbot::Services::Lifecycle().is_bot(id))
            out.push_back(ObjectGuid::Create<HighGuid::Player>(id));
    return out;
}

void PlayerbotV2CreatorBackend::Commit(CharacterDatabaseTransaction trans, std::function<void(bool stored)> onStored)
{
    commits_.AddCallback(CharacterDatabase.AsyncCommitTransaction(trans)).AfterComplete(std::move(onStored));
}

void PlayerbotV2CreatorBackend::Rename(ObjectGuid guid, std::string const& newName, std::function<void(bool stored)> onStored)
{
    // What the core's `.character rename <old> <new>` writes for an offline character (cs_character.cpp), in one transaction.
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHAR_DECLINED_NAME);
    stmt->setUInt64(0, guid.GetCounter());
    trans->Append(stmt);
    stmt = CharacterDatabase.GetPreparedStatement(CHAR_UPD_NAME_BY_GUID);
    stmt->setString(0, newName);
    stmt->setUInt64(1, guid.GetCounter());
    trans->Append(stmt);
    Commit(trans, std::move(onStored));
}

void PlayerbotV2CreatorBackend::SetSurname(ObjectGuid guid, std::string const& surname, std::function<void(bool stored)> onStored)
{
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_UPD_CHAR_SURNAME);
    stmt->setString(0, surname);
    stmt->setUInt64(1, guid.GetCounter());
    trans->Append(stmt);
    Commit(trans, std::move(onStored));
}

void PlayerbotV2CreatorBackend::SetAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>> const& choices,
                                              std::function<void(bool stored)> onStored)
{
    // The same rows Player::SaveToDB writes for the customizations: the old set out, the new set in, one transaction.
    CharacterDatabaseTransaction trans = CharacterDatabase.BeginTransaction();
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_DEL_CHARACTER_CUSTOMIZATIONS);
    stmt->setUInt64(0, guid.GetCounter());
    trans->Append(stmt);
    for (auto const& [optionId, choiceId] : choices)
    {
        stmt = CharacterDatabase.GetPreparedStatement(CHAR_INS_CHARACTER_CUSTOMIZATION);
        stmt->setUInt64(0, guid.GetCounter());
        stmt->setUInt32(1, optionId);
        stmt->setUInt32(2, choiceId);
        trans->Append(stmt);
    }
    Commit(trans, std::move(onStored));
}

bool PlayerbotV2CreatorBackend::CurrentAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>>& out) const
{
    out.clear();
    // A synchronous read of one offline character's rows (a player command, not a per-tick path). Only a number goes into
    // the statement.
    QueryResult r = CharacterDatabase.PQuery(
        "SELECT chrCustomizationOptionID, chrCustomizationChoiceID FROM character_customizations WHERE guid = {} ORDER BY chrCustomizationOptionID",
        guid.GetCounter());
    if (!r)
        return true;
    do
    {
        Field* f = r->Fetch();
        out.emplace_back(f[0].GetUInt32(), f[1].GetUInt32());
    } while (r->NextRow());
    return true;
}

void PlayerbotV2CreatorBackend::SetOwner(ObjectGuid guid, uint32 account, uint64 character)
{
    ::Playerbot::Services::Owners().SetOwner(guid.GetCounter(), account, character);
}

void PlayerbotV2CreatorBackend::Update()
{
    commits_.ProcessReadyCallbacks();
    BotCharacterFactory::ProcessCommitCallbacks();
}

} // namespace Playerbot::V2::Creator
