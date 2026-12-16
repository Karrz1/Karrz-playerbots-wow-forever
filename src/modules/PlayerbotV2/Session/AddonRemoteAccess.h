// SPDX-License-Identifier: GPL-2.0-or-later
// AddonRemoteAccess - who may manage which bot from the panel (ForeverBots Remote). Shared by AddonRemote.cpp and RemoteCamp.cpp.
// World thread only.

#pragma once

#include "Define.h"
#include "ObjectGuid.h"

#include <string>
#include <vector>

class Player;
class WorldSession;

namespace Playerbot::V2::AddonRemote {

struct Wire;

struct Access
{
    char const* answer = nullptr;   // nullptr = allowed, else an answer code of RemoteInventoryRules.h
    ObjectGuid guid;
    bool alt = false;
    Player* bot = nullptr;          // logged in as a bot (headless), else nullptr
};

// Playerbot.Remote.Enable, not your main, OwnerRegistry or same account, Playerbot.Remote.Scope; bot set when logged in as a bot.
Access ResolveBot(WorldSession* sess, uint64 guid_low);

// Every bot of the asking account that is logged in as a bot now and that ResolveBot allows, by guid.
std::vector<Access> OwnOnlineBots(WorldSession* sess);

// The bot's state blocks an action (dead, combat, flight, trading, casting, teleport, loot): an answer code, else nullptr.
char const* BotStateBlock(Player* bot);

// Sends <head>|<page>|<pages>|<after>|<records of that page>, the records packed into pages the panel can take (about 11 KB).
void SendPaged(WorldSession* sess, uint32 seq, Wire const& wire, char const* mtype, std::vector<std::string> head,
               std::vector<std::string> const& after, uint32 page, std::vector<std::string> const& recs);

} // namespace Playerbot::V2::AddonRemote
