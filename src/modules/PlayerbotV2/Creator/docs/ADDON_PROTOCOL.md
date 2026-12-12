# ForeverBot Creator - Add-on protocol (PBC)

Frames use the existing PBC framing `1|seqHex|idx|tot|MTYPE|payload`; fields are `|`-separated and escaped
(`|` -> `\p`, `\` -> `\\`). All messages are answered only when `Playerbot.Creator.Enable` and
`Playerbot.Creator.Addon.Enable` are both 1; otherwise the response carries `FEATURE_DISABLED`.

| Request | Response |
|---|---|
| `CREATOR_CAPS_REQ` | `CREATOR_CAPS_RESP\|on\|backend\|capsHex\|create,surname,rename,customize,randomize\|owned\|maxOwned\|costs(5, copper)\|createCooldownLeft\|surnamesEnabled` |
| `CREATOR_OPTIONS_REQ[\|race\|gender\|class]` | `CREATOR_OPTIONS_RESP\|race:cls.cls;...\|cls:t.h.d;...\|optionName:choices;...\|displayId\|primaries\|secondaries` (appearance and a display id for the 3D preview only for a creatable pair). Every race is listed; one of the other faction ends in `!` (shown grayed out, not creatable for this character); the roles list covers the own faction's classes only. `primaries`: the primary professions this realm lets a player choose (`skill.skill...`, `Creator/CreatorProfessions.h`: 9 on a Classic realm, 11 with Jewelcrafting and Inscription elsewhere); `secondaries`: the secondary professions every new bot gets anyway (`185.356.129` on Classic, `185.356` elsewhere). An older server sends neither: the add-on then hides the choice |
| `CREATOR_PREVIEW_REQ\|race\|gender\|class\|look n,n,... (0 random)` | `CREATOR_PREVIEW_RESP\|displayId\|exactId`: displayId is the textured NPC display of the same body that shows most of the chosen values, never one baked with a choice the race cannot take (`BotCharacterFactory::PreviewDisplay`). exactId is the exact look as a display made for this client only: its CreatureDisplayInfo, CreatureDisplayInfoExtra, and CreatureDisplayInfoOption rows (no clothes: the client draws item textures on such a display only in part) come as one `SMSG_HOTFIX_CONNECT` push just before (a plain `SMSG_DB_REPLY` only reaches the client cache, read at the next login), and `CMSG_DB_QUERY_BULK` for them is answered from `PrivateDbRecords` (`BotCharacterFactory::ExactPreviewDisplay`). Ids from 1 900 000 000, below 2^31, new ones every request |
| `CREATOR_NAMECHECK_REQ\|name` | `CREATOR_NAMECHECK_RESP\|code\|message` |
| `CREATOR_CREATE_REQ\|reqId\|name\|surname\|race\|class\|role(0 tank,1 healer,2 dps)\|gender(0/1)\|spec\|look[\|professions]` | `CREATOR_CREATE_RESP\|reqId\|code\|state\|guidLow\|cost\|message` |
| `CREATOR_RENAME_REQ\|reqId\|companion\|newName` | `CREATOR_RENAME_RESP\|reqId\|code\|state\|message` |
| `CREATOR_SURNAME_REQ\|reqId\|companion\|surname ('' clears)` | `CREATOR_SURNAME_RESP\|reqId\|code\|state\|message` |
| `CREATOR_LOOK_REQ\|reqId\|companion\|random or n,n,...` | `CREATOR_LOOK_RESP\|reqId\|code\|state\|message` |

`code` is one of the error codes in `CreatorRules.h` (`OK`, `INVALID_NAME`, `NAME_UNAVAILABLE`, `COOLDOWN_ACTIVE`,
`DUPLICATE_REQUEST`, ...). `state`: `rejected`, `persisting`, `ready`, `offline`, `failed`. The final outcome of a
`persisting` creation arrives as a system chat message.

`professions` (optional 10th field): up to two primary profession skill lines, dot separated (`186.164`); empty or missing =
automatic (the setup pipeline's class pairing, as before). The server refuses with `INVALID_PROFESSION` anything but up to
two different primaries of `primaries` (`ProfessionChoiceValid`). The chosen apprentice spells are learned in
`BotCharacterFactory` before the first save (no database change: they are the character's own spell and skill rows); the setup
pipeline keeps them, fills a free slot from the class pairing and gives the tools and starter recipes from the same table.

The window for these messages is the ForeverBot Creator in the **ForeverBots Panel** (by Tempritscher, not part of this
repository: `ForeverBotsPanel_Creator.lua`). It sends through the panel's own PBC line and opens from the **New Bot** button of
the panel's bot window; the 3D preview shows the `displayId` model, and after a creation the real bot once it is in the group.
