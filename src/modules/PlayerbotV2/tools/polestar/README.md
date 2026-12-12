# Polestar guides for the self-bot guide follower

`ps_dump.py` and `ps_to_sql.py` are scoon's own scripts (GPL-2.0-or-later, like his other contributions to WoW Forever Bots).
They turn the levelling guides of the Polestar Guides add-on into the world tables the guide follower reads
(`Bot/Guide/GuideFollower`, rule `idle:guide_follow`).

## The guide data is GPL-3.0

Polestar (https://github.com/fitzforge/polestar, author 0xFitz and the Polestar contributors) is free software under the GNU General
Public License version 3. Its `LICENSE-EXCEPTION.md` lets packs made with its compiler use other terms, but not guide text copied
from Polestar's own guides, and our guides are Polestar's own. So:

- `sql/custom/world/2026_12_08_70_world_scoon_polestar_guides.sql` (generated from Polestar 0.4.3.1) is licensed GPL-3.0. The full
  licence text is `LICENSE-GPL-3.0.txt` in this folder.
- It is a separate data file the server reads from the database at run time. No Polestar code or guide text is part of the
  module's C++ code, which stays GPL-2.0 as described in `NOTICE.md`.
- Its source is Polestar's guides at version 0.4.3.1: https://github.com/fitzforge/polestar (folder `guides/`), and the compiled
  add-on on CurseForge ("Polestar Guides").

## Rebuilding the SQL

```
python ps_dump.py <folder holding Polestar_Guides*> guides.json
python ps_to_sql.py guides.json <Polestar_Guides/MapFrames.lua> scoon_polestar_guides.sql
```

Import into the world database (the custom SQL updater does this for the shipped file). In game: `.playerbot self guide reload`.
