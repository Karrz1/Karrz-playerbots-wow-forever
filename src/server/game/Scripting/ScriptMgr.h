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

#ifndef SC_SCRIPTMGR_H
#define SC_SCRIPTMGR_H

#include "Common.h"
#include "ObjectGuid.h"
#include "Tuples.h"
#include <boost/preprocessor/punctuation/remove_parens.hpp>
#include <memory>
#include <string_view>
#include <vector>

class AccountMgr;
class AreaTrigger;
class AreaTriggerAI;
class AuctionHouseObject;
class Aura;
class AuraScript;
class Battlefield;
class Battleground;
class BattlegroundMap;
class BattlegroundScript;
class Channel;
class Conversation;
class ConversationAI;
class Creature;
class CreatureAI;
class DynamicObject;
class GameObject;
class GameObjectAI;
class Guild;
class Group;
class InstanceMap;
class InstanceScript;
class Item;
class Map;
class ModuleReference;
class OutdoorPvP;
class Player;
class Quest;
class ScriptMgr;
class Spell;
class SpellInfo;
class SpellScript;
class SpellCastTargets;
class Transport;
class Unit;
class Vehicle;
class Weather;
class WorldPacket;
class WorldSocket;
class WorldObject;
class WorldSession;

struct AchievementEntry;
struct AreaTriggerEntry;
struct AuctionPosting;
struct ConditionSourceInfo;
struct Condition;
struct CreatureTemplate;
struct CreatureData;
struct ItemTemplate;
struct MapEntry;
struct PlayerChoice;
struct PlayerChoiceResponse;
struct Position;
struct QuestObjective;
struct SceneTemplate;
struct WorldStateTemplate;

namespace Trinity::ChatCommands { struct ChatCommandBuilder; }

enum BattlegroundTypeId : uint32;
enum Difficulty : int16;
enum DuelCompleteType : uint8;
enum Emote : uint32;
enum InventoryResult : uint8;
enum QuestStatus : uint8;
enum RemoveMethod : uint8;
enum ShutdownExitCode : uint32;
enum ShutdownMask : uint32;
enum SpellEffIndex : uint8;
enum WeatherState : uint32;
enum XPColorChar : uint8;

#define VISIBLE_RANGE       166.0f                          //MAX visible range (size of grid)

/*
    @todo Add more script type classes.

    MailScript
    SessionScript
    CollisionScript
    ArenaTeamScript

*/

/*
    Standard procedure when adding new script type classes:

    First of all, define the actual class, and have it inherit from ScriptObject, like so:

    class MyScriptType : public ScriptObject
    {
        uint32 _someId;

        private:

            void RegisterSelf();

        protected:

            MyScriptType(char const* name, uint32 someId)
                : ScriptObject(name), _someId(someId)
            {
                ScriptRegistry<MyScriptType>::AddScript(this);
            }

        public:

            // If a virtual function in your script type class is not necessarily
            // required to be overridden, just declare it virtual with an empty
            // body. If, on the other hand, it's logical only to override it (i.e.
            // if it's the only method in the class), make it pure virtual, by adding
            // = 0 to it.
            virtual void OnSomeEvent(uint32 someArg1, std::string& someArg2) { }

            // This is a pure virtual function:
            virtual void OnAnotherEvent(uint32 someArg) = 0;
    }

    Next, you need to add a specialization for ScriptRegistry. Put this in the bottom of
    ScriptMgr.cpp:

    template class ScriptRegistry<MyScriptType>;

    Now, add a cleanup routine in ScriptMgr::~ScriptMgr:

    SCR_CLEAR(MyScriptType);

    Now your script type is good to go with the script system. What you need to do now
    is add functions to ScriptMgr that can be called from the core to actually trigger
    certain events. For example, in ScriptMgr.h:

    void OnSomeEvent(uint32 someArg1, std::string& someArg2);
    void OnAnotherEvent(uint32 someArg);

    In ScriptMgr.cpp:

    void ScriptMgr::OnSomeEvent(uint32 someArg1, std::string& someArg2)
    {
        FOREACH_SCRIPT(MyScriptType)->OnSomeEvent(someArg1, someArg2);
    }

    void ScriptMgr::OnAnotherEvent(uint32 someArg)
    {
        FOREACH_SCRIPT(MyScriptType)->OnAnotherEvent(someArg1, someArg2);
    }

    Now you simply call these two functions from anywhere in the core to trigger the
    event on all registered scripts of that type.
*/

class TC_GAME_API ScriptObject
{
    friend class ScriptMgr;

    public:

        ScriptObject(ScriptObject const& right) = delete;
        ScriptObject(ScriptObject&& right) = delete;
        ScriptObject& operator=(ScriptObject const& right) = delete;
        ScriptObject& operator=(ScriptObject&& right) = delete;

        std::string const& GetName() const;

    protected:

        explicit ScriptObject(char const* name) noexcept;
        virtual ~ScriptObject();

    private:

        // Names are interned for the lifetime of the process, so this reference, and every view
        // taken from it, stays valid after the script object itself was destroyed by a script
        // context release while spells created from it are still alive.
        std::string const& _name;
};

class TC_GAME_API SpellScriptLoader : public ScriptObject
{
    protected:

        explicit SpellScriptLoader(char const* name) noexcept;

    public:

        // Should return a fully valid SpellScript pointer.
        virtual SpellScript* GetSpellScript() const;

        // Should return a fully valid AuraScript pointer.
        virtual AuraScript* GetAuraScript() const;
};

// Attaches SpellScript and AuraScript hooks to any spell, not only to the spells listed in
// spell_script_names. The loader is asked for every spell and every aura created, on map threads,
// so it must answer from an immutable per-spell set and must not allocate when it returns null.
// Every call has to return a new object: an attachment is validated for the spell like a
// table-bound script is validated on startup, and then created once more for the spell, aura or
// cast which uses it. Validation and construction therefore run on map threads and must not
// mutate shared state. A global loader must return a script only for spells it fits: the core
// validates the script on every cast/aura apply (a global script is not checked once at startup
// like a spell_script_names one), so a script whose hooks do not match the spell's effects logs
// an error on every cast; return nullptr for spells you do not handle. The core builds the
// script twice per matching cast (a validation probe, then the real one), so keep Register()
// cheap. Returning the same script class from a global loader and from a spell_script_names row
// for the same spell attaches it twice; the core does not warn.
class TC_GAME_API GlobalSpellScriptLoader : public ScriptObject
{
    protected:

        explicit GlobalSpellScriptLoader(char const* name) noexcept;

    public:

        // Return a fully valid SpellScript pointer, or nullptr for a spell this loader does not handle.
        virtual SpellScript* GetSpellScript(SpellInfo const* spellInfo) const;

        // Return a fully valid AuraScript pointer, or nullptr for a spell this loader does not handle.
        virtual AuraScript* GetAuraScript(SpellInfo const* spellInfo) const;
};

class TC_GAME_API ServerScript : public ScriptObject
{
    protected:

        explicit ServerScript(char const* name) noexcept;

    public:

        ~ServerScript();

        // Called when reactive socket I/O is started (WorldTcpSessionMgr).
        virtual void OnNetworkStart();

        // Called when reactive I/O is stopped.
        virtual void OnNetworkStop();

        // Called when a remote socket establishes a connection to the server. Do not store the socket object.
        virtual void OnSocketOpen(std::shared_ptr<WorldSocket> socket);

        // Called when a socket is closed. Do not store the socket object, and do not rely on the connection
        // being open; it is not.
        virtual void OnSocketClose(std::shared_ptr<WorldSocket> socket);

        // Called when a packet is sent to a client. The packet object is a copy of the original packet, so reading
        // and modifying it is safe.
        virtual void OnPacketSend(WorldSession* session, WorldPacket& packet);

        // Called when a (valid) packet is received by a client. The packet object is a copy of the original packet, so
        // reading and modifying it is safe. Make sure to check WorldSession pointer before usage, it might be null in case of auth packets
        virtual void OnPacketReceive(WorldSession* session, WorldPacket& packet);
};

class TC_GAME_API WorldScript : public ScriptObject
{
    protected:

        explicit WorldScript(char const* name) noexcept;

    public:

        ~WorldScript();

        // Called when the open/closed state of the world changes.
        virtual void OnOpenStateChange(bool open);

        // Called after the world configuration is (re)loaded.
        virtual void OnConfigLoad(bool reload);

        // Called before the message of the day is changed.
        virtual void OnMotdChange(std::string& newMotd);

        // Called when a world shutdown is initiated.
        virtual void OnShutdownInitiate(ShutdownExitCode code, ShutdownMask mask);

        // Called when a world shutdown is cancelled.
        virtual void OnShutdownCancel();

        // Called on every world tick (don't execute too heavy code here).
        virtual void OnUpdate(uint32 diff);

        // Called on every world tick before the maps are updated (don't execute too heavy code here).
        virtual void OnBeforeMapsUpdate(uint32 diff);

        // Called once after the world is loaded, before the network starts and the realm is set online.
        virtual void OnWorldInitialized();

        // Called when the world is started.
        virtual void OnStartup();

        // Called when the world is actually shut down.
        virtual void OnShutdown();

        // Called before a battleground queue opens a new (non arena) instance; return false to hold it for now.
        virtual bool CanCreateBattleground(uint32 battlemasterListId, uint8 bracketId);

        // Called after a .reload command (in game, console or remote) finished without error, with the
        // full command path, e.g. "reload config", "reload creature_template", "reload all quest".
        // Lets modules refresh what they cached from the reloaded config or tables.
        virtual void OnAfterReload(std::string_view command);

