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

// ForeverBot Creator (Tempritscher / OxideGer): the pure rules in Creator/CreatorRules.h.

#include "tc_catch2.h"

#include "../../src/modules/PlayerbotV2/Creator/CreatorRules.h"
#include "../../src/modules/PlayerbotV2/Creator/CreatorProfessions.h"

using namespace Playerbot::V2::Creator;

TEST_CASE("BotCreator: the five words of .bot create", "[botcreator]")
{
    CreateArgs const a = ParseCreateArgs("Ragnar Human Warrior Tank Male");
    REQUIRE(a.error.empty());
    CHECK(a.name == "Ragnar");
    CHECK(a.race == "human");
    CHECK(a.cls == "warrior");
    CHECK(a.role == "tank");
    CHECK(a.gender == "male");
    CHECK_FALSE(a.hasSurname);
    CHECK_FALSE(a.hasSpec);
    CHECK_FALSE(a.hasLook);
}

TEST_CASE("BotCreator: named arguments in any place, a quoted surname with spaces", "[botcreator]")
{
    CreateArgs const a = ParseCreateArgs("Ragnar --spec protection human warrior tank male --surname \"of the Vale\" --look 3,0,12");
    REQUIRE(a.error.empty());
    CHECK(a.name == "Ragnar");
    CHECK(a.race == "human");
    CHECK(a.hasSurname);
    CHECK(a.surname == "of the Vale");
    CHECK(a.hasSpec);
    CHECK(a.spec == "protection");
    REQUIRE(a.look == std::vector<uint32>{ 3, 0, 12 });
}

TEST_CASE("BotCreator: malformed .bot create arguments are refused", "[botcreator]")
{
    CHECK_FALSE(ParseCreateArgs("").error.empty());
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank").error.empty());                  // missing gender
    {
        // Gender before role is accepted too.
        CreateArgs const swapped = ParseCreateArgs("Testname human warrior male tank --surname \"vom H\xC3\xBC" "gel\"");
        CHECK(swapped.error.empty());
        CHECK(swapped.role == "tank");
        CHECK(swapped.gender == "male");
        CHECK(swapped.surname == "vom H\xC3\xBC" "gel");
        CreateArgs const fem = ParseCreateArgs("Ayla nightelf druid f healer");
        CHECK(fem.role == "healer");
        CHECK(fem.gender == "f");
    }
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male extra").error.empty());       // too many
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male --surname").error.empty());   // no value
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male --surname A --surname B").error.empty());
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male --gear bis").error.empty());  // unknown option
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male --surname \"open").error.empty());
    CHECK_FALSE(ParseCreateArgs("Rag\"nar human warrior tank male").error.empty());
    CHECK_FALSE(ParseCreateArgs("Ragnar human warrior tank male --look 1,,2").error.empty());
    CHECK_FALSE(ParseCreateArgs(std::string(300, 'a')).error.empty());                        // too long
}

TEST_CASE("BotCreator: appearance value lists", "[botcreator]")
{
    std::vector<uint32> v;
    CHECK(ParseLook("1", v));
    CHECK(v == std::vector<uint32>{ 1 });
    CHECK(ParseLook("0,255,7", v));
    CHECK_FALSE(ParseLook("", v));
    CHECK_FALSE(ParseLook("1,", v));
    CHECK_FALSE(ParseLook(",1", v));
    CHECK_FALSE(ParseLook("256", v));
    CHECK_FALSE(ParseLook("1,x", v));
    CHECK_FALSE(ParseLook("-1", v));
    std::string many;
    for (int i = 0; i < 33; ++i)
        many += (i ? ",1" : "1");
    CHECK_FALSE(ParseLook(many, v));
}

