# ForeverBot Creator - Testing

Unit tests (Catch2, `tests/game/ClassicBotCreatorRules.cpp`, tag `[botcreator]`; `tests/game/ClassicBotCustomizationRoll.cpp`,
tag `[botcustomization]`):

```
tests.exe "[botcreator],[botcustomization]"
```

They cover argument parsing, look lists, UTF-8 and surname rules, error codes, rate limiter, replay guard, cost and
limit math, and the DB2-independent customization picker.

Not covered by unit tests (needs a running realm): database writes, name races, summoning, add-on round trips,
appearance numbering compared with the client's character screen. Suggested manual checks:

1. Enable `Playerbot.Creator.Enable = 1`, restart, confirm migration 75 applied.
2. `.bot create` without arguments -> faction race/class list.
3. Create, rename, surname, appearance set / randomize; check `characters`, `character_customizations`, audit rows.
4. Try another account's companion name -> `BOT_NOT_FOUND`.
5. Cooldown, cost and limit refusals; refund on a forced failure.
