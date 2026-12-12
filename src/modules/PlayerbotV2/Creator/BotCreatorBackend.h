// ForeverBot Creator - Created by Tempritscher (OxideGer). Part of the WoW Forever Bots module (PlayerbotV2, GPL-2.0).
//
// BotCreatorBackend.h: what the Creator needs from a bot system, so the service (authorization, validation, limits, costs,
// cooldowns, audit) does not depend on how a bot system makes, stores and logs in its companions.
//
// Only one backend exists: PlayerbotV2CreatorBackend (this module). TortoiseBots is announced for WoW Forever (Karrz,
// 2026-11-19) but its source and APIs are not available, so there is no TortoiseBots backend, not even a stub: a backend
// that claims a capability must perform it. Capabilities() tells callers (the commands, the add-on) what the backend can do;
// an operation whose capability is missing is refused with Error::UnsupportedCapability before anything is touched.
//
// All calls are world-thread only.
#pragma once

#include "CreatorRules.h"
#include "ObjectGuid.h"

#include <functional>
#include <string>
#include <vector>

class Player;
class WorldSession;

namespace Playerbot::V2::Creator
{

enum Capability : uint32
{
    CapCreateCompanion  = 0x01,   // a new persistent companion owned by the caller
    CapRenameCompanion  = 0x02,   // first name of an owned, offline companion
    CapSurname          = 0x04,   // surname of an owned, offline companion
    CapUpdateAppearance = 0x08,   // appearance of an owned, offline companion
    CapOwnedCompanions  = 0x10,   // list the caller's companions
    CapCreationOptions  = 0x20,   // races, classes, roles and appearance options for a creation
    CapTransfer         = 0x40,   // GM: move a companion to another owner
};

// A companion as the Creator sees it.
struct CompanionInfo
{
    ObjectGuid  guid;
    std::string name;
    std::string surname;
    uint8       race = 0;
    uint8       cls = 0;
    uint8       gender = 0;
    uint8       level = 0;
    uint32      ownerAccount = 0;
    uint64      ownerCharacter = 0;   // 0 = any character of the owning account
    bool        persistent = false;   // a permanent companion on a bot pool account (not an alt, not a world bot)
    bool        loaned = false;       // a Group Finder loan: lives only in that group
    bool        hired = false;        // hired from a broker
    bool        online = false;       // in the world, or its login is in flight
};

// The validated creation the service hands the backend.
struct CreateSpec
{
    std::string         name;          // normalized and checked
    std::string         surname;       // checked, may be empty
    uint8               race = 0;
    uint8               cls = 0;
    uint8               gender = 0;
    uint8               role = 0;      // Playerbot::Role value
    uint32              spec = 0;      // 0 = the role's default spec
    std::vector<uint32> look;          // creator numbering, empty = rolled
    std::vector<uint16> professions;   // chosen primary professions (skill lines, checked), empty = the class pairing
};

class BotCreatorBackend
{
public:
    virtual ~BotCreatorBackend() = default;

    virtual char const* Name() const = 0;
    virtual uint32 Capabilities() const = 0;
    virtual bool Ready() const = 0;

    // Starts the creation of a companion owned by (ownerAccount, ownerCharacter). On success `guid` is the new character's
    // and `onStored` runs later on the world thread with the database's answer. On failure `error` and `why` say why and
    // nothing was created.
    virtual bool CreateCompanion(WorldSession* ownerSession, uint32 ownerAccount, uint64 ownerCharacter, CreateSpec const& spec,
                                 std::function<void(bool stored)> onStored, ObjectGuid& guid, Error& error, std::string& why) = 0;

    // Undoes what CreateCompanion registered in memory for a character whose row never reached the database.
    virtual void ForgetFailedCompanion(ObjectGuid guid, std::string const& name, uint32 botAccount) = 0;

    // Logs the companion in for its owner (the existing companion setup pipeline: level, spells, talents, gear, group).
    virtual bool CallCompanion(Player* owner, ObjectGuid guid, uint8 role, std::string& why) = 0;

    virtual bool Describe(ObjectGuid guid, CompanionInfo& out) const = 0;
    virtual std::vector<ObjectGuid> OwnedCompanions(uint32 account) const = 0;

    // Offline mutations. The write is one transaction; `onStored` runs on the world thread with the database's answer.
    virtual void Rename(ObjectGuid guid, std::string const& newName, std::function<void(bool stored)> onStored) = 0;
    virtual void SetSurname(ObjectGuid guid, std::string const& surname, std::function<void(bool stored)> onStored) = 0;
    virtual void SetAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>> const& choices,
                               std::function<void(bool stored)> onStored) = 0;
    virtual bool CurrentAppearance(ObjectGuid guid, std::vector<std::pair<uint32, uint32>>& out) const = 0;

    virtual void SetOwner(ObjectGuid guid, uint32 account, uint64 character) = 0;

    // Runs the database answers that have arrived. World thread, every world update.
    virtual void Update() = 0;
};

} // namespace Playerbot::V2::Creator
