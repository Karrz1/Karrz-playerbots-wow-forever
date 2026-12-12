#include "SelfBotController.h"

#include "Bot/BotAI.h"
#include "Bot/BotArchetype.h"
#include "Bot/BotPersonality.h"
#include "Bot/BotRegistry.h"
#include "Bot/BotRng.h"
#include "Bot/Guide/GuideFollower.h"   // the self-bot session: questing held, guide paused, summary at off (scoon)
#include "Chat.h"
#include "Fleet/BotAccountMgr.h"
#include "Fleet/BotIdentityRegistry.h"
#include "Fleet/OwnerRegistry.h"
#include "Services.h"
#include "Session/HumanLogin.h"
#include "Threading/SnapshotPublisher.h"
#include "Threading/TickScheduler.h"
#include "Util/ConfigReader.h"
#include "Api/ClassicSpec.h"
#include "Bot/ClassTables.h"
#include "DatabaseEnv.h"
#include "Group.h"
#include "ObjectAccessor.h"
#include "Log.h"
#include "MotionMaster.h"
#include "Player.h"
#include "WorldSession.h"

#include <mutex>
#include <unordered_map>

namespace Playerbot::SelfControl {

namespace {

// The key policy of each running self bot (who turned it on decides it). World thread only, but kept under a lock so a status read
// from anywhere stays safe. An entry outlives a logout harmlessly: the next Activate overwrites it, Deactivate erases it.
std::mutex g_keys_mtx;
std::unordered_map<BotId, KeyPolicy> g_keys;

KeyPolicy PolicyOf(BotId id)
{
    std::lock_guard lk(g_keys_mtx);
    auto it = g_keys.find(id);
    return it == g_keys.end() ? KeyPolicy::KeepKeys : it->second;
}

void SetPolicy(BotId id, KeyPolicy p)
{
    std::lock_guard lk(g_keys_mtx);
    g_keys[id] = p;
}

void ErasePolicy(BotId id)
{
    std::lock_guard lk(g_keys_mtx);
    g_keys.erase(id);
}

BotId IdOf(Player const* me) { return BotId(me->GetGUID().GetCounter()); }

// Hands the player's role choice to the running bot logic, as BotCommandParser's `setrole` does for a bot (BotAI::effective_role and
// the Classic spec override the rotation is picked by), without its PersistDeclaredRole: nothing is written for a player's own
// character. Auto clears both.
void ApplyRole(Player* me, SelfRole role)
{
    Role r = Role::Unknown;
    uint32 spec = 0;
    uint8 const cls = me->GetClass();
    switch (role)
    {
        case SelfRole::Tank:   r = Role::Tank;   spec = TankSpecForClass(cls);   break;
        case SelfRole::Healer: r = Role::Healer; spec = HealerSpecForClass(cls); break;
        case SelfRole::Dps:
        {
            r = Role::Dps;
            uint32 const inferred = Classic::InferClassicSpec(me);
            spec = (IsTankSpec(cls, uint16(inferred)) || IsHealerSpec(cls, uint16(inferred))) ? DpsSpecForClass(cls) : inferred;
            break;
        }
        default: break;
    }
    if (BotAI* ai = Services::Registry().ai(IdOf(me)))
        ai->set_role_override(r);
    Classic::SetSpecOverride(me, spec);
}

// scoon: the end of a self-bot session (`off` or logout): the summary to the player, questing off, the guide paused (progress kept).
void EndQuestingSession(Player* me)
{
    uint64 const guid = me->GetGUID().GetCounter();
    std::string const summary = ::Playerbot::Guide::SelfSessionEnd(me);
    ::Playerbot::Guide::SetRoam(guid, false);
    if (::Playerbot::Guide::IsEnabled(guid))
        ::Playerbot::Guide::Disable(me);
    if (!summary.empty() && me->GetSession() && me->IsInWorld())
        ChatHandler(me->GetSession()).SendSysMessage(summary);
}
} // namespace

OnResult Activate(Player* me, KeyPolicy policy)
{
    if (!me || !me->GetSession() || !Services::Initialized())
        return OnResult::NotReady;
    BotId const id = IdOf(me);
    if (Services::Registry().has(id))
        return OnResult::AlreadyAttached;   // never a second attachment

    // CRITICAL: a TRANSIENT mark. A real human character is handed to the bot logic for this session only; a saved mark made
    // BotPopulationManager::LoginExisting grab the character at the next boot (2026-05-20: six alts locked out) and brought the
    // bot logic back at every login (Session/HumanLogin.h).
    if (!Services::Lifecycle().is_bot(id))
        Services::Lifecycle().mark_as_bot_transient(id);
    Services::Owners().SetOwner(id, me->GetSession()->GetAccountId(), /*player_guid=*/0u);

    BotPersonality const personality = Services::Config().random_personality()
        ? RandomPersonality(SeedForBot(id)) : DefaultPersonality();
    Services::Registry().register_bot(id, personality, BotRng{SeedForBot(id)});
    Services::Scheduler().register_bot(id, ActivityTier::Idle);

    Mask const features = Prefs::Instance().Get(id);
    if (BotAI* ai = Services::Registry().ai(id))
    {
        // A coherent archetype from a deterministic roll, no database write (the character is a human's own, marked transient).
        if (Services::Config().archetype_enabled())
            ai->set_archetype(RollArchetype(SeedForBot(id)));
        ai->set_self_features(features);
    }
    if (Prefs::Instance().GetRole(id) != SelfRole::Auto)
        ApplyRole(me, Prefs::Instance().GetRole(id));

    // With LockWhileMoving the client stops sending its movement every frame, which would overwrite each server MotionMaster
    // command (the bot's chase and point moves visibly fought the client). ControlUpdate is network state only: a crash cannot
    // lock the character, the next login gives the client control (Player::SendInitialPacketsAfterAddToMap).
    SetPolicy(id, policy);
    if (!ClientKeepsKeys(policy, features))
        me->SetClientControl(me, false);

    // scoon: every session starts held: it fights, heals and follows, but goes nowhere on its own until the person says so
    // (`.playerbot self go`, `quest on` or `guide on`; a level 60 self bot hearthed out of AQ40 and quested in Durotar). A guide left
    // on from an earlier session is paused (its progress is kept).
    ::Playerbot::Guide::SetRoam(id, false);
    ::Playerbot::Guide::SelfSessionStart(me);
    if (::Playerbot::Guide::IsEnabled(id))
        ::Playerbot::Guide::Disable(me);

    TC_LOG_INFO("playerbot.v2.self", "self bot on: {} ({}) {}", me->GetName(), id, Describe(features));
    return OnResult::Attached;
}

OffResult Deactivate(Player* me)
{
    if (!me || !me->GetSession() || !Services::Initialized())
        return OffResult::NotReady;
    BotId const id = IdOf(me);
    bool const was_attached = Services::Registry().has(id);
    bool const marked       = Services::Lifecycle().is_bot(id);
    if (!was_attached && !marked)
        return OffResult::NotAttached;

    if (was_attached)
    {
        Services::Scheduler().unregister_bot(id);
        Services::Snapshots().remove(id);
        Services::Registry().unregister_bot(id);   // its intent queue goes with it: nothing queued runs afterwards
    }
    // As at logout: the player's own character loses the mark for good (a summoned alt kept it, and the bot logic came back at the
    // next login); a bot pool character someone plays by hand keeps its database row.
    V2::HumanLoginAction const action = V2::HumanClientAction(marked, false,
        marked && Services::Accounts().is_pool_account(me->GetSession()->GetAccountId()));
    if (action == V2::HumanLoginAction::Release)
        Services::Lifecycle().unmark_as_bot(id);
    else if (action == V2::HumanLoginAction::SkipThisLogin)
        Services::Lifecycle().unmark_as_bot_transient(id);
    Services::Owners().ClearOwner(id);
    // A pinned role's spec override would outlive the bot logic (Classic::EffectiveSpecId reads it for the player too): cleared.
    if (Prefs::Instance().GetRole(id) != SelfRole::Auto)
        Classic::SetSpecOverride(me, 0);

    // The bot logic's last move (a path to a quest giver, a follow, a chase) is a server spline the client cannot steer out of: it
    // kept the character for up to a minute after `off` (Discord 11-20). Stop it, then the keys go back to the client.
    me->GetMotionMaster()->Clear();
    me->StopMoving();
    me->SetClientControl(me, true);
    ErasePolicy(id);
    EndQuestingSession(me);

    TC_LOG_INFO("playerbot.v2.self", "self bot off: {} ({})", me->GetName(), id);
    return OffResult::Detached;
}

void OnLogout(Player* me)
{
    if (!me)
        return;
    BotId const id = IdOf(me);
    ErasePolicy(id);
    if (Prefs::Instance().GetRole(id) != SelfRole::Auto)
        Classic::SetSpecOverride(me, 0);
    EndQuestingSession(me);
}

void SetFeatures(Player* me, Mask mask)
{
    if (!me || !Services::Initialized())
        return;
    BotId const id = IdOf(me);
    mask = Sanitize(mask);
    Mask const before = Prefs::Instance().Get(id);
    Prefs::Instance().Set(id, mask);
    if (!Services::Registry().has(id))
        return;   // kept for the next `on`
    if (BotAI* ai = Services::Registry().ai(id))
        ai->set_self_features(mask);
    // Movement handed to the player or back. A bot move still running when Move goes off is stopped, or it would carry the
    // character on to its end; only on that change, so a player who already walks himself is never stopped by a later `set`.
    if ((before & Move) && !(mask & Move))
    {
        me->GetMotionMaster()->Clear();
        me->StopMoving();
    }
    KeyPolicy const policy = PolicyOf(id);
    if (ClientKeepsKeys(policy, before) != ClientKeepsKeys(policy, mask))
        me->SetClientControl(me, ClientKeepsKeys(policy, mask));
    TC_LOG_DEBUG("playerbot.v2.self", "self bot features: {} ({}) {}", me->GetName(), id, Describe(mask));
}

RoleResult SetRole(Player* me, SelfRole role)
{
    if (!me || !Services::Initialized())
        return RoleResult::NotReady;
    if (!ClassCanRole(me->GetClass(), role))
        return RoleResult::NotForClass;
    BotId const id = IdOf(me);
    Prefs::Instance().SetRole(id, role);
    if (Services::Registry().has(id))
        ApplyRole(me, role);
    TC_LOG_DEBUG("playerbot.v2.self", "self bot role: {} ({}) {}", me->GetName(), id, RoleName(role));
    return RoleResult::Set;
}

void SetMode(Player* me, SelfMode mode)
{
    if (!me)
        return;
    Prefs::Instance().SetMode(IdOf(me), mode);
}

std::string GroupStatusLine(Player const* me)
{
    if (!me)
        return "group=none";
    Group const* g = me->GetGroup();
    if (!g)
        return "group=none";
    uint32 members = 0, online = 0, alive = 0, dead = 0;
    std::string main_tank = "none", main_assist = "none";
    for (Group::MemberSlot const& slot : g->GetMemberSlots())
    {
        ++members;
        if (slot.flags & MEMBER_FLAG_MAINTANK)   main_tank = slot.name;
        if (slot.flags & MEMBER_FLAG_MAINASSIST) main_assist = slot.name;
        Player const* m = ObjectAccessor::FindConnectedPlayer(slot.guid);
        if (!m)
            continue;
        ++online;
        if (m->IsAlive()) ++alive; else ++dead;
    }
    std::string out = std::string("group=") + (g->isRaidGroup() ? "raid" : "party");
    out += " members=" + std::to_string(members) + " online=" + std::to_string(online) + " alive=" + std::to_string(alive) +
           " dead=" + std::to_string(dead);
    if (g->isRaidGroup())
        out += " subgroup=" + std::to_string(unsigned(g->GetMemberGroup(me->GetGUID())) + 1);
    out += " maintank=" + main_tank + " mainassist=" + main_assist;
    return out;
}

namespace {
std::string ProfileKey(std::string const& name) { return "self:" + name; }   // ValidProfileName: nothing to escape
}

ProfileResult SaveProfile(Player* me, std::string const& name)
{
    if (!me || !me->GetSession() || !ValidProfileName(name))
        return me ? ProfileResult::Invalid : ProfileResult::NotReady;
    BotId const id = IdOf(me);
    ProfileData d;
    d.features = Prefs::Instance().Get(id);
    d.role     = Prefs::Instance().GetRole(id);
    d.mode     = Prefs::Instance().GetMode(id);
    CharacterDatabase.DirectPExecute(
        "REPLACE INTO playerbot_v2_squad_preset (owner_account_id, preset_name, payload_json) VALUES ({}, '{}', '{}')",
        me->GetSession()->GetAccountId(), ProfileKey(name), EncodeProfile(d));
    return ProfileResult::Ok;
}

ProfileResult LoadProfile(Player* me, std::string const& name)
{
    if (!me || !me->GetSession())
        return ProfileResult::NotReady;
    if (!ValidProfileName(name))
        return ProfileResult::Invalid;
    QueryResult r = CharacterDatabase.PQuery(
        "SELECT payload_json FROM playerbot_v2_squad_preset WHERE owner_account_id = {} AND preset_name = '{}'",
        me->GetSession()->GetAccountId(), ProfileKey(name));
    if (!r)
        return ProfileResult::NotFound;
    ProfileData d;
    if (!DecodeProfile(r->Fetch()[0].GetString(), me->GetClass(), d))
        return ProfileResult::Invalid;   // damaged, or a role this character's class cannot play: nothing is applied
    SetFeatures(me, d.features);
    SetMode(me, d.mode);
    SetRole(me, d.role);
    return ProfileResult::Ok;
}

ProfileResult DeleteProfile(Player* me, std::string const& name)
{
    if (!me || !me->GetSession())
        return ProfileResult::NotReady;
    if (!ValidProfileName(name))
        return ProfileResult::Invalid;
    QueryResult r = CharacterDatabase.PQuery(
        "SELECT 1 FROM playerbot_v2_squad_preset WHERE owner_account_id = {} AND preset_name = '{}'",
        me->GetSession()->GetAccountId(), ProfileKey(name));
    if (!r)
        return ProfileResult::NotFound;
    CharacterDatabase.DirectPExecute(
        "DELETE FROM playerbot_v2_squad_preset WHERE owner_account_id = {} AND preset_name = '{}'",
        me->GetSession()->GetAccountId(), ProfileKey(name));
    return ProfileResult::Ok;
}

std::vector<std::string> ListProfiles(Player const* me)
{
    std::vector<std::string> out;
    if (!me || !me->GetSession())
        return out;
    QueryResult r = CharacterDatabase.PQuery(
        "SELECT preset_name FROM playerbot_v2_squad_preset WHERE owner_account_id = {} AND preset_name LIKE 'self:%' "
        "ORDER BY preset_name", me->GetSession()->GetAccountId());
    if (!r)
        return out;
    do
    {
        std::string const key = r->Fetch()[0].GetString();
        if (key.size() > 5)
            out.push_back(key.substr(5));
    } while (r->NextRow());
    return out;
}

SelfStatus Query(Player const* me)
{
    SelfStatus st;
    if (!me || !Services::Initialized())
        return st;
    BotId const id = IdOf(me);
    st.marked   = Services::Lifecycle().is_bot(id);
    st.attached = Services::Registry().has(id);
    st.features = Prefs::Instance().Get(id);
    st.role     = Prefs::Instance().GetRole(id);
    st.mode     = Prefs::Instance().GetMode(id);
    st.keys     = PolicyOf(id);
    st.client_keys = !st.attached || ClientKeepsKeys(st.keys, st.features);
    if (st.attached)
        if (BotAI const* ai = Services::Registry().ai(id))
            if (char const* rule = ai->last_rule_fired())   // a static rule name or a registry name: stable for the copy
                st.doing = rule;
    return st;
}

} // namespace Playerbot::SelfControl