        // Called once for each instance map after its instance data was created or loaded (the instance
        // script's Create or Load ran first, when the map has one), including instances whose map has no
        // InstanceMapScript. Runs with the map registry lock released, on the game thread that created the
        // map, not on the map update thread; the map is registered but has not been returned to a caller
        // yet. saveData is the instance save data that was restored, or nullptr when the instance was
        // started fresh (a new lock, or a dungeon whose saved state is not restored); the pointer is only
        // valid for the duration of the call. Notification only: do not write instance save data, and do
        // not despawn or kill creatures or end combat here. The InstanceMap pointer is valid only for the
        // duration of the call; a module that needs the map later keeps the instance id and looks the map
        // up again (there is no unload notification in this hook family). Map creation must stay on the
        // world thread (callers of CreateMap), so a module must not create instance maps from a map update
        // thread.
        virtual void OnInstanceMapLoad(InstanceMap* map, char const* saveData);

        // Called when the core asks whether an encounter is running in an instance map. The answer is the
        // instance script's answer ORed with any module's answer, so a map without a script can report an
        // encounter. Called on whatever thread asks (instance entry, spell checks), so keep it cheap and
        // read-only: do not despawn or kill creatures, end combat, or call IsEncounterInProgress() back.
        // Combat resurrection charges stay on the instance script; a hook-only encounter does not withhold
        // them, so the limit cannot block resurrections on a map without a script.
        virtual bool OnInstanceEncounterCheck(InstanceMap* map);

        // Called after a game event (game_event table) started, once its spawns, quests, vendors and SmartAI scripts
        // were applied (world thread). Do not kill, despawn, delete, remove from the world or end combat inside the
        // hook; defer it to the next update, the same rule as the AllCreatureScript hooks.
        virtual void OnGameEventStart(uint16 eventId);

        // Called after a game event stopped, once all of it was removed again (world thread). Same handler rule as
        // OnGameEventStart: do not kill, despawn, delete, remove from the world or end combat inside the hook.
        virtual void OnGameEventStop(uint16 eventId);
};

class TC_GAME_API FormulaScript : public ScriptObject
{
    protected:

        explicit FormulaScript(char const* name) noexcept;

    public:

        ~FormulaScript();

        // Called after calculating honor.
        virtual void OnHonorCalculation(float& honor, uint8 level, float multiplier);

        // Called after gray level calculation.
        virtual void OnGrayLevelCalculation(uint8& grayLevel, uint8 playerLevel);

        // Called after calculating experience color.
        virtual void OnColorCodeCalculation(XPColorChar& color, uint8 playerLevel, uint8 mobLevel);

        // Called after calculating zero difference.
        virtual void OnZeroDifferenceCalculation(uint8& diff, uint8 playerLevel);

        // Called after calculating base experience gain.
        virtual void OnBaseGainCalculation(uint32& gain, uint8 playerLevel, uint8 mobLevel);

        // Called after calculating experience gain.
        virtual void OnGainCalculation(uint32& gain, Player* player, Unit* unit);

        // Called when calculating the experience rate for group experience.
        virtual void OnGroupRateCalculation(float& rate, uint32 count, bool isRaid);
};

template<class TMap>
class TC_GAME_API MapScript
{
        MapEntry const* _mapEntry;

    protected:

        explicit MapScript(MapEntry const* mapEntry) noexcept;

    public:

        MapScript(MapScript const& right) = delete;
        MapScript(MapScript&& right) = delete;
        MapScript& operator=(MapScript const& right) = delete;
        MapScript& operator=(MapScript&& right) = delete;

        // Gets the MapEntry structure associated with this script. Can return NULL.
        MapEntry const* GetEntry() const;

        // Called when the map is created.
        virtual void OnCreate(TMap* map);

        // Called just before the map is destroyed.
        virtual void OnDestroy(TMap* map);

        // Called when a player enters the map.
        virtual void OnPlayerEnter(TMap* map, Player* player);

        // Called when a player leaves the map.
        virtual void OnPlayerLeave(TMap* map, Player* player);

        virtual void OnUpdate(TMap* map, uint32 diff);
};

class TC_GAME_API WorldMapScript : public ScriptObject, public MapScript<Map>
{
    protected:

        explicit WorldMapScript(char const* name, uint32 mapId) noexcept;

    public:

        ~WorldMapScript();
};

class TC_GAME_API InstanceMapScript : public ScriptObject, public MapScript<InstanceMap>
{
    protected:

        explicit InstanceMapScript(char const* name, uint32 mapId) noexcept;

    public:

        ~InstanceMapScript();

        // Gets an InstanceScript object for this instance.
        virtual InstanceScript* GetInstanceScript(InstanceMap* map) const;
};

class TC_GAME_API BattlegroundMapScript : public ScriptObject, public MapScript<BattlegroundMap>
{
    protected:

        explicit BattlegroundMapScript(char const* name, uint32 mapId) noexcept;

    public:

        ~BattlegroundMapScript();

        // Gets an BattlegroundScript object for this battleground.
        virtual BattlegroundScript* GetBattlegroundScript(BattlegroundMap* map) const;
};

class TC_GAME_API ItemScript : public ScriptObject
{
    protected:

        explicit ItemScript(char const* name) noexcept;

    public:

        ~ItemScript();

        // Called when a player accepts a quest from the item.
        virtual bool OnQuestAccept(Player* player, Item* item, Quest const* quest);

        // Called when a player uses the item.
        virtual bool OnUse(Player* player, Item* item, SpellCastTargets const& targets, ObjectGuid castId);

        // Called when the item expires (is destroyed).
        virtual bool OnExpire(Player* player, ItemTemplate const* proto);

        // Called when the item is destroyed.
        virtual bool OnRemove(Player* player, Item* item);

        // Called before casting a combat spell from this item (chance on hit spells of item template, can be used to prevent cast if returning false)
        virtual bool OnCastItemCombatSpell(Player* player, Unit* victim, SpellInfo const* spellInfo, Item* item);
};

// The roll behind a swing or a spell hit, for UnitScript::OnHitOutcome
enum HitOutcomeKind : uint8
{
    HIT_OUTCOME_HIT = 0,
    HIT_OUTCOME_CRIT,
    HIT_OUTCOME_MISS,
    HIT_OUTCOME_DODGE,
    HIT_OUTCOME_PARRY,
    HIT_OUTCOME_BLOCK,
    HIT_OUTCOME_GLANCING,
    HIT_OUTCOME_CRUSHING,
    HIT_OUTCOME_RESIST,
    HIT_OUTCOME_OTHER
};

class TC_GAME_API UnitScript : public ScriptObject
{
    protected:

        explicit UnitScript(char const* name) noexcept;

    public:

        ~UnitScript();

        // Called when a unit deals healing to another unit
        virtual void OnHeal(Unit* healer, Unit* reciever, uint32& gain);

        // Called after a heal landed: what the heal was worth before the target's missing health capped it (`raw`) and what it restored (`effective`);
        // the difference is overheal. `spellId` is 0 for a heal without a spell.
        virtual void OnHealOutcome(Unit* healer, Unit* target, uint32 spellId, uint32 raw, uint32 effective);

        // Called when a unit deals damage to another unit
        virtual void OnDamage(Unit* attacker, Unit* victim, uint32& damage);

        // Called just before OnDamage with the spell that dealt the damage (null for a melee swing)
        virtual void OnDamageSpell(Unit* attacker, Unit* victim, uint32 damage, SpellInfo const* spellInfo);

        // Called before the damage of a swing or a direct spell hit is dealt, and for a spell that missed, with what the roll gave. spellId is 0
        // for a melee swing; outcome is a HitOutcomeKind
        virtual void OnHitOutcome(Unit* attacker, Unit* victim, uint32 spellId, uint8 outcome, uint32 damage);

        // Called when DoT's Tick Damage is being Dealt
        virtual void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage);

        // Called when Melee Damage is being Dealt
        virtual void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage);

        // Called when Spell Damage is being Dealt
        virtual void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo);

        // Called when a unit is killed, before the kill (loot, rewards, death state) is processed (map thread)
        virtual void OnUnitDeath(Unit* victim, Unit* killer);
};

class TC_GAME_API AllCreatureScript : public ScriptObject
{
    protected:

        explicit AllCreatureScript(char const* name) noexcept;

    public:

        ~AllCreatureScript();

        // Called when a creature (pets included) is added to the world (map thread, maps update in parallel).
        virtual void OnCreatureAddWorld(Creature* creature);

        // Called when a creature (pets included) has been removed from the world (map thread). IsInWorld() is already
        // false. Do not despawn, delete or remove the creature from this hook, and never keep the pointer for later:
        // defer by GUID and look the creature up again on the next update.
        virtual void OnCreatureRemoveWorld(Creature* creature);

        // The hooks below only tell a script what happened, for every creature (pets included, no ScriptName needed).
        // They run on the map thread after the core has run the creature's own AI for the same event, and a script
        // can not change the AI or the outcome.
        // A handler must not kill, despawn or teleport units, end combat or change threat synchronously: OnCreatureLeaveCombat
        // can run inside CombatManager::EndAllPvECombat's loop over the combat references, where that frees a reference
        // that loop still uses. Queue such work and run it on the next update.

        // Called when a creature starts a fight, after the AI's JustEngagedWith (once per engagement). Only AIs that engage
        // fire it: totems and NullCreatureAI creatures never do. Charming or possessing a creature swaps its AI without
        // ending the engagement, so engagements can nest (engage of the own AI, engage of the pet or possess AI, then the
        // two combat ends in reverse order).
        virtual void OnCreatureEngage(Creature* creature, Unit* target);

