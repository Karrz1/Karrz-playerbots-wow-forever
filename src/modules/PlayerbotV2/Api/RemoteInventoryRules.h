// SPDX-License-Identifier: GPL-2.0-or-later
// RemoteInventoryRules - the pure part of the remote inventory (ForeverBots Remote, phase 2): which bots a player may manage
// from the panel, how the panel names a place in a bot's bags, and the guards against a repeated or flooded request. No engine
// types: the game side is Session/AddonRemote.cpp. Tested in tests/game/ClassicRemoteInventory.cpp.
//
// Wire places. The panel names a place as <container>,<slot>:
//     0          backpack, slot 0..
//     1..4       the four bag slots, slot 0..bag size-1
//     100        worn equipment, slot = equipment slot
//     200..208   the bank: 200 is the bank's own tab, 201..208 its bags (Classic 1.60 keeps the bank's own slots in a container
//                in bank bag slot 63, BankBagSlots in Player.h)
//     300        key ring, slot 0..31
// ToEngine turns that into the engine's (bag, slot) byte pair; the numbers below mirror Player.h and are checked against it by
// static_asserts in AddonRemote.cpp.

#pragma once

#include <cstdint>
#include <deque>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

namespace Playerbot::V2::RemoteInventory {

// ---- who may be managed (Playerbot.Remote.Scope) ----------------------------------------------------------------------
enum ScopeBits : std::uint8_t
{
    SCOPE_COMPANIONS = 0x01,   // bots made for the player (.bot add, hired, created) on a bot account
    SCOPE_ALTS       = 0x02,   // the player's own characters of the same account, logged in as bots
    SCOPE_ALL        = SCOPE_COMPANIONS | SCOPE_ALTS
};

constexpr bool ScopeAllows(std::uint8_t scope, bool is_alt)
{
    return (scope & (is_alt ? SCOPE_ALTS : SCOPE_COMPANIONS)) != 0;
}

// ---- engine constants (mirrors Player.h; asserted in AddonRemote.cpp) ---------------------------------------------------
namespace Engine {
constexpr std::uint8_t BAG_0               = 255;   // INVENTORY_SLOT_BAG_0
constexpr std::uint8_t EQUIPMENT_END       = 19;    // EQUIPMENT_SLOT_END
constexpr std::uint8_t BAG_SLOT_START      = 30;    // INVENTORY_SLOT_BAG_START
constexpr std::uint8_t BAG_SLOT_END        = 34;    // INVENTORY_SLOT_BAG_END
constexpr std::uint8_t PACK_START          = 35;    // INVENTORY_SLOT_ITEM_START
constexpr std::uint8_t PACK_END            = 63;    // INVENTORY_SLOT_ITEM_END
constexpr std::uint8_t BANK_BAG_START      = 63;    // BANK_SLOT_BAG_START
constexpr std::uint8_t BANK_BAG_END        = 72;    // BANK_SLOT_BAG_END
constexpr std::uint8_t KEYRING_START       = 112;   // KEYRING_SLOT_START
constexpr std::uint8_t KEYRING_END         = 144;   // KEYRING_SLOT_END
}

namespace Wire {
constexpr std::uint16_t BACKPACK   = 0;
constexpr std::uint16_t BAG_FIRST  = 1;
constexpr std::uint16_t BAG_LAST   = 4;
constexpr std::uint16_t EQUIPMENT  = 100;
constexpr std::uint16_t BANK_FIRST = 200;
constexpr std::uint16_t BANK_LAST  = 208;
constexpr std::uint16_t KEYRING    = 300;
}

struct EnginePos
{
    std::uint8_t bag = 0;
    std::uint8_t slot = 0;
    constexpr std::uint16_t Packed() const { return std::uint16_t((std::uint16_t(bag) << 8) | slot); }
    constexpr bool operator==(EnginePos const&) const = default;
};

enum class Area : std::uint8_t { Bags, Equipment, Bank, KeyRing };

struct Place
{
    std::uint16_t container = 0;
    std::uint8_t slot = 0;
    constexpr bool operator==(Place const&) const = default;
};

constexpr Area AreaOf(std::uint16_t container)
{
    if (container == Wire::EQUIPMENT) return Area::Equipment;
    if (container >= Wire::BANK_FIRST && container <= Wire::BANK_LAST) return Area::Bank;
    if (container == Wire::KEYRING) return Area::KeyRing;
    return Area::Bags;
}

// The engine place of a wire place; nullopt for a container or slot that cannot exist. The size of a bag is not known here: the
// game side checks the slot against the real bag (Player::IsValidPos).
constexpr std::optional<EnginePos> ToEngine(Place p)
{
    using namespace Engine;
    if (p.container == Wire::BACKPACK)
    {
        if (p.slot >= PACK_END - PACK_START) return std::nullopt;
        return EnginePos{ BAG_0, std::uint8_t(PACK_START + p.slot) };
    }
    if (p.container >= Wire::BAG_FIRST && p.container <= Wire::BAG_LAST)
        return EnginePos{ std::uint8_t(BAG_SLOT_START + p.container - Wire::BAG_FIRST), p.slot };
    if (p.container == Wire::EQUIPMENT)
    {
        if (p.slot >= EQUIPMENT_END) return std::nullopt;
        return EnginePos{ BAG_0, p.slot };
    }
    if (p.container >= Wire::BANK_FIRST && p.container <= Wire::BANK_LAST)
        return EnginePos{ std::uint8_t(BANK_BAG_START + p.container - Wire::BANK_FIRST), p.slot };
    if (p.container == Wire::KEYRING)
    {
        if (p.slot >= KEYRING_END - KEYRING_START) return std::nullopt;
        return EnginePos{ BAG_0, std::uint8_t(KEYRING_START + p.slot) };
    }
    return std::nullopt;
}

// The wire place of an engine place (the item's own GetBagSlot/GetSlot); nullopt for a place the panel does not show (buyback,
// the bag slots themselves, child equipment).
constexpr std::optional<Place> FromEngine(EnginePos e)
{
    using namespace Engine;
    if (e.bag == BAG_0)
    {
        if (e.slot < EQUIPMENT_END) return Place{ Wire::EQUIPMENT, e.slot };
        if (e.slot >= PACK_START && e.slot < PACK_END) return Place{ Wire::BACKPACK, std::uint8_t(e.slot - PACK_START) };
        if (e.slot >= KEYRING_START && e.slot < KEYRING_END) return Place{ Wire::KEYRING, std::uint8_t(e.slot - KEYRING_START) };
        return std::nullopt;
    }
    if (e.bag >= BAG_SLOT_START && e.bag < BAG_SLOT_END)
        return Place{ std::uint16_t(Wire::BAG_FIRST + e.bag - BAG_SLOT_START), e.slot };
    if (e.bag >= BANK_BAG_START && e.bag < BANK_BAG_END)
        return Place{ std::uint16_t(Wire::BANK_FIRST + e.bag - BANK_BAG_START), e.slot };
    return std::nullopt;
}

// The container wire code of a bag that sits in engine bag slot `bag_slot` (a bag itself: 30..33 or 63..71); 0xFFFF for none.
constexpr std::uint16_t ContainerOfBagSlot(std::uint8_t bag_slot)
{
    using namespace Engine;
    if (bag_slot >= BAG_SLOT_START && bag_slot < BAG_SLOT_END) return std::uint16_t(Wire::BAG_FIRST + bag_slot - BAG_SLOT_START);
    if (bag_slot >= BANK_BAG_START && bag_slot < BANK_BAG_END) return std::uint16_t(Wire::BANK_FIRST + bag_slot - BANK_BAG_START);
    return 0xFFFF;
}

// ---- actions ----------------------------------------------------------------------------------------------------------
enum class Op : std::uint8_t { None, Move, Split, Equip, Unequip, Give, Enchant };

constexpr Op ParseOp(std::string_view w)
{
    if (w == "move")    return Op::Move;
    if (w == "split")   return Op::Split;
    if (w == "equip")   return Op::Equip;
    if (w == "unequip") return Op::Unequip;
    if (w == "give")    return Op::Give;
    if (w == "enchant") return Op::Enchant;
    return Op::None;
}

// Answers of INV_ACT_RESP (first field). "ok" is the only success.
namespace Answer {
constexpr char const* Ok         = "ok";
constexpr char const* Dup        = "dup";          // the token was done before: nothing done again
constexpr char const* Busy       = "busy";         // rate limit
constexpr char const* Off        = "off";          // Playerbot.Remote.Enable / Scope
constexpr char const* Auth       = "auth";         // not the player's bot
constexpr char const* Offline    = "offline";      // the bot is not logged in as a bot (stored data only)
constexpr char const* BadArgs    = "bad";          // malformed request
constexpr char const* Changed    = "changed";      // the item is no longer where/what the panel saw: refresh
constexpr char const* State      = "state";        // bot in combat, dead, on a flight, trading, casting
constexpr char const* NeedBanker = "banker";       // a bank place needs a banker in reach of the bot
constexpr char const* Refused    = "refused";      // the game refused it (no room, wrong slot, cannot use ...)
constexpr char const* Bound      = "bound";        // soulbound or quest item: cannot be traded
constexpr char const* TooFar     = "far";          // trade partner out of trade range
constexpr char const* Target     = "target";       // trade partner not valid (not the owner, not one of his bots, offline, busy)
}

// ---- repeat and flood guards -----------------------------------------------------------------------------------------
// The panel sends a token with every action. A request that arrives twice (a resend, two clients answering) is done once: the
// ledger remembers the last `capacity` tokens per account.
class TokenLedger
{
public:
    explicit TokenLedger(std::size_t capacity = 64) : _capacity(capacity ? capacity : 1) { }

