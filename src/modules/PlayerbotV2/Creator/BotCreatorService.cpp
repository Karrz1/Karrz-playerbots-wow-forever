// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
#include "BotCreatorService.h"
#include "PlayerbotV2CreatorBackend.h"
#include "CreatorProfessions.h"

#include "../Bot/ClassTables.h"
#include "../Bot/SpecWords.h"
#include "../Fleet/BotAccountMgr.h"
#include "../Fleet/BotCharacterFactory.h"
#include "../Fleet/BotComposition.h"
#include "../Fleet/BotNamePool.h"
#include "../Fleet/InstanceGroupCap.h"
#include "../Fleet/SkyborneIsle.h"
#include "../HireHooks.h"
#include "../Services.h"

#include "CharacterCache.h"
#include "Chat.h"
#include "Config.h"
#include "DatabaseEnv.h"
#include "DB2Stores.h"
#include "GameTime.h"
#include "Group.h"
#include "Log.h"
#include "Map.h"
#include "ObjectAccessor.h"
#include "ObjectMgr.h"
#include "Player.h"
#include "StringFormat.h"
#include "Util.h"
#include "WorldSession.h"

#include <algorithm>

namespace Playerbot::V2::Creator
{

namespace
{

// The races the character screen of a WoW Forever realm offers: the eight Classic races and the two Skyborne races. The
// same list `.bot add` picks companion races from (PickCompanionRace in cs_playerbot_v2.cpp); a race without PlayerInfo
// on this realm drops out through BotComposition::IsLegalRaceClass.
constexpr uint8 kCompanionRaces[] = { RACE_HUMAN, RACE_ORC, RACE_DWARF, RACE_NIGHTELF, RACE_UNDEAD_PLAYER, RACE_TAUREN, RACE_GNOME,
                                      RACE_TROLL, Fleet::Skyborne::kRaceAlliance, Fleet::Skyborne::kRaceHorde };

constexpr uint8 kClasses[] = { CLASS_WARRIOR, CLASS_PALADIN, CLASS_HUNTER, CLASS_ROGUE, CLASS_PRIEST, CLASS_SHAMAN, CLASS_MAGE,
                               CLASS_WARLOCK, CLASS_DRUID };

bool IsCompanionRace(uint8 race)
{
    return std::ranges::find(kCompanionRaces, race) != std::end(kCompanionRaces);
}

uint64 Now()
{
    return uint64(GameTime::GetGameTime());
}

uint64 CooldownKey(uint32 account, Operation op)
{
    return (uint64(account) << 8) | uint64(op);
}

// At most `bytes` bytes of `s`, never cutting a UTF-8 sequence.
std::string Clip(std::string const& s, size_t bytes)
{
    if (s.size() <= bytes)
        return s;
    size_t n = bytes;
    while (n > 0 && (static_cast<unsigned char>(s[n]) & 0xC0) == 0x80)
        --n;
    return s.substr(0, n);
}

std::string Money(uint64 copper)
{
    uint64 const g = copper / 10000, s = (copper / 100) % 100, c = copper % 100;
    if (g)
        return Trinity::StringFormat("{}g {}s {}c", g, s, c);
    if (s)
        return Trinity::StringFormat("{}s {}c", s, c);
    return Trinity::StringFormat("{}c", c);
}

std::string RoleWord(uint8 role)
{
    switch (::Playerbot::Role(role))
    {
        case ::Playerbot::Role::Tank:   return "tank";
        case ::Playerbot::Role::Healer: return "healer";
        case ::Playerbot::Role::Dps:    return "dps";
        default:                        return "?";
    }
}

// The rejections worth an audit row: someone reached for what is not theirs, or kept hammering.
bool SecurityRelevant(Error e)
{
    switch (e)
    {
        case Error::NotOwner:
        case Error::PermissionDenied:
        case Error::BotNotPersistent:
        case Error::HireRestricted:
        case Error::RateLimited:
        case Error::DuplicateRequest:
            return true;
        default:
            return false;
    }
}

uint32 ConfigUInt(char const* key, int64 def, int64 lo, int64 hi)
{
    int64 const raw = sConfigMgr->GetInt64Default(key, def, true);
    int64 const v = ClampConfig(raw, lo, hi);
    if (v != raw)
        TC_LOG_WARN("playerbot.v2", "[creator] {} = {} is out of range {}..{}, using {}", key, raw, lo, hi, v);
    return uint32(v);
}

uint64 ConfigCost(char const* key)
{
    int64 const raw = sConfigMgr->GetInt64Default(key, 0, true);
    uint64 const v = ClampCost(raw, MAX_MONEY_AMOUNT);
    if (int64(v) != raw)
        TC_LOG_WARN("playerbot.v2", "[creator] {} = {} is out of range 0..{}, using {}", key, raw, MAX_MONEY_AMOUNT, v);
    return v;
}

} // namespace

void Config::Load()
{
    enable                  = sConfigMgr->GetBoolDefault("Playerbot.Creator.Enable", false, true);
    playerCreate            = sConfigMgr->GetBoolDefault("Playerbot.Creator.Player.Create", true, true);
    playerSurname           = sConfigMgr->GetBoolDefault("Playerbot.Creator.Player.Surname", true, true);
    playerRename            = sConfigMgr->GetBoolDefault("Playerbot.Creator.Player.Rename", true, true);
    playerCustomize         = sConfigMgr->GetBoolDefault("Playerbot.Creator.Player.Customize", true, true);
    playerRandomize         = sConfigMgr->GetBoolDefault("Playerbot.Creator.Player.Randomize", true, true);
    maxOwnedBots            = ConfigUInt("Playerbot.Creator.MaxOwnedBots", 10, 0, 200);
    createCooldownSec       = ConfigUInt("Playerbot.Creator.CreateCooldownSeconds", 10, 0, 7 * 86400);
    renameCooldownSec       = ConfigUInt("Playerbot.Creator.RenameCooldownSeconds", 86400, 0, 30 * 86400);
    customizeCooldownSec    = ConfigUInt("Playerbot.Creator.CustomizeCooldownSeconds", 60, 0, 7 * 86400);
    maxRequestsPerMinute    = ConfigUInt("Playerbot.Creator.MaxRequestsPerMinute", 30, 1, 600);
    createCost              = ConfigCost("Playerbot.Creator.CreateCost");
    renameCost              = ConfigCost("Playerbot.Creator.RenameCost");
    surnameCost             = ConfigCost("Playerbot.Creator.SurnameCost");
    customizeCost           = ConfigCost("Playerbot.Creator.CustomizationCost");
    randomizeCost           = ConfigCost("Playerbot.Creator.RandomizeCost");
    allowHiredCustomization = sConfigMgr->GetBoolDefault("Playerbot.Creator.AllowHiredCustomization", false, true);
    allowCreateInInstances  = sConfigMgr->GetBoolDefault("Playerbot.Creator.AllowCreateInInstances", false, true);
    allowRenameInInstances  = sConfigMgr->GetBoolDefault("Playerbot.Creator.AllowRenameInInstances", false, true);
    gmOverrideLimits        = sConfigMgr->GetBoolDefault("Playerbot.Creator.GM.OverrideLimits", false, true);
    auditLog                = sConfigMgr->GetBoolDefault("Playerbot.Creator.AuditLog", true, true);
    addonEnable             = sConfigMgr->GetBoolDefault("Playerbot.Creator.Addon.Enable", true, true);
}

BotCreatorService& BotCreatorService::Instance()
{
    static BotCreatorService instance;
    return instance;
}

BotCreatorService::BotCreatorService() : backend_(std::make_unique<PlayerbotV2CreatorBackend>()) { }

void BotCreatorService::Init(bool schemaReady)
{
    cfg_.Load();
    cooldowns_.clear();
    schemaReady_ = schemaReady;
    if (!schemaReady)
    {
        if (cfg_.enable)
            TC_LOG_ERROR("server.loading", "[PlayerbotV2] ForeverBot Creator: migration {} is not applied (sql/playerbot_v2/ is older than "
                         "this worldserver); the Creator stays off.", kRequiredMigration);
        cfg_.enable = false;
        return;
    }
    uint64 const now = Now();
    // Cooldowns survive a restart (a rename cooldown is a day long): the ones still running are loaded, the rest dropped.
    CharacterDatabase.DirectPExecute("DELETE FROM playerbot_v2_creator_cooldown WHERE until_unix <= {}", now);
    if (QueryResult r = CharacterDatabase.PQuery("SELECT account_id, operation, until_unix FROM playerbot_v2_creator_cooldown"))
    {
        do
        {
            Field* f = r->Fetch();
            uint8 const op = f[1].GetUInt8();
            if (op < uint8(Operation::Count))
                cooldowns_[CooldownKey(f[0].GetUInt32(), Operation(op))] = f[2].GetUInt64();
        } while (r->NextRow());
    }
    if (uint32 const days = ConfigUInt("Playerbot.Creator.AuditRetentionDays", 180, 0, 3650))
        CharacterDatabase.DirectPExecute("DELETE FROM playerbot_v2_creator_audit WHERE created_unix < {}", now - uint64(days) * 86400);
    TC_LOG_INFO("server.loading", "[PlayerbotV2] ForeverBot Creator: {} (backend {}), {} running cooldowns",
                cfg_.enable ? "enabled" : "disabled", backend_->Name(), uint32(cooldowns_.size()));
}

void BotCreatorService::ReloadConfig()
{
    cfg_.Load();
    if (!schemaReady_)
        cfg_.enable = false;
}

void BotCreatorService::Update()
{
    backend_->Update();
}

// ---- helpers -----------------------------------------------------------------------------------------------------------------------------

std::vector<uint8> BotCreatorService::CreatableRaces(Player const* player) const
{
    std::vector<uint8> out;
    for (uint8 race : kCompanionRaces)
        if ((!player || Player::TeamForRace(race) == player->GetTeam()) && !CreatableClasses(race).empty())
            out.push_back(race);
    return out;
}

std::vector<uint8> BotCreatorService::CreatableClasses(uint8 race) const
{
    std::vector<uint8> out;
    if (!IsCompanionRace(race))
        return out;
    for (uint8 cls : kClasses)
        if (BotComposition::IsLegalRaceClass(race, cls))
            out.push_back(cls);
    return out;
}

bool BotCreatorService::RoleFitsClass(uint8 cls, uint8 role)
{
    switch (::Playerbot::Role(role))
    {
        case ::Playerbot::Role::Tank:   return ::Playerbot::TankSpecForClass(cls) != 0;
        case ::Playerbot::Role::Healer: return ::Playerbot::HealerSpecForClass(cls) != 0;
        case ::Playerbot::Role::Dps:    return true;
        default:                        return false;
    }
}

uint32 BotCreatorService::ResolveSpec(uint8 cls, std::string const& word)
{
    SpecWords::Word const w = SpecWords::Parse(cls, word);
    if (w.kind != SpecWords::Kind::Spec)
        return 0;
    // A number is passed through by Parse: it counts only when it is one of this class's Classic specs.
    for (auto const& n : SpecWords::Detail::kNames)
        if (n.cls == cls && n.spec == w.spec)
            return w.spec;
    return 0;
}

uint8 BotCreatorService::SpecRole(uint8 cls, uint32 spec)
{
    if (::Playerbot::IsTankSpec(cls, uint16(spec)))
        return uint8(::Playerbot::Role::Tank);
    if (::Playerbot::IsHealerSpec(cls, uint16(spec)))
        return uint8(::Playerbot::Role::Healer);
    return uint8(::Playerbot::Role::Dps);
}

uint32 BotCreatorService::OwnedCount(uint32 account) const
{
    uint32 n = 0;
    for (ObjectGuid guid : backend_->OwnedCompanions(account))
    {
        CompanionInfo info;
        if (backend_->Describe(guid, info) && info.persistent && !info.loaned)
            ++n;
    }
    return n;
}

uint64 BotCreatorService::CooldownLeft(uint32 account, Operation op) const
{
    auto const it = cooldowns_.find(CooldownKey(account, op));
    return it == cooldowns_.end() ? 0 : CooldownRemaining(it->second, Now());
}

uint64 BotCreatorService::CostOf(Operation op) const
{
    switch (op)
    {
        case Operation::Create:    return cfg_.createCost;
        case Operation::Rename:    return cfg_.renameCost;
        case Operation::Surname:   return cfg_.surnameCost;
        case Operation::Customize: return cfg_.customizeCost;
        case Operation::Randomize: return cfg_.randomizeCost;
        default:                   return 0;
    }
}

bool BotCreatorService::GmOverride(WorldSession* sess) const
{
    return cfg_.gmOverrideLimits && sess && sess->GetSecurity() >= SEC_GAMEMASTER;
}

bool BotCreatorService::CheckCooldown(WorldSession* sess, Operation op, Result& out) const
{
    if (GmOverride(sess))
        return true;
    if (uint64 const left = CooldownLeft(sess->GetAccountId(), op))
    {
        out.error = Error::CooldownActive;
        out.message = Trinity::StringFormat("{} Wait {} more second(s).", ErrorText(Error::CooldownActive), left);
        return false;
    }
    return true;
}

void BotCreatorService::StartCooldown(uint32 account, Operation op)
{
    uint32 const seconds = op == Operation::Create ? cfg_.createCooldownSec
                         : (op == Operation::Rename || op == Operation::Surname) ? cfg_.renameCooldownSec
                         : (op == Operation::Customize || op == Operation::Randomize) ? cfg_.customizeCooldownSec : 0;
    if (!seconds)
        return;
    uint64 const until = Now() + seconds;
    cooldowns_[CooldownKey(account, op)] = until;
    CharacterDatabase.PExecute("REPLACE INTO playerbot_v2_creator_cooldown (account_id, operation, until_unix) VALUES ({}, {}, {})",
                               account, uint32(op), until);
}

bool BotCreatorService::CheckFunds(Player* player, uint64 cost, Result& out) const
{
    if (!cost || player->HasEnoughMoney(cost))
        return true;
    out.error = Error::InsufficientFunds;
    out.message = Trinity::StringFormat("{} It costs {}.", ErrorText(Error::InsufficientFunds), Money(cost));
    return false;
}

void BotCreatorService::Charge(Player* player, uint64 cost)
{
    if (cost)
        player->ModifyMoney(-int64(cost));
}

void BotCreatorService::Refund(ObjectGuid payer, uint64 cost, char const* what)
{
    if (!cost)
        return;
    if (Player* p = ObjectAccessor::FindConnectedPlayer(payer))
    {
        p->ModifyMoney(int64(cost));
        Notify(payer, Trinity::StringFormat("{} refunded for the failed {}.", Money(cost), what));
        return;
    }
    // The payer logged out before the database answered: the refund is owed and recorded for a GM (no mail is invented here).
    TC_LOG_ERROR("playerbot.v2", "[creator] RECOVERY_REQUIRED: {} copper owed to {} for a failed {} (owner offline)", cost,
                 payer.ToString(), what);
}

void BotCreatorService::Notify(ObjectGuid player, std::string const& text) const
{
    if (Player* p = ObjectAccessor::FindConnectedPlayer(player))
        if (WorldSession* s = p->GetSession())
            ChatHandler(s).SendSysMessage(text);
}

void BotCreatorService::Audit(Operation op, std::string const& requestId, uint32 account, uint64 character, ObjectGuid target,
                              std::string const& before, std::string const& after, Error result, char const* via, bool overridden)
{
    TC_LOG_INFO("playerbot.v2", "[creator] {} via {} account {} char {} target {} '{}' -> '{}': {}{}", OperationName(op), via, account,
                character, target.GetCounter(), before, after, ErrorCode(result), overridden ? " (GM override)" : "");
    if (!cfg_.auditLog)
        return;
    std::string b = Clip(before, 64), a = Clip(after, 64), rid = Clip(requestId, 16), v = Clip(via ? via : "", 8);
    CharacterDatabase.EscapeString(b);
    CharacterDatabase.EscapeString(a);
    CharacterDatabase.EscapeString(rid);
    CharacterDatabase.EscapeString(v);
    CharacterDatabase.PExecute(
        "INSERT INTO playerbot_v2_creator_audit (created_unix, operation, request_id, via, actor_account, actor_guid, target_guid, "
        "old_value, new_value, result, gm_override, backend) VALUES ({}, '{}', '{}', '{}', {}, {}, {}, '{}', '{}', '{}', {}, '{}')",
        Now(), OperationName(op), rid, v, account, character, target.GetCounter(), b, a, ErrorCode(result), overridden ? 1 : 0,
        backend_->Name());
}

Result BotCreatorService::Refuse(WorldSession* sess, Operation op, Error e, std::string detail, ObjectGuid target, std::string const& requestId)
{
    ++stats_.rejected;
    Result r;
    r.error = e;
    r.message = detail.empty() ? std::string(ErrorText(e)) : std::string(ErrorText(e)) + " " + detail;
    r.guid = target;
    uint32 const account = sess ? sess->GetAccountId() : 0;
    if (SecurityRelevant(e) && auditRate_.Allow(account, Now(), 10))
        Audit(op, requestId, account, sess && sess->GetPlayer() ? sess->GetPlayer()->GetGUID().GetCounter() : 0, target, {}, detail, e,
              "check", false);
    else
        TC_LOG_DEBUG("playerbot.v2", "[creator] {} refused for account {}: {} {}", OperationName(op), account, ErrorCode(e), detail);
    return r;
}

bool BotCreatorService::Gate(WorldSession* sess, Operation op, bool playerSwitch, Result& out)
{
    if (!cfg_.enable)
    { out = Refuse(sess, op, Error::FeatureDisabled); return false; }
    if (!backend_->Ready())
    { out = Refuse(sess, op, Error::BackendUnavailable); return false; }
    if (!sess || !sess->GetPlayer() || !sess->GetPlayer()->IsInWorld())
    { out = Refuse(sess, op, Error::BadArguments, "This works in game only."); return false; }
    if (!playerSwitch)
    { out = Refuse(sess, op, Error::PermissionDenied, "This realm has it switched off."); return false; }
    // One limiter for the commands and the add-on alike, kept across reconnects.
    if (!GmOverride(sess) && !rate_.Allow(sess->GetAccountId(), Now(), cfg_.maxRequestsPerMinute))
    { out = Refuse(sess, op, Error::RateLimited); return false; }
    return true;
}

Error BotCreatorService::CheckName(WorldSession* sess, std::string& name, std::string& detail) const
{
    if (name.empty() || !IsValidUtf8(name))
    { detail = "The name is empty or not valid text."; return Error::InvalidName; }
    if (!normalizePlayerName(name))
    { detail = "The name has characters a name cannot have."; return Error::InvalidName; }
    LocaleConstant const locale = sess ? sess->GetSessionDbcLocale() : LOCALE_enUS;
    if (ResponseCodes const code = ObjectMgr::CheckPlayerName(name, locale, true); code != CHAR_NAME_SUCCESS)
    {
        detail = code == CHAR_NAME_TOO_SHORT ? "It is too short." : code == CHAR_NAME_TOO_LONG ? "It is too long." : "";
        return Error::InvalidName;
    }
    if (sObjectMgr->IsReservedName(name))
        return Error::NameUnavailable;
    if (sCharacterCache->GetCharacterCacheByName(name))
        return Error::NameUnavailable;
    // The cache holds every character the server knows; the table is asked as well, as the core's `.character rename` does
    // (CHAR_SEL_CHECK_NAME), for a row the cache has not seen.
    CharacterDatabasePreparedStatement* stmt = CharacterDatabase.GetPreparedStatement(CHAR_SEL_CHECK_NAME);
    stmt->setString(0, name);
    if (CharacterDatabase.Query(stmt))
        return Error::NameUnavailable;
    return Error::None;
}

bool BotCreatorService::ResolveOwnedOffline(WorldSession* sess, std::string const& botName, Operation op, CompanionInfo& info, Result& out)
{
    std::string wanted = botName;
    if (wanted.empty() || !IsValidUtf8(wanted) || !normalizePlayerName(wanted))
    { out = Refuse(sess, op, Error::BotNotFound); return false; }
    uint32 const account = sess->GetAccountId();
    bool found = false;
    for (ObjectGuid guid : backend_->OwnedCompanions(account))
    {
        CompanionInfo candidate;
        if (backend_->Describe(guid, candidate) && candidate.name == wanted)
        {
            info = candidate;
            found = true;
            break;
        }
    }
    if (!found)
    {
        // Someone else's character answers like no character at all (nothing about other accounts is told), but the attempt
        // is audited.
        if (CharacterCacheEntry const* other = sCharacterCache->GetCharacterCacheByName(wanted))
        {
            Result ignored = Refuse(sess, op, Error::NotOwner, {}, other->Guid);
            (void)ignored;
            --stats_.rejected;   // counted once, below
        }
        out = Refuse(sess, op, Error::BotNotFound);
        return false;
    }
    // Re-checked by GUID: a permanent companion of this account, bound to this character or to the whole account.
    if (info.ownerAccount != account)
    { out = Refuse(sess, op, Error::NotOwner, {}, info.guid); return false; }
    if (info.ownerCharacter && info.ownerCharacter != sess->GetPlayer()->GetGUID().GetCounter())
    { out = Refuse(sess, op, Error::NotOwner, "It belongs to another of your characters.", info.guid); return false; }
    if (!info.persistent || info.loaned)
    { out = Refuse(sess, op, Error::BotNotPersistent, {}, info.guid); return false; }
    if (info.hired && !cfg_.allowHiredCustomization)
    { out = Refuse(sess, op, Error::HireRestricted, "Hired companions keep their name and looks.", info.guid); return false; }
    if (IsMutationPending(info.guid))
    { out = Refuse(sess, op, Error::BotBusy, {}, info.guid); return false; }
    if (info.online)
    { out = Refuse(sess, op, Error::BotOnline, {}, info.guid); return false; }
    return true;
}

// ---- create ------------------------------------------------------------------------------------------------------------------------------

Result BotCreatorService::Create(WorldSession* sess, CreateRequest const& req)
{
    Result out;
    Operation const op = Operation::Create;
    if (!Gate(sess, op, cfg_.playerCreate, out))
        return out;
    if (!(backend_->Capabilities() & CapCreateCompanion))
        return Refuse(sess, op, Error::UnsupportedCapability);
    Player* me = sess->GetPlayer();
    uint32 const account = sess->GetAccountId();
    if (creating_.count(account))
        return Refuse(sess, op, Error::BotBusy, "Your last companion is still being created.");

    // Race, class, faction, gender, role, spec: from the realm's own data, never from a list the client sent.
    if (!IsCompanionRace(req.race) || CreatableClasses(req.race).empty())
        return Refuse(sess, op, Error::InvalidRace);
    if (Player::TeamForRace(req.race) != me->GetTeam())
        return Refuse(sess, op, Error::InvalidFaction, "It could not join your group.");
    if (!sChrClassesStore.LookupEntry(req.cls) || std::ranges::find(kClasses, req.cls) == std::end(kClasses))
        return Refuse(sess, op, Error::InvalidClass);
    if (!BotComposition::IsLegalRaceClass(req.race, req.cls))
        return Refuse(sess, op, Error::InvalidRaceClass);
    if (req.gender != GENDER_MALE && req.gender != GENDER_FEMALE)
        return Refuse(sess, op, Error::InvalidGender);
    if (req.role > uint8(::Playerbot::Role::Dps) || !RoleFitsClass(req.cls, req.role))
        return Refuse(sess, op, Error::InvalidRole);
    uint32 spec = 0;
    if (req.spec)
    {
        spec = ResolveSpec(req.cls, *req.spec);
        if (!spec)
            return Refuse(sess, op, Error::InvalidSpec, "Unknown specialization for that class.");
        if (SpecRole(req.cls, spec) != req.role)
            return Refuse(sess, op, Error::InvalidSpec, Trinity::StringFormat("{} is a {} specialization.",
                SpecWords::Label(spec) ? SpecWords::Label(spec) : "That", RoleWord(SpecRole(req.cls, spec))));
    }

    std::string name = req.name;
    std::string detail;
    if (Error const e = CheckName(sess, name, detail); e != Error::None)
        return Refuse(sess, op, e, detail);

    std::string surname;
    if (req.surname)
    {
        if (!CharacterCache::AreSurnamesEnabled())
            return Refuse(sess, op, Error::UnsupportedCapability, "Surnames are off on this realm.");
        if (!cfg_.playerSurname)
            return Refuse(sess, op, Error::PermissionDenied, "Surnames are switched off for the bot creator.");
        if (!SurnameTextOk(*req.surname, detail))
            return Refuse(sess, op, Error::InvalidSurname, detail);
        surname = *req.surname;
    }

    if (!req.look.empty())
    {
        std::vector<std::pair<uint32, uint32>> probe;
        if (!BotCharacterFactory::PickAppearance(req.race, req.gender, req.cls, req.look, sess->GetSessionDbcLocale(), probe, detail))
            return Refuse(sess, op, Error::InvalidAppearance, detail);
    }

    if (!ProfessionChoiceValid(req.professions, ::Playerbot::IsVanillaRealm()))
        return Refuse(sess, op, Error::InvalidProfession);

    bool const overridden = GmOverride(sess);
    if (!overridden && !MayOwnAnother(OwnedCount(account), cfg_.maxOwnedBots))
        return Refuse(sess, op, Error::OwnerLimitReached, Trinity::StringFormat("The limit is {}.", cfg_.maxOwnedBots));

    if (Group const* g = me->GetGroup(); g && g->isRaidGroup() && g->IsFull())
        return Refuse(sess, op, Error::GroupFull);
    if (std::string full; Fleet::CompanionSpawnFull(me, 0, full))
        return Refuse(sess, op, Error::GroupFull, full);
    if (!cfg_.allowCreateInInstances && me->GetMap()->Instanceable())
        return Refuse(sess, op, Error::InstanceRestricted);
    // Hired mode: companions come from brokers; the Creator is no way around that.
    if (Fleet::Hiring().MustHire(me))
        return Refuse(sess, op, Error::HireRestricted, {}, ObjectGuid::Empty, req.requestId);

    if (!CheckCooldown(sess, op, out))
        return out;
    uint64 const cost = cfg_.createCost;
    if (!CheckFunds(me, cost, out))
        return out;

    // Everything checked: the backend makes the character. The answer of its write comes back through `pending`.
    struct Pending
    {
        ObjectGuid  guid;
        ObjectGuid  owner;
        uint32      account = 0;
        uint32      botAccount = 0;
        std::string name;
        uint8       role = 0;
        uint64      cost = 0;
        std::string requestId;
        std::string via;
    };
    auto pending = std::make_shared<Pending>();
    pending->owner = me->GetGUID();
    pending->account = account;
    pending->name = name;
    pending->role = req.role;
    pending->cost = cost;
    pending->requestId = req.requestId;
    pending->via = req.via ? req.via : "command";

    CreateSpec spec_;
    spec_.name = name;
    spec_.surname = surname;
    spec_.race = req.race;
    spec_.cls = req.cls;
    spec_.gender = req.gender;
    spec_.role = req.role;
    spec_.spec = spec;
    spec_.look = req.look;
    spec_.professions = req.professions;

    ObjectGuid guid;
    Error error = Error::None;
    std::string why;
    auto onStored = [this, pending](bool stored)
    {
        pending_.erase(pending->guid.GetCounter());
        creating_.erase(pending->account);
        if (!stored)
        {
            ++stats_.failed;
            TC_LOG_ERROR("playerbot.v2", "[creator] the character row of {} ({}) was not stored; creation undone", pending->name,
                         pending->guid.ToString());
            backend_->ForgetFailedCompanion(pending->guid, pending->name, pending->botAccount);
            Refund(pending->owner, pending->cost, "creation");
            Notify(pending->owner, Trinity::StringFormat("{} could not be saved and was not created.", pending->name));
            Audit(Operation::Create, pending->requestId, pending->account, pending->owner.GetCounter(), pending->guid, {}, pending->name,
                  Error::PersistenceFailed, pending->via.c_str(), false);
            return;
        }
        // Stored. The owner, if still in the world, gets the companion now through the normal companion setup; otherwise it
        // waits offline and `.bot call` brings it later.
        Player* owner = ObjectAccessor::FindConnectedPlayer(pending->owner);
        if (!owner || !owner->IsInWorld())
            return;
        std::string reason;
        if (backend_->CallCompanion(owner, pending->guid, pending->role, reason))
            Notify(pending->owner, Trinity::StringFormat("{} is on the way.", pending->name));
        else
            Notify(pending->owner, Trinity::StringFormat("{} was created but could not log in ({}). `.bot call {}` brings it.",
                                                         pending->name, reason, pending->name));
    };

    if (!backend_->CreateCompanion(sess, account, me->GetGUID().GetCounter(), spec_, onStored, guid, error, why))
    {
        ++stats_.failed;
        TC_LOG_WARN("playerbot.v2", "[creator] create {} for account {} failed: {}", name, account, why);
        // Validation was done above; what is left is the factory's own refusal, told plainly without internals.
        return Refuse(sess, op, error, error == Error::CreationFailed ? "The server log has the details." : std::string{});
    }

    pending->guid = guid;
    pending->botAccount = sCharacterCache->GetCharacterAccountIdByGuid(guid);
    pending_.insert(guid.GetCounter());
    creating_.insert(account);
    Charge(me, cost);
    StartCooldown(account, op);
    ++stats_.created;
    Audit(op, req.requestId, account, me->GetGUID().GetCounter(), guid, {},
          Trinity::StringFormat("{}{}{} race {} class {} {} {}", name, surname.empty() ? "" : " ", surname, req.race, req.cls,
                                req.gender == GENDER_MALE ? "male" : "female", RoleWord(req.role)),
          Error::None, pending->via.c_str(), overridden);

    out.error = Error::None;
    out.guid = guid;
    out.cost = cost;
    out.state = "persisting";
    out.message = Trinity::StringFormat("Creating {}{}{}{}.", name, surname.empty() ? "" : " ", surname,
                                        cost ? Trinity::StringFormat(" for {}", Money(cost)) : std::string());
    return out;
}

Result BotCreatorService::NameCheck(WorldSession* sess, std::string const& rawName, char const* /*via*/)
{
    Result out;
    if (!Gate(sess, Operation::NameCheck, true, out))
        return out;
    std::string name = rawName;
    std::string detail;
    Error const e = CheckName(sess, name, detail);
    if (e == Error::InvalidName)
        return Refuse(sess, Operation::NameCheck, e, detail);
    if (e != Error::None)
    {
        out.error = e;
        out.message = ErrorText(Error::NameUnavailable);   // never says why (a player's name, a reserved one, a bot's)
        return out;
    }
    out.error = Error::None;
    out.state = "ready";
    out.message = Trinity::StringFormat("The name {} is available.", name);
    return out;
}

// ---- rename, surname ---------------------------------------------------------------------------------------------------------------------

Result BotCreatorService::Rename(WorldSession* sess, std::string const& bot, std::string const& rawNewName, char const* via)
{
    Result out;
    Operation const op = Operation::Rename;
    if (!Gate(sess, op, cfg_.playerRename, out))
        return out;
    if (!(backend_->Capabilities() & CapRenameCompanion))
        return Refuse(sess, op, Error::UnsupportedCapability);
    CompanionInfo info;
    if (!ResolveOwnedOffline(sess, bot, op, info, out))
        return out;
    Player* me = sess->GetPlayer();
    if (!cfg_.allowRenameInInstances && me->GetMap()->Instanceable())
        return Refuse(sess, op, Error::InstanceRestricted, {}, info.guid);
    std::string newName = rawNewName;
    std::string detail;
    if (Error const e = CheckName(sess, newName, detail); e != Error::None)
        return Refuse(sess, op, e, detail, info.guid);
    if (!CheckCooldown(sess, op, out))
        return out;
    uint64 const cost = cfg_.renameCost;
    if (!CheckFunds(me, cost, out))
        return out;

    std::string const oldName = info.name;
    ObjectGuid const guid = info.guid;
    ObjectGuid const payer = me->GetGUID();
    uint32 const account = sess->GetAccountId();
    std::string const viaText = via ? via : "command";
    // The new name is taken in the cache at once (world thread), so no other request can have it while the write is in flight.
    sCharacterCache->UpdateCharacterData(guid, newName);
    pending_.insert(guid.GetCounter());
    backend_->Rename(guid, newName, [this, guid, oldName, newName, payer, account, cost, viaText](bool stored)
    {
        pending_.erase(guid.GetCounter());
        if (stored)
        {
            // A pool name the companion got at creation goes back to the pool (BotNamePool releases only what it handed out).
            Fleet::BotNamePool::Release(oldName);
            Notify(payer, Trinity::StringFormat("{} is now called {}.", oldName, newName));
            return;
        }
        ++stats_.failed;
        if (CharacterCacheEntry const* taken = sCharacterCache->GetCharacterCacheByName(oldName); taken && taken->Guid != guid)
            TC_LOG_ERROR("playerbot.v2", "[creator] RECOVERY_REQUIRED: rename of {} to {} failed and the old name is taken meanwhile; "
                         "the database still has the old name, the cache the new one", guid.ToString(), newName);
        else
            sCharacterCache->UpdateCharacterData(guid, oldName);
        Refund(payer, cost, "rename");
        Notify(payer, Trinity::StringFormat("Renaming {} failed; it keeps its name.", oldName));
        Audit(Operation::Rename, {}, account, payer.GetCounter(), guid, oldName, newName, Error::PersistenceFailed, viaText.c_str(), false);
    });
    Charge(me, cost);
    StartCooldown(account, op);
    ++stats_.renamed;
    Audit(op, {}, account, payer.GetCounter(), guid, oldName, newName, Error::None, viaText.c_str(), GmOverride(sess));
    out.error = Error::None;
    out.guid = guid;
    out.cost = cost;
    out.state = "persisting";
    out.message = Trinity::StringFormat("Renaming {} to {}.", oldName, newName);
    return out;
}

Result BotCreatorService::SetSurname(WorldSession* sess, std::string const& bot, std::optional<std::string> const& surname, char const* via)
{
    Result out;
    Operation const op = Operation::Surname;
    if (!Gate(sess, op, cfg_.playerSurname, out))
        return out;
    if (!(backend_->Capabilities() & CapSurname))
        return Refuse(sess, op, Error::UnsupportedCapability);
    if (!CharacterCache::AreSurnamesEnabled())
        return Refuse(sess, op, Error::UnsupportedCapability, "Surnames are off on this realm.");
    CompanionInfo info;
    if (!ResolveOwnedOffline(sess, bot, op, info, out))
        return out;
    std::string detail;
    if (surname && !SurnameTextOk(*surname, detail))
        return Refuse(sess, op, Error::InvalidSurname, detail, info.guid);
    if (!CheckCooldown(sess, op, out))
        return out;
    Player* me = sess->GetPlayer();
    uint64 const cost = cfg_.surnameCost;
    if (!CheckFunds(me, cost, out))
        return out;

    std::string const newSurname = surname.value_or(std::string());
    std::string const oldSurname = info.surname;
    std::string const name = info.name;
    ObjectGuid const guid = info.guid;
    ObjectGuid const payer = me->GetGUID();
    uint32 const account = sess->GetAccountId();
    std::string const viaText = via ? via : "command";
    pending_.insert(guid.GetCounter());
    backend_->SetSurname(guid, newSurname, [this, guid, name, oldSurname, newSurname, payer, account, cost, viaText](bool stored)
    {
        pending_.erase(guid.GetCounter());
        if (stored)
        {
            sCharacterCache->UpdateCharacterSurname(guid, newSurname);
            Notify(payer, newSurname.empty() ? Trinity::StringFormat("{} has no surname now.", name)
                                             : Trinity::StringFormat("{} is now {} {}.", name, name, newSurname));
            return;
        }
        ++stats_.failed;
        Refund(payer, cost, "surname change");
        Notify(payer, Trinity::StringFormat("Changing the surname of {} failed.", name));
        Audit(Operation::Surname, {}, account, payer.GetCounter(), guid, oldSurname, newSurname, Error::PersistenceFailed, viaText.c_str(), false);
    });
    Charge(me, cost);
    StartCooldown(account, op);
    ++stats_.surnamed;
    Audit(op, {}, account, payer.GetCounter(), guid, oldSurname, newSurname, Error::None, viaText.c_str(), GmOverride(sess));
    out.error = Error::None;
    out.guid = guid;
    out.cost = cost;
    out.state = "persisting";
    out.message = newSurname.empty() ? Trinity::StringFormat("Clearing the surname of {}.", name)
                                     : Trinity::StringFormat("Setting the surname of {} to {}.", name, newSurname);
    return out;
}

// ---- appearance --------------------------------------------------------------------------------------------------------------------------

Result BotCreatorService::DescribeAppearance(WorldSession* sess, std::string const& bot, std::vector<std::string>& lines)
{
    Result out;
    if (!Gate(sess, Operation::Customize, true, out))
        return out;
    std::string wanted = bot;
    if (wanted.empty() || !IsValidUtf8(wanted) || !normalizePlayerName(wanted))
        return Refuse(sess, Operation::Customize, Error::BotNotFound);
    CompanionInfo info;
    bool found = false;
    for (ObjectGuid guid : backend_->OwnedCompanions(sess->GetAccountId()))
        if (backend_->Describe(guid, info) && info.name == wanted)
        {
            found = true;
            break;
        }
    if (!found || !info.persistent)
        return Refuse(sess, Operation::Customize, Error::BotNotFound);
    std::vector<std::pair<uint32, uint32>> current;
    backend_->CurrentAppearance(info.guid, current);
    auto const options = BotCharacterFactory::AppearanceOptions(info.race, info.gender, info.cls, sess->GetSessionDbcLocale());
    auto const numbers = BotCharacterFactory::AppearanceNumbers(info.race, info.gender, info.cls, current);
    lines.push_back(Trinity::StringFormat("{}: {} appearance options (number: current of choices)", info.name, options.size()));
    for (size_t i = 0; i < options.size(); ++i)
        lines.push_back(Trinity::StringFormat("{} {}: {} of {}", i + 1, options[i].name, i < numbers.size() && numbers[i] ? std::to_string(numbers[i]) : std::string("-"),
                                              options[i].choices));
    out.error = Error::None;
    out.guid = info.guid;
    out.state = "ready";
    return out;
}

Result BotCreatorService::Customize(WorldSession* sess, std::string const& bot, std::vector<uint32> const& values, char const* via)
{
    Result out;
    Operation const op = values.empty() ? Operation::Randomize : Operation::Customize;
    if (!Gate(sess, op, op == Operation::Randomize ? cfg_.playerRandomize : cfg_.playerCustomize, out))
        return out;
    if (!(backend_->Capabilities() & CapUpdateAppearance))
        return Refuse(sess, op, Error::UnsupportedCapability);
    CompanionInfo info;
    if (!ResolveOwnedOffline(sess, bot, op, info, out))
        return out;

    std::vector<std::pair<uint32, uint32>> current;
    backend_->CurrentAppearance(info.guid, current);
    std::vector<uint32> wanted;
    if (op == Operation::Customize)
    {
        // A 0 keeps the current choice of that option; the given numbers replace theirs.
        wanted = BotCharacterFactory::AppearanceNumbers(info.race, info.gender, info.cls, current);
        if (values.size() > wanted.size())
            return Refuse(sess, op, Error::InvalidAppearance, Trinity::StringFormat("{} values given, {} has {} options.", values.size(),
                                                                                    info.name, wanted.size()), info.guid);
        for (size_t i = 0; i < values.size(); ++i)
            if (values[i])
                wanted[i] = values[i];
    }
    std::vector<std::pair<uint32, uint32>> choices;
    std::string detail;
    if (!BotCharacterFactory::PickAppearance(info.race, info.gender, info.cls, wanted, sess->GetSessionDbcLocale(), choices, detail))
        return Refuse(sess, op, Error::InvalidAppearance, detail, info.guid);
    // The same rule the start-up repair applies: never store what the client could reject.
    if (!BotCharacterFactory::IsAppearanceValid(info.race, info.gender, info.cls, choices))
        return Refuse(sess, op, Error::InvalidAppearance, {}, info.guid);
    if (!CheckCooldown(sess, op, out))
        return out;
    Player* me = sess->GetPlayer();
    uint64 const cost = CostOf(op);
    if (!CheckFunds(me, cost, out))
        return out;

    auto describe = [](std::vector<std::pair<uint32, uint32>> const& set)
    {
        std::string s;
        for (auto const& [o, c] : set)
            s += Trinity::StringFormat("{}{}:{}", s.empty() ? "" : ",", o, c);
        return s;
    };
    std::string const before = describe(current), after = describe(choices), name = info.name;
    ObjectGuid const guid = info.guid;
    ObjectGuid const payer = me->GetGUID();
    uint32 const account = sess->GetAccountId();
    std::string const viaText = via ? via : "command";
    pending_.insert(guid.GetCounter());
    backend_->SetAppearance(guid, choices, [this, guid, name, before, after, payer, account, cost, viaText, op](bool stored)
    {
        pending_.erase(guid.GetCounter());
        if (stored)
        {
            Notify(payer, Trinity::StringFormat("{} has a new look. `.bot call {}` to see it.", name, name));
            return;
        }
        ++stats_.failed;
        Refund(payer, cost, "appearance change");
        Notify(payer, Trinity::StringFormat("Changing the look of {} failed; it keeps its old one.", name));
        Audit(op, {}, account, payer.GetCounter(), guid, before, after, Error::PersistenceFailed, viaText.c_str(), false);
    });
    Charge(me, cost);
    StartCooldown(account, op);
    ++stats_.customized;
    Audit(op, {}, account, payer.GetCounter(), guid, before, after, Error::None, viaText.c_str(), GmOverride(sess));
    out.error = Error::None;
    out.guid = guid;
    out.cost = cost;
    out.state = "persisting";
    out.message = Trinity::StringFormat("Changing the look of {}.", name);
    return out;
}

Result BotCreatorService::Randomize(WorldSession* sess, std::string const& bot, char const* via)
{
    return Customize(sess, bot, {}, via);
}

// ---- GM ----------------------------------------------------------------------------------------------------------------------------------

std::vector<std::string> BotCreatorService::Inspect(std::string const& botName) const
{
    std::vector<std::string> lines;
    std::string name = botName;
    CharacterCacheEntry const* entry = (!name.empty() && IsValidUtf8(name) && normalizePlayerName(name)) ? sCharacterCache->GetCharacterCacheByName(name) : nullptr;
    CompanionInfo info;
    if (!entry || !backend_->Describe(entry->Guid, info))
    {
        lines.push_back("No character of that name.");
        return lines;
    }
    lines.push_back(Trinity::StringFormat("{}{}{} ({}): level {} race {} class {} {}", info.name, info.surname.empty() ? "" : " ", info.surname,
                                          info.guid.ToString(), info.level, info.race, info.cls, info.gender == GENDER_MALE ? "male" : "female"));
    lines.push_back(Trinity::StringFormat("owner account {} character {}, permanent companion: {}, loaned: {}, hired: {}, online: {}, write pending: {}",
                                          info.ownerAccount, info.ownerCharacter, info.persistent ? "yes" : "no", info.loaned ? "yes" : "no",
                                          info.hired ? "yes" : "no", info.online ? "yes" : "no", IsMutationPending(info.guid) ? "yes" : "no"));
    if (info.ownerAccount)
        lines.push_back(Trinity::StringFormat("owner's companions: {} (creator limit {}), create cooldown {}s, rename cooldown {}s",
                                              OwnedCount(info.ownerAccount), cfg_.maxOwnedBots, CooldownLeft(info.ownerAccount, Operation::Create),
                                              CooldownLeft(info.ownerAccount, Operation::Rename)));
    return lines;
}

Result BotCreatorService::Transfer(WorldSession* gm, std::string const& botName, std::string const& playerName)
{
    Operation const op = Operation::Transfer;
    if (!backend_->Ready())
        return Refuse(gm, op, Error::BackendUnavailable);
    std::string bot = botName, player = playerName;
    if (bot.empty() || player.empty() || !IsValidUtf8(bot) || !IsValidUtf8(player) || !normalizePlayerName(bot) || !normalizePlayerName(player))
        return Refuse(gm, op, Error::BadArguments);
    CharacterCacheEntry const* botEntry = sCharacterCache->GetCharacterCacheByName(bot);
    CharacterCacheEntry const* playerEntry = sCharacterCache->GetCharacterCacheByName(player);
    if (!botEntry)
        return Refuse(gm, op, Error::BotNotFound);
    if (!playerEntry || ::Playerbot::Services::Accounts().is_pool_account(playerEntry->AccountId))
        return Refuse(gm, op, Error::BadArguments, "The new owner must be a player's character.");
    CompanionInfo info;
    if (!backend_->Describe(botEntry->Guid, info) || !info.persistent || info.loaned)
        return Refuse(gm, op, Error::BotNotPersistent, {}, botEntry->Guid);
    if (info.online || IsMutationPending(info.guid))
        return Refuse(gm, op, Error::BotOnline, {}, info.guid);
    std::string const before = Trinity::StringFormat("{}/{}", info.ownerAccount, info.ownerCharacter);
    backend_->SetOwner(info.guid, playerEntry->AccountId, playerEntry->Guid.GetCounter());
    std::string const after = Trinity::StringFormat("{}/{}", playerEntry->AccountId, playerEntry->Guid.GetCounter());
    Audit(op, {}, gm ? gm->GetAccountId() : 0, gm && gm->GetPlayer() ? gm->GetPlayer()->GetGUID().GetCounter() : 0, info.guid, before, after,
          Error::None, "gm", true);
    Result out;
    out.error = Error::None;
    out.guid = info.guid;
    out.state = "ready";
    out.message = Trinity::StringFormat("{} now belongs to {} (account {}).", info.name, playerEntry->Name, playerEntry->AccountId);
    return out;
}

std::vector<std::string> BotCreatorService::Stats() const
{
    return {
        Trinity::StringFormat("ForeverBot Creator: {}, backend {} ({}), add-on {}", cfg_.enable ? "enabled" : "disabled", backend_->Name(),
                              backend_->Ready() ? "ready" : "not ready", cfg_.addonEnable ? "on" : "off"),
        Trinity::StringFormat("since start: {} created, {} renamed, {} surnames, {} looks changed, {} refused, {} failed writes",
                              stats_.created, stats_.renamed, stats_.surnamed, stats_.customized, stats_.rejected, stats_.failed),
        Trinity::StringFormat("now: {} writes pending, {} creations in flight, {} cooldowns, {} accounts rate-tracked",
                              pending_.size(), creating_.size(), cooldowns_.size(), rate_.Accounts()),
    };
}

std::vector<std::string> BotCreatorService::AuditTail(std::string const& filter) const
{
    std::vector<std::string> lines;
    std::string where;
    if (!filter.empty())
    {
        if (std::ranges::all_of(filter, [](char c) { return c >= '0' && c <= '9'; }) && filter.size() <= 10)
            where = Trinity::StringFormat("WHERE actor_account = {}", std::stoul(filter));
        else
        {
            std::string name = filter;
            CharacterCacheEntry const* e = (IsValidUtf8(name) && normalizePlayerName(name)) ? sCharacterCache->GetCharacterCacheByName(name) : nullptr;
            if (!e)
            {
                lines.push_back("No character of that name (give a bot name or an account id).");
                return lines;
            }
            where = Trinity::StringFormat("WHERE target_guid = {} OR actor_guid = {}", e->Guid.GetCounter(), e->Guid.GetCounter());
        }
    }
    QueryResult r = CharacterDatabase.PQuery(
        "SELECT created_unix, operation, via, actor_account, actor_guid, target_guid, old_value, new_value, result, gm_override "
        "FROM playerbot_v2_creator_audit {} ORDER BY id DESC LIMIT 20", where);
    if (!r)
    {
        lines.push_back(cfg_.auditLog ? "No audit entries." : "No audit entries (Playerbot.Creator.AuditLog is off).");
        return lines;
    }
    do
    {
        Field* f = r->Fetch();
        lines.push_back(Trinity::StringFormat("{} {} via {} acct {} char {} target {} '{}' -> '{}' {}{}", TimeToTimestampStr(time_t(f[0].GetUInt64())),
                                              f[1].GetString(), f[2].GetString(), f[3].GetUInt32(), f[4].GetUInt64(), f[5].GetUInt64(),
                                              f[6].GetString(), f[7].GetString(), f[8].GetString(), f[9].GetUInt8() ? " (GM)" : ""));
    } while (r->NextRow());
    return lines;
}

} // namespace Playerbot::V2::Creator
