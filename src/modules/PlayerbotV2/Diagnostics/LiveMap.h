// LiveMap - a small file the launcher's Map tab reads (Playerbot.LiveMap.Enable, off by default).
//
// With the key on, the world thread writes, every Playerbot.LiveMap.IntervalSec seconds, where everyone online is: real players and
// bots, their name, level, class, side, map, zone and position, and whether they fight, are dead or are grouped. The file is
// livemap.json in the server's LogsDir; it is replaced whole each time (written beside it, then renamed), so a reader never sees half
// a file. Nothing leaves the PC: the launcher on the same PC reads it. Format: Diagnostics/LiveMap.cpp, top comment.
//
// World thread: Update, Shutdown. The JSON is built on the world thread (a read of every player); the disk write happens on one small
// thread of its own, so a slow disk never stalls the game.
#pragma once

#include <cstdint>

namespace Playerbot::Diagnostics::LiveMap
{

void Update(std::uint32_t now_ms);
void Shutdown();

} // namespace Playerbot::Diagnostics::LiveMap
