# TortoiseBots Forever Manager: addon ↔ server protocol

> [!NOTE]
> **The TortoiseBotsForever server speaks this protocol now** (`TBM:VERBS`, `TBM:CAPS`, the `TBM:ORDER*` streams and
> the `order` verb). Older builds without it still run in bridge mode: see "Bridge mode" in `PORT-NOTES.md`.

This is the wire contract between **TortoiseBotsForeverManager** (this addon) and the server module. It is the same
as TortoiseBotsManager 2.4.1, so the server side can reuse the TortoiseBots command layer unchanged. Only the
client API underneath changed (see `PORT-NOTES.md`).

Direction follows the player: **C→S** is the addon asking, **S→C** is the module answering.

## 1. Transport

| | |
|---|---|
| Addon-message prefix | `TBM` (`C.ADDON_PREFIX`) |
| Addon channel | `PARTY` (`C.ADDON_TRANSPORT`) after `TBM:TRANSPORT\|party`, or `WHISPER` to the player's own name after `TBM:TRANSPORT\|whisper` |
| Chat fallback | `.bot <verb> [args]` via `SendChatMessage`, until the server advertises the addon channel (or when it answers `none`) |
| Addon-message payload | the command **without** the `.bot ` prefix: `<verb> [args]` |

- The client asks for the handshake with a `roster` request as a `TBM` addon-message **whisper to the
  player's own name** (solo or grouped); the module answers that. The module also answers with
  `TBM:TRANSPORT|party` (a non-battleground group) or `TBM:TRANSPORT|whisper` (solo or a battleground
  with no pre-battleground group). From then on commands travel as addon messages on `PARTY`, or as
  `WHISPER` addon messages to `UnitName("player")` on the whisper transport, while the module mirrors
  its chat replies onto the same addon channel. Both transports carry every addon verb, including
  `inv`/`inventory`/`item`, `professions`, `order` and `lootlog`. A `TBM:TRANSPORT|none` (or another
  channel) switches the addon back to chat (`.bot …`).
- The addon sends the handshake on load/login, on `PLAYER_ENTERING_WORLD` (including loading
  screens), on debounced `GROUP_ROSTER_UPDATE`, and when `TBM:VERSION` or `TBM:PROTO` changes.
  Unanswered requests retry after 2 s, 5 s, 15 s, then every 60 s until `TBM:VERBS` and
  `TBM:CAPS` commit; a commit stops the retries. A VERSION/PROTO change or an unanswered
  periodic roster check restarts the cycle. The status line shows "Connecting to server…",
  then "Server not answering" after the 15 s step; `/tbfm sync` (or the Sync button)
  re-runs the handshake and `/tbfm debug handshake` shows the last request, reply, counts
  and state.
- Replies that arrive as addon messages are parsed exactly like the system-chat lines:
  `<prefix>`, `<text>`, `<channel>`, `<sender>` → `OnAddonMessage`. On modern clients the
  event is `CHAT_MSG_ADDON` with `(prefix, text, channel, senderName, senderGUID, isPing, isZone)`.