        // Called when a creature that is alive and in the world leaves combat. This is not evade-only: it fires on every
        // combat end (an evade, a scripted end of the engagement, a pet or guardian whose combat ends, a charm ending).
        // It does not fire when the creature dies (OnCreatureJustDied) or leaves the world while in combat (a dismissed
        // pet only gets OnCreatureRemoveWorld). After a respawn a combat end can arrive without a matching
        // OnCreatureEngage, when the creature despawned in JustDied before the core ended its engagement. Vehicle AIs
        // (VehicleAI) may never fire it: they do not end their engagements.
        virtual void OnCreatureLeaveCombat(Creature* creature);

        // Called when a creature dies, after the AI's JustDied. killer can be null. The creature may already be out of
        // the world and OnCreatureRemoveWorld may have fired (a summon whose JustDied despawns it): check IsInWorld() and
        // do not keep the pointer.
        virtual void OnCreatureJustDied(Creature* creature, Unit* killer);

        // Called when a living creature appears in the world after its spawn or respawn, after the AI's JustAppeared
        // (not on every AI Reset, which also runs on evade). Not for a corpse, and not if JustAppeared despawned it.
        virtual void OnCreatureAppear(Creature* creature);
};

class TC_GAME_API CreatureScript : public ScriptObject
{
    protected:

        explicit CreatureScript(char const* name) noexcept;

    public:

        ~CreatureScript();

        // Called when a CreatureAI object is needed for the creature.
        virtual CreatureAI* GetAI(Creature* creature) const = 0;
};

class TC_GAME_API AllGameObjectScript : public ScriptObject
{
    protected:

        explicit AllGameObjectScript(char const* name) noexcept;

    public:

        ~AllGameObjectScript();

        // Called when a gameobject is added to the world (map thread, maps update in parallel). Transports (boats,
        // zeppelins) fire add and remove world at every map crossing on the same gameobject, so it is not one-time.
        virtual void OnGameObjectAddWorld(GameObject* go);

        // Called when a gameobject has been removed from the world (map thread). IsInWorld() is already false and the
        // gameobject is out of the map's stores. Do not despawn, delete or remove the gameobject from this hook, and
        // never keep the pointer for later: defer by GUID and look the gameobject up again on the next update.
        virtual void OnGameObjectRemoveWorld(GameObject* go);

        // Called when a player uses a gameobject and the use passed the core's checks: after the AI's OnGossipHello
        // (also when the AI handled the use), and for a use the AI did not handle after the cooldown check. It is not
        // called for a use that the core rejects (cooldown, immunity flag), and only for players as users. It only tells
        // a script what happened: it can not change the AI or the outcome, and it runs for every gameobject, also those
        // without a ScriptName (map thread). The gameobject can still be removed by the script (the core stops the use
        // then), but prefer to defer that to the next update. When the AI handled the use, IsInWorld() may already be
        // false here: OnGossipHello can remove the gameobject as part of a valid use.
        virtual void OnGameObjectUse(GameObject* go, Player* player);
};

class TC_GAME_API GameObjectScript : public ScriptObject
{
    protected:

        explicit GameObjectScript(char const* name) noexcept;

    public:

        ~GameObjectScript();

        // Called when a GameObjectAI object is needed for the gameobject.
        virtual GameObjectAI* GetAI(GameObject* go) const = 0;
};

class TC_GAME_API AreaTriggerScript : public ScriptObject
{
    protected:

        explicit AreaTriggerScript(char const* name) noexcept;

    public:

        ~AreaTriggerScript();

        // Called when the area trigger is activated by a player.
        virtual bool OnTrigger(Player* player, AreaTriggerEntry const* trigger);

        // Called when the area trigger is left by a player.
        virtual bool OnExit(Player* player, AreaTriggerEntry const* trigger);
};

class TC_GAME_API OnlyOnceAreaTriggerScript : public AreaTriggerScript
{
        using AreaTriggerScript::AreaTriggerScript;

    public:

        ~OnlyOnceAreaTriggerScript();

        bool OnTrigger(Player* player, AreaTriggerEntry const* trigger) final;

    protected:
        // returns true if the trigger was successfully handled, false if we should try again next time
        virtual bool TryHandleOnce(Player* player, AreaTriggerEntry const* trigger) = 0;
        void ResetAreaTriggerDone(InstanceScript* instance, uint32 triggerId);
        void ResetAreaTriggerDone(Player const* player, AreaTriggerEntry const* trigger);
};

class TC_GAME_API BattlefieldScript : public ScriptObject
{
    protected:

        explicit BattlefieldScript(char const* name) noexcept;

    public:

        ~BattlefieldScript();

        virtual Battlefield* GetBattlefield(Map* map) const = 0;
};

class TC_GAME_API OutdoorPvPScript : public ScriptObject
{
    protected:

        explicit OutdoorPvPScript(char const* name) noexcept;

    public:

        ~OutdoorPvPScript();

        // Should return a fully valid OutdoorPvP object for the type ID.
        virtual OutdoorPvP* GetOutdoorPvP(Map* map) const = 0;
};

class TC_GAME_API CommandScript : public ScriptObject
{
    protected:

        explicit CommandScript(char const* name) noexcept;

    public:

        ~CommandScript();

        // Should return a pointer to a valid command table (ChatCommand array) to be used by ChatHandler.
        virtual std::span<Trinity::ChatCommands::ChatCommandBuilder const> GetCommands() const = 0;
};

class TC_GAME_API WeatherScript : public ScriptObject
{
    protected:

        explicit WeatherScript(char const* name) noexcept;

    public:

        ~WeatherScript();

        // Called when the weather changes in the zone this script is associated with.
        virtual void OnChange(Weather* weather, WeatherState state, float grade);

        virtual void OnUpdate(Weather* weather, uint32 diff);
};

class TC_GAME_API AuctionHouseScript : public ScriptObject
{
    protected:

        explicit AuctionHouseScript(char const* name) noexcept;

    public:

        ~AuctionHouseScript();

        // Called when an auction is added to an auction house.
        virtual void OnAuctionAdd(AuctionHouseObject* ah, AuctionPosting* auction);

        // Called when an auction is removed from an auction house.
        virtual void OnAuctionRemove(AuctionHouseObject* ah, AuctionPosting* auction);

        // Called when an auction was succesfully completed.
        virtual void OnAuctionSuccessful(AuctionHouseObject* ah, AuctionPosting* auction);

        // Called when an auction expires.
        virtual void OnAuctionExpire(AuctionHouseObject* ah, AuctionPosting* auction);
};

class TC_GAME_API ConditionScript : public ScriptObject
{
    protected:

        explicit ConditionScript(char const* name) noexcept;

    public:

        ~ConditionScript();

        // Called when a single condition is checked for a player.
        virtual bool OnConditionCheck(Condition const* condition, ConditionSourceInfo& sourceInfo);
};

class TC_GAME_API VehicleScript : public ScriptObject
{
    protected:

        explicit VehicleScript(char const* name) noexcept;

    public:

        ~VehicleScript();

        // Called after a vehicle is installed.
        virtual void OnInstall(Vehicle* veh);

        // Called after a vehicle is uninstalled.
        virtual void OnUninstall(Vehicle* veh);

        // Called when a vehicle resets.
        virtual void OnReset(Vehicle* veh);

        // Called after an accessory is installed in a vehicle.
        virtual void OnInstallAccessory(Vehicle* veh, Creature* accessory);

        // Called after a passenger is added to a vehicle.
        virtual void OnAddPassenger(Vehicle* veh, Unit* passenger, int8 seatId);

        // Called after a passenger is removed from a vehicle.
        virtual void OnRemovePassenger(Vehicle* veh, Unit* passenger);
};

class TC_GAME_API DynamicObjectScript : public ScriptObject
{
    protected:

        explicit DynamicObjectScript(char const* name) noexcept;

    public:

        ~DynamicObjectScript();

        virtual void OnUpdate(DynamicObject* obj, uint32 diff);
};

class TC_GAME_API TransportScript : public ScriptObject
{
    protected:

        explicit TransportScript(char const* name) noexcept;

    public:

        ~TransportScript();

        // Called when a player boards the transport.
        virtual void OnAddPassenger(Transport* transport, Player* player);

        // Called when a creature boards the transport.
        virtual void OnAddCreaturePassenger(Transport* transport, Creature* creature);

        // Called when a player exits the transport.
        virtual void OnRemovePassenger(Transport* transport, Player* player);

        // Called when a transport moves.
        virtual void OnRelocate(Transport* transport, uint32 mapId, float x, float y, float z);

        virtual void OnUpdate(Transport* transport, uint32 diff);
};

class TC_GAME_API AchievementScript : public ScriptObject
{
    protected:

        explicit AchievementScript(char const* name) noexcept;

    public:

        ~AchievementScript();

        // Called when an achievement is completed.
        virtual void OnCompleted(Player* player, AchievementEntry const* achievement);
};

class TC_GAME_API AchievementCriteriaScript : public ScriptObject
{
    protected:

        explicit AchievementCriteriaScript(char const* name) noexcept;

    public:

        ~AchievementCriteriaScript();

        // Called when an additional criteria is checked.
        virtual bool OnCheck(Player* source, Unit* target) = 0;
};

class TC_GAME_API PlayerScript : public ScriptObject
{
    protected:

        explicit PlayerScript(char const* name) noexcept;

    public:

        ~PlayerScript();

        // Called when a player kills another player
        virtual void OnPVPKill(Player* killer, Player* killed);

        // Called when a player kills a creature
        virtual void OnCreatureKill(Player* killer, Creature* killed);

        // Called when a player is killed by a creature
        virtual void OnPlayerKilledByCreature(Creature* killer, Player* killed);

        // Called when a player's level changes (after the level is applied)
        virtual void OnLevelChanged(Player* player, uint8 oldLevel);