    // true = first time (remembered now); false = seen before.
    bool Claim(std::uint32_t account, std::string const& token)
    {
        if (token.empty()) return true;   // no token: no repeat protection asked for
        auto& list = _seen[account];
        for (std::string const& t : list)
            if (t == token) return false;
        list.push_back(token);
        while (list.size() > _capacity) list.pop_front();
        return true;
    }

    void Forget(std::uint32_t account) { _seen.erase(account); }

private:
    std::size_t _capacity;
    std::unordered_map<std::uint32_t, std::deque<std::string>> _seen;
};

// At most `burst` actions in any `window_ms`, per account.
class RateGate
{
public:
    RateGate(std::uint32_t burst, std::uint32_t window_ms) : _burst(burst ? burst : 1), _window(window_ms) { }

    bool Allow(std::uint32_t account, std::uint32_t now_ms)
    {
        auto& q = _hits[account];
        while (!q.empty() && now_ms - q.front() >= _window) q.pop_front();
        if (q.size() >= _burst) return false;
        q.push_back(now_ms);
        return true;
    }

    void Forget(std::uint32_t account) { _hits.erase(account); }

private:
    std::uint32_t _burst, _window;
    std::unordered_map<std::uint32_t, std::deque<std::uint32_t>> _hits;
};

// ---- the item the panel acts on ----------------------------------------------------------------------------------------
// The panel names an item by its guid AND where and how many it saw. If any of the three no longer holds, the action is refused
// with Answer::Changed: never act on a stack that moved, merged or was sold since the panel drew it.
struct Expected
{
    std::uint64_t guid = 0;
    Place place;
    std::uint32_t count = 0;
};

constexpr bool StillMatches(Expected const& e, std::uint64_t guid, std::optional<Place> place, std::uint32_t count)
{
    return guid == e.guid && place && *place == e.place && count == e.count;
}

// A split takes 1..count-1 off a stack: anything else is a move or nothing.
constexpr bool ValidSplit(std::uint32_t stack, std::uint32_t take)
{
    return take > 0 && take < stack;
}

// ---- bot-to-bot hand-over --------------------------------------------------------------------------------------------
// Bots decline every trade with another bot (BotAI: "a trade with another bot: cancelled at once"). A hand-over its owner
// starts from the panel is the one exception: the pair is armed for one window of at most kTransferArmMs, both ways, and only
// that pair. Anything else between two bots stays declined.
constexpr std::uint32_t kTransferArmMs = 90000u;   // as long as TradeFlow keeps an unfinished window open

class TransferArms
{
public:
    void Arm(std::uint64_t giver, std::uint64_t taker, std::uint32_t now_ms)
    {
        Sweep(now_ms);
        _arms[giver] = Entry{ taker, now_ms };
        _arms[taker] = Entry{ giver, now_ms };
    }

