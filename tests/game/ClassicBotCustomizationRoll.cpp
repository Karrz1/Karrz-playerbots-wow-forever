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

#include "../../src/modules/PlayerbotV2/Fleet/BotCustomizationRoll.h"

using namespace Playerbot::V2;

TEST_CASE("Bot customization roll honours dependent choices", "[botcustomization]")
{
    // Option 1 = hair style (choices 10, 11); option 2 = hair colour whose choices 20 and 21 exist only for
    // style 10 and style 11. The colour option comes BEFORE the style in the list, as option ids need not be ordered.
    std::vector<CustomizationRollOption> options(2);
    options[0].id = 2;
    options[0].choices = { { 20, { { 10 } } }, { 21, { { 11 } } } };
    options[1].id = 1;
    options[1].choices = { { 10, {} }, { 11, {} } };

    std::mt19937 rng(1234);
    for (int i = 0; i < 500; ++i)
    {
        auto const rolled = RollCustomizationChoices(options, rng);
        REQUIRE(rolled.size() == 2);
        CHECK(rolled[0].first == 1);
        CHECK(rolled[1].first == 2);
        CHECK(rolled[1].second == rolled[0].second + 10);   // 10 -> 20, 11 -> 21
    }
}

TEST_CASE("Bot customization roll leaves out an option that can never be offered", "[botcustomization]")
{
    std::vector<CustomizationRollOption> options(2);
    options[0].id = 1;
    options[0].choices = { { 10, {} } };
    options[1].id = 2;
    options[1].choices = { { 20, { { 99 } } } };   // needs a choice nobody can select

    std::mt19937 rng(1);
    auto const rolled = RollCustomizationChoices(options, rng);
    REQUIRE(rolled.size() == 1);
    CHECK(rolled[0] == std::pair<uint32, uint32>{ 1, 10 });
}

namespace {
// Creator order: option 7 skin (choices 70..72), option 3 hair style (30, 31), option 5 hair colour whose choice 50
// exists for every style and 51 only for style 31.
std::vector<CustomizationRollOption> PickOptions()
{
    std::vector<CustomizationRollOption> options(3);
    options[0].id = 7;
    options[0].choices = { { 70, {} }, { 71, {} }, { 72, {} } };
    options[1].id = 3;
    options[1].choices = { { 30, {} }, { 31, {} } };
    options[2].id = 5;
    options[2].choices = { { 50, {} }, { 51, { { 31 } } } };
    return options;
}
}

TEST_CASE("Bot customization pick takes the chosen numbers in creator order", "[botcustomization]")
{
    std::mt19937 rng(7);
    auto const picked = PickCustomizationChoices(PickOptions(), { 3, 2, 2 }, rng);
    REQUIRE(picked.error == CustomizationPickError::None);
    CHECK(picked.choices == std::vector<std::pair<uint32, uint32>>{ { 3, 31 }, { 5, 51 }, { 7, 72 } });
}

TEST_CASE("Bot customization pick rolls what is left out, around the chosen values", "[botcustomization]")
{
    std::mt19937 rng(3);
    for (int i = 0; i < 200; ++i)
    {
        // Only the hair colour that needs style 31 is chosen: the style roll must land on 31.
        auto const picked = PickCustomizationChoices(PickOptions(), { 0, 0, 2 }, rng);
        REQUIRE(picked.error == CustomizationPickError::None);
        REQUIRE(picked.choices.size() == 3);
        CHECK(picked.choices[0] == std::pair<uint32, uint32>{ 3, 31 });
        CHECK(picked.choices[1] == std::pair<uint32, uint32>{ 5, 51 });
    }
    auto const none = PickCustomizationChoices(PickOptions(), {}, rng);
    CHECK(none.error == CustomizationPickError::None);
    CHECK(none.choices.size() == 3);
}

TEST_CASE("Bot customization pick refuses values the options cannot take", "[botcustomization]")
{
    std::mt19937 rng(5);
    auto picked = PickCustomizationChoices(PickOptions(), { 1, 1, 1, 1 }, rng);
    CHECK(picked.error == CustomizationPickError::TooManyValues);

    picked = PickCustomizationChoices(PickOptions(), { 4 }, rng);
    CHECK(picked.error == CustomizationPickError::ValueOutOfRange);
    CHECK(picked.option == 0);

    picked = PickCustomizationChoices(PickOptions(), { 1, 3 }, rng);
    CHECK(picked.error == CustomizationPickError::ValueOutOfRange);
    CHECK(picked.option == 1);

    picked = PickCustomizationChoices(PickOptions(), { 1, 1, 2 }, rng);   // colour 51 needs style 31, style 30 chosen
    CHECK(picked.error == CustomizationPickError::DependencyUnmet);
    CHECK(picked.option == 2);
}