        // Called when a player's free talent points change (right before the change is applied)
        virtual void OnFreeTalentPointsChanged(Player* player, uint32 points);

        // Called when a player's talent points are reset (right before the reset is done)
        virtual void OnTalentsReset(Player* player, bool involuntarily);

        // Called when a player's money is modified (before the modification is done)
        virtual void OnMoneyChanged(Player* player, int64& amount);

        // Called when a player's money is at limit (amount = money tried to add)
        virtual void OnMoneyLimit(Player* player, int64 amount);

        // Called when a player gains XP (before anything is given)
        virtual void OnGiveXP(Player* player, uint32& amount, Unit* victim);

        // Called when a player's reputation changes (before it is actually changed)
        virtual void OnReputationChange(Player* player, uint32 factionId, int32& standing, bool incremental);

        // Called when a duel is requested
        virtual void OnDuelRequest(Player* target, Player* challenger);

        // Called when a duel starts (after 3s countdown)
        virtual void OnDuelStart(Player* player1, Player* player2);

        // Called when a duel ends
        virtual void OnDuelEnd(Player* winner, Player* loser, DuelCompleteType type);

        // The following methods are called when a player sends a chat message.
        virtual void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg);

        virtual void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Player* receiver);

        virtual void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Group* group);

        virtual void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Guild* guild);

        virtual void OnChat(Player* player, uint32 type, uint32 lang, std::string& msg, Channel* channel);

        // VETO hook. Default true: no change without a script. Returning false drops a player's say/yell/emote/whisper/
        // group/guild/officer/channel message before anything is sent (ChatMessageResult::BlockedByScript). It does
        // not apply to messages the core or creatures send. Called after the core's own checks and before OnChat and
        // the send (world thread, in the chat opcode). Not called for AFK/DND and the addon message opcodes. A handler
        // must not kill, despawn, delete, remove from the world or end combat inside the hook; defer it to the next
        // update.
        virtual bool OnChatAllowed(Player* player, uint32 type, uint32 lang, std::string const& msg);

        virtual bool OnChatAllowed(Player* player, uint32 type, uint32 lang, std::string const& msg, Player* receiver);

        virtual bool OnChatAllowed(Player* player, uint32 type, uint32 lang, std::string const& msg, Group* group);

        virtual bool OnChatAllowed(Player* player, uint32 type, uint32 lang, std::string const& msg, Guild* guild);

        virtual bool OnChatAllowed(Player* player, uint32 type, uint32 lang, std::string const& msg, Channel* channel);

        // The following methods are called after a player's say, yell, whisper, group or guild message was sent (map thread).
        virtual void OnChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg);

        virtual void OnChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Player* receiver);

        virtual void OnChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Group* group);

        virtual void OnChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Guild* guild);

        // The following methods are called after a player's addon message was sent as a whisper or to the group (map thread).
        virtual void OnAddonMessageSent(Player* player, uint32 type, std::string const& prefix, std::string const& text, Player* receiver);

        virtual void OnAddonMessageSent(Player* player, uint32 type, std::string const& prefix, std::string const& text, Group* group);

        // Called before a chat command typed by a player is looked up, with the command text without its leading '.' or
        // '!', for example "bot add". It runs before the core's command lookup and before any RBAC/permission check, and
        // it can swallow any command, core commands included: the script must check the player's rights itself and
        // return true only for commands it owns. Return true when the script handled the command: the core does not run
        // its own handler then and the client gets no "unknown command" answer. Not called for the console, remote
        // access and addon commands.
        virtual bool OnCommand(Player* player, std::string_view command);

        // Called after a group ping was relayed to the group (map thread). type is a PingSubjectType value.
        virtual void OnPingUnit(Player* player, Group* group, Unit* target, uint8 type);

        virtual void OnPingWorldPoint(Player* player, Group* group, Position const& point, uint8 type);

        // Both of the below are called on emote opcodes.
        virtual void OnClearEmote(Player* player);

        virtual void OnTextEmote(Player* player, uint32 textEmote, uint32 emoteNum, ObjectGuid guid);

        // Called when a player selects an option of a gossip menu that was sent with a player or an item as its source,
        // and only then: menus of creatures and gameobjects go to their AI (the core has no handler for the two sources,
        // so the module that sent the menu answers it). menuId is the gossip menu id and listId the option's order index
        // in that menu, code the promotion code (empty when there is none). The core only checks that the player has a
        // gossip menu open for `source`; the script must check that the item still exists and is still the player's, and
        // that menuId is the menu it sent.
        virtual void OnGossipSelect(Player* player, ObjectGuid source, uint32 menuId, uint32 listId, std::string const& code);

        // Called when a player uses an item, for every item and not only items that have a ScriptName, before the item's
        // own ItemScript::OnUse. Return true when the script handled the use: the core then runs neither the ItemScript nor
        // the item's spell, and it is up to the script to send the client what it needs so the item does not stay stuck
        // in its grey cast state. A script must not destroy the item inside the hook (the core still holds the Item
        // pointer while the hook runs); do it after the hook returned, for example in an event.
        virtual bool OnItemUse(Player* player, Item* item, SpellCastTargets const& targets, ObjectGuid castId);

        // Called in Spell::Cast.
        virtual void OnSpellCast(Player* player, Spell* spell, bool skipCheck);

        // Called when a player logs in.
        virtual void OnLogin(Player* player, bool firstLogin);

        // Called when a player logs out.
        virtual void OnLogout(Player* player);

        // Called when a player is created.
        virtual void OnCreate(Player* player);

        // Called when a player is deleted.
        virtual void OnDelete(ObjectGuid guid, uint32 accountId);

        // Called when a player delete failed
        virtual void OnFailedDelete(ObjectGuid guid, uint32 accountId);

        // Called when a player is about to be saved.
        virtual void OnSave(Player* player);

        // Called when a player is bound to an instance
        virtual void OnBindToInstance(Player* player, Difficulty difficulty, uint32 mapId, bool permanent, uint8 extendState);

        // Called when a player switches to a new zone
        virtual void OnUpdateZone(Player* player, uint32 newZone, uint32 newArea);

        // Called when a player changes to a new map (after moving to new map)
        virtual void OnMapChanged(Player* player);

        // Called after a player's quest status has been changed
        virtual void OnQuestStatusChange(Player* player, uint32 questId);

        // Called when a player presses release when he died
        virtual void OnPlayerRepop(Player* player);

        // Called when a player completes a movie
        virtual void OnMovieComplete(Player* player, uint32 movieId);

        // Called when a looted item was stored in the player's bags (map thread)
        virtual void OnLootItem(Player* player, Item* item);

        // Called after a player (alone or as group leader) joined a battleground queue
        virtual void OnBattlegroundQueueJoin(Player* player, uint32 bgTypeId, uint8 bracketId);

        // Called when a player is invited to a battleground instance, and again on the invite reminder
        virtual void OnBattlegroundInvite(Player* player, uint32 instanceId, uint32 bgTypeId);

        // Called when a player's request to enter a battleground is refused. reason: 1 not in queue, 2 invalid queue slot,
        // 3 no group info, 4 not invited, 5 instance gone, 6 no bracket, 7 frozen (GM freeze), 8 invite no longer valid
        virtual void OnBattlegroundPortFailed(Player* player, uint8 reason, uint32 instanceId);

        // Called after a player joined the dungeon finder
        virtual void OnLfgJoin(Player* player, uint32 dungeonId, uint8 roles);

        // Called when a player posts (listed) or removes (!listed) a Classic Group Finder listing
        virtual void OnGroupFinderListing(Player* player, uint32 categoryId, std::vector<uint32> const& activities, bool listed);

        // Called when `applicant` invites a player who is already in a group (the sign-up of the Group Finder list until its Apply
        // button is answered). Return true when the script took the request: the usual "already in a group" answer is then not sent.
        virtual bool OnGroupFinderJoinRequest(Player* member, Player* applicant);

        // Called when a player searches the Classic Group Finder list, before the listings are read
        virtual void OnGroupFinderSearch(Player* searcher);

        // Called when a dungeon finder proposal is sent to a player
        virtual void OnLfgProposal(Player* player, uint32 proposalId);

        // VETO hook. Default EQUIP_ERR_OK: no change without a script. A refusal makes Player::CanUseItem fail, so the
        // item cannot be used, equipped or received (also the auction house "usable only" filter, the achievement
        // criterion and the ammo checks). It is skipped while the player is loading. Runs often, so answer fast and do
        // not change any state. The group loot need/greed check calls Player::CanRollNeedForItem, not this hook, so a
        // refusal here does not change loot rolls. It runs on the thread that already runs the check (map or world
        // thread). A handler must not kill, despawn, delete or remove anything from the world, or end combat
        // synchronously: defer that to the next update.
        virtual InventoryResult OnCanUseItem(Player const* player, ItemTemplate const* proto);

        // The four hooks below are notifications only and run on the map thread, inside the code path that changes the
        // state they name. A handler must not kill, despawn, delete, remove from the world or end combat synchronously
        // inside them; defer that to the next update. Nothing in the core registers them.

        // Called after a player entered combat (map thread). enemy is a unit it is now in combat with; it can be null.
        virtual void OnEnterCombat(Player* player, Unit* enemy);

        // Called after a player left combat (map thread).
        virtual void OnLeaveCombat(Player* player);

        // Called after a dead player was brought back to life, health and power restored (map thread).
        virtual void OnResurrect(Player* player);

        // Called when environmental damage killed the player. type is an EnviromentalDamage value (fall, lava, drowning, ...).
        virtual void OnEnvironmentalDeath(Player* player, uint8 type);

        // The item notifications below are notify-only and run on the world or map thread that already runs the code. Nothing
        // fires unless a script overrides them, so a player without such a script sees no change. A handler must not kill,
        // despawn or remove anything from the world synchronously, and must not destroy or move the item while the hook
        // runs; do that on the next update instead.

        // Called after an item was put into an equipment slot and its stats applied (world or map thread). Not while the player loads.
        virtual void OnItemEquip(Player* player, Item* item, uint8 bag, uint8 slot);

        // Called after an item left an equipment slot: moved, swapped or destroyed (world or map thread). On destroy the item is
        // deleted right after the call; do not keep the pointer.
        virtual void OnItemUnequip(Player* player, Item* item, uint8 bag, uint8 slot);

        // Called after a new item, or an item from another owner (trade, mail, guild bank), was stored in the player's
        // bags or equipped straight from a vendor, quest reward or the character bank (world or map thread). Not for moves
        // inside the player's own inventory. item is the stack it ended up in.
        virtual void OnItemAdd(Player* player, Item* item);

        // Called after a trade completed: both sides' items are in their new bags, the gold is with its new owner and
        // both inventories were saved (world session update, once per trade). trader is the other player. Notify-only:
        // the trade is complete either way. A handler must not kill, despawn, delete, remove from the world or end
        // combat synchronously; defer that to the next update.
        virtual void OnTradeCompleted(Player* player, Player* trader);

        // Called after a player's mail was saved and is on its way to the recipient (world session update, also from
        // the asynchronous mail count check). money and cod are in copper; hasItems says whether the mail carries
        // attachments. Notify-only: the mail is sent either way. A handler must not kill, despawn, delete, remove from
        // the world or end combat synchronously; defer that to the next update.
        virtual void OnMailSent(Player* player, ObjectGuid receiverGuid, ObjectGuid mailbox, std::string const& subject,
            std::string const& body, uint64 money, uint64 cod, bool hasItems);

        // Called for every client area trigger a player enters (entered = true) or leaves, after the core's distance and
        // condition checks and before the trigger's own AreaTriggerScript (world session update). It also fires for
        // triggers without an areatrigger_scripts row. Notify-only: the core then runs the trigger's script and its own
        // handling (teleport, rest, quest exploration) unchanged. A handler must not kill, despawn, delete, remove from
        // the world or end combat synchronously; defer that to the next update.
        virtual void OnAreaTrigger(Player* player, AreaTriggerEntry const* trigger, bool entered);

        // Called after a player received looted money, once for each group member that got a share. amount is the money
        // added, in copper. Notify-only. Runs on the world thread, in the loot money opcode. A handler must not kill,
        // despawn, delete, remove from the world or end combat synchronously; defer that to the next update.
        virtual void OnLootMoney(Player* player, uint64 amount);

        // Called after a player abandoned a quest from the quest log. Not called for quests the core removes itself.
        // Notify-only. Runs on the world thread, in the quest log remove opcode. A handler must not kill, despawn,
        // delete, remove from the world or end combat synchronously; defer that to the next update.
        virtual void OnQuestAbandon(Player* player, uint32 questId);

        // Called after a player learned a talent and its spell was learned as well. Notify-only. Runs on the world
        // thread, in the talent opcode. A handler must not kill, despawn, delete, remove from the world or end combat
        // synchronously; defer that to the next update.
        virtual void OnLearnTalent(Player* player, uint32 talentId, uint32 spellId);

        // Called after a skill's stored value changed, with the old and the new value (not while the player loads).
        // A profession child line reports its own change. Notify-only. Runs on the thread that already runs the change
        // (map or world thread). A handler must not kill, despawn, delete, remove from the world or end combat
        // synchronously; defer that to the next update.
        virtual void OnSkillChange(Player* player, uint32 skillId, uint16 oldValue, uint16 newValue);

        // Called after a player in the world learned a new spell (not for spells restored at login). Notify-only. Runs
        // on the thread that already runs the change (map or world thread). A handler must not kill, despawn, delete,
        // remove from the world or end combat synchronously; defer that to the next update.
        virtual void OnLearnSpell(Player* player, uint32 spellId);

        // Called after a player learned a new flight path node. Notify-only. Runs on the thread that already runs the
        // change (world thread from the taxi opcodes and gossip, map thread from a spell). A handler must not kill,
        // despawn, delete, remove from the world or end combat synchronously; defer that to the next update.
        virtual void OnDiscoverTaxi(Player* player, uint32 taxiNodeId);

        // Called after a text emote resolved to its animation emote (an Emote value), after OnTextEmote. Notify-only.
        // Runs on the world thread, in the text emote opcode. A handler must not kill, despawn, delete, remove from
        // the world or end combat synchronously; defer that to the next update.
        virtual void OnEmote(Player* player, uint32 emote);
};

