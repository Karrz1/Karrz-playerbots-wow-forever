// MoveChurn - which bots start and stop their moves far more often than a walking player would, and what makes them.
//
// The pop-in meter (TestPlayer popin-report, 8 Dec) saw world bots in Stormwind send 165 move paths a minute, every second one a stop:
// on the client a bot that walks a step, halts, walks on. A player walking across town sends a handful. This counts, per bot and out of
// combat, every new movement spline its character gets (a path or a stop) and who started it: the rule that fired with the intent that
// launched it ("idle:town_errand/MoveTo"), or the motion generator that re-planned between intents ("generator:FOLLOW"). Once a minute
// the bots over the threshold are logged:
//   [move_churn] Name zone=1519 splines=142 stops=70 (per min) idle:inn_walk/MoveTo 88 (stops 44), generator:FOLLOW 30 (stops 0), ...
// Only counting; nothing here changes what a bot does. World thread only (the intent executor).

#pragma once

#include "Define.h"
#include <algorithm>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Playerbot::Diagnostics::MoveChurn {

struct SourceCount
{
    std::string source;
    uint32 splines = 0;
    uint32 stops = 0;
};

struct BotReport
{
    uint64 bot = 0;
    uint32 splines = 0;
    uint32 stops = 0;
    std::vector<SourceCount> top;   // most splines first
};

class Tracker
{
public:
    // A new spline on the bot's character: `stop` when it is a stop (the spline is done at once).
    void Note(uint64 bot, std::string_view source, bool stop)
    {
        Bot& b = bots_[bot];
        ++b.splines;
        if (stop) ++b.stops;
        SourceCount& s = b.sources[std::string(source)];
        if (s.source.empty()) s.source = std::string(source);
        ++s.splines;
        if (stop) ++s.stops;
    }

    // The last spline id seen on the bot, to tell a generator's re-plan (an id change no intent made) from the bot's own intents.
    uint32& LastSeen(uint64 bot) { return last_seen_[bot]; }
    void Forget(uint64 bot) { last_seen_.erase(bot); }

    // The bots with at least `min_splines` in the window, most first (at most `max_bots`, each with its `max_sources` top sources);
    // the window starts over.
    std::vector<BotReport> Flush(uint32 min_splines, size_t max_bots, size_t max_sources)
    {
        std::vector<BotReport> out;
        for (auto& [id, b] : bots_)
        {
            if (b.splines < min_splines)
                continue;
            BotReport r;
            r.bot = id;
            r.splines = b.splines;
            r.stops = b.stops;
            for (auto& [name, s] : b.sources)
                r.top.push_back(s);
            std::sort(r.top.begin(), r.top.end(), [](SourceCount const& a, SourceCount const& c)
                { return a.splines != c.splines ? a.splines > c.splines : a.source < c.source; });
            if (r.top.size() > max_sources)
                r.top.resize(max_sources);
            out.push_back(std::move(r));
        }
        std::sort(out.begin(), out.end(), [](BotReport const& a, BotReport const& c)
            { return a.splines != c.splines ? a.splines > c.splines : a.bot < c.bot; });
        if (out.size() > max_bots)
            out.resize(max_bots);
        bots_.clear();
        return out;
    }

private:
    struct Bot
    {
        uint32 splines = 0;
        uint32 stops = 0;
        std::unordered_map<std::string, SourceCount> sources;
    };
    std::unordered_map<uint64, Bot> bots_;
    std::unordered_map<uint64, uint32> last_seen_;
};

// How long the new spline runs, so a path cut into many short legs shows: "<1s", "1-3s", ">3s"; nothing for a stop.
// Appended to the source as " <1s" (a source is counted per length, so "generator:2 <1s 40" is forty short legs).
inline std::string LengthTag(bool stop, int32 duration_ms)
{
    if (stop) return {};
    if (duration_ms < 1000) return " <1s";
    if (duration_ms <= 3000) return " 1-3s";
    return " >3s";
}

// "stop@State_Idle.cpp:5176": the file's own name (no folders) and the line of the code that asked for a stop.
inline std::string SiteLabel(char const* prefix, char const* file, uint32 line)
{
    std::string_view f(file ? file : "?");
    if (size_t const slash = f.find_last_of("/\\"); slash != std::string_view::npos)
        f.remove_prefix(slash + 1);
    return std::string(prefix) + std::string(f) + ":" + std::to_string(line);
}

// One line's sources: "idle:inn_walk/MoveTo 88 (stops 44), generator:FOLLOW 30 (stops 0)".
inline std::string SourcesText(std::vector<SourceCount> const& top)
{
    std::string s;
    for (SourceCount const& c : top)
    {
        if (!s.empty()) s += ", ";
        s += c.source + " " + std::to_string(c.splines) + " (stops " + std::to_string(c.stops) + ")";
    }
    return s;
}

} // namespace Playerbot::Diagnostics::MoveChurn
