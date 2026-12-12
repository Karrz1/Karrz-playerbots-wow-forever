// GuildOrder - the pure part of a guild order: a player whispers a world bot of their own guild "order <item link or name> [x20]", and
// the bot gets that item for them (from its bags, by gathering it, or by making it) and mails it to them when the count is there.
// "order list" says what the bot is working on, "order cancel" ends it. Parsing, who may order, where to farm and what the order does
// next live here (no engine types), tested in tests/game/ClassicGuildOrder.cpp. The game side is Fleet/GuildOrders.cpp.
//
// Sources: the bot's bags, herb and ore nodes on its own continent, things it can make with what it carries (handed to PlayerCraftOrders),
// and creature drops (it hunts the creatures that drop the item, at or below its level). Later: skinning, buying, and asking other guild
// bots for parts.
// Nothing comes from nowhere: the bot gathers with its own skill and pays nothing it does not have.

#pragma once

#include "PlayerCraftOrder.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace Playerbot::V2::GuildOrder {

enum class Kind : std::uint8_t { None, Get, List, Cancel };

struct Request
{
    Kind type = Kind::None;
    std::uint32_t count = 1;
    std::uint32_t item_entry = 0;   // from an item link, else 0
    std::string name;               // lower case free text, empty for a link
};

namespace detail {

inline std::string Lower(std::string_view text)
{
    std::string s;
    s.reserve(text.size());
    for (char c : text)
        s.push_back(c >= 'A' && c <= 'Z' ? char(c - 'A' + 'a') : c);
    return PlayerCraft::detail::Squeeze(s);
}

} // namespace detail

// `text` is the whole whisper: "order list" | "order cancel" | "order |hitem:2770::::|h[Copper Ore]|h x20" | "order copper ore 20".
// Case-insensitive; the count is the first or last word ("x20", "20x" or "20"), clamped to 1..max_count. Kind::None when the first word
// is not "order" or nothing was asked for. The item part is read exactly like a craft order (PlayerCraft::ParseRequest).
inline Request ParseRequest(std::string_view text, std::uint32_t max_count)
{
    Request r;
    std::string const s = detail::Lower(text);
    if (s.rfind("order", 0) != 0 || (s.size() > 5 && s[5] != ' '))
        return r;
    std::string const rest = s.size() > 5 ? s.substr(6) : std::string();
    if (rest.empty())
        return r;
    if (rest == "list" || rest == "status")
    {
        r.type = Kind::List;
        return r;
    }
    if (rest == "cancel" || rest == "stop")
    {
        r.type = Kind::Cancel;
        return r;
    }
    // the original text keeps the link's case; only the word "order" is swapped for "craft"
    std::string_view t = text;
    while (!t.empty() && (t.front() == ' ' || t.front() == '\t'))
        t.remove_prefix(1);
    PlayerCraft::Request const c = PlayerCraft::ParseRequest("craft" + std::string(t.substr(std::min<std::size_t>(5, t.size()))), max_count);
    if (c.type != PlayerCraft::Kind::Craft)
        return r;
    r.type = Kind::Get;
    r.count = c.count;
    r.item_entry = c.item_entry;
    r.name = c.name;
    return r;
}

// Who may give the order. The bot is a world bot (no owner, not a hired or party bot), in the same guild as the player, and not
// grouped (a grouped bot is busy with its group).
struct Who
{
    bool enabled = false;          // Playerbot.GuildOrders.Enable
    bool bot_owned = false;        // a companion or hired bot: its owner's orders only
    bool bot_in_group = false;
    std::uint64_t bot_guild = 0;
    std::uint64_t player_guild = 0;
    bool busy_for_other = false;   // the bot already works an order for another player
};

// nullptr: the order may be taken; else the reason word for the reply.
constexpr char const* Refusal(Who const& w)
{
    if (!w.enabled)                             return "disabled";
    if (w.bot_owned)                            return "owned";
    if (w.player_guild == 0 || w.bot_guild != w.player_guild) return "not_guild";
    if (w.bot_in_group)                         return "in_group";
    if (w.busy_for_other)                       return "busy";
    return nullptr;
}

// ---- Where to farm ---------------------------------------------------------------------------------------------------------------

struct Spawn { float x = 0.f, y = 0.f, z = 0.f; };

struct Spot
{
    float x = 0.f, y = 0.f, z = 0.f;   // a real spawn (correct floor)
    std::uint32_t nodes = 0;           // spawns within kSpotRadius
};

constexpr float kSpotRadius   = 150.0f;   // nodes counted around a spot, and how far the bot roams from it
constexpr float kSpotApart    = 300.0f;   // two spots of one order are at least this far apart
constexpr std::size_t kMaxSpots = 6;

