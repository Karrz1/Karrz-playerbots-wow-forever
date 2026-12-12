// AhUpgradeCount - how many auction gear upgrades bots have bought since the server started (idle:ah_buy_upgrade, AuctionRules.cpp),
// and how much they paid, for the world spawner's [world_economy] line; and the bots' auction trade for the [world_ah] line.
#pragma once

#include <cstdint>

namespace Playerbot
{
std::uint64_t AhUpgradesBought();
std::uint64_t AhUpgradesCopper();

// Bot auction trade since the server started (AuctionRules.cpp): posts (and how many of them were priced off the live market),
// the copper they asked, buys of every kind and what they paid, buys skipped as dearer than the live market (AhLikeLive).
struct AhLiveCounts
{
    std::uint64_t posts = 0, posts_market = 0, post_copper = 0, buys = 0, buy_copper = 0, too_dear = 0, sell_trips = 0;
};
AhLiveCounts AhLiveCountsNow();
// A town errand sent a bot with goods to sell to the auction house first (AmbientRules.cpp).
void NoteAhSellTrip();
}
