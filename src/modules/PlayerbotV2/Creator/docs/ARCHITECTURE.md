# ForeverBot Creator - Architecture

```
 .bot create / rename / ...      CREATOR_* add-on frames         .playerbot creator ...
 (Commands/cs_playerbot_v2.cpp)  (Session/AddonControl.cpp)      (GM)
              \                         |                         /
               +------------ BotCreatorService (world thread) ---+
                 feature switch -> session -> rate limit -> ownership -> validation
                 -> limits / hire policy / group+instance -> cooldown -> cost -> backend -> audit
                                        |
                              BotCreatorBackend (interface)
                                        |
                         PlayerbotV2CreatorBackend
       BotCharacterFactory::Create (pool account slot, DB2-checked customizations, async commit)
       OwnerRegistry (owner, declared role, stored spec)  BotPopulationManager / BotSessionMgr (summon)
```

## Threading and persistence

* Everything runs on the world thread. Database writes use `CharacterDatabase.AsyncCommitTransaction`; their
  `AfterComplete` callbacks are drained in `BotCreatorService::Update()` (called from `OnWorldUpdate`) via the backend's
  own `AsyncCallbackProcessor<TransactionCallback>` and `BotCharacterFactory::ProcessCommitCallbacks()`.
* While a write for a companion is in flight its GUID is in `pending_`; `BotSessionMgr::LoginBot` refuses to log it in
  (`IsMutationPending`), so a login can never load stale rows.
* Names: validated with the core `ObjectMgr::CheckPlayerName`, reserved names, `CharacterCache` and
  `CHAR_SEL_CHECK_NAME`; the new name is put into `CharacterCache` immediately (so a second request on the same tick is
  refused) and reverted if the write fails. The `characters.name` UNIQUE index is the final guarantee.
* Creation: the factory is called with `nameFromPool = false` (the player's own name, never a pool name). On commit the
  companion is summoned if the owner is online; on failure the service compensates (owner record, identity mark,
  refund, cooldown).

## Ownership

Targets are resolved by name **among the caller's own companions** (OwnerRegistry by account) and re-checked by GUID.
A name that belongs to someone else's bot answers `BOT_NOT_FOUND` (no information leak) and is audited as `NOT_OWNER`.

## Hire system

`HireHooks::IsHired` was added (HireModule overrides it). In hire mode (`MustHire`) creation is refused
(`HIRE_RESTRICTED`); hired companions cannot be changed unless `Playerbot.Creator.AllowHiredCustomization = 1`.

## Extension points

`BotCreatorBackend` + `Capability` flags. Only the PlayerbotV2 backend exists. A TortoiseBots backend was **not**
written: its source is not available in this repository, and the spec forbids inventing its API.
