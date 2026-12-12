// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
//
// BotCreatorService: the one place every Creator entry point goes through - the `.bot` player commands, the
// `.playerbot creator` GM commands and the ForeverBots add-on's CREATOR_* messages (Session/AddonControl.cpp). It owns the
// rules none of them may skip:
//
//   feature switches (Playerbot.Creator.*)  ->  the authenticated session  ->  rate limit  ->  ownership
//   ->  validation (name, surname, race, class, faction, gender, role, spec, appearance)  ->  limits, hire policy,
//   group/instance  ->  cooldown  ->  cost  ->  backend  ->  audit
//
// Nothing the client sends is trusted: the caller is always the session the command or the add-on message came in on, a
// target companion is resolved by name among that account's own companions and then checked again by GUID.
//
// Persistence. Every write goes through an asynchronous transaction whose answer arrives on the world thread (the backend's
// Update). A companion whose write is in flight is "pending": BotSessionMgr::LoginBot refuses it (IsMutationPending), so a
// login can never load the old row. The name is reserved in CharacterCache at once (world thread), so a second request for
// the same name is refused before the database answers; the characters.name UNIQUE index is the final guarantee.
//
// World thread only.
#pragma once

#include "BotCreatorBackend.h"
#include "CreatorRules.h"

#include "ObjectGuid.h"

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

class Player;
class WorldSession;

namespace Playerbot::V2::Creator
{

// sql/playerbot_v2/0075_forever_bot_creator.sql: playerbot_v2_creator_cooldown and playerbot_v2_creator_audit.
constexpr uint32 kRequiredMigration = 75;

struct Config
{
    bool   enable = false;
    bool   playerCreate = true;
    bool   playerSurname = true;
    bool   playerRename = true;
    bool   playerCustomize = true;
    bool   playerRandomize = true;
    uint32 maxOwnedBots = 10;
    uint32 createCooldownSec = 10;
    uint32 renameCooldownSec = 86400;
    uint32 customizeCooldownSec = 60;
    uint32 maxRequestsPerMinute = 30;
    uint64 createCost = 0;
    uint64 renameCost = 0;
    uint64 surnameCost = 0;
    uint64 customizeCost = 0;
    uint64 randomizeCost = 0;
    bool   allowHiredCustomization = false;
    bool   allowCreateInInstances = false;
    bool   allowRenameInInstances = false;
    bool   gmOverrideLimits = false;
    bool   auditLog = true;
    bool   addonEnable = true;

    void Load();
};

// What the caller asked for in `.bot create` or CREATOR_CREATE_REQ, already turned into ids by the entry point.
struct CreateRequest
{
    std::string         name;
    std::optional<std::string> surname;
    uint8               race = 0;
    uint8               cls = 0;
    uint8               gender = 0xFF;
    uint8               role = 0xFF;          // Playerbot::Role value; 0xFF = not given
    std::optional<std::string> spec;          // a spec word or id
    std::vector<uint32> look;
    std::vector<uint16> professions;          // primary profession skill lines (CreatorProfessions.h), empty = automatic
    std::string         requestId;            // the add-on's request id, empty from a command
    char const*         via = "command";
};

// The answer to every operation. `state` is for the add-on: rejected, persisting, ready, offline, failed.
struct Result
{
    Error       error = Error::None;
    std::string message;
    ObjectGuid  guid;
    uint64      cost = 0;
    char const* state = "rejected";
    bool ok() const { return error == Error::None; }
};

class BotCreatorService
{
public:
    static BotCreatorService& Instance();

    // Config and the persistent cooldowns. Called once the bot services are up (Module init). `schemaReady`: migration
    // kRequiredMigration (its tables) is applied; without it the Creator stays off whatever the config says.
    void Init(bool schemaReady);
    void ReloadConfig();
    // The database answers of the writes in flight. World thread, every world update.
    void Update();

    Config const& Cfg() const { return cfg_; }
    BotCreatorBackend& Backend() { return *backend_; }