class TC_GAME_API AccountScript : public ScriptObject
{
    protected:

        explicit AccountScript(char const* name) noexcept;

    public:

        ~AccountScript();

        // Called when an account logged in succesfully
        virtual void OnAccountLogin(uint32 accountId);

        // Called when an account login failed
        virtual void OnFailedAccountLogin(uint32 accountId);

        // Called when Email is successfully changed for Account
        virtual void OnEmailChange(uint32 accountId);

        // Called when Email failed to change for Account
        virtual void OnFailedEmailChange(uint32 accountId);

        // Called when Password is successfully changed for Account
        virtual void OnPasswordChange(uint32 accountId);

        // Called when Password failed to change for Account
        virtual void OnFailedPasswordChange(uint32 accountId);
};

class TC_GAME_API GuildScript : public ScriptObject
{
    protected:

        explicit GuildScript(char const* name) noexcept;

    public:

        ~GuildScript();

        // Called when a member is added to the guild.
        virtual void OnAddMember(Guild* guild, Player* player, uint8 plRank);

        // Called when a member is removed from the guild.
        virtual void OnRemoveMember(Guild* guild, ObjectGuid guid, bool isDisbanding, bool isKicked);

        // Called when the guild MOTD (message of the day) changes.
        virtual void OnMOTDChanged(Guild* guild, std::string const& newMotd);

        // Called when the guild info is altered.
        virtual void OnInfoChanged(Guild* guild, std::string const& newInfo);

        // Called when a guild is created.
        virtual void OnCreate(Guild* guild, Player* leader, std::string const& name);

        // Called when a guild is disbanded.
        virtual void OnDisband(Guild* guild);

        // Called when a guild member withdraws money from a guild bank.
        virtual void OnMemberWitdrawMoney(Guild* guild, Player* player, uint64& amount, bool isRepair);

        // Called when a guild member deposits money in a guild bank.
        virtual void OnMemberDepositMoney(Guild* guild, Player* player, uint64& amount);

        // Called when a guild member moves an item in a guild bank.
        virtual void OnItemMove(Guild* guild, Player* player, Item* pItem, bool isSrcBank, uint8 srcContainer, uint8 srcSlotId,
            bool isDestBank, uint8 destContainer, uint8 destSlotId);

        virtual void OnEvent(Guild* guild, uint8 eventType, ObjectGuid::LowType playerGuid1, ObjectGuid::LowType playerGuid2, uint8 newRank);

        virtual void OnBankEvent(Guild* guild, uint8 eventType, uint8 tabId, ObjectGuid::LowType playerGuid, uint64 itemOrMoney, uint16 itemStackCount, uint8 destTabId);
};

class TC_GAME_API GroupScript : public ScriptObject
{
    protected:

        explicit GroupScript(char const* name) noexcept;

    public:

        ~GroupScript();

        // Called when a member is added to a group.
        virtual void OnAddMember(Group* group, ObjectGuid guid);

        // Called when a member is invited to join a group.
        virtual void OnInviteMember(Group* group, ObjectGuid guid);

        // Called when a member is removed from a group.
        virtual void OnRemoveMember(Group* group, ObjectGuid guid, RemoveMethod method, ObjectGuid kicker, char const* reason);

        // Called when the leader of a group is changed.
        virtual void OnChangeLeader(Group* group, ObjectGuid newLeaderGuid, ObjectGuid oldLeaderGuid);

        // Called when a group is disbanded.
        virtual void OnDisband(Group* group);

        // Called when a raid member is moved to another subgroup (map thread).
        virtual void OnSubgroupChange(Group* group, ObjectGuid guid, uint8 subgroup);

        // Called when a player sets a member's party role with CMSG_SET_ROLE (the role menu), after the role is stored.
        // Roles are LfgRoles masks (tank 0x02, healer 0x04, damage 0x08; 0 = no role).
        virtual void OnMemberRoleSet(Group* group, ObjectGuid setter, ObjectGuid target, uint8 oldRole, uint8 newRole);

        // Called after a group was created, its leader added and it was added to the group manager, for every group
        // (party, battleground, dungeon finder and bot groups too). A script can look the group up by its GUID. Runs on
        // the thread that already runs that path: the world session update for an accepted party invite, the world
        // update for a dungeon finder group, the map update for a battleground group. Notify-only: the hook cannot
        // change the group. A handler must not delete the group, remove its members, despawn units, remove them from
        // the world or end combat synchronously; defer that work to the next update.
        virtual void OnCreate(Group* group, ObjectGuid leaderGuid);

        // Called after a player accepted a group invite and was added to the group (world session update). Notify-only:
        // the player is a member either way. A handler must not delete the group, remove its members, despawn units,
        // remove them from the world or end combat synchronously; defer that work to the next update.
        virtual void OnMemberAccepted(Group* group, Player* player);
};

class TC_GAME_API AreaTriggerEntityScript : public ScriptObject
{
    protected:

        explicit AreaTriggerEntityScript(char const* name) noexcept;

    public:

        ~AreaTriggerEntityScript();

        // Called when a AreaTriggerAI object is needed for the areatrigger.
        virtual AreaTriggerAI* GetAI(AreaTrigger* at) const;
};