    // Whether `self` may trade with `partner` now because its owner armed that pair.
    bool Expects(std::uint64_t self, std::uint64_t partner, std::uint32_t now_ms) const
    {
        auto it = _arms.find(self);
        return it != _arms.end() && it->second.partner == partner && now_ms - it->second.armed_ms < kTransferArmMs;
    }

    void Disarm(std::uint64_t bot)
    {
        auto it = _arms.find(bot);
        if (it == _arms.end()) return;
        auto other = _arms.find(it->second.partner);
        if (other != _arms.end() && other->second.partner == bot) _arms.erase(other);
        _arms.erase(it);
    }

    std::size_t Size() const { return _arms.size(); }

private:
    struct Entry { std::uint64_t partner = 0; std::uint32_t armed_ms = 0; };

    void Sweep(std::uint32_t now_ms)
    {
        for (auto it = _arms.begin(); it != _arms.end(); )
            it = now_ms - it->second.armed_ms >= kTransferArmMs ? _arms.erase(it) : std::next(it);
    }

    std::unordered_map<std::uint64_t, Entry> _arms;
};

// The process-wide arms (Api/RemoteTransfer.cpp, guarded by a mutex: the panel arms on the world thread, BotAI reads on the
// bot workers).
void ArmTransfer(std::uint64_t giver, std::uint64_t taker, std::uint32_t now_ms);
bool TransferExpected(std::uint64_t self, std::uint64_t partner, std::uint32_t now_ms);
void DisarmTransfer(std::uint64_t bot);

} // namespace Playerbot::V2::RemoteInventory