// The farm spots for a bot at (bx, by): spawns of the node on the bot's map, ranked by distance with a bonus for a dense patch (each
// other node within kSpotRadius is worth 40 yards), a patch of fewer than 3 nodes only when nothing better exists. Up to kMaxSpots,
// kSpotApart apart, nearest-ranked first. Spawns past `max_dist` are left out (0 = no limit).
inline std::vector<Spot> PickSpots(std::span<Spawn const> spawns, float bx, float by, float max_dist = 0.f)
{
    struct Cand { Spot spot; float score; float dist; };
    std::vector<Cand> c;
    c.reserve(spawns.size());
    float const r2 = kSpotRadius * kSpotRadius;
    for (std::size_t i = 0; i < spawns.size(); ++i)
    {
        Spawn const& a = spawns[i];
        float const dx = a.x - bx, dy = a.y - by;
        float const d = std::sqrt(dx * dx + dy * dy);
        if (max_dist > 0.f && d > max_dist)
            continue;
        std::uint32_t n = 0;
        for (Spawn const& b : spawns)
        {
            float const ex = b.x - a.x, ey = b.y - a.y;
            if (ex * ex + ey * ey <= r2)
                ++n;
        }
        float score = d - 40.0f * float(n - 1);
        if (n < 3)
            score += 100000.0f;   // a lone node: last resort
        c.push_back({ { a.x, a.y, a.z, n }, score, d });
    }
    std::sort(c.begin(), c.end(), [](Cand const& l, Cand const& r) { return l.score != r.score ? l.score < r.score : l.dist < r.dist; });
    std::vector<Spot> out;
    float const apart2 = kSpotApart * kSpotApart;
    for (Cand const& k : c)
    {
        bool near_taken = false;
        for (Spot const& s : out)
        {
            float const ex = s.x - k.spot.x, ey = s.y - k.spot.y;
            if (ex * ex + ey * ey < apart2)
            {
                near_taken = true;
                break;
            }
        }
        if (near_taken)
            continue;
        out.push_back(k.spot);
        if (out.size() >= kMaxSpots)
            break;
    }
    return out;
}

// ---- What the order does next ------------------------------------------------------------------------------------------------------

constexpr std::uint32_t kSpotNoGainMs  = 15u * 60u * 1000u;   // a spot that gave nothing for this long: next spot
constexpr std::uint32_t kNoGainEndMs   = 60u * 60u * 1000u;   // nothing new for an hour: the order ends
constexpr std::uint32_t kOrderMaxMs    = 3u * 60u * 60u * 1000u;
constexpr std::uint32_t kOfflineKeepMs = 30u * 60u * 1000u;   // a bot that logged out keeps its order this long

enum class Step : std::uint8_t
{
    Deliver,      // the count is there: mail it
    Farm,         // keep working the current spot
    NextSpot,     // the spot is spent: go to the next one
    EndNoSource,  // no spot left (all tried) and the count is not there
    EndTimeout,   // too long without a new item, or past the order's time
    EndGone,      // the bot stayed offline
};

struct State
{
    std::uint32_t have = 0;         // the item in the bot's bags now
    std::uint32_t want = 0;
    bool online = true;
    std::uint32_t now_ms = 0;
    std::uint32_t started_ms = 0;
    std::uint32_t last_gain_ms = 0; // last time `have` went up (started_ms at first)
    std::uint32_t spot_since_ms = 0;// when the bot took its current spot
    std::size_t spot = 0;           // index of the current spot
    std::size_t spots = 0;          // spots planned (0: nothing to farm, bags or crafting only)
    std::uint32_t offline_since_ms = 0;
};

constexpr Step Next(State const& s)
{
    if (s.have >= s.want && s.want > 0)
        return Step::Deliver;
    if (!s.online)
        return s.now_ms - s.offline_since_ms >= kOfflineKeepMs ? Step::EndGone : Step::Farm;
    if (s.now_ms - s.started_ms >= kOrderMaxMs || s.now_ms - s.last_gain_ms >= kNoGainEndMs)
        return Step::EndTimeout;
    if (s.spots == 0)
        return Step::EndNoSource;
    std::uint32_t const since = s.last_gain_ms > s.spot_since_ms ? s.last_gain_ms : s.spot_since_ms;
    if (s.now_ms - since >= kSpotNoGainMs)
        return s.spot + 1 < s.spots ? Step::NextSpot : Step::EndNoSource;
    return Step::Farm;
}

// A bot on its way or at its spot stops for these: a fight, low health or mana (it eats and drinks first), nearly full bags.
struct Pause
{
    bool in_combat = false;
    std::uint32_t hp_pct = 100;
    std::uint32_t mana_pct = 100;   // 100 for a class without mana
    std::uint32_t free_slots = 16;
    bool dead = false;
};

constexpr bool Paused(Pause const& p)
{
    return p.dead || p.in_combat || p.hp_pct < 60 || p.mana_pct < 40 || p.free_slots < 2;
}

} // namespace Playerbot::V2::GuildOrder