class TC_GAME_API ConversationScript : public ScriptObject
{
    protected:

        explicit ConversationScript(char const* name) noexcept;

    public:

        ~ConversationScript();

        // Called when a ConversationAI object is needed for the conversation.
        virtual ConversationAI* GetAI(Conversation* conversation) const;
};

class TC_GAME_API SceneScript : public ScriptObject
{
    protected:

        explicit SceneScript(char const* name) noexcept;

    public:

        ~SceneScript();

        // Called when a player start a scene
        virtual void OnSceneStart(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);

        // Called when a player receive trigger from scene
        virtual void OnSceneTriggerEvent(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate, std::string const& triggerName);

        // Called when a scene is canceled
        virtual void OnSceneCancel(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);

        // Called when a scene is completed
        virtual void OnSceneComplete(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);
};

class TC_GAME_API QuestScript : public ScriptObject
{
    protected:

        explicit QuestScript(char const* name) noexcept;

    public:

        ~QuestScript();

        // Called when a quest status change
        virtual void OnQuestStatusChange(Player* player, Quest const* quest, QuestStatus oldStatus, QuestStatus newStatus);

        // Called for auto accept quests when player closes quest UI after seeing initial quest details
        virtual void OnAcknowledgeAutoAccept(Player* player, Quest const* quest);

        // Called when a quest objective data change
        virtual void OnQuestObjectiveChange(Player* player, Quest const* quest, QuestObjective const& objective, int32 oldAmount, int32 newAmount);
};

class TC_GAME_API WorldStateScript : public ScriptObject
{
    protected:

        explicit WorldStateScript(char const* name) noexcept;

    public:

        ~WorldStateScript();

        // Called when worldstate changes value, map is optional
        virtual void OnValueChange(int32 worldStateId, int32 oldValue, int32 newValue, Map const* map);
};

class TC_GAME_API EventScript : public ScriptObject
{
    protected:

        explicit EventScript(char const* name) noexcept;

    public:

        ~EventScript();

        // Called when a game event is triggered
        virtual void OnTrigger(WorldObject* object, WorldObject* invoker, uint32 eventId);
};

class TC_GAME_API PlayerChoiceScript : public ScriptObject
{
    protected:

        explicit PlayerChoiceScript(char const* name) noexcept;

    public:

        ~PlayerChoiceScript();

        /**
         * @param object           Source object of the PlayerChoice (can be nullptr)
         * @param player           Player making the choice
         * @param choice           Database template of PlayerChoice
         * @param response         Database template of selected PlayerChoice response
         * @param clientIdentifier Dynamically generated identifier of the response, changes every time PlayerChoice is sent to player
         */
        virtual void OnResponse(WorldObject* object, Player* player, PlayerChoice const* choice, PlayerChoiceResponse const* response, uint16 clientIdentifier);
};

// Manages registration, loading, and execution of scripts.
class TC_GAME_API ScriptMgr
{
    friend class ScriptObject;

    private:
        ScriptMgr();
        ~ScriptMgr();

        ScriptMgr(ScriptMgr const& right) = delete;
        ScriptMgr(ScriptMgr&& right) = delete;
        ScriptMgr& operator=(ScriptMgr const& right) = delete;
        ScriptMgr& operator=(ScriptMgr&& right) = delete;

        void FillSpellSummary();
        void LoadDatabase();

        void IncreaseScriptCount() { ++_scriptCount; }
        void DecreaseScriptCount() { --_scriptCount; }

    public: /* Initialization */
        static ScriptMgr* instance();

        void Initialize();

        uint32 GetScriptCount() const { return _scriptCount; }

        typedef void(*ScriptLoaderCallbackType)();

        /// Sets the script loader callback which is invoked to load scripts
        /// (Workaround for circular dependency game <-> scripts)
        void SetScriptLoader(ScriptLoaderCallbackType script_loader_callback)
        {
            _script_loader_callback = script_loader_callback;
        }

    public: /* Updating script ids */
        /// Inform the ScriptMgr that an entity has a changed script id
        void NotifyScriptIDUpdate();
        /// Synchronize all scripts with their current ids
        void SyncScripts();

    public: /* Script contexts */
        /// Set the current script context, which allows the ScriptMgr
        /// to accept new scripts in this context.
        /// Requires a SwapScriptContext() call afterwards to load the new scripts.
        void SetScriptContext(std::string const& context);
        /// Returns the current script context.
        std::string const& GetCurrentScriptContext() const { return _currentContext; }
        /// Releases all scripts associated with the given script context immediately.
        /// Requires a SwapScriptContext() call afterwards to finish the unloading.
        void ReleaseScriptContext(std::string const& context);
        /// Executes all changed introduced by SetScriptContext and ReleaseScriptContext.
        /// It is possible to combine multiple SetScriptContext and ReleaseScriptContext
        /// calls for better performance (bulk changes).
        void SwapScriptContext(bool initialize = false);

        /// Returns the context name of the static context provided by the worldserver
        static std::string const& GetNameOfStaticContext();

        /// Acquires a strong module reference to the module containing the given script name,
        /// which prevents the shared library which contains the script from unloading.
        /// The shared library is lazy unloaded as soon as all references to it are released.
        std::shared_ptr<ModuleReference> AcquireModuleReferenceOfScriptName(
            std::string const& scriptname) const;

    public: /* Unloading */

        void Unload();

    public: /* SpellScriptLoader */

        void CreateSpellScripts(SpellInfo const* spellInfo, std::vector<SpellScript*>& scriptVector, Spell* invoker) const;
        void CreateAuraScripts(SpellInfo const* spellInfo, std::vector<AuraScript*>& scriptVector, Aura* invoker) const;
        SpellScriptLoader* GetSpellScriptLoader(uint32 scriptId);

    public: /* ServerScript */

        void OnNetworkStart();
        void OnNetworkStop();
        void OnSocketOpen(std::shared_ptr<WorldSocket> const& socket);
        void OnSocketClose(std::shared_ptr<WorldSocket> const& socket);
        void OnPacketReceive(WorldSession* session, WorldPacket const& packet);
        void OnPacketSend(WorldSession* session, WorldPacket const& packet);

    public: /* WorldScript */

        void OnOpenStateChange(bool open);
        void OnConfigLoad(bool reload);
        void OnMotdChange(std::string& newMotd);
        void OnShutdownInitiate(ShutdownExitCode code, ShutdownMask mask);
        void OnShutdownCancel();
        void OnWorldUpdate(uint32 diff);
        void OnWorldBeforeMapsUpdate(uint32 diff);
        void OnWorldInitialized();
        void OnStartup();
        void OnShutdown();
        bool CanCreateBattleground(uint32 battlemasterListId, uint8 bracketId);
        void OnAfterReload(std::string_view command);
        void OnInstanceMapLoad(InstanceMap* map, char const* saveData);
        bool OnInstanceEncounterCheck(InstanceMap* map);
        void OnGameEventStart(uint16 eventId);
        void OnGameEventStop(uint16 eventId);

    public: /* FormulaScript */

        void OnHonorCalculation(float& honor, uint8 level, float multiplier);
        void OnGrayLevelCalculation(uint8& grayLevel, uint8 playerLevel);
        void OnColorCodeCalculation(XPColorChar& color, uint8 playerLevel, uint8 mobLevel);
        void OnZeroDifferenceCalculation(uint8& diff, uint8 playerLevel);
        void OnBaseGainCalculation(uint32& gain, uint8 playerLevel, uint8 mobLevel);
        void OnGainCalculation(uint32& gain, Player* player, Unit* unit);
        void OnGroupRateCalculation(float& rate, uint32 count, bool isRaid);

    public: /* MapScript */

        void OnCreateMap(Map* map);
        void OnDestroyMap(Map* map);
        void OnPlayerEnterMap(Map* map, Player* player);
        void OnPlayerLeaveMap(Map* map, Player* player);
        void OnMapUpdate(Map* map, uint32 diff);

    public: /* InstanceMapScript */

        InstanceScript* CreateInstanceData(InstanceMap* map);

    public: /* ItemScript */

        bool OnQuestAccept(Player* player, Item* item, Quest const* quest);
        bool OnItemUse(Player* player, Item* item, SpellCastTargets const& targets, ObjectGuid castId);
        bool OnItemExpire(Player* player, ItemTemplate const* proto);
        bool OnItemRemove(Player* player, Item* item);
        bool OnCastItemCombatSpell(Player* player, Unit* victim, SpellInfo const* spellInfo, Item* item);

    public: /* AllCreatureScript */

        void OnCreatureAddWorld(Creature* creature);
        void OnCreatureRemoveWorld(Creature* creature);
        void OnCreatureEngage(Creature* creature, Unit* target);
        void OnCreatureLeaveCombat(Creature* creature);
        void OnCreatureJustDied(Creature* creature, Unit* killer);
        void OnCreatureAppear(Creature* creature);

    public: /* CreatureScript */

        bool CanCreateCreatureAI(uint32 scriptId) const;
        CreatureAI* GetCreatureAI(Creature* creature);

    public: /* AllGameObjectScript */

        void OnGameObjectAddWorld(GameObject* go);
        void OnGameObjectRemoveWorld(GameObject* go);
        void OnGameObjectUse(GameObject* go, Player* player);

    public: /* GameObjectScript */

        bool CanCreateGameObjectAI(uint32 scriptId) const;
        GameObjectAI* GetGameObjectAI(GameObject* go);

    public: /* AreaTriggerScript */

        bool OnAreaTrigger(Player* player, AreaTriggerEntry const* trigger, bool entered);

    public: /* BattlefieldScript */

        Battlefield* CreateBattlefield(uint32 scriptId, Map* map);