    // ---- player operations (the caller is `sess`, never anything the client names) ----------------------------------------------
    Result Create(WorldSession* sess, CreateRequest const& req);
    Result NameCheck(WorldSession* sess, std::string const& name, char const* via);
    Result Rename(WorldSession* sess, std::string const& bot, std::string const& newName, char const* via);
    // nullopt clears the surname.
    Result SetSurname(WorldSession* sess, std::string const& bot, std::optional<std::string> const& surname, char const* via);
    // `values`: one per option in creator order, 0 = keep the current choice.
    Result Customize(WorldSession* sess, std::string const& bot, std::vector<uint32> const& values, char const* via);
    Result Randomize(WorldSession* sess, std::string const& bot, char const* via);
    // The bot's appearance options with the current choice numbers, one line each.
    Result DescribeAppearance(WorldSession* sess, std::string const& bot, std::vector<std::string>& lines);

    // ---- creation options (for the help text and the add-on) --------------------------------------------------------------------
    // Races a companion of `player` may be (their faction, a race the realm's character screen offers).
    std::vector<uint8> CreatableRaces(Player const* player) const;
    std::vector<uint8> CreatableClasses(uint8 race) const;
    static bool RoleFitsClass(uint8 cls, uint8 role);
    // A spec word or id for `cls` -> spec id, 0 when it is not one of the class's Classic specs.
    static uint32 ResolveSpec(uint8 cls, std::string const& word);
    static uint8 SpecRole(uint8 cls, uint32 spec);
    uint32 OwnedCount(uint32 account) const;
    // Seconds left of the caller's cooldown for `op` (0 = none).
    uint64 CooldownLeft(uint32 account, Operation op) const;
    uint64 CostOf(Operation op) const;

    // ---- the login guard ---------------------------------------------------------------------------------------------------------
    bool IsMutationPending(ObjectGuid guid) const { return pending_.count(guid.GetCounter()) != 0; }

    // ---- GM (`.playerbot creator ...`) -----------------------------------------------------------------------------------------------
    std::vector<std::string> Inspect(std::string const& botName) const;
    Result Transfer(WorldSession* gm, std::string const& botName, std::string const& playerName);
    std::vector<std::string> Stats() const;
    std::vector<std::string> AuditTail(std::string const& filter) const;

private:
    BotCreatorService();

    // Common gate: feature on, backend ready, a live player on the session, the request rate. Sets `out` on refusal.
    bool Gate(WorldSession* sess, Operation op, bool playerSwitch, Result& out);
    // The caller's own permanent companion called `botName`, ready for an offline change. Sets `out` on refusal.
    bool ResolveOwnedOffline(WorldSession* sess, std::string const& botName, Operation op, CompanionInfo& info, Result& out);
    // Name rules (normalize, core name check, reserved, cache, database). Normalizes `name` in place.
    Error CheckName(WorldSession* sess, std::string& name, std::string& detail) const;
    bool GmOverride(WorldSession* sess) const;
    bool CheckCooldown(WorldSession* sess, Operation op, Result& out) const;
    void StartCooldown(uint32 account, Operation op);
    bool CheckFunds(Player* player, uint64 cost, Result& out) const;
    void Charge(Player* player, uint64 cost);
    void Refund(ObjectGuid payer, uint64 cost, char const* what);

    Result Refuse(WorldSession* sess, Operation op, Error e, std::string detail = {}, ObjectGuid target = ObjectGuid::Empty,
                  std::string const& requestId = {});
    void Audit(Operation op, std::string const& requestId, uint32 account, uint64 character, ObjectGuid target,
               std::string const& before, std::string const& after, Error result, char const* via, bool overridden);
    void Notify(ObjectGuid player, std::string const& text) const;

    Config cfg_;
    bool schemaReady_ = false;
    std::unique_ptr<BotCreatorBackend> backend_;
    RateLimiter rate_;
    RateLimiter auditRate_;   // rejected-request audit rows per account (log growth)
    // (account << 8 | op) -> unix second the cooldown ends.
    std::unordered_map<uint64, uint64> cooldowns_;
    std::unordered_set<uint64> pending_;           // bot guid-low with a write in flight
    std::unordered_set<uint32> creating_;          // accounts with a creation in flight (one at a time)
    struct Counters { uint64 created = 0, renamed = 0, surnamed = 0, customized = 0, rejected = 0, failed = 0; } stats_;
};

inline BotCreatorService& Service() { return BotCreatorService::Instance(); }

} // namespace Playerbot::V2::Creator
