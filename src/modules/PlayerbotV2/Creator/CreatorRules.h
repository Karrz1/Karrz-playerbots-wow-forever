// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
//
// CreatorRules.h: the pure rules of the ForeverBot Creator, free of game types so they are unit tested
// (tests/game/ClassicBotCreatorRules.cpp): the structured error codes, the argument grammar of `.bot create`,
// UTF-8 and surname text checks, the per-account request rate limit, the duplicate-request guard of the add-on
// protocol and the overflow-safe cost arithmetic. Everything that touches the game lives in BotCreatorService.
#pragma once

#include "Define.h"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <deque>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace Playerbot::V2::Creator
{

// The structured result of every Creator operation. The add-on receives ErrorCode(); players read ErrorText().
enum class Error : uint8
{
    None,
    FeatureDisabled,
    BackendUnavailable,
    PermissionDenied,
    NotOwner,
    InvalidName,
    NameUnavailable,
    InvalidSurname,
    InvalidRace,
    InvalidClass,
    InvalidRaceClass,
    InvalidFaction,
    InvalidGender,
    InvalidRole,
    InvalidSpec,
    InvalidAppearance,
    InvalidProfession,
    BotNotFound,
    BotNotPersistent,
    BotOnline,
    BotBusy,
    GroupFull,
    InstanceRestricted,
    OwnerLimitReached,
    PoolLimitReached,
    HireRestricted,
    InsufficientFunds,
    CooldownActive,
    RateLimited,
    CreationFailed,
    PersistenceFailed,
    LoginPending,
    LoginFailed,
    UnsupportedCapability,
    BadArguments,
    DuplicateRequest,
    InternalError,
};

inline char const* ErrorCode(Error e)
{
    switch (e)
    {
        case Error::None:                  return "OK";
        case Error::FeatureDisabled:       return "FEATURE_DISABLED";
        case Error::BackendUnavailable:    return "BACKEND_UNAVAILABLE";
        case Error::PermissionDenied:      return "PERMISSION_DENIED";
        case Error::NotOwner:              return "NOT_OWNER";
        case Error::InvalidName:           return "INVALID_NAME";
        case Error::NameUnavailable:       return "NAME_UNAVAILABLE";
        case Error::InvalidSurname:        return "INVALID_SURNAME";
        case Error::InvalidRace:           return "INVALID_RACE";
        case Error::InvalidClass:          return "INVALID_CLASS";
        case Error::InvalidRaceClass:      return "INVALID_RACE_CLASS";
        case Error::InvalidFaction:        return "INVALID_FACTION";
        case Error::InvalidGender:         return "INVALID_GENDER";
        case Error::InvalidRole:           return "INVALID_ROLE";
        case Error::InvalidSpec:           return "INVALID_SPEC";
        case Error::InvalidAppearance:     return "INVALID_APPEARANCE";
        case Error::InvalidProfession:     return "INVALID_PROFESSION";
        case Error::BotNotFound:           return "BOT_NOT_FOUND";
        case Error::BotNotPersistent:      return "BOT_NOT_PERSISTENT";
        case Error::BotOnline:             return "BOT_ONLINE";
        case Error::BotBusy:               return "BOT_BUSY";
        case Error::GroupFull:             return "GROUP_FULL";
        case Error::InstanceRestricted:    return "INSTANCE_RESTRICTED";
        case Error::OwnerLimitReached:     return "OWNER_LIMIT_REACHED";
        case Error::PoolLimitReached:      return "POOL_LIMIT_REACHED";
        case Error::HireRestricted:        return "HIRE_RESTRICTED";
        case Error::InsufficientFunds:     return "INSUFFICIENT_FUNDS";
        case Error::CooldownActive:        return "COOLDOWN_ACTIVE";
        case Error::RateLimited:           return "RATE_LIMITED";
        case Error::CreationFailed:        return "CREATION_FAILED";
        case Error::PersistenceFailed:     return "PERSISTENCE_FAILED";
        case Error::LoginPending:          return "LOGIN_PENDING";
        case Error::LoginFailed:           return "LOGIN_FAILED";
        case Error::UnsupportedCapability: return "UNSUPPORTED_CAPABILITY";
        case Error::BadArguments:          return "BAD_ARGUMENTS";
        case Error::DuplicateRequest:      return "DUPLICATE_REQUEST";
        case Error::InternalError:         return "INTERNAL_ERROR";
    }
    return "INTERNAL_ERROR";
}

// The default player-facing sentence for an error. The service adds the detail (which value, how long) where it helps.
inline char const* ErrorText(Error e)
{
    switch (e)
    {
        case Error::None:                  return "Done.";
        case Error::FeatureDisabled:       return "The bot creator is not enabled on this realm.";
        case Error::BackendUnavailable:    return "The bot system is not ready.";
        case Error::PermissionDenied:      return "You are not allowed to do that.";
        case Error::NotOwner:              return "That is not one of your companions.";
        case Error::InvalidName:           return "That name is not allowed.";
        case Error::NameUnavailable:       return "The requested name is unavailable.";
        case Error::InvalidSurname:        return "That surname is not allowed.";
        case Error::InvalidRace:           return "Unknown or unavailable race.";
        case Error::InvalidClass:          return "Unknown or unavailable class.";
        case Error::InvalidRaceClass:      return "That race cannot be that class.";
        case Error::InvalidFaction:        return "That race is from the other faction.";
        case Error::InvalidGender:         return "Gender must be male or female.";
        case Error::InvalidRole:           return "That class cannot play that role.";
        case Error::InvalidSpec:           return "That specialization does not fit the class and role.";
        case Error::InvalidAppearance:     return "That appearance is not available.";
        case Error::InvalidProfession:     return "Pick up to two different primary professions this realm has.";
        case Error::BotNotFound:           return "No companion of yours has that name.";
        case Error::BotNotPersistent:      return "Only your own permanent companions can be changed.";
        case Error::BotOnline:             return "The companion must be offline: `.bot dismiss` it first.";
        case Error::BotBusy:               return "A change to that companion is still being saved. Try again in a moment.";
        case Error::GroupFull:             return "Your group is full.";
        case Error::InstanceRestricted:    return "Not inside a dungeon, raid or battleground.";
        case Error::OwnerLimitReached:     return "You already have the most companions allowed.";
        case Error::PoolLimitReached:      return "The realm has no room for another bot right now.";
        case Error::HireRestricted:        return "This realm uses hired bots: hire one from a Sellsword Captain instead.";
        case Error::InsufficientFunds:     return "You do not have enough money.";
        case Error::CooldownActive:        return "You did that too recently.";
        case Error::RateLimited:           return "Too many requests. Wait a minute.";
        case Error::CreationFailed:        return "The companion could not be created.";
        case Error::PersistenceFailed:     return "The change could not be saved.";
        case Error::LoginPending:          return "The companion was created and is on the way.";
        case Error::LoginFailed:           return "The companion was created but could not log in: `.bot call` it.";
        case Error::UnsupportedCapability: return "That is not supported.";
        case Error::BadArguments:          return "Wrong arguments.";
        case Error::DuplicateRequest:      return "That request was already handled.";
        case Error::InternalError:         return "Something went wrong. The server log has the details.";
    }
    return "Something went wrong.";
}

// The operations the Creator audits, cools down and rate limits.
enum class Operation : uint8
{
    Create,
    NameCheck,
    Rename,
    Surname,
    Customize,
    Randomize,
    Transfer,
    Count
};

inline char const* OperationName(Operation op)
{
    switch (op)
    {
        case Operation::Create:    return "create";
        case Operation::NameCheck: return "namecheck";
        case Operation::Rename:    return "rename";
        case Operation::Surname:   return "surname";
        case Operation::Customize: return "customize";
        case Operation::Randomize: return "randomize";
        case Operation::Transfer:  return "transfer";
        case Operation::Count:     break;
    }
    return "?";
}

// ---- text ---------------------------------------------------------------------------------------------------------------------

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF.
inline bool IsValidUtf8(std::string_view s)
{
    size_t i = 0;
    while (i < s.size())
    {
        unsigned char const c = static_cast<unsigned char>(s[i]);
        size_t len = 0;
        uint32 cp = 0;
        if (c < 0x80)                { ++i; continue; }
        else if ((c & 0xE0) == 0xC0) { len = 2; cp = c & 0x1F; }
        else if ((c & 0xF0) == 0xE0) { len = 3; cp = c & 0x0F; }
        else if ((c & 0xF8) == 0xF0) { len = 4; cp = c & 0x07; }
        else                         return false;
        if (i + len > s.size())
            return false;
        for (size_t k = 1; k < len; ++k)
        {
            unsigned char const cc = static_cast<unsigned char>(s[i + k]);
            if ((cc & 0xC0) != 0x80)
                return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if ((len == 2 && cp < 0x80) || (len == 3 && cp < 0x800) || (len == 4 && cp < 0x10000))
            return false;   // overlong
        if (cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += len;
    }
    return true;
}

// Code points in valid UTF-8 (the caller checked it).
inline size_t Utf8Length(std::string_view s)
{
    size_t n = 0;
    for (char c : s)
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
            ++n;
    return n;
}

// The core's surname rule (Classic 1.60 "Name Surname", WorldSession::HandleCharCreateOpcode): up to 48 characters,
// no name check. The Creator adds what a typed chat argument needs on top, never less: valid UTF-8, no control
// characters, no '|' (the chat link and colour escape), no leading, trailing or doubled spaces. Empty is not a surname:
// clearing one is its own command word.
constexpr size_t kMaxSurnameChars = 48;

inline bool SurnameTextOk(std::string_view s, std::string& why)
{
    if (s.empty())
    { why = "the surname is empty"; return false; }
    if (!IsValidUtf8(s))
    { why = "the surname is not valid text"; return false; }
    if (Utf8Length(s) > kMaxSurnameChars)
    { why = "the surname is longer than 48 characters"; return false; }
    if (s.front() == ' ' || s.back() == ' ')
    { why = "the surname starts or ends with a space"; return false; }
    for (size_t i = 0; i < s.size(); ++i)
    {
        unsigned char const c = static_cast<unsigned char>(s[i]);
        if (c < 0x20 || c == 0x7F)
        { why = "the surname has a control character"; return false; }
        if (c == '|')
        { why = "the surname has a '|'"; return false; }
        if (c == ' ' && i + 1 < s.size() && s[i + 1] == ' ')
        { why = "the surname has two spaces in a row"; return false; }
    }
    return true;
}

inline std::string ToLowerAscii(std::string_view s)
{
    std::string out(s);
    for (char& c : out)
        c = char(std::tolower(static_cast<unsigned char>(c)));
    return out;
}

// ---- `.bot create` grammar -------------------------------------------------------------------------------------------------------
//
//   .bot create <name> <race> <class> <role> <gender> [--surname <surname>] [--spec <spec>] [--look <v1,v2,...>]
//
// Words are separated by spaces; a value with spaces is put in double quotes (--surname "of the Vale"). Each named argument
// may appear once. The command framework gives the handler the text after "create" (Tail), parsed here and nowhere else.

constexpr size_t kMaxArgumentBytes = 256;
constexpr size_t kMaxTokens        = 16;
constexpr size_t kMaxLookValues    = 32;
constexpr uint32 kMaxLookValue     = 255;

// Splits on spaces; "..." keeps spaces inside one token (no escapes inside quotes). False with `error` on an unclosed
// quote, too many tokens or too long a text.
inline bool Tokenize(std::string_view text, std::vector<std::string>& out, std::string& error)
{
    out.clear();
    if (text.size() > kMaxArgumentBytes)
    { error = "the arguments are too long"; return false; }
    size_t i = 0;
    while (i < text.size())
    {
        while (i < text.size() && (text[i] == ' ' || text[i] == '\t'))
            ++i;
        if (i >= text.size())
            break;
        std::string tok;
        if (text[i] == '"')
        {
            size_t const end = text.find('"', i + 1);
            if (end == std::string_view::npos)
            { error = "a quote is not closed"; return false; }
            tok.assign(text.substr(i + 1, end - i - 1));
            i = end + 1;
            if (i < text.size() && text[i] != ' ' && text[i] != '\t')
            { error = "text right after a closing quote"; return false; }
        }
        else
        {
            size_t const start = i;
            while (i < text.size() && text[i] != ' ' && text[i] != '\t')
            {
                if (text[i] == '"')
                { error = "a quote inside a word"; return false; }
                ++i;
            }
            tok.assign(text.substr(start, i - start));
        }
        if (out.size() >= kMaxTokens)
        { error = "too many words"; return false; }
        out.push_back(std::move(tok));
    }
    return true;
}

// "3,0,12": the appearance values (0 = rolled). False on an empty entry, a non-number, a value above kMaxLookValue or more
// than kMaxLookValues values.
inline bool ParseLook(std::string_view text, std::vector<uint32>& out)
{
    out.clear();
    if (text.empty())
        return false;
    size_t start = 0;
    while (start <= text.size())
    {
        size_t const comma = text.find(',', start);
        std::string_view const part = text.substr(start, comma == std::string_view::npos ? std::string_view::npos : comma - start);
        if (part.empty() || part.size() > 3)
            return false;
        uint32 v = 0;
        for (char c : part)
        {
            if (c < '0' || c > '9')
                return false;
            v = v * 10 + uint32(c - '0');
        }
        if (v > kMaxLookValue || out.size() >= kMaxLookValues)
            return false;
        out.push_back(v);
        if (comma == std::string_view::npos)
            break;
        start = comma + 1;
    }
    return true;
}

struct CreateArgs
{
    std::string name;
    std::string race;
    std::string cls;
    std::string role;
    std::string gender;
    bool hasSurname = false;
    std::string surname;
    bool hasSpec = false;
    std::string spec;
    bool hasLook = false;
    std::vector<uint32> look;
    std::string error;   // empty = parsed
};

inline CreateArgs ParseCreateArgs(std::string_view text)
{
    CreateArgs a;
    std::vector<std::string> tok;
    if (!Tokenize(text, tok, a.error))
        return a;
    std::vector<std::string> positional;
    for (size_t i = 0; i < tok.size(); ++i)
    {
        std::string const& t = tok[i];
        if (t.size() > 2 && t[0] == '-' && t[1] == '-')
        {
            std::string const key = ToLowerAscii(t.substr(2));
            if (i + 1 >= tok.size())
            { a.error = "--" + key + " needs a value"; return a; }
            std::string const& value = tok[++i];
            if (key == "surname")
            {
                if (a.hasSurname) { a.error = "--surname given twice"; return a; }
                a.hasSurname = true;
                a.surname = value;
            }
            else if (key == "spec")
            {
                if (a.hasSpec) { a.error = "--spec given twice"; return a; }
                a.hasSpec = true;
                a.spec = value;
            }
            else if (key == "look")
            {
                if (a.hasLook) { a.error = "--look given twice"; return a; }
                a.hasLook = true;
                if (!ParseLook(value, a.look))
                { a.error = "--look takes numbers separated by commas, e.g. --look 3,0,12"; return a; }
            }
            else
            { a.error = "unknown option --" + key; return a; }
            continue;
        }
        positional.push_back(t);
    }
    if (positional.size() != 5)
    {
        a.error = positional.size() < 5 ? "missing arguments" : "too many arguments";
        return a;
    }
    a.name = positional[0];
    a.race = ToLowerAscii(positional[1]);
    a.cls = ToLowerAscii(positional[2]);
    a.role = ToLowerAscii(positional[3]);
    a.gender = ToLowerAscii(positional[4]);
    // Role and gender in either order (`tank male` or `male tank`): the gender words cannot be a role.
    auto const isGender = [](std::string const& w) { return w == "male" || w == "m" || w == "female" || w == "f"; };
    if (isGender(a.role) && !isGender(a.gender))
        std::swap(a.role, a.gender);
    return a;
}

// ---- limits -------------------------------------------------------------------------------------------------------------------

// A configured integer held inside [lo, hi]; out of range goes to the nearer bound.
inline int64 ClampConfig(int64 value, int64 lo, int64 hi)
{
    return std::clamp(value, lo, hi);
}

// A configured price: negative is free, above `maxMoney` is `maxMoney`.
inline uint64 ClampCost(int64 configured, uint64 maxMoney)
{
    if (configured <= 0)
        return 0;
    return std::min<uint64>(uint64(configured), maxMoney);
}

// a + b without wrapping. False when it would exceed `max`.
inline bool AddCostChecked(uint64 a, uint64 b, uint64 max, uint64& out)
{
    if (a > max || b > max - a)
        return false;
    out = a + b;
    return true;
}

// Seconds left of a cooldown that ends at `until` (unix seconds). 0 = over.
inline uint64 CooldownRemaining(uint64 until, uint64 now)
{
    return until > now ? until - now : 0;
}

// Owned companions against the Creator's cap. `max` 0 = the Creator sets no cap of its own.
inline bool MayOwnAnother(size_t owned, uint32 max)
{
    return max == 0 || owned < max;
}

// Requests per account per minute, shared by the commands and the add-on (one limiter for both). Bounded: each account keeps
// at most `maxPerMinute` stamps and the map at most kMaxAccounts accounts (the stalest goes first).
class RateLimiter
{
public:
    static constexpr size_t kMaxAccounts = 4096;

    // True when the request is allowed (and counted). `maxPerMinute` 0 = no limit.
    bool Allow(uint32 account, uint64 nowSec, uint32 maxPerMinute)
    {
        if (maxPerMinute == 0)
            return true;
        auto it = stamps_.find(account);
        if (it == stamps_.end())
        {
            if (stamps_.size() >= kMaxAccounts)
                EvictStalest();
            it = stamps_.emplace(account, std::deque<uint64>{}).first;
        }
        std::deque<uint64>& q = it->second;
        while (!q.empty() && q.front() + 60 <= nowSec)
            q.pop_front();
        if (q.size() >= maxPerMinute)
            return false;
        q.push_back(nowSec);
        return true;
    }

    void Forget(uint32 account) { stamps_.erase(account); }
    size_t Accounts() const { return stamps_.size(); }

private:
    void EvictStalest()
    {
        auto stalest = stamps_.end();
        uint64 oldest = UINT64_MAX;
        for (auto it = stamps_.begin(); it != stamps_.end(); ++it)
        {
            uint64 const last = it->second.empty() ? 0 : it->second.back();
            if (last < oldest)
            {
                oldest = last;
                stalest = it;
            }
        }
        if (stalest != stamps_.end())
            stamps_.erase(stalest);
    }

    std::unordered_map<uint32, std::deque<uint64>> stamps_;
};

// The add-on's mutation requests carry a client request id: the same id from the same account within kReplayTtlSec is the
// same click arriving twice (a resend, a reconnect) and is not carried out again. Bounded per account.
class ReplayGuard
{
public:
    static constexpr uint64 kReplayTtlSec  = 120;
    static constexpr size_t kMaxPerAccount = 64;
    static constexpr size_t kMaxAccounts   = 4096;

    // True when (account, requestId) was seen within the TTL; otherwise it is remembered and false is returned.
    bool SeenBefore(uint32 account, std::string const& requestId, uint64 nowSec)
    {
        auto it = seen_.find(account);
        if (it == seen_.end())
        {
            if (seen_.size() >= kMaxAccounts)
                seen_.erase(seen_.begin());
            it = seen_.emplace(account, std::deque<std::pair<std::string, uint64>>{}).first;
        }
        auto& q = it->second;
        while (!q.empty() && q.front().second + kReplayTtlSec <= nowSec)
            q.pop_front();
        for (auto const& [id, at] : q)
            if (id == requestId)
                return true;
        if (q.size() >= kMaxPerAccount)
            q.pop_front();
        q.emplace_back(requestId, nowSec);
        return false;
    }

    void Forget(uint32 account) { seen_.erase(account); }

private:
    std::unordered_map<uint32, std::deque<std::pair<std::string, uint64>>> seen_;
};

// A request id from the add-on: 1-16 characters of [0-9A-Za-z].
inline bool RequestIdOk(std::string_view id)
{
    if (id.empty() || id.size() > 16)
        return false;
    return std::ranges::all_of(id, [](char c) { return std::isalnum(static_cast<unsigned char>(c)) != 0; });
}

} // namespace Playerbot::V2::Creator
