// LiveMap - see LiveMap.h.
//
// livemap.json (version 1):
//   { "v": 1, "time": <unix seconds>, "interval": <seconds>,
//     "maps":  { "<map id>": "<map name>", ... },
//     "zones": { "<zone id>": "<zone name>", ... },
//     "units": [ { "name": "...", "level": 12, "class": 1, "race": 1, "side": "A"|"H", "map": 0, "zone": 12,
//                  "x": -9000.5, "y": 120.2, "bot": true, "owned": false, "group": true, "combat": false, "dead": false }, ... ] }
// x / y are world coordinates of the map (the launcher fits them to its canvas). Names are UTF-8. Players in a loading screen or
// between maps are left out of that write.

#include "LiveMap.h"

#include "../Fleet/OwnerRegistry.h"
#include "../Services.h"
#include "../Bot/BotRegistry.h"

#include "Config.h"
#include "DB2Stores.h"
#include "GameTime.h"
#include "Log.h"
#include "ObjectAccessor.h"
#include "Player.h"
#include "SharedDefines.h"
#include "World.h"
#include "WorldSession.h"

#include <algorithm>
#include <condition_variable>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <mutex>
#include <shared_mutex>
#include <string>
#include <thread>

namespace Playerbot::Diagnostics::LiveMap
{
namespace
{

struct Writer
{
    std::mutex mtx;
    std::condition_variable cv;
    std::string pending;        // the newest file text; an older one not yet written is dropped
    std::string path;
    bool have = false;
    bool stop = false;
    std::thread thread;
    bool warned = false;

