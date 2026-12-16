// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
//
// PlayerbotV2CreatorBackend: the Creator's backend over this module's own systems, reused unchanged:
//   * BotCharacterFactory::Create         the character, on a bot pool account (BotAccountMgr)
//   * OwnerRegistry                       ownership (playerbot_v2_character.owner_account_id / owner_player_guid),
//                                         declared role and stored spec
//   * BotPopulationManager::QueueCompanionSetup + BotSessionMgr::LoginBot
//                                         the companion setup every `.bot add` companion gets (level, spells, talents,
//                                         gear, group)
//   * the core's character statements     CHAR_UPD_NAME_BY_GUID, CHAR_DEL_CHAR_DECLINED_NAME, CHAR_UPD_CHAR_SURNAME,
//                                         CHAR_DEL_CHARACTER_CUSTOMIZATIONS, CHAR_INS_CHARACTER_CUSTOMIZATION
//   * CharacterCache                      name, surname and the name index
#pragma once

#include "BotCreatorBackend.h"

#include "AsyncCallbackProcessor.h"
#include "DatabaseEnvFwd.h"
#include "Transaction.h"

namespace Playerbot::V2::Creator
{

class PlayerbotV2CreatorBackend final : public BotCreatorBackend
{
public:
    char const* Name() const override { return "PlayerbotV2"; }
    uint32 Capabilities() const override;
    bool Ready() const override;

    bool CreateCompanion(WorldSession* ownerSession, uint32 ownerAccount, uint64 ownerCharacter, CreateSpec const& spec,
                         std::function<void(bool stored)> onStored, ObjectGuid& guid, Error& error, std::string& why) override;
    void ForgetFailedCompanion(ObjectGuid guid, std::string const& name, uint32 botAccount) override;
    bool CallCompanion(Player* owner, ObjectGuid guid, uint8 role, std::string& why) override;

    bool Describe(ObjectGuid guid, CompanionInfo& out) const override;
    std::vector<ObjectGuid> OwnedCompanions(uint32 account) const override;

    void Rename(ObjectGuid guid, std::string const& newName, std::function<void(bool stored)> onStored) override;
    void SetSurname(ObjectGuid guid, std::string const& surname, std::function<void(bool stored)> onStored) override;
    void SetAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>> const& choices,
                       std::function<void(bool stored)> onStored) override;
    bool CurrentAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>>& out) const override;

    void SetOwner(ObjectGuid guid, uint32 account, uint64 character) override;

    void Update() override;

private:
    void Commit(CharacterDatabaseTransaction trans, std::function<void(bool stored)> onStored);

    AsyncCallbackProcessor<TransactionCallback> commits_;
};

} // namespace Playerbot::V2::Creator