    public: /* BattlegroundScript */

        BattlegroundScript* CreateBattlegroundData(BattlegroundMap* map);

    public: /* OutdoorPvPScript */

        OutdoorPvP* CreateOutdoorPvP(uint32 scriptId, Map* map);

    public: /* CommandScript */

        std::vector<Trinity::ChatCommands::ChatCommandBuilder> GetChatCommands();

    public: /* WeatherScript */

        void OnWeatherChange(Weather* weather, WeatherState state, float grade);
        void OnWeatherUpdate(Weather* weather, uint32 diff);

    public: /* AuctionHouseScript */

        void OnAuctionAdd(AuctionHouseObject* ah, AuctionPosting* auction);
        void OnAuctionRemove(AuctionHouseObject* ah, AuctionPosting* auction);
        void OnAuctionSuccessful(AuctionHouseObject* ah, AuctionPosting* auction);
        void OnAuctionExpire(AuctionHouseObject* ah, AuctionPosting* auction);

    public: /* ConditionScript */

        bool OnConditionCheck(Condition const* condition, ConditionSourceInfo& sourceInfo);

    public: /* VehicleScript */

        void OnInstall(Vehicle* veh);
        void OnUninstall(Vehicle* veh);
        void OnReset(Vehicle* veh);
        void OnInstallAccessory(Vehicle* veh, Creature* accessory);
        void OnAddPassenger(Vehicle* veh, Unit* passenger, int8 seatId);
        void OnRemovePassenger(Vehicle* veh, Unit* passenger);

    public: /* DynamicObjectScript */

        void OnDynamicObjectUpdate(DynamicObject* dynobj, uint32 diff);

    public: /* TransportScript */

        void OnAddPassenger(Transport* transport, Player* player);
        void OnAddCreaturePassenger(Transport* transport, Creature* creature);
        void OnRemovePassenger(Transport* transport, Player* player);
        void OnTransportUpdate(Transport* transport, uint32 diff);
        void OnRelocate(Transport* transport, uint32 mapId, float x, float y, float z);

    public: /* AchievementScript */

        void OnAchievementCompleted(Player* player, AchievementEntry const* achievement);

    public: /* AchievementCriteriaScript */

        bool OnCriteriaCheck(uint32 scriptId, Player* source, Unit* target);

    public: /* PlayerScript */

        void OnPVPKill(Player* killer, Player* killed);
        void OnCreatureKill(Player* killer, Creature* killed);
        void OnPlayerKilledByCreature(Creature* killer, Player* killed);
        void OnPlayerLevelChanged(Player* player, uint8 oldLevel);
        void OnPlayerFreeTalentPointsChanged(Player* player, uint32 newPoints);
        void OnPlayerTalentsReset(Player* player, bool involuntarily);
        void OnPlayerMoneyChanged(Player* player, int64& amount);
        void OnPlayerMoneyLimit(Player* player, int64 amount);
        void OnGivePlayerXP(Player* player, uint32& amount, Unit* victim);
        void OnPlayerReputationChange(Player* player, uint32 factionID, int32& standing, bool incremental);
        void OnPlayerDuelRequest(Player* target, Player* challenger);
        void OnPlayerDuelStart(Player* player1, Player* player2);
        void OnPlayerDuelEnd(Player* winner, Player* loser, DuelCompleteType type);
        void OnPlayerChat(Player* player, uint32 type, uint32 lang, std::string& msg);
        void OnPlayerChat(Player* player, uint32 type, uint32 lang, std::string& msg, Player* receiver);
        void OnPlayerChat(Player* player, uint32 type, uint32 lang, std::string& msg, Group* group);
        void OnPlayerChat(Player* player, uint32 type, uint32 lang, std::string& msg, Guild* guild);
        void OnPlayerChat(Player* player, uint32 type, uint32 lang, std::string& msg, Channel* channel);
        bool CanPlayerChat(Player* player, uint32 type, uint32 lang, std::string const& msg);
        bool CanPlayerChat(Player* player, uint32 type, uint32 lang, std::string const& msg, Player* receiver);
        bool CanPlayerChat(Player* player, uint32 type, uint32 lang, std::string const& msg, Group* group);
        bool CanPlayerChat(Player* player, uint32 type, uint32 lang, std::string const& msg, Guild* guild);
        bool CanPlayerChat(Player* player, uint32 type, uint32 lang, std::string const& msg, Channel* channel);
        void OnPlayerChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg);
        void OnPlayerChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Player* receiver);
        void OnPlayerChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Group* group);
        void OnPlayerChatSent(Player* player, uint32 type, uint32 lang, std::string const& msg, Guild* guild);
        void OnPlayerAddonMessageSent(Player* player, uint32 type, std::string const& prefix, std::string const& text, Player* receiver);
        void OnPlayerAddonMessageSent(Player* player, uint32 type, std::string const& prefix, std::string const& text, Group* group);
        bool OnPlayerCommand(Player* player, std::string_view command);
        void OnPlayerPingUnit(Player* player, Group* group, Unit* target, uint8 type);
        void OnPlayerPingWorldPoint(Player* player, Group* group, Position const& point, uint8 type);
        void OnPlayerClearEmote(Player* player);
        void OnPlayerTextEmote(Player* player, uint32 textEmote, uint32 emoteNum, ObjectGuid guid);
        void OnPlayerGossipSelect(Player* player, ObjectGuid source, uint32 menuId, uint32 listId, std::string const& code);
        void OnPlayerSpellCast(Player* player, Spell* spell, bool skipCheck);
        void OnPlayerLogin(Player* player, bool firstLogin);
        void OnPlayerLogout(Player* player);
        void OnPlayerCreate(Player* player);
        void OnPlayerDelete(ObjectGuid guid, uint32 accountId);
        void OnPlayerFailedDelete(ObjectGuid guid, uint32 accountId);
        void OnPlayerSave(Player* player);
        void OnPlayerBindToInstance(Player* player, Difficulty difficulty, uint32 mapid, bool permanent, uint8 extendState);
        void OnPlayerUpdateZone(Player* player, uint32 newZone, uint32 newArea);
        void OnQuestStatusChange(Player* player, uint32 questId);
        void OnPlayerRepop(Player* player);
        void OnMovieComplete(Player* player, uint32 movieId);
        void OnPlayerLootItem(Player* player, Item* item);
        void OnPlayerBattlegroundQueueJoin(Player* player, uint32 bgTypeId, uint8 bracketId);
        void OnPlayerBattlegroundInvite(Player* player, uint32 instanceId, uint32 bgTypeId);
        void OnPlayerBattlegroundPortFailed(Player* player, uint8 reason, uint32 instanceId);
        void OnPlayerLfgJoin(Player* player, uint32 dungeonId, uint8 roles);
        void OnPlayerGroupFinderListing(Player* player, uint32 categoryId, std::vector<uint32> const& activities, bool listed);
        bool OnPlayerGroupFinderJoinRequest(Player* member, Player* applicant);
        void OnPlayerGroupFinderSearch(Player* searcher);
        void OnPlayerLfgProposal(Player* player, uint32 proposalId);
        void OnPlayerItemEquip(Player* player, Item* item, uint8 bag, uint8 slot);
        void OnPlayerItemUnequip(Player* player, Item* item, uint8 bag, uint8 slot);
        void OnPlayerItemAdd(Player* player, Item* item);
        void OnPlayerLootMoney(Player* player, uint64 amount);
        void OnPlayerQuestAbandon(Player* player, uint32 questId);
        void OnPlayerLearnTalent(Player* player, uint32 talentId, uint32 spellId);
        void OnPlayerSkillChange(Player* player, uint32 skillId, uint16 oldValue, uint16 newValue);
        void OnPlayerLearnSpell(Player* player, uint32 spellId);
        void OnPlayerDiscoverTaxi(Player* player, uint32 taxiNodeId);
        void OnPlayerEmote(Player* player, uint32 emote);
        void OnPlayerChoiceResponse(WorldObject* object, Player* player, PlayerChoice const* choice, PlayerChoiceResponse const* response, uint16 clientIdentifier);
        InventoryResult OnPlayerCanUseItem(Player const* player, ItemTemplate const* proto);
        void OnPlayerEnterCombat(Player* player, Unit* enemy);
        void OnPlayerLeaveCombat(Player* player);
        void OnPlayerResurrect(Player* player);
        void OnPlayerEnvironmentalDeath(Player* player, uint8 type);
        void OnPlayerTradeCompleted(Player* player, Player* trader);
        void OnPlayerMailSent(Player* player, ObjectGuid receiverGuid, ObjectGuid mailbox, std::string const& subject,
            std::string const& body, uint64 money, uint64 cod, bool hasItems);

    public: /* AccountScript */

        void OnAccountLogin(uint32 accountId);
        void OnFailedAccountLogin(uint32 accountId);
        void OnEmailChange(uint32 accountId);
        void OnFailedEmailChange(uint32 accountId);
        void OnPasswordChange(uint32 accountId);
        void OnFailedPasswordChange(uint32 accountId);

    public: /* GuildScript */

        void OnGuildAddMember(Guild* guild, Player* player, uint8 plRank);
        void OnGuildRemoveMember(Guild* guild, ObjectGuid guid, bool isDisbanding, bool isKicked);
        void OnGuildMOTDChanged(Guild* guild, const std::string& newMotd);
        void OnGuildInfoChanged(Guild* guild, const std::string& newInfo);
        void OnGuildCreate(Guild* guild, Player* leader, const std::string& name);
        void OnGuildDisband(Guild* guild);
        void OnGuildMemberWitdrawMoney(Guild* guild, Player* player, uint64 &amount, bool isRepair);
        void OnGuildMemberDepositMoney(Guild* guild, Player* player, uint64 &amount);
        void OnGuildItemMove(Guild* guild, Player* player, Item* pItem, bool isSrcBank, uint8 srcContainer, uint8 srcSlotId,
            bool isDestBank, uint8 destContainer, uint8 destSlotId);
        void OnGuildEvent(Guild* guild, uint8 eventType, ObjectGuid::LowType playerGuid1, ObjectGuid::LowType playerGuid2, uint8 newRank);
        void OnGuildBankEvent(Guild* guild, uint8 eventType, uint8 tabId, ObjectGuid::LowType playerGuid, uint64 itemOrMoney, uint16 itemStackCount, uint8 destTabId);

    public: /* GroupScript */

        void OnGroupAddMember(Group* group, ObjectGuid guid);
        void OnGroupInviteMember(Group* group, ObjectGuid guid);
        void OnGroupRemoveMember(Group* group, ObjectGuid guid, RemoveMethod method, ObjectGuid kicker, char const* reason);
        void OnGroupChangeLeader(Group* group, ObjectGuid newLeaderGuid, ObjectGuid oldLeaderGuid);
        void OnGroupDisband(Group* group);
        void OnGroupSubgroupChange(Group* group, ObjectGuid guid, uint8 subgroup);
        void OnGroupMemberRoleSet(Group* group, ObjectGuid setter, ObjectGuid target, uint8 oldRole, uint8 newRole);
        void OnGroupCreate(Group* group, ObjectGuid leaderGuid);
        void OnGroupMemberAccepted(Group* group, Player* player);

    public: /* UnitScript */

        void OnHeal(Unit* healer, Unit* reciever, uint32& gain);
        void OnHealOutcome(Unit* healer, Unit* target, uint32 spellId, uint32 raw, uint32 effective);
        void OnDamage(Unit* attacker, Unit* victim, uint32& damage);
        void OnDamageSpell(Unit* attacker, Unit* victim, uint32 damage, SpellInfo const* spellInfo);
        void OnHitOutcome(Unit* attacker, Unit* victim, uint32 spellId, uint8 outcome, uint32 damage);
        void ModifyPeriodicDamageAurasTick(Unit* target, Unit* attacker, uint32& damage);
        void ModifyMeleeDamage(Unit* target, Unit* attacker, uint32& damage);
        void ModifySpellDamageTaken(Unit* target, Unit* attacker, int32& damage, SpellInfo const* spellInfo);
        void OnUnitDeath(Unit* victim, Unit* killer);

    public: /* AreaTriggerEntityScript */

        bool CanCreateAreaTriggerAI(uint32 scriptId) const;
        AreaTriggerAI* GetAreaTriggerAI(AreaTrigger* areaTrigger);

    public: /* ConversationScript */

        bool CanCreateConversationAI(uint32 scriptId) const;
        ConversationAI* GetConversationAI(Conversation* conversation);

    public: /* SceneScript */

        void OnSceneStart(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);
        void OnSceneTrigger(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate, std::string const& triggerName);
        void OnSceneCancel(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);
        void OnSceneComplete(Player* player, uint32 sceneInstanceID, SceneTemplate const* sceneTemplate);

    public: /* QuestScript */

        void OnQuestStatusChange(Player* player, Quest const* quest, QuestStatus oldStatus, QuestStatus newStatus);
        void OnQuestAcknowledgeAutoAccept(Player* player, Quest const* quest);
        void OnQuestObjectiveChange(Player* player, Quest const* quest, QuestObjective const& objective, int32 oldAmount, int32 newAmount);

    public: /* WorldStateScript */

        void OnWorldStateValueChange(WorldStateTemplate const* worldStateTemplate, int32 oldValue, int32 newValue, Map const* map);

    public: /* EventScript */

        void OnEventTrigger(WorldObject* object, WorldObject* invoker, uint32 eventId);

    private:
        uint32 _scriptCount;
        bool _scriptIdUpdated;

        ScriptLoaderCallbackType _script_loader_callback;

        std::string _currentContext;
};