    void Run()
    {
        for (;;)
        {
            std::string text, to;
            {
                std::unique_lock lock(mtx);
                cv.wait(lock, [this] { return stop || have; });
                if (stop && !have) return;
                text.swap(pending);
                to = path;
                have = false;
            }
            std::string const tmp = to + ".tmp";
            {
                std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
                if (!f)
                {
                    if (!warned)
                        TC_LOG_WARN("playerbot.v2", "[livemap] cannot write {}: check LogsDir", tmp);
                    warned = true;
                    continue;
                }
                f.write(text.data(), std::streamsize(text.size()));
            }
            std::error_code ec;
            std::filesystem::rename(tmp, to, ec);   // replaces the old file in one step
            if (ec && !warned)
            {
                TC_LOG_WARN("playerbot.v2", "[livemap] cannot replace {}: {}", to, ec.message());
                warned = true;
            }
        }
    }
};

Writer& W()
{
    static Writer w;
    return w;
}

uint32 g_last_ms = 0;
bool g_started = false;

void AppendEscaped(std::string& out, std::string_view s)
{
    out += '"';
    for (char const ch : s)
    {
        unsigned char const c = static_cast<unsigned char>(ch);
        if (c == '"' || c == '\\') { out += '\\'; out += ch; }
        else if (c < 0x20) { char buf[8]; std::snprintf(buf, sizeof(buf), "\\u%04x", c); out += buf; }
        else out += ch;
    }
    out += '"';
}

void AppendFloat(std::string& out, float v)
{
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.1f", v);
    out += buf;
}

std::string BuildJson(uint32 interval_s)
{
    std::string units;
    units.reserve(64 * 1024);
    std::map<uint32, std::string> maps, zones;
    LocaleConstant const locale = sWorld->GetDefaultDbcLocale();
    bool first = true;
    std::shared_lock holder(*HashMapHolder<Player>::GetLock());
    for (auto const& [guid, p] : ObjectAccessor::GetPlayers())
    {
        if (!p || !p->IsInWorld() || p->IsBeingTeleported() || !p->GetSession())
            continue;
        uint32 const map = p->GetMapId();
        uint32 const zone = p->GetZoneId();
        if (!maps.contains(map))
        {
            MapEntry const* me = sMapStore.LookupEntry(map);
            maps[map] = me ? std::string(me->MapName[locale]) : std::string();
        }
        if (zone && !zones.contains(zone))
        {
            AreaTableEntry const* ae = sAreaTableStore.LookupEntry(zone);
            zones[zone] = ae ? std::string(ae->AreaName[locale]) : std::string();
        }
        uint64 const id = guid.GetCounter();
        bool const real_client = !p->GetSession()->IsBot();
        bool const bot = !real_client && Services::Registry().has(id);
        bool const owned = bot && Services::Owners().GetOwner(id).account_id != 0;
        if (!first) units += ',';
        first = false;
        units += "{\"name\":";
        AppendEscaped(units, p->GetName());
        units += ",\"level\":" + std::to_string(p->GetLevel());
        units += ",\"class\":" + std::to_string(p->GetClass());
        units += ",\"race\":" + std::to_string(p->GetRace());
        units += p->GetTeam() == ALLIANCE ? ",\"side\":\"A\"" : ",\"side\":\"H\"";
        units += ",\"map\":" + std::to_string(map);
        units += ",\"zone\":" + std::to_string(zone);
        units += ",\"x\":"; AppendFloat(units, p->GetPositionX());
        units += ",\"y\":"; AppendFloat(units, p->GetPositionY());
        units += bot ? ",\"bot\":true" : ",\"bot\":false";
        units += owned ? ",\"owned\":true" : ",\"owned\":false";
        units += p->GetGroup() ? ",\"group\":true" : ",\"group\":false";
        units += p->IsInCombat() ? ",\"combat\":true" : ",\"combat\":false";
        units += p->IsAlive() ? ",\"dead\":false}" : ",\"dead\":true}";
    }
    std::string out;
    out.reserve(units.size() + 4096);
    out += "{\"v\":1,\"time\":" + std::to_string(GameTime::GetGameTime()) + ",\"interval\":" + std::to_string(interval_s) + ",\"maps\":{";
    bool f = true;
    for (auto const& [id, name] : maps)
    {
        if (!f) out += ',';
        f = false;
        out += '"' + std::to_string(id) + "\":";
        AppendEscaped(out, name);
    }
    out += "},\"zones\":{";
    f = true;
    for (auto const& [id, name] : zones)
    {
        if (!f) out += ',';
        f = false;
        out += '"' + std::to_string(id) + "\":";
        AppendEscaped(out, name);
    }
    out += "},\"units\":[";
    out += units;
    out += "]}\n";
    return out;
}

} // namespace

void Update(uint32 now_ms)
{
    // Read live, so ".reload config" turns it on and off.
    if (!sConfigMgr->GetBoolDefault("Playerbot.LiveMap.Enable", false, true))
        return;
    uint32 const interval_s = uint32(std::clamp(sConfigMgr->GetIntDefault("Playerbot.LiveMap.IntervalSec", 5, true), 2, 60));
    if (g_last_ms && uint32(now_ms - g_last_ms) < interval_s * 1000u)
        return;
    g_last_ms = now_ms;

    Writer& w = W();
    if (!g_started)
    {
        g_started = true;
        w.thread = std::thread([&w] { w.Run(); });
        TC_LOG_INFO("playerbot.v2", "[livemap] on: {} every {} s", (std::filesystem::path(sLog->GetLogsDir()) / "livemap.json").string(), interval_s);
    }
    std::string text = BuildJson(interval_s);
    {
        std::lock_guard lock(w.mtx);
        w.pending = std::move(text);
        w.path = (std::filesystem::path(sLog->GetLogsDir()) / "livemap.json").string();
        w.have = true;
    }
    w.cv.notify_one();
}

void Shutdown()
{
    if (!g_started)
        return;
    Writer& w = W();
    {
        std::lock_guard lock(w.mtx);
        w.stop = true;
    }
    w.cv.notify_one();
    if (w.thread.joinable())
        w.thread.join();
    g_started = false;
}

} // namespace Playerbot::Diagnostics::LiveMap
