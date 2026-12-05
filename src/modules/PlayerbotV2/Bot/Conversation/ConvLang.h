// ConvLang - the conversation data of one language beyond English, Russian and German (pure, unit tested with BotConversation).
//
// BotConversation answers a player in their own language: English, Russian and German are written into BotConversation.cpp;
// every other client language has one LangData here (Bot/Conversation/ConvLang<Xx>.cpp): its answer pools, the words a player
// of that language types for each intent, its jokes, ask-backs, repeat answers, follow-up questions, the words for classes,
// activities and professions, and its client's names of the places the bots give directions to.
//
// A language without LangData (or a reader of English) gets the English answer.

#pragma once

#include "../BotConversation.h"

#include <string>
#include <utility>
#include <vector>

namespace Playerbot::V2::ConvData {

// Each pool is ordered short to long: Terse bots draw from the first half only.
struct Pools
{
    std::vector<std::string> rude;
    std::vector<std::string> neutral;
    std::vector<std::string> polite;
};

// The words a player types for an intent: whole words or phrases of the normalized line (lower case, no punctuation).
struct Keywords
{
    std::vector<char const*> you;          // "you" words: tu / toi / te ...
    std::vector<char const*> insult;
    std::vector<char const*> bot;          // with a you-word: "are you a bot"
    std::vector<char const*> bye;
    std::vector<char const*> thanks;
    std::vector<char const*> joke;
    std::vector<char const*> duel;
    std::vector<char const*> way;          // "how do I get to", "where is"
    std::vector<char const*> quest;        // quest words
    std::vector<char const*> quest_plea;   // help / where / how with a quest word
    std::vector<char const*> quest_join;   // together / want with a quest word
    std::vector<char const*> guild;
    std::vector<char const*> trade;        // professions, crafting
    std::vector<char const*> want_trade;
    std::vector<char const*> where_from;
    std::vector<char const*> name;
    std::vector<char const*> where_you;
    std::vector<char const*> level;
    std::vector<char const*> cls;
    std::vector<char const*> how;
    std::vector<char const*> doing;
    std::vector<char const*> group;        // group / dungeon words ...
    std::vector<char const*> group_ask;    // ... with one of these: an invite
    std::vector<char const*> like;
    std::vector<char const*> help;
    std::vector<char const*> compliment;
    std::vector<char const*> greet;
    std::vector<char const*> question;     // question words that open a line
};

// A place the bots give directions to, by its English name in BotConversation.cpp's table.
struct Dest
{
    char const* en;
    char const* keys[3];                   // what a player types (lower case); nullptr when fewer
    char const* name;                      // the client's name
    char const* route;
};

struct LangData
{
    Pools const& (*pools)(ConvIntent intent, int variant);
    Pools ask_back;
    Pools again;
    Pools insistent;
    std::vector<std::string> jokes;
    std::vector<std::string> follow_ups;
    std::vector<std::pair<char const*, char const*>> words;   // English class / activity / profession word -> this language
    char const* and_word;                  // joins two professions
    char const* zone_fallback;             // "around here"
    std::vector<Dest> dests;
    Keywords keys;
    // Keywords match anywhere in the line, not only as whole words: Korean and Chinese put endings and particles right after a
    // word ("몇렙이야", "你在哪里"), so a whole-word match would miss them.
    bool substring = false;
};

LangData const& French();
LangData const& SpanishSpain();
LangData const& SpanishMexico();
LangData const& Brazilian();
LangData const& Korean();
LangData const& SimplifiedChinese();
LangData const& TraditionalChinese();

// The data of a Locale::Lang number, or nullptr (English, Russian, German, or a language without data yet).
LangData const* DataFor(uint8_t lang);
// Every language with data, for the classification (a player's words are recognized whatever their client).
std::vector<LangData const*> const& AllData();

// `en` in that language's words, or `en` when it has none.
std::string Word(LangData const& d, std::string const& en);

} // namespace Playerbot::V2::ConvData