TEST_CASE("BotCreator: strict UTF-8", "[botcreator]")
{
    CHECK(IsValidUtf8("Ragnar"));
    CHECK(IsValidUtf8("J\xC3\xB6rg"));                   // Jörg
    CHECK(IsValidUtf8("\xD0\x98\xD0\xB2\xD0\xB0\xD0\xBD"));   // Иван
    CHECK_FALSE(IsValidUtf8("\xC3"));                    // cut short
    CHECK_FALSE(IsValidUtf8("\xC0\xAF"));                // overlong '/'
    CHECK_FALSE(IsValidUtf8("\xED\xA0\x80"));            // surrogate
    CHECK_FALSE(IsValidUtf8("\xF5\x80\x80\x80"));        // above U+10FFFF
    CHECK_FALSE(IsValidUtf8("\xFF"));
    CHECK(Utf8Length("J\xC3\xB6rg") == 4);
}

TEST_CASE("BotCreator: surnames follow the core's 48-character rule and stay chat-safe", "[botcreator]")
{
    std::string why;
    CHECK(SurnameTextOk("Stoneborn", why));
    CHECK(SurnameTextOk("of the Vale", why));
    CHECK(SurnameTextOk(std::string(48, 'a'), why));
    CHECK_FALSE(SurnameTextOk(std::string(49, 'a'), why));
    CHECK_FALSE(SurnameTextOk("", why));
    CHECK_FALSE(SurnameTextOk(" Stone", why));
    CHECK_FALSE(SurnameTextOk("Stone ", why));
    CHECK_FALSE(SurnameTextOk("of  the", why));
    CHECK_FALSE(SurnameTextOk("Stone|cffff0000", why));
    CHECK_FALSE(SurnameTextOk("Stone\nborn", why));
    CHECK_FALSE(SurnameTextOk("\xC3", why));
    // 48 two-byte characters are 96 bytes and still fit.
    std::string umlauts;
    for (int i = 0; i < 48; ++i)
        umlauts += "\xC3\xB6";
    CHECK(SurnameTextOk(umlauts, why));
}

TEST_CASE("BotCreator: every error has a code and a sentence", "[botcreator]")
{
    for (uint8 e = uint8(Error::None); e <= uint8(Error::InternalError); ++e)
    {
        CHECK(std::string(ErrorCode(Error(e))).size() > 1);
        CHECK(std::string(ErrorText(Error(e))).size() > 1);
    }
    CHECK(std::string(ErrorCode(Error::NotOwner)) == "NOT_OWNER");
    CHECK(std::string(ErrorCode(Error::NameUnavailable)) == "NAME_UNAVAILABLE");
}

TEST_CASE("BotCreator: the request limit is per account and per minute", "[botcreator]")
{
    RateLimiter r;
    for (int i = 0; i < 3; ++i)
        CHECK(r.Allow(1, 1000, 3));
    CHECK_FALSE(r.Allow(1, 1000, 3));
    CHECK(r.Allow(2, 1000, 3));          // another account is not affected
    CHECK_FALSE(r.Allow(1, 1059, 3));    // still inside the minute
    CHECK(r.Allow(1, 1060, 3));          // the first stamps have aged out
    CHECK(r.Allow(9, 0, 0));             // 0 = no limit
}

TEST_CASE("BotCreator: the request limiter stays bounded", "[botcreator]")
{
    RateLimiter r;
    for (uint32 a = 0; a < RateLimiter::kMaxAccounts + 50; ++a)
        r.Allow(a, a, 5);
    CHECK(r.Accounts() <= RateLimiter::kMaxAccounts);
}

TEST_CASE("BotCreator: a repeated add-on request id is recognised", "[botcreator]")
{
    ReplayGuard g;
    CHECK_FALSE(g.SeenBefore(1, "a1", 100));
    CHECK(g.SeenBefore(1, "a1", 150));
    CHECK_FALSE(g.SeenBefore(2, "a1", 150));                          // per account
    CHECK_FALSE(g.SeenBefore(1, "a1", 100 + ReplayGuard::kReplayTtlSec + 1));   // expired, then remembered again
    CHECK(RequestIdOk("Ab12"));
    CHECK_FALSE(RequestIdOk(""));
    CHECK_FALSE(RequestIdOk("a|b"));
    CHECK_FALSE(RequestIdOk(std::string(17, 'a')));
}

