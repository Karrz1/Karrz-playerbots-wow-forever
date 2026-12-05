// SelfBotController - turns a player's own character into a self bot and back, for both ways in: `.playerbot self` (Commands/
// cs_playerbot_v2.cpp HandleSelf) and the add-on's SELF message (Session/AddonControl.cpp HandleSelfToggle). Both did the same
// steps in their own copy before; now they share this one, so on, off and the hand-back of control cannot drift apart.
//
// World thread only (command and add-on handlers): it touches the Player and the services' registries. The bot logic itself never
// calls in here; it reads the features from BotAI (SelfControl.h).
//
// Hand-back of control (`Deactivate`): the bot is unregistered (its intent queue goes with its registry entry, so nothing it queued
// runs afterwards), its last server move is stopped, the movement keys go back to the client, and the session mark is released as
// at logout (HumanLogin.h). A melee swing or a cast already running is left to the player: it is his character from then on.

#pragma once

#include "Bot/SelfControl.h"
#include <string>
#include <vector>

class Player;

namespace Playerbot::SelfControl {

// Who holds the movement keys while the self bot runs.
//   KeepKeys        - the client keeps them; pressing a key interrupts the bot's current move (the `.playerbot self on` way).
//   LockWhileMoving - the server takes them while the bot may move, so client packets do not fight its splines (the add-on's
//                     self toggle); with Move off the client keeps them.
enum class KeyPolicy : uint8_t { KeepKeys = 0, LockWhileMoving = 1 };

// Does the client keep the movement keys? Pure; tested.
constexpr bool ClientKeepsKeys(KeyPolicy policy, Mask features)
{
    return policy == KeyPolicy::KeepKeys || !(features & Move);
}

struct SelfStatus
{
    bool      marked      = false;   // in the bot table (session mark or a pool character)
    bool      attached    = false;   // the bot logic is registered and drives the character
    Mask      features    = kSelfDefault;   // the player's choice (Prefs), also while off
    SelfRole  role        = SelfRole::Auto;   // the player's role choice (Prefs), also while off
    SelfMode  mode        = SelfMode::Auto;   // auto / combat / custom (Prefs)
    KeyPolicy keys        = KeyPolicy::KeepKeys;
    bool      client_keys = true;    // the client holds the movement keys right now
    std::string doing;               // the bot logic's last fired rule (BotAI::last_rule_fired: "classic_war:execute", "idle:loot_corpse")
};

enum class OnResult : uint8_t { Attached, AlreadyAttached, NotReady };
enum class OffResult : uint8_t { Detached, NotAttached, NotReady };

OnResult  Activate(Player* me, KeyPolicy policy);
OffResult Deactivate(Player* me);
// A real client logs out (Module::OnPlayerLogout, which unregisters a self bot itself): drops what the controller keeps for the
// session, so nothing of the self bot outlives it - the key policy, and a pinned role's Classic spec override (read by
// Classic::EffectiveSpecId for the player too). The player's switches, role and mode (Prefs) stay for the next `on`.
void      OnLogout(Player* me);
// Stores the player's choice, hands it to the running bot logic at once, and moves the keys where the policy says.
void      SetFeatures(Player* me, Mask mask);
SelfStatus Query(Player const* me);

// The role the rotation plays: Auto = what the talents give; the others pin it as the owner's `setrole` does for a bot (BotAI role
// override and Classic spec override, both memory only; no database write for a player's own character). Refused for a role the
// class cannot play (SelfControl::ClassCanRole). Kept for the next `on` while the self bot is off.
enum class RoleResult : uint8_t { Set, NotForClass, NotReady };
RoleResult SetRole(Player* me, SelfRole role);

// Records the mode a command leaves (SelfControl::ModeAfter); the features it brings are set with SetFeatures.
void SetMode(Player* me, SelfMode mode);

// Group and raid awareness for `status raid`, read live from the player's Group on the world thread:
// "group=raid members=12 online=11 alive=10 dead=1 subgroup=2 maintank=Name mainassist=none" ("group=none" outside a group).
std::string GroupStatusLine(Player const* me);

// Profiles: the player's switches, role and mode under a name, per account, in playerbot_v2_squad_preset (preset_name
// "self:<name>"; no new table). Names are checked by SelfControl::ValidProfileName before they get here.
enum class ProfileResult : uint8_t { Ok, NotFound, Invalid, NotReady };
ProfileResult SaveProfile(Player* me, std::string const& name);
ProfileResult LoadProfile(Player* me, std::string const& name);      // applies features, role and mode
ProfileResult DeleteProfile(Player* me, std::string const& name);
std::vector<std::string> ListProfiles(Player const* me);

// One line, key=value, the same for the chat reply and the add-on:
// "attached=1 marked=1 keys=client mode=auto role=auto features=4194303 move=on ...". With a group only that group's features.
// Pure; tested.
inline std::string StatusLine(SelfStatus const& st, FeatureGroup const* only = nullptr)
{
    std::string out = "attached=";
    out += st.attached ? '1' : '0';
    out += " marked=";
    out += st.marked ? '1' : '0';
    out += " keys=";
    out += st.client_keys ? "client" : "server";
    out += " mode=";
    out += ModeName(st.mode);
    out += " role=";
    out += RoleName(st.role);
    out += " features=" + std::to_string(unsigned(st.features)) + ' ' + Describe(st.features, only);
    if (st.attached && !st.doing.empty())
        out += " doing=" + st.doing;   // what the bot did last
    return out;
}

} // namespace Playerbot::SelfControl