- Chat-sent commands are hidden locally (`.bot …`, `TBM:…`, the module's stock replies);
  failures and non-protocol lines stay visible.
- Addon messages are throttled by the client (about ten at once, then one per second).
  The port retries a line refused with result code 3 (`AddonMessageThrottle`) or 8
  (`ChannelThrottle`) once per second, five times, and traces the give-up in `/tbfm trace`.
- The addon throttles itself: one request per `C.SEND_DELAY` = 0.35 s, rest queued in order.

## 2. Field conventions

- Fields are separated by `|`; the first field is `TBM:<TYPE>`.
- `-` (or an empty field) means "none/unknown" unless a type says otherwise (`inf` for the
  order time limit, `0/0` for an empty run).
- Lists inside one field use `,` (state keys, capabilities, marks), `+` (known spell
  names), `;` (item/reagent rows) and `:` (numbers inside those rows). Values may contain
  spaces but never `|`.
- Numbers are decimal; ids are the game's entry ids.
- A stream (`*_BEGIN … *_END`) is committed only when its promised count matches; a
  mismatch is reported and the stream discarded. A mismatched `TBM:VERBS` stream is logged
  in the addon's debug output and the handshake retries. Extra trailing fields are ignored,
  so a newer module can append fields without breaking older addons.

## 3. Handshake and capability lines

| S→C line | Fields | Meaning |
|---|---|---|
| `TBM:TRANSPORT|<channel>` | `party`, `whisper`, `none` or another channel name | Use addon messages on `PARTY` / on a `WHISPER` to self / go back to chat |
| `TBM:PROTO|<protocol>|<minAddonProtocol>` | int, int | Module protocol level and the oldest addon protocol it accepts |
| `TBM:VERSION|<version>` | e.g. `v2.4.1`, or a dated build id | Module version (semantic = shown in the header) |
| `TBM:CAPS|<cap>[,<cap>]…` | capability tokens | Features the module offers; each line replaces the whole set |
| `TBM:VERBS_BEGIN|<n>` / `TBM:VERBS|<tok>,…` / `TBM:VERBS_END` | token count, chunks | Native verbs the module answers; committed on END when the count matches |
| `TBM:LATEST|<moduleVersion>\|<addonVersion>` | versions or `-` | Newest releases known to the module; drives the update hint |

Capability tokens the addon gates on: `pull-seconds`, `engage`, `flee`, `inventory`, `claimed-roster`,
`guild-orders`, `guild-order-farm`, `guild-order-farm-nodes`, `guild-order-nobuy`, `guild-order-steps`, `dungeon-run`, `loot-log`, `downtime`, `choice`,
`focus-mark`, `blessing`, `blessing-player`, `professions`, `armory`, `use-object`, `hiring`, `hire-anywhere`,
`hire-raid`, `dungeon-teleport` (`behavior` is advertised but not gated on). Farm orders are offered only while the server sends `guild-order-farm`; with `guild-order-farm-nodes` as well, the Farm window offers only the Herbs and Ore filters. An unknown token is ignored. Once `TBM:CAPS` and `TBM:VERBS` commit, each control follows the server's advertised verbs; the legacy `.tb`
GM bridge is only available to an explicit GM (the server advertises the `tb-gm` cap only to a GM; the Classic client has no API for it) and, after the handshake, only when `TBM:CAPS` includes `tb-gm`.

## 4. Commands (C→S)

Everything after `.bot ` on chat is sent verbatim as the addon-message payload. Replies
are listed with each command; `ACK`/`ERR` mean `TBM:ACTION_ACK|…` / `TBM:ACTION_ERR|…`.

### Lifecycle / roster
| Command | Reply |
|---|---|
| `roster`, `list` | `TBM:TRANSPORT`, `PROTO`, `VERSION`, `VERBS_*`, `CAPS`, roster stream, `TBM:BOTSTATE_*` trailer |
| `alts` | `TBM:ALTSUM|…` lines + `TBM:ALTSUM_END|<count>` |
| `invite <Bot>` | `ACK invite …` and/or the stock "Invitation sent" chat line |
| `summon <Bot>` | `ACK summon …` / the stock "Summoning …" line |
| `help` | `Bot commands: …` (hidden; proves the module is present) |

### Party actions and switches
| Command | Reply |
|---|---|
| `action <intent> [<Bot>]` | `ACK <intent>|<party\|bot:Name>|<n>|<detail>`, `ERR <intent>|<code>|<message>` |
| `behavior <Bot>` | `TBM:BOTSTATE_BEGIN|1`, `TBM:BOTSTATE|<bot>|<k=v,…>`, `TBM:BOTSTATE_END`, `ACK behavior` |
| `behavior party <key> <on\|off>` | `ACK behavior|party|<n>|<key>=<on\|off>` |
| `strategy <token>` / `strategy ±feature` | `ACK strategy …`, the "Strategy change … applied" line |
| `formation <scope> <name>` | `ACK formation …` ("formation set to …") |
| `role <scope> <role>` | `ACK role …` |
| `totem <Bot> status` | `TBM:TOTEM|<bot>|earth=…,fire=…,water=…,air=…,mode=<auto\|prepull\|manual>[,known=a+b]` |
| `totem <Bot> set <four names,>` | `ACK totem set …`, `ERR totem set …` |
| `totem party drop` | `ACK totem drop …` |
| `blessing <scope> status` | `TBM:BLESSING|<bot>|warrior=…,paladin=…,druid=…,known=…` (one line per paladin) |
| `choice <Bot> <kind> status` | `TBM:CHOICE|<bot>|<kind>=<value\|auto>,known=v+v` |
| `service <Bot>` | `TBM:SERVICE|<bot>|<food>|<water>|<healthstone>|<portals>` |
| `hire <class> [race] [male\|female] [role\|spec] [t0..t7] [level=<n>]` | `ACK hire|bot:<Name>|1|tier <n>, fee <copper> copper`, `ERR hire|<code>|<message>`; the tab shows on `hiring` and explains flags if `hire-anywhere` is off |
| `hire info` | `TBM:HIRE_INFO|<maxCompanions>|<free 0/1>|<feesEnabled 0/1>|<highestUnlockedTier>|<raidsEnabled 0/1>|<default20>|<default40>|<spread>` |
| `hire raid <composition> [tier] [level=<n>]` | `TBM:HIRE_RAID_STEP|<n>|<planned>|<class>|<role>|<spec>|<ok/err>|<reason>` per slot, ending with `TBM:HIRE_RAID|<ok/partial/refused>|<hired>|<planned>|<t>|<h>|<d>|<tier>|<fee>|<stopped>` |
| `hire raid quote <composition> [tier] [level=<n>]` | `TBM:HIRE_RAID_QUOTE|<planned>|<feeCopper>|<free 0/1>|<reason>` (no hiring, no charge) |
| `hire raid stop` | Stops the running raid hire queue and emits the final `TBM:HIRE_RAID|partial|...` line |
| `repair`, `sell`, `learn`, `rest`, `ready`, `rebuff`, `release`, `downtime`, `autogear <Bot>`, `maintenance <Bot>` | `ACK`/`ERR` (buttons; same words as the server commands) |

### Dungeon teleport
Requires a group of at least 5 online members (party or raid) with 1 tank, 1 healer and 3 damage dealers;
GMs are exempt. The server advertises `dungeon-teleport` in `TBM:CAPS` and its `features` row, and the Party tab's
**Dungeon** button opens the cached list (hidden while the feature is off; disabled with a reason in combat,
dead, on a taxi, or below 5 group members).

| Command | Reply |
|---|---|
| `dungeon list` | one line per dungeon: `TortoiseBots: dungeon list: <key> <minLevel> <maxLevel> <kind> <dest> <Name>`, then `TortoiseBots: dungeon: ok <n> dungeons` |
| `dungeon <key>` | `TortoiseBots: dungeon <key>: ok started; <Name>, <n> bot(s) follow` (more text may follow), or `TortoiseBots: dungeon: refused <code>: <text>` |

### Bot panel
| Command | Reply |
|---|---|
| `inv <Bot>` | `TBM:INV_BEGIN|<bot>|<copper>`, `TBM:INV_EQ|…`, `TBM:INV_ITEM|…`, `TBM:INV_END|<bot>|<free>|<total>` |
| `professions <Bot>` | `TBM:PROF_BEGIN|<bot>`, `TBM:PROF|…`, `TBM:RECIPE|…`, `TBM:RECIPE_MISSING|…`, `TBM:PROF_END|<bot>|<recipes>[|<missing>]` |
| `armory [<Bot>]` | `TBM:ARMORY_BEGIN|<n>`, one `TBM:ARMORY|…` plus its `TBM:ARMORY_EQ|…` strip per bot, `TBM:ARMORY_END|<n>`; `ACK armory\|roster\|<n>\|-` on the addon channel |
| `item <Bot> equip <bag> <slot>`, `item <Bot> unequip <slot>`, `item <Bot> use <bag> <slot>`, `item <Bot> trade` | `ACK item …`, refreshed `INV_*` snapshot |
| `command <Bot> <verb> [args]` | stock chat replies (whisper mirror via `ACK`), e.g. bank/mail/spells/pet |

### Guild orders
| Command | Reply |
|---|---|
| `order list` | `TBM:ORDER_ACCESS|…`, `TBM:ORDER_BEGIN|<n>`, `TBM:ORDER|…` rows, `TBM:ORDER_END` |
| `order search <Bot> <farm\|buy\|craft> [cat=<c>] <text>` / `order search <Bot> enchant <text>` | `TBM:ORDER_ITEMS_*` or `TBM:ORDER_ENCHANTS_*` stream |
| `order <Bot> <farm\|buy\|craft> <itemId> <n> [hours\|inf] [keep] [gold=<copper>] [bring=<ids>]` | `ACK order\|bot:<Bot>\|1\|<verb>`, `ERR order\|<code>\|<message>` |
| `order <Bot> enchant <spellId> [hours\|inf] [gold=<copper>] [bring=<ids>]` / `order <Bot> preview …` | same `ACK order …` |
| `order <Bot> cancel` / `remove` | `ACK order …` |
| `order <Bot> steps` | `TBM:ORDER_STEPS_BEGIN|<bot>|<n>|<dropped>`, `TBM:ORDER_STEP|…`, `TBM:ORDER_STEPS_END|<bot>` |
| `order access` / `order rank <i>` / `order reassign <sub> <new>` | `ACK order …` + `TBM:ORDER_ACCESS|…` |
| `order <Bot> meet` | `ACK order|bot:<Bot>|1|meet coming\|meet later\|meet gathering` |

### Dungeon teleport replies
```
TortoiseBots: dungeon list: <key> <minLevel> <maxLevel> <dungeon|raid> <stone|entrance> <Name with spaces>
TortoiseBots: dungeon: ok <n> dungeons
TortoiseBots: dungeon <key>: ok started; <Name>, <n> bot(s) follow
TortoiseBots: dungeon: refused <code>: <text>
```
Refusal codes include `usage`, `unknown-dungeon`, `disabled`, `in-combat`, `dead`, `in-flight`,
`teleporting`, `in-battleground`, `in-instance`, `on-cooldown`, `no-destination`, `teleport-refused`,
`group-too-small` and `group-roles`; the addon shows `<text>` in the status line.

### Loot history, run leader, server info
| Command | Reply |
|---|---|
| `lootlog` / `lootlog <cursor>` | `TBM:LOOT_BEGIN|<n>|<nextCursor>`, `TBM:LOOT|…`, `TBM:LOOT_END|<nextCursor>` |
| `run list` | `Dungeon plans: …` chat line + `ACK run list|plans|<n>|-` |
| `run start …`, `run pause`, `run resume`, `run skip`, `run stop [reason]`, `run here`, `run status` | `TBM:RUN|…`, `ACK`/`ERR run …` |
| `commander bind party <lead>`, `commander bind <lead> raid`, `commander unbind`, `commander status`, `cmd enter near` | `ACK`/`ERR commander …`, `TBM:RAID_LAYOUT|…` |
| `features` | `Server features: …` chat line + one `TBM:FEATURE|<key>|<value>|<label>` per switch |
| `features all <text>` | `Config: N keys match …` + `TBM:CONFIG_BEGIN|<matches>`, `TBM:CONFIG|<key>|<value>`, `TBM:CONFIG_END|<shown>|<matches>` |

## 5. Replies (S→C)

### Roster and guild bots
```
TBM:ROSTER_BEGIN|<n>
TBM:ROSTER|<guid>|<name>|<classId>|<serverState>|<group 0|1>|<location>|<ccMark|->|<className>
TBM:ALTBOTS|<Name1,Name2>        (optional; owned alts playing on their own)
TBM:ROSTER_END
TBM:CLAIMED_BEGIN|<n>
TBM:CLAIMED|<guid>|<name>|<classId>|<level>|<serverState>|<group 0|1>|<location>|<gearLocked 0|1>|<profs|->|<alt 0|1>|<className>
TBM:CLAIMED_END
TBM:CC_ASSIGN_BEGIN|<n>
TBM:CC_ASSIGN|<Name>|<mark>
TBM:CC_ASSIGN_END
```
`<serverState>` is a lifecycle word (`online`, `starting`, `offline`, …). `<profs>` is
`skillId:value;…` or `-`. Rows are unique by name; a rejected row drops the whole stream.

### Alt summary
```
TBM:ALTSUM|<name>|<text>          (text is a whole sentence, may contain item links)
TBM:ALTSUM_END|<count>
```

### Bot panel
```
TBM:BOTSTATE_BEGIN|<n> |  TBM:BOTSTATE|<bot>|<key>=<value>[,<key>=<value>] |  TBM:BOTSTATE_END
TBM:INV_BEGIN|<bot>|<copper>
TBM:INV_EQ|<slot>|<itemId>|<durability>|<maxDurability>[|<slots>]
TBM:INV_ITEM|<bag>|<slot>|<itemId>|<count>|<flags>
TBM:INV_END|<bot>|<free>|<total>
TBM:PROF_BEGIN|<bot>
TBM:PROF|<skillId>|<value>|<max>
TBM:RECIPE|<skillId>|<spellId>|<itemId|0>|<orange>|<yellow>|<green>|<grey>[|<order>]
TBM:RECIPE_MISSING|<skillId>|<spellId>|<itemId|0>|<reqSkill>|<recipeItemId|0>
TBM:PROF_END|<bot>|<recipeCount>[|<missingCount>]
TBM:ARMORY_BEGIN|<n>
TBM:ARMORY|<name>|<classId>|<level>|<online>|<inGroup>|<role>|<spec>|<avgIlvl>|
           <meleeHit>|<rangedHit>|<spellHit>|<defense>|<fire>+<nature>+<frost>+<shadow>+<arcane>|<hitCap>|<defCap>|<stats>
TBM:ARMORY_EQ|<name>|<part>/<parts>|<slot>:<itemId>:<enchantId>:<miss>:<quality>,…
TBM:ARMORY_END|<n>
TBM:SERVICE|<bot>|<food 0|1>|<water 0|1>|<healthstone 0|1>|<portal spellId:city,…|->
TBM:TOTEM|<bot>|earth=<v>,fire=<v>,water=<v>,air=<v>,mode=<auto|prepull|manual>[,known=a+b]
TBM:CHOICE|<bot>|<kind>=<value|auto>,known=<v>+<v>
TBM:BLESSING|<bot>|warrior=<b>,paladin=<b>,…,druid=<b>,known=<b>+<b>[,players=<Name>:<b>+…]
```
`INV_*` flags: `e` equippable, `u` upgrade over the equipped item, `b` no-trade.
`ARMORY` `<role>` is `tank`, `healer`, `melee`, `ranged` or `caster`; the three hit values are the bonuses the
server's miss roll applies, `<defCap>` is the defense that keeps a +3 opponent from critting a tank, and `<stats>`
is `ap=…,crit=…,armor=…,sta=…,sp=…,heal=…,scrit=…,mp5=…,int=…` (`-` when the bot is offline). An equipment strip
longer than one addon message arrives in numbered `part/parts` lines; the addon joins them and treats a strip as
known only when every part arrived (`1/1` for the usual single message). `<miss>` is `0` fine, `1` item present
without its permanent enchant, `2` an empty slot that should hold something; `<quality>` colours items the client
has not cached yet.
`BOTSTATE` keys are the per-bot switches (e.g. `move=follow`, `loot=on`, `aoe=off`).

### Orders
```
TBM:ORDER_BEGIN|<n>
TBM:ORDER|<bot>|<type>|<itemId>|<item>|<have>|<want>|<state>|<reason>|<zone>|<difficulty>|
          <hours>|<keep>|<parent>|<goldCap>|<step>|<need>|<carry>|<bring>
TBM:ORDER_END
TBM:ORDER_ACCESS|<rankIndex>|<rankName>|<tabsOk>|<tabsDenied>|<gold 0|1>|<canSetRank 0|1>
TBM:ORDER_ITEMS_BEGIN|<n> / TBM:ORDER_ITEM|<itemId>|<item>|<quality>|<sources>|<minLevel>|<skill>|<verdict>|<zone>|<chance>|<difficulty>|<category> / TBM:ORDER_ITEMS_END
TBM:ORDER_ENCHANTS_BEGIN|<n> / TBM:ORDER_ENCHANT|<spellId>|<name>|<slot>|<reqSkill>|<verdict>|<reagents> / TBM:ORDER_ENCHANTS_END
TBM:ORDER_WHO_BEGIN|<kind>|<n> / TBM:ORDER_WHO|<kind>|<itemId>|<item>|<quality>|<slot>|<reqSkill>|<bots> / TBM:ORDER_WHO_END
TBM:ORDER_STEPS_BEGIN|<bot>|<n>|<dropped> / TBM:ORDER_STEP|<bot>|<ageSec>|<state>|<reason>|<step>|<itemId> / TBM:ORDER_STEPS_END|<bot>
TBM:ORDER_PREVIEW|…                        (same row shape as ORDER)
```
`ORDER` inside `BEGIN/END` replaces the whole list; outside a stream it updates one bot's
row. `need`/`reagents` are `itemId:need:have;…` (or `-`); `bring` is a comma list of
ticked item ids (or `-`). `ORDER_WHO` `<bots>` is `name:skill:have:need:busy;…` (online
bots only, `busy` 1 while that bot runs an order). Step lists are memory-only and capped
by the server.

### Loot, run, server info
```
TBM:LOOT_BEGIN|<n>|<nextCursor>
TBM:LOOT|<ts>|<bot>|<event StoreLootAction|LootMoney|LootRoll>|<itemId>|<item>|<sourceType>|<source>|<quality>
TBM:LOOT_END|<nextCursor>
TBM:RUN|<plan>|<state>|<step>/<steps>|<leg>|<kind>|<phase>|<note>[|left <K>][|speed <x>]
TBM:RAID_LAYOUT|<bots>|<tanks>|<tankHealers>|<raidHealers>|<groups>
TBM:RAID_LAYOUT|warning|<text>
TBM:FEATURE|<key>|<value on|off|N>|<label>
TBM:CONFIG_BEGIN|<matches> / TBM:CONFIG|<key>|<value> / TBM:CONFIG_END|<shown>|<matches>
TBM:LATEST|<moduleVersion|->|<addonVersion|->
```

### Acknowledgements and errors
```
TBM:ACTION_ACK|<intent>|<scope>|<count>|<detail>
TBM:ACTION_ERR|<intent>|<code>|<message>
TBM:ORDER_FAIL|<bot>|<verb>|<code>|<text>
```
`<scope>` is `party`, `raid` or `bot:<Name>`; `<count>` is the number of bots the order
reached; `<detail>` is verb-specific (`on`/`off`/`mixed`, a stance, a CC mark, a meet
state, `-` for none). Unknown intents are shown in the status line, never crash.

`ORDER_FAIL` reports that the server could not carry out `<verb>` for `<bot>`:
`<code>` is a stable machine token (e.g. `rest-in-combat`) and `<text>` is a complete
English sentence for the player. Fields never contain `|`, `-` means empty, and
unknown extra fields are ignored. The server also sends `<text>` as a chat system message; the addon shows it on screen at
most once per 8 seconds for the same bot+verb+code, keeps the last reason per bot,
and clears it when a later `ACTION_ACK` for the same bot and verb succeeds.

## 6. Compatibility rules for the Forever module

1. Keep the prefix `TBM`, the verbs and the field order above.
2. Append new fields at the end only; older addons ignore extras.
3. A stream's `BEGIN` count is authoritative; send `END` only after the promised rows.
4. Keep replies on the transport that carried the request (addon message ↔ chat).
5. Do not reuse a state/reason token with a new meaning; unknown tokens are displayed raw.
6. `TBM:TRANSPORT|party` or `TBM:TRANSPORT|whisper` must be sent before the addon-message transport is expected.
