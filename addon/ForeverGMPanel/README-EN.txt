ForeverGM Panel 1.3.0 — Game Master window for WoW Forever servers (ForeverCore)
===============================================================================
Credits: Tempritscher        Discord: https://discord.gg/QJBM6tR3E4

A large GM window with a side bar, icons and live previews, for everyone who runs their own
WoW Forever server with the ForeverCore repack (TrinityCore + PlayerbotV2). 12 languages.

INSTALL
  1. Quit WoW.
  2. Copy the "ForeverGMPanel" folder into  ...\_forever_\Interface\AddOns\
     (...\Interface\AddOns\ForeverGMPanel\ForeverGMPanel.toc must exist). Delete any older test copy first.
  3. Start WoW. /fgm or the minimap button opens the window.

SETTINGS
  In the game's Options, like the ForeverBots Panel: Options > AddOns > ForeverGM Panel
  (or the gear in the window, right-click the minimap button, /fgm settings).

GM RIGHTS
  The panel only sends normal GM commands, exactly as if you typed them; the server decides
  what your account may use. Full rights, in the worldserver console:
      account set seclevel <account> 3 -1
  Nothing is sent at login. After a login or /reload, the first time you open the panel or send a
  command it asks the server once for your visibility and GM badge (".gm visible", ".gm chat" with
  no argument: they only report, nothing is switched).

SECTIONS
  GM Tools   GM mode, visibility, fly, badge, every cheat as a switch with a state light,
             speed and size sliders, quick actions (repair, revive, kill, respawn, reset cooldowns,
             remove / list auras, dismount, unstuck, save ...)
  Players    3D view of your target; help, levels, gold, character changes, discipline
             (mute and ban with duration and reason).
  Items      Server search, quality and type filters (armour, weapons, mounts), favourites,
             recently given; armour and weapons are tried on your character live; give to you /
             your target / a name, mail, who has it.
  Spells & Talents  Global server search and a class spell list. Learn a spell for yourself or
             your target after confirmation. Talent search is included; learning a spell does
             not allocate talent points. "Professions" tab: lists every profession; learn it, set a
             level or max it out (300) for you or your target (bots too), optionally with all recipes, or remove it.
  Creatures  Server search, favourites, near me; live 3D model; spawn saved or temporary —
             always with a confirmation window showing the model; tools for the targeted NPC.
  Objects    Builder: search, favourites, near me; live 3D model (the panel asks the server for the
             model in the background); "Try in the World" places the object for 30 seconds;
             place, move, turn, activate, delete.
  Teleport   Server locations (a click on a result asks first), your own bookmarks, capitals,
             Forever zones, teleport a player.
  Server     Info, tickets, announcements, restart / shutdown with delay, reloads, world events.
  Events     World events: search, festival quick pick, list the running ones; start, stop or show
             the details of the selected event — every start and stop asks first.
  Bots       PlayerbotV2 fleet: reports, world population, log in / out all, summon all,
             set every bot's level.
  Console    Any command, history, saved commands.

COMMANDS
  /fgm, /fgm settings, /fgm <section>, /fgm reset, /fgm lang <code>, /fgm minimap, /fgm help.
  Key binding via macro: /run ForeverGMPanel_Toggle()

NOTES
  * Searches run on the server (.lookup ...): results arrive after a moment.
  * In combat the client blocks chat sent by add-ons: the command goes into the chat box, press Enter.
  * Every command was checked against the ForeverCore command tables. Tooltips show the exact command.

SUPPORT
  My add-ons are free and always will be. If the panel saves you time, you can buy me a coffee:
  https://www.paypal.com/paypalme/tempritscher  (also the "Buy Me a Coffee" button in the panel).