TEST_CASE("BotCreator: costs and limits never wrap", "[botcreator]")
{
    constexpr uint64 kMax = 99999999999ULL;
    CHECK(ClampCost(-5, kMax) == 0);
    CHECK(ClampCost(0, kMax) == 0);
    CHECK(ClampCost(500, kMax) == 500);
    CHECK(ClampCost(INT64_MAX, kMax) == kMax);
    uint64 out = 0;
    CHECK(AddCostChecked(10, 20, kMax, out));
    CHECK(out == 30);
    CHECK_FALSE(AddCostChecked(kMax, 1, kMax, out));
    CHECK_FALSE(AddCostChecked(UINT64_MAX, UINT64_MAX, kMax, out));
    CHECK(ClampConfig(-1, 0, 200) == 0);
    CHECK(ClampConfig(999, 0, 200) == 200);
    CHECK(CooldownRemaining(110, 100) == 10);
    CHECK(CooldownRemaining(100, 110) == 0);
    CHECK(MayOwnAnother(9, 10));
    CHECK_FALSE(MayOwnAnother(10, 10));
    CHECK(MayOwnAnother(1000, 0));
}

TEST_CASE("BotCreator: the profession list of the add-on", "[botcreator]")
{
    std::vector<uint16> v;
    CHECK(ParseProfessionList("", v));
    CHECK(v.empty());
    REQUIRE(ParseProfessionList("186.164", v));
    CHECK(v == std::vector<uint16>{ 186, 164 });
    REQUIRE(ParseProfessionList("171", v));
    CHECK(v == std::vector<uint16>{ 171 });
    CHECK_FALSE(ParseProfessionList("186.", v));
    CHECK_FALSE(ParseProfessionList(".186", v));
    CHECK_FALSE(ParseProfessionList("186..164", v));
    CHECK_FALSE(ParseProfessionList("abc", v));
    CHECK_FALSE(ParseProfessionList("0", v));
    CHECK_FALSE(ParseProfessionList("70000", v));
    CHECK_FALSE(ParseProfessionList("123456", v));
}

TEST_CASE("BotCreator: a profession choice the realm allows", "[botcreator]")
{
    // nothing picked: the class pairing of the setup pipeline
    CHECK(ProfessionChoiceValid({}, true));
    // one or two different primaries of the realm
    CHECK(ProfessionChoiceValid({ 186 }, true));
    CHECK(ProfessionChoiceValid({ 186, 164 }, true));
    CHECK(ProfessionChoiceValid({ 182, 171 }, false));
    // never three, never the same twice
    CHECK_FALSE(ProfessionChoiceValid({ 186, 164, 171 }, true));
    CHECK_FALSE(ProfessionChoiceValid({ 186, 186 }, true));
    // not a primary profession (Cooking 185, First Aid 129) or not a skill at all
    CHECK_FALSE(ProfessionChoiceValid({ 185 }, true));
    CHECK_FALSE(ProfessionChoiceValid({ 129, 186 }, true));
    CHECK_FALSE(ProfessionChoiceValid({ 9999 }, false));
    // Jewelcrafting and Inscription only where the realm has them
    CHECK_FALSE(ProfessionChoiceValid({ 755 }, true));
    CHECK_FALSE(ProfessionChoiceValid({ 186, 773 }, true));
    CHECK(ProfessionChoiceValid({ 755, 773 }, false));
}

TEST_CASE("BotCreator: the choosable professions per realm", "[botcreator]")
{
    std::vector<uint16> const classic = ChoosableProfessions(true);
    std::vector<uint16> const modern = ChoosableProfessions(false);
    CHECK(classic.size() == 9);
    CHECK(modern.size() == 11);
    CHECK(std::find(classic.begin(), classic.end(), 755) == classic.end());
    CHECK(std::find(modern.begin(), modern.end(), 773) != modern.end());
    for (uint16 skill : modern)
    {
        auto const* p = FindPrimaryProfession(skill);
        REQUIRE(p);
        CHECK(p->apprentice != 0);
    }
    CHECK(FindPrimaryProfession(185) == nullptr);
}
