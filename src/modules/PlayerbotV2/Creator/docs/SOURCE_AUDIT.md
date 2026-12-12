# ForeverBot Creator - Source audit

Symbols the Creator relies on, checked in this repository:

| Symbol | Where |
|---|---|
| `BotCharacterFactory::Create`, `BotAccountMgr::AcquireSlot` | `Fleet/BotCharacterFactory.*`, `Fleet/BotAccountMgr.*` |
| `OwnerRegistry::SetOwner / SetDeclaredRole / SetStoredSpec / BotsOwnedBy` | `Fleet/OwnerRegistry.*` |
| `BotIdentityRegistry` mark / unmark / is_bot | `Fleet/BotIdentityRegistry.*` |
| `BotPopulationManager::QueueCompanionSetup`, `BotSessionMgr::LoginBot` | `Fleet/`, `Session/` |
| `Fleet::Hiring()` (`MustHire`, `IsLoaned`, new `IsHired`) | `HireHooks.h`, `Hire/HireModule.cpp` |
| `CharacterDatabase.AsyncCommitTransaction`, `TransactionCallback::AfterComplete`, `AsyncCallbackProcessor` | core database layer |
| `CHAR_UPD_NAME_BY_GUID`, `CHAR_DEL_CHAR_DECLINED_NAME`, `CHAR_UPD_CHAR_SURNAME`, `CHAR_DEL_CHARACTER_CUSTOMIZATIONS`, `CHAR_INS_CHARACTER_CUSTOMIZATION`, `CHAR_SEL_CHECK_NAME` | `CharacterDatabase.h` |
| `CharacterCache::UpdateCharacterData / UpdateCharacterSurname / AreSurnamesEnabled` | `src/server/game/Cache/CharacterCache.h` |
| `ObjectMgr::CheckPlayerName`, reserved names | `ObjectMgr.h` |
| DB2 `ChrCustomizationReq`, allowed customizations | `Fleet/BotCustomizationRoll.h`, factory |
| PBC framing helpers `Escape`, `SplitPipes`, `SendFields` | `Session/AddonControl.cpp` |

Pre-existing defect fixed on the way: `BotNamePool::Release` could push a name that was never handed out back into its
bucket (duplicate entries); it now only releases names handed out by `Acquire`.