namespace Trinity::SpellScripts
{
    template<typename T>
    concept IsSpellScript = std::is_base_of_v<SpellScript, T>;

    template<typename T>
    concept IsAuraScript = std::is_base_of_v<AuraScript, T>;

    template<typename T>
    concept IsSpellOrAuraScript = IsSpellScript<T> || IsAuraScript<T>;

    template<typename T, typename Other>
    concept ComplementScriptFor = (IsSpellScript<T> && IsAuraScript<Other>)
        || (IsAuraScript<T> && IsSpellScript<Other>)
        || std::same_as<T, void>;

    template<typename T>
    concept ArgsTuple = Trinity::is_tuple_v<T>;
}

template <Trinity::SpellScripts::IsSpellOrAuraScript Script1, Trinity::SpellScripts::ComplementScriptFor<Script1> Script2, Trinity::SpellScripts::ArgsTuple ArgsType>
class GenericSpellAndAuraScriptLoader : public SpellScriptLoader
{
public:
    GenericSpellAndAuraScriptLoader(char const* name, ArgsType&& args) noexcept : SpellScriptLoader(name), _args(std::move(args)) { }

private:
    SpellScript* GetSpellScript() const override
    {
        if constexpr (Trinity::SpellScripts::IsSpellScript<Script1>)
            return Trinity::new_from_tuple<Script1>(_args);
        else if constexpr (Trinity::SpellScripts::IsSpellScript<Script2>)
            return Trinity::new_from_tuple<Script2>(_args);
        else
            return nullptr;
    }

    AuraScript* GetAuraScript() const override
    {
        if constexpr (Trinity::SpellScripts::IsAuraScript<Script1>)
            return Trinity::new_from_tuple<Script1>(_args);
        else if constexpr (Trinity::SpellScripts::IsAuraScript<Script2>)
            return Trinity::new_from_tuple<Script2>(_args);
        else
            return nullptr;
    }

    ArgsType _args;
};

#define RegisterSpellAndAuraScriptPairWithArgs(script_1, script_2, script_name, ...) new GenericSpellAndAuraScriptLoader<BOOST_PP_REMOVE_PARENS(script_1), BOOST_PP_REMOVE_PARENS(script_2), decltype(std::make_tuple(__VA_ARGS__))>(script_name, std::make_tuple(__VA_ARGS__))
#define RegisterSpellAndAuraScriptPair(script_1, script_2) RegisterSpellAndAuraScriptPairWithArgs(script_1, script_2, #script_1)
#define RegisterSpellScriptWithArgs(spell_script, script_name, ...) RegisterSpellAndAuraScriptPairWithArgs(spell_script, void, script_name, __VA_ARGS__)
#define RegisterSpellScript(spell_script) RegisterSpellAndAuraScriptPairWithArgs(spell_script, void, #spell_script)

template <class AI>
class GenericCreatureScript : public CreatureScript
{
    public:
        GenericCreatureScript(char const* name) noexcept : CreatureScript(name) { }
        CreatureAI* GetAI(Creature* me) const override { return new AI(me); }
};
#define RegisterCreatureAI(ai_name) new GenericCreatureScript<ai_name>(#ai_name)

template <class AI, AI* (*AIFactory)(Creature*)>
class FactoryCreatureScript : public CreatureScript
{
    public:
        FactoryCreatureScript(char const* name) noexcept : CreatureScript(name) { }
        CreatureAI* GetAI(Creature* me) const override { return AIFactory(me); }
};
#define RegisterCreatureAIWithFactory(ai_name, factory_fn) new FactoryCreatureScript<ai_name, &factory_fn>(#ai_name)

template <class AI>
class GenericGameObjectScript : public GameObjectScript
{
    public:
        GenericGameObjectScript(char const* name) noexcept : GameObjectScript(name) { }
        GameObjectAI* GetAI(GameObject* go) const override { return new AI(go); }
};
#define RegisterGameObjectAI(ai_name) new GenericGameObjectScript<ai_name>(#ai_name)

template <class AI, AI* (*AIFactory)(GameObject*)>
class FactoryGameObjectScript : public GameObjectScript
{
    public:
        FactoryGameObjectScript(char const* name) noexcept : GameObjectScript(name) { }
        GameObjectAI* GetAI(GameObject* me) const override { return AIFactory(me); }
};
#define RegisterGameObjectAIWithFactory(ai_name, factory_fn) new FactoryGameObjectScript<ai_name, &factory_fn>(#ai_name)

template <class AI>
class GenericAreaTriggerEntityScript : public AreaTriggerEntityScript
{
    public:
        GenericAreaTriggerEntityScript(char const* name) noexcept : AreaTriggerEntityScript(name) { }
        AreaTriggerAI* GetAI(AreaTrigger* at) const override { return new AI(at); }
};
#define RegisterAreaTriggerAI(ai_name) new GenericAreaTriggerEntityScript<ai_name>(#ai_name)

template <class AI>
class GenericConversationScript : public ConversationScript
{
public:
    GenericConversationScript(char const* name) noexcept : ConversationScript(name) {}
    ConversationAI* GetAI(Conversation* conversation) const override { return new AI(conversation); }
};
#define RegisterConversationAI(ai_name) new GenericConversationScript<ai_name>(#ai_name)

template<class Script>
class GenericBattlegroundMapScript : public BattlegroundMapScript
{
public:
    GenericBattlegroundMapScript(char const* name, uint32 mapId) noexcept : BattlegroundMapScript(name, mapId) { }

    BattlegroundScript* GetBattlegroundScript(BattlegroundMap* map) const override { return new Script(map); }
};
#define RegisterBattlegroundMapScript(script_name, mapId) new GenericBattlegroundMapScript<script_name>(#script_name, mapId)

#define sScriptMgr ScriptMgr::instance()

#endif
