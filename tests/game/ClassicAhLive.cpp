/*
 * This file is part of the TrinityCore Project. See AUTHORS file for Copyright information
 *
 * This program is free software; you can redistribute it and/or modify it
 * under the terms of the GNU General Public License as published by the
 * Free Software Foundation; either version 2 of the License, or (at your
 * option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but WITHOUT
 * ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or
 * FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License for
 * more details.
 *
 * You should have received a copy of the GNU General Public License along
 * with this program. If not, see <http://www.gnu.org/licenses/>.
 */
#include "tc_catch2.h"
#include <cmath>

#include "../../src/modules/PlayerbotV2/Bot/AhLive.h"

using namespace Playerbot::V2::AhLive;

TEST_CASE("A stay at the auctioneer follows the live spread", "[ClassicAhLive]")
{
    REQUIRE(StayMs(0.0f) == 5000u);
    REQUIRE(StayMs(0.5f) == 50000u);              // the live median
    REQUIRE(StayMs(0.95f) > 230000u);
    REQUIRE(StayMs(1.0f) <= 360000u);             // never past six minutes
    for (float u = 0.0f; u < 0.99f; u += 0.05f)
        REQUIRE(StayMs(u) <= StayMs(u + 0.05f));  // longer the higher the roll
}

TEST_CASE("Posts take the live 2 / 8 / 24 hour shares", "[ClassicAhLive]")
{
    REQUIRE(PostMinutes(0.01f) == 120u);
    REQUIRE(PostMinutes(0.30f) == 480u);
    REQUIRE(PostMinutes(0.73f) == 480u);
    REQUIRE(PostMinutes(0.90f) == 1440u);
}

TEST_CASE("The asking price matches the lowest sane listing, else the market", "[ClassicAhLive]")
{
    // No live price: the caller keeps its own pricing.
    REQUIRE(AskPrice(0, 5000, 10, 0.1f) == 0u);
    // A sane lowest listing (60%..200% of the market): matched 7 times in 10, else 1 silver under.
    REQUIRE(AskPrice(10000, 9050, 10, 0.1f) == 9000u);
    REQUIRE(AskPrice(10000, 9050, 10, 0.9f) == 8900u);
    // A silly cheap or dear lowest listing is not followed: the market price up to 30% over it.
    REQUIRE(AskPrice(10000, 1000, 10, 0.0f) == 10000u);
    REQUIRE(AskPrice(10000, 50000, 10, 1.0f) == 13000u);
    REQUIRE(AskPrice(10000, 0, 10, 0.5f) == 11500u);
    // Never below what a vendor pays, rounded up to the silver; never below 1 silver.
    REQUIRE(AskPrice(10000, 9000, 20050, 0.1f) == 20100u);
    REQUIRE(AskPrice(50, 0, 0, 0.0f) == 100u);
    // Always whole silver.
    REQUIRE(AskPrice(12345, 0, 0, 0.37f) % 100u == 0u);
}

TEST_CASE("A buyer does not pay over the market limit", "[ClassicAhLive]")
{
    REQUIRE(BuyOk(0, 999999, 150));          // no live price: the other guards decide
    REQUIRE(BuyOk(10000, 15000, 150));
    REQUIRE_FALSE(BuyOk(10000, 15001, 150));
}

TEST_CASE("The auction house keeps its live share of the city's bots, spread over its spots", "[ClassicAhLive]")
{
    REQUIRE(CellTarget(150, 2, 25, 8, 30) == 19);   // 38 of 150 over two spots
    REQUIRE(CellTarget(10, 2, 25, 8, 30) == 8);     // a quiet city keeps the fixture
    REQUIRE(CellTarget(600, 2, 25, 8, 30) == 30);   // never over the spot cap
    REQUIRE(CellTarget(150, 0, 25, 8, 30) == 30);   // no spot known: treated as one
}

TEST_CASE("Bots stand where live players stand at an auctioneer: in reach, in front", "[ClassicAhLive]")
{
    for (int i = 0; i < 100; ++i)
    {
        float const u = float(i) / 100.0f;
        float dist = 0.f, angle = 9.f;
        LiveStandSpot(u, u, u, dist, angle);
        REQUIRE(dist >= 1.2f);
        REQUIRE(dist <= 5.0f);                       // in reach of the auctioneer
        REQUIRE(std::fabs(angle) <= 80.0f * 0.0175f); // never behind the counter
    }
    float dist = 0.f, angle = 0.f;
    LiveStandSpot(0.5f, 0.5f, 0.9f, dist, angle);
    REQUIRE(dist == Catch::Approx(2.61f));            // the live median
    REQUIRE(angle == Catch::Approx(24.5f * 0.017453293f));
}
