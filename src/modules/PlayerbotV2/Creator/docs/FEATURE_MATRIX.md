# ForeverBot Creator - Feature matrix

| Feature | Status |
|---|---|
| `.bot create` (name, race, class, gender, role, spec, surname, look) | Implemented |
| `.bot namecheck / rename / surname / appearance / randomize` | Implemented |
| `.playerbot creator help / inspect / audit / stats / reload / transfer` | Implemented |
| Config switches, limits, cooldowns (persistent), costs with refund | Implemented |
| Audit table + retention | Implemented |
| Async persistence + login guard | Implemented |
| Add-on protocol `CREATOR_*` (server side) | Implemented |
| Creator window | In the ForeverBots Panel (outside this repository), with 3D preview of race and gender; create only, rename / surname / look of existing bots via commands |
| Granular RBAC permissions | Blocked (core `RBAC.h` is being changed on another branch) |
| Personality, templates, party presets | Not implemented (later phase) |
| TortoiseBots backend | Not implemented (no source available; interface only) |
| Gender / race / faction change, `CustomName` | Not implemented |
| Localised messages | No - English only |
| Group frame name refresh after rename | Stale until the companion rejoins the group |
