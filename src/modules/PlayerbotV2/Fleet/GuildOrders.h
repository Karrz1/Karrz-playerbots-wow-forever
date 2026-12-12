// GuildOrders - "order <item> [x20]" whispered by a player to a world bot of their own guild: the bot gets the item (its bags, herb and
// ore nodes it can pick on its continent, a recipe it can make with what it carries, or the creatures that drop it) and mails the count
// to the player. "order list"
// and "order cancel" too. Pure rules: Bot/GuildOrder.h. Off unless Playerbot.GuildOrders.Enable = 1.
//
// Threads: Submit() may be called from a chat handler on a map thread: it only queues the text. Tick() runs on the world thread and does
// everything else (checks, the node search, mail, whispers). Holds() and FarmSpot() are read by rules and the API on any thread, under
// the store's mutex.

#pragma once

#include "ObjectGuid.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Playerbot::V2::GuildOrders {

// True when `text` is an order word ("order ...") and guild orders are on. The caller then hands it to Submit and stops looking.
bool IsOrderText(std::string const& text);

void Submit(ObjectGuid player, ObjectGuid bot, std::string const& text);

// Call about once a second from the world update.
void Tick(std::uint32_t now_ms);

// The bot keeps this item for an order: never sold, posted or thrown away. Any thread.
bool Holds(std::uint64_t bot_low, std::uint32_t item_entry);

// The spot the bot farms for its order on map `map_id`. False when it has no farm order there. Any thread.
bool FarmSpot(std::uint64_t bot_low, std::uint32_t map_id, float& x, float& y, float& z);

// The node entries (gameobject template ids) that give the bot's order item. Any thread; empty when none.
bool IsOrderNode(std::uint64_t bot_low, std::uint32_t go_entry);

// The bot hunts this creature for its order (a drop no node gives). Any thread.
bool IsOrderMob(std::uint64_t bot_low, std::uint32_t creature_entry);

std::uint32_t Pending();

// Test helpers for the dev commands (.playerbot orderfor / orders / orderpick), world thread only.
std::string Describe(std::uint64_t bot_low);           // one line on the bot's order, "no order" when none
std::vector<std::uint64_t> OrderBots();                // bots with an order
// An online world bot that can gather `item` (skill, a patch on its continent, free) and an online member of its guild to order it.
bool PickTestPair(std::uint32_t item, std::string& bot_name, std::string& requester_name, std::string& why);

} // namespace Playerbot::V2::GuildOrders
