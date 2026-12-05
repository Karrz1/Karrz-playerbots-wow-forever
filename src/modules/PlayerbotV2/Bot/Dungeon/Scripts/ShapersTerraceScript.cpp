// ShapersTerraceScript - per-dungeon advice for The Shaper's Terrace (map 3001, Classic 1.60 Forever, levels 58-60).
// The creatures and the boss fights are in classic_instance_shapers_terrace.cpp and 2026_11_19_72_world_forever_shapers_terrace.sql;
// the route (playerbot_dungeon_routes, 0074_shapers_terrace_route_to_the_green_panel.sql) and this file follow the same boss
// order, one wing at a time from live's landing ledge (the bots jump off it into the pool, a nav link): the north (Cinder, Snowtalon),
// the middle (Tor'Rel and Izha'Rel, then south to the green panel for Vitrix, Venomridge, Bolt), the south (Thunderhoof, King Op,
// the Direhorn Matriarch), then Nanaya (every leg path-checked on the 3001 navmesh).
// The standing bosses are at live's spots (world 2026_11_25_82, Karrz's capture of 25 Nov 2026). Bolt, Cinder, Snowtalon and Vitrix
// stand nowhere: as on live (capture of 1 Dec 2026) each comes when its Archival Panel is used (world 2026_12_01_60 and
// classic_instance_shapers_terrace.cpp), about 4 s later, and goes for whoever used it. The tank uses the panel as it passes
// (use_go_entries, idle:dungeon_use_gate_lever), and the waypoint of each of the four is its panel, where the group waits for it
// (owed_boss_holds). The Titanosaur is not a boss of the dungeon: he stands behind the Titanic Door, live's locked raid gate (Karrz
// used it 12 times, it never opened), and a closed door is not walked through.

#include "../DungeonScript.h"

namespace Playerbot {

namespace {

class ShapersTerraceScript final : public DungeonScript
{
public:
    uint32_t  map_id() const override { return 3001; }   // The Shaper's Terrace
    char const* name() const override { return "shapers_terrace"; }

    // the four an Archival Panel calls: no creature row
    std::vector<uint32_t> scripted_spawn_bosses() const override { return { 262081, 261974, 262297, 272561 }; }

    DungeonAdvice get_advice(BotSnapshotView const& /*s*/) const override
    {
        DungeonAdvice a;
        // Izha'Rel slows and shocks the group while Tor'Rel holds the tank: she dies first.
        a.high_priority_kill_entries = {
            253218,   // Izha'Rel
        };
        a.mandatory_interrupt_spells = {
            1310513,   // Chain Lightning (Thunderhoof, Bolt)
            1291380,   // Chain Lightning (Nanaya, yellow panel)
            1291167,   // Blizzard (Nanaya, blue crystal; its 10 y area trigger 43329 has no end, the bots step out of it)
        };
        // Cinder's Conflagration confuses a player who is not the tank for 4 s and every second burns every ally within 5 y of them
        // for 300 (16806, radius index 8; the area check adds the 1.5 y combat reach of whoever it hits). shapers_full af61 (22 Nov):
        // the five stood within 5 y of each other at Cinder and the mage died to it. The others keep 7 y from its carrier.
        a.keep_clear_of_carriers = {
            { 1310512, 7.0f },   // Conflagration (Cinder)
        };
        // Vitrix's Poison Shock (1312870, instant, radius index 13: 10 y round its target) hit two of the group for 1269 and 1470 in
        // one cast at 6.5 and 10.1 y from him (shapers_full af63, 23 Nov), and the priest, healing the stack through every cast, ran
        // out of mana. The ranged and the healer spread 10 y from everyone.
        a.spread_from_bosses = {
            { 272561, 10.0f },   // Vitrix
        };
        // The Archival Panels: yellow 672255 (Bolt), fire 673520 (Cinder), ice 672256 (Snowtalon), green 650303 (Vitrix).
        a.use_go_entries = { 672255, 673520, 672256, 650303 };
        // A panel's boss comes about 4 s after the use, and from where it appears: Bolt on the cliff 60 y west of his panel, Vitrix
        // 96 y west of hers (live: the encounter started 11 s after their emotes). 30 s at the panel before the boss is given up.
        a.owed_boss_holds = { { 262081, 30000 }, { 261974, 30000 }, { 262297, 30000 }, { 272561, 30000 } };
        a.bosses = {
            261974,   // Cinder
            262297,   // Snowtalon
            261811,   // Tor'Rel (with Izha'Rel)
            272561,   // Vitrix
            261813,   // Venomridge
            262081,   // Bolt
            261812,   // Thunderhoof
            261993,   // King Op
            262127,   // Direhorn Matriarch
            261809,   // Nanaya
        };
        // 1:1 with `bosses`: the standing bosses' spawn spots (2026_11_25_82_world_forever_shapers_terrace_live_spawns.sql); for the
        // four a panel calls, the route's crumb at the panel (0074).
        a.progression_waypoints = {
            { -5904.2f, -862.5f, 113.10f },   // Cinder (fire panel 673520, 8 y)
            { -5443.1f, -792.4f, 21.74f },    // Snowtalon (ice panel 672256, 8 y)
            { -5628.3f, -1223.8f, 33.84f },   // Tor'Rel
            { -5514.3f, -1334.0f, 32.00f },   // Vitrix (green panel 650303, 6 y)
            { -5908.8f, -1192.2f, 6.80f },    // Venomridge
            { -5933.6f, -1225.42f, 9.53f },   // Bolt (yellow panel 672255, 5 y)
            { -5952.4f, -1463.5f, 8.57f },    // Thunderhoof
            { -6107.1f, -1971.4f, 43.60f },   // King Op
            { -5862.1f, -1739.6f, 13.21f },   // Direhorn Matriarch
            { -5854.2f, -1587.5f, 37.31f },   // Nanaya
        };
        return a;
    }
};

} // anonymous

std::unique_ptr<DungeonScript> MakeShapersTerraceScript()
{
    return std::make_unique<ShapersTerraceScript>();
}

} // namespace Playerbot
