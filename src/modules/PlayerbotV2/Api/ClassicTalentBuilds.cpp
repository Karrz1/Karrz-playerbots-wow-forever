// SPDX-License-Identifier: GPL-2.0-or-later
#include "ClassicTalentBuilds.h"
#include "SharedDefines.h"
#include <array>

namespace Playerbot::Classic {

namespace {

// 1.12 talent names. Each list spends 51 points; ranks are bought in order,
// so early entries are what a levelling bot gets first. A rank that the tree
// refuses (tier not reached yet) is skipped and retried on the next apply.

// ---- Warrior ----
constexpr TalentPick kWarriorArms[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list put 25 points in Arms, so Mortal Strike (row 7: 30 Arms + Sweeping Strikes) and the Fury-row Flurry / Improved Whirlwind were refused
    // every run. 31 Arms / 20 Fury = 51 (Death Wish, Fury row 5, would need a 21st Fury point - no room with Mortal Strike).
    { "Improved Heroic Strike", 3 }, { "Improved Rend", 3 }, { "Deflection", 2 },              // Arms row 1: 8
    { "Improved Tactical Mastery", 3 }, { "Improved Overpower", 2 },                            // row 2: 13
    { "Anger Management", 1 }, { "Deep Wounds", 3 },                                            // row 3: 17
    { "Two-Handed Weapon Specialization", 3 }, { "Impale", 2 },                                 // row 4: 22
    { "Sweeping Strikes", 1 }, { "Weaponmaster", 5 }, { "Bloodthrill", 2 },                     // row 5: 30
    { "Mortal Strike", 1 },                                                                     // row 7: 31
    { "Cruelty", 5 }, { "Unbridled Wrath", 5 },                                                 // Fury rows 1-2: 10
    { "Furious Precision", 3 }, { "Enrage", 5 },                                                // row 3: 18
    { "Improved Execute", 2 },                                                                  // row 4: 20
};
constexpr TalentPick kWarriorFury[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list: Improved Thunder Clap (Protection tree) refused, Impale never reached. 17 Arms / 34 Fury = 51.
    { "Improved Heroic Strike", 3 }, { "Improved Rend", 3 }, { "Deflection", 2 },              // Arms row 1: 8
    { "Improved Tactical Mastery", 3 },                                                         // row 2: 11
    { "Anger Management", 1 }, { "Deep Wounds", 3 },                                            // row 3: 15
    { "Impale", 2 },                                                                            // row 4: 17
    { "Cruelty", 5 }, { "Unbridled Wrath", 5 },                                                 // Fury rows 1-2: 10
    { "Furious Precision", 3 }, { "Enrage", 5 },                                                // row 3: 18
    { "Dual Wield Specialization", 5 }, { "Improved Execute", 2 },                              // row 4: 25
    { "Death Wish", 1 }, { "Improved Berserker Rage", 2 },                                      // row 5: 28
    { "Flurry", 3 }, { "Improved Whirlwind", 2 },                                               // row 6: 33
    { "Bloodthirst", 1 },                                                                       // row 7: 34
};
constexpr TalentPick kWarriorProtection[] = {
    // Forever's Protection tree has no Toughness, Improved Shield Block, Improved Taunt or One-Handed Weapon Specialization (readiness audit
    // group 4); it has Iron Will, Improved Shield Bash, Improved Shield Wall, Master of Defense, Vanguard and Bastion in their place.
    // A rank above a node's maximum is clamped by the walk.
    { "Shield Specialization", 5 }, { "Anticipation", 5 }, { "Iron Will", 5 }, { "Last Stand", 1 },
    { "Improved Shield Wall", 2 }, { "Defiance", 5 }, { "Improved Sunder Armor", 3 }, { "Improved Shield Bash", 2 },
    { "Concussion Blow", 1 }, { "Master of Defense", 5 }, { "Shield Slam", 1 },
    { "Improved Revenge", 2 }, { "Vanguard", 3 }, { "Bastion", 3 },
    { "Improved Heroic Strike", 3 }, { "Deflection", 2 }, { "Improved Tactical Mastery", 3 },
    { "Cruelty", 5 },
    { "Improved Bloodrage", 2, true }, { "Booming Voice", 5, true },   // fillers, see Arms
};

// ---- Paladin ----
constexpr TalentPick kPaladinHoly[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 25 points (Divine Intellect is a Protection talent in Forever, so the Holy rows behind it never opened).
    { "Spiritual Focus", 5 },                                                                                      // Holy row 1: 5
    { "Healing Light", 3 }, { "Reverence", 2 }, { "Purifying Power", 2 },                                          // row 2: 12
    { "Divine Favor", 1 }, { "Illumination", 5 }, { "Holy Conduit", 2 },                                           // row 3: 20
    { "Infusion of Light", 2 }, { "Oath of Light|Voice of Truth", 1 }, { "Divine Precision", 2 },                  // row 4: 25
    { "Holy Shock", 1 }, { "Boundless Light", 2 },                                                                 // row 5: 28
    { "Holy Power", 5 },                                                                                           // row 6: 33
    { "Light's Vigil", 1 },                                                                                        // row 7: 34
    { "Consecrated Ground", 2 },                                                                                   // row 5: 36
    { "Divine Intellect", 5 },                                                                                     // Protection row 1: 5
    { "Guardian's Favor", 2 }, { "Precision", 3 },                                                                 // row 2: 10
    { "Improved Hammer of Justice", 3 }, { "Toughness", 2 },                                                       // row 3: 15
};
constexpr TalentPick kPaladinProtection[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 47 points (One-Handed Weapon Specialization is not a Forever node, Unyielding Faith sits behind 10 Retribution points).
    { "Redoubt", 5 }, { "Divine Intellect", 5 },                                                                   // Protection row 1: 10
    { "Precision", 3 }, { "Guardian's Favor", 2 }, { "Sacred Duty", 2 },                                           // row 2: 17
    { "Templar's Bulwark", 1 }, { "Improved Hammer of Justice", 3 }, { "Shield Specialization", 2 }, { "Toughness", 5 },   // row 3: 28
    { "Swift Judgement", 1 }, { "Improved Righteous Fury", 3 }, { "Anticipation", 5 },                             // row 4: 37
    { "Holy Shield", 1 }, { "Reckoning", 5 }, { "Stoicism", 2 },                                                   // row 5: 45
    { "Iron Creed", 3 },                                                                                           // row 6: 48
    { "Shieldsworn", 1 },                                                                                          // row 7: 49
    { "Divine Strength", 2 },                                                                                      // Holy row 1: 2
};
constexpr TalentPick kPaladinRetribution[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list: Swift Judgement and Shieldsworn (Protection rows 4/7) refused, Instrument of Law does not exist, Champion of the Light (row 6)
    // missing, 5 points in Deflection (parry). 31 Retribution / 12 Holy / 8 Protection (Precision = hit) = 51.
    { "Benediction", 5 },                                                                       // Ret row 1: 5
    { "Improved Judgement", 2 }, { "Conviction", 3 }, { "Sanctified Judgement", 3 },           // row 2: 13
    { "Vindication", 3 }, { "Seal of Command", 1 },                                             // row 3: 17
    { "Two-Handed Weapon Specialization", 3 }, { "Sacred Arbiter", 1 },                         // row 4: 21
    { "Vengeance", 3 }, { "Repentance", 1 },                                                    // row 5: 25
    { "Champion of the Light", 5 },                                                             // row 6: 30
    { "Unsealed Wrath|Twist of Light", 1 },                                                     // row 7: 31
    { "Divine Strength", 5 }, { "Improved Seals", 5 }, { "Purifying Power", 2 },              // Holy rows 1-2: 12
    { "Divine Intellect", 5 }, { "Precision", 3 },                                              // Protection rows 1-2: 8
};

// ---- Hunter ----
constexpr TalentPick kHunterBeastMastery[] = {
    // Forever names (talent coverage dump of the client data): Deadly Aspects is the Improved Aspect of the Hawk, Lethal Attacks the Lethal Shots;
    // Aimed Shot is a trainer spell there, not a talent.
    // Bestial Wrath (node 104961, row 7) needs 30 points in the tab and Intimidation, which hangs under Bestial Swiftness (client tree of
    // 70755). 0.1.29 spent 28 there and never got it (scorecard: "refused Bestial Wrath has parents: node 104964", "Bestial Wrath 0/1"):
    // Bestial Swiftness and Frenzy 5 make the 30; the 3 points come off Efficiency.
    { "Deadly Aspects", 5 }, { "Endurance Training", 5 }, { "Unleashed Fury", 5 }, { "Ferocity", 5 }, { "Bestial Swiftness", 1 },
    { "Intimidation", 1 }, { "Bestial Discipline", 2 }, { "Spirit Bond", 1 }, { "Frenzy", 5 },
    { "Bestial Wrath", 1 },
    // Mortal Shots (node 105002) hangs under Careful Aim (node 105008) in full: without it Mortal Shots was refused in every scorecard
    // (236: "refused Mortal Shots has parents: node 105008 edge type 2 0/5"), and its row needs 15 points in Marksmanship.
    { "Lethal Attacks", 5 }, { "Careful Aim", 5 },
    { "Improved Arcane Shot", 5 }, { "Mortal Shots", 5 },
};
constexpr TalentPick kHunterMarksmanship[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list had 46 points and Improved Serpent Sting (not in the Forever tree). 46 Marksmanship / 5 Beast Mastery = 51.
    { "Lethal Attacks", 5 }, { "Hawk Eye", 3 },                                                 // MM row 1: 8
    { "Efficiency", 5 }, { "Careful Aim", 5 }, { "Improved Stings", 3 },                        // row 2: 21
    { "Improved Arcane Shot", 5 }, { "Lone Wolf", 1 }, { "Rapid Killing", 2 },                  // row 3: 29
    { "Trueshot Aura", 1 }, { "Mortal Shots", 5 },                                              // row 4: 35
    { "Barrage", 3 }, { "Rapid Recuperation", 2 },                                              // row 5: 40
    { "Ranged Weapon Specialization", 5 },                                                      // row 6: 45
    { "Sniper Shot", 1 },                                                                       // row 7: 46
    { "Deadly Aspects", 5 },                                                                    // BM row 1: 5
};
constexpr TalentPick kHunterSurvival[] = {
    // Forever's Survival nodes (client tree of 70755): no Monster / Humanoid Slaying, Trap Mastery or Killer Instinct, and Wyvern Sting is a
    // spell. Lightning Reflexes (row 6, +15% agility) is there now and needs 25 points in the tab: the rows before it take the talents a bot
    // that also levels and fights in melee uses. The rest goes to Marksmanship: Lethal Attacks, Careful Aim, Improved Arcane Shot, Lone Wolf
    // (+20% damage with no pet out; the bot sends the pet away in a raid) and Mortal Shots. Entrapment, Clever Traps and Improved Wing Clip
    // (traps and snares) are left out; 0.1.29 survival was the lowest hunter (547-616 dps).
    { "Deflection", 5 }, { "Survivalist", 5 }, { "Savage Strikes", 2 }, { "Surefooted", 3 }, { "Deterrence", 1 },
    { "Survival Tactics", 2 }, { "Counterattack", 1 }, { "Predator's Edge", 5 }, { "Resourcefulness", 1 }, { "Lightning Reflexes", 5 },
    { "Lethal Attacks", 5 }, { "Careful Aim", 5 },   // Mortal Shots needs Careful Aim in full, see Beast Mastery
    { "Improved Arcane Shot", 5 }, { "Lone Wolf", 1 }, { "Mortal Shots", 5 },
};

// ---- Rogue ----
// Client 70790 renamed Improved Sinister Strike (13732) to Efficient Strikes and Improved Eviscerate (14162) to Coup de Grace.
constexpr TalentPick kRogueAssassination[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com, client 1.60): a row opens at 5 points per row spent IN THAT TREE.
    // Dual Wield Specialization is Combat row 5 (20 Combat points first) and the old list put only 14 there, so it was refused every run;
    // Murder does not exist. 29 Assassination (Seal Fate, row 6, needs 25) / 22 Combat (Dual Wield Specialization, row 5, needs 20) = 51.
    { "Malice", 5 }, { "Ruthlessness", 3 }, { "Improved Slice and Dice", 3 },                       // rows 1-2: 11
    { "Lethality", 2 }, { "Vigor", 2 },                                                             // row 3: 15
    { "Cold Blood", 1 }, { "Improved Poisons", 5 },                                                 // row 4: 21
    { "Relentless Strikes", 5 },                                                                    // row 5: 26
    { "Seal Fate", 3 },                                                                             // row 6: 29
    { "Improved Sinister Strike|Efficient Strikes", 2 }, { "Lightning Reflexes", 5 }, { "Improved Eviscerate|Coup de Grace", 2 }, // row 1: 9
    { "Precision", 3 }, { "Puncturing Wounds", 3 },                                                 // row 2: 15
    { "Aggression", 3 }, { "Weapon Expertise", 2 },                                                 // row 4: 20
    { "Dual Wield Specialization", 2 },                                                             // row 5: 22
};
constexpr TalentPick kRogueCombat[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list put 28 points in Combat, so Adrenaline Rush (row 7: 30 Combat + Blade Flurry) was refused, and Relentless Strikes (Assassination
    // row 5) too. 31 Combat / 20 Assassination = 51.
    { "Improved Sinister Strike|Efficient Strikes", 2 }, { "Lightning Reflexes", 5 }, { "Improved Eviscerate|Coup de Grace", 3 }, // Combat row 1: 10
    { "Precision", 3 }, { "Puncturing Wounds", 3 },                                             // row 2: 16
    { "Endurance", 1 },                                                                         // row 3: 17
    { "Weapon Expertise", 2 }, { "Aggression", 3 },                                             // row 4: 22
    { "Dual Wield Specialization", 2 }, { "Blade Flurry", 1 }, { "Hack and Slash", 5 },        // row 5: 30
    { "Adrenaline Rush", 1 },                                                                   // row 7: 31
    { "Malice", 5 }, { "Ruthlessness", 3 }, { "Improved Slice and Dice", 3 },                  // Assassination rows 1-2: 11
    { "Lethality", 2 }, { "Vigor", 2 },                                                         // row 3: 15
    { "Improved Poisons", 5 },                                                                  // row 4: 20
};
constexpr TalentPick kRogueSubtlety[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 43 points (Dual Wield Specialization is Combat row 5 (20 Combat points), Master of Deception and Precision above their Forever ranks).
    { "Opportunity", 5 }, { "Master of Deception", 3 }, { "Setup", 3 },                                            // Subtlety row 1: 11
    { "Camouflage", 3 }, { "Improved Ambush", 3 }, { "Dirty Deeds", 2 },                                           // row 2: 19
    { "Initiative", 3 }, { "Premeditation", 1 }, { "Serrated Blades", 3 },                                         // row 3: 26
    { "Ghostly Strike", 1 },                                                                                       // row 4: 27
    { "Heightened Senses", 2 }, { "Preparation", 1 }, { "Hemorrhage", 1 },                                         // row 5: 31
    { "Boot Knife", 5 },                                                                                           // row 6: 36
    { "Death Mark", 1 },                                                                                           // row 7: 37
    { "Improved Eviscerate|Coup de Grace", 3 }, { "Improved Sinister Strike|Efficient Strikes", 2 },               // Combat row 1: 5
    { "Precision", 3 }, { "Puncturing Wounds", 3 },                                                                // row 2: 11
    { "Endurance", 2 }, { "Composure", 1 },                                                                        // row 3: 14
};

// ---- Priest ----
constexpr TalentPick kPriestDiscipline[] = {
    // Forever's Discipline tab (client node list of class 5, support scorecard 230) has no Divine Spirit or Force of Will; it has Twin Disciplines,
    // Soul Warding, Renewed Hope, Penance and Divine Aegis, the shield and crit-heal talents a discipline healer is built round.
    { "Twin Disciplines", 5 }, { "Improved Power Word: Shield", 3 }, { "Silent Resolve", 3 }, { "Martyrdom", 1 },
    { "Inner Focus", 1 }, { "Meditation", 3 }, { "Mental Agility", 3 }, { "Soul Warding", 1 }, { "Mental Strength", 5 },
    { "Renewed Hope", 5 }, { "Penance", 1 }, { "Divine Aegis", 3 }, { "Power Infusion", 1 },
    // 51 points: with Martyrdom at 2 the list held 52 and Inspiration, last, stopped at 2 of 3 (support scorecard 233).
    { "Improved Renew", 3 }, { "Holy Specialization", 5 }, { "Divine Fury", 5 }, { "Inspiration", 3 },
};
constexpr TalentPick kPriestHoly[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 33 points (Silent Resolve, Improved Power Word: Shield, Meditation, Inner Focus, Martyrdom and Mental Agility are Discipline rows 2-3 behind 5 Discipline points).
    { "Improved Renew", 3 }, { "Holy Specialization", 5 }, { "Twilight Focus", 3 },                                // Holy row 1: 11
    { "Divine Fury", 5 },                                                                                          // row 2: 16
    { "Inspiration", 3 }, { "Holy Nova", 1 },                                                                      // row 3: 20
    { "Improved Healing", 3 }, { "Holy Reach", 2 }, { "Holy Binding", 1 },                                         // row 4: 26
    { "Litany of Light", 2 }, { "Spirit of Redemption", 1 }, { "Spiritual Guidance", 5 },                          // row 5: 34
    { "Spiritual Healing", 3 },                                                                                    // row 6: 37
    { "Prayer of Mending", 1 },                                                                                    // row 7: 38
    { "Twin Disciplines", 5 },                                                                                     // Discipline row 1: 5
    { "Mental Strength", 5 },                                                                                      // row 2: 10
    { "Meditation", 3 },                                                                                           // row 3: 13
};
constexpr TalentPick kPriestShadow[] = {
    // Scoon 2026-11-29: back to the 0.1.40 list. The 41/0/10 Forever-tree rebuild scored lower in all six runs (918-997 against 1013-1059);
    // the server fills the points the list leaves (this list holds 51 on the bot: Power in Light and Twin Disciplines fill Discipline row 1).
    { "Spirit Tap", 5 }, { "Improved Shadow Word: Pain", 2 }, { "Shadow Focus", 5 }, { "Mind Flay", 1 },
    { "Improved Mind Blast", 5 }, { "Shadow Weaving", 5 }, { "Vampiric Embrace", 1 }, { "Silence", 1 },
    { "Shadow Reach", 3 }, { "Darkness", 5 }, { "Shadowform", 1 },
    { "Wand Specialization", 5 }, { "Improved Power Word: Shield", 3 },
    { "Inner Focus", 1 }, { "Meditation", 3 }, { "Martyrdom", 2 }, { "Mental Agility", 5 },
};

// ---- Shaman ----
constexpr TalentPick kShamanElemental[] = {
    // Scoon 2026-11-29: Forever tree (talentsforever.com, client 1.60): the old list held 47 (Lava Burst is not a node). 45 Elemental
    // (Lightning Mastery) / 6 Enhancement = 51.
    { "Convection", 5 }, { "Concussion", 5 },                                                                      // Elemental row 1: 10
    { "Call of Flame", 3 }, { "Elemental Devastation", 3 }, { "Reverberation", 5 }, { "Elemental Alacrity", 3 },   // row 2: 24
    { "Elemental Focus", 1 }, { "Elemental Warding", 3 },                                                          // row 3: 28
    { "Eye of the Storm", 3 }, { "Trial by Fire", 2 },                                                             // row 4: 33
    { "Call of Thunder", 1 }, { "Lightning Overload", 3 }, { "Elemental Reach", 2 },                               // row 5: 39
    { "Elemental Fury", 5 },                                                                                       // row 6: 44
    { "Lightning Mastery", 1 },                                                                                    // row 7: 45
    { "Ancestral Knowledge", 5 }, { "Earth's Grasp", 1 },                                                          // Enhancement row 1: 6
};
constexpr TalentPick kShamanEnhancement[] = {
    // Scoon 2026-11-29: Forever tree (talentsforever.com, client 1.60): the old list held 43 (Anticipation, Improved Stormstrike, Mental
    // Dexterity and Mental Quickness above their ranks). 40 Enhancement / 11 Elemental (Elemental Devastation: melee crit after a spell crit) = 51.
    { "Thundering Strikes", 5 }, { "Ancestral Knowledge", 5 },                                                     // Enhancement row 1: 10
    { "Mental Dexterity", 3 }, { "Improved Lightning Shield", 3 },                                                 // row 2: 16
    { "Elemental Weapons", 3 }, { "Shamanistic Focus", 1 }, { "Anticipation", 3 },                                 // row 3: 23
    { "Flurry", 5 }, { "Stormstrike", 1 },                                                                         // row 4: 29
    { "Spirit Weapons", 1 }, { "Mental Quickness", 2 }, { "Improved Stormstrike", 2 },                             // row 5: 34
    { "Maelstrom Weapon", 5 },                                                                                     // row 6: 39
    { "Rage of the Farseer", 1 },                                                                                  // row 7: 40
    { "Concussion", 5 },                                                                                           // Elemental row 1: 5
    { "Elemental Devastation", 3 }, { "Call of Flame", 3 },                                                        // row 2: 11
};
constexpr TalentPick kShamanRestoration[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 48 points (Healing Focus above its 3 ranks (taken twice), Purification and Riptide short of their rows).
    { "Improved Healing Wave", 5 }, { "Tidal Focus", 5 },                                                          // Restoration row 1: 10
    { "Natural Grace", 3 }, { "Totemic Focus", 5 }, { "Mindfulness", 3 },                                          // row 2: 21
    { "Healing Focus", 3 }, { "Ancestral Healing", 3 }, { "Water Shield", 1 },                                     // row 3: 28
    { "Tidal Mastery", 5 }, { "Restorative Totems", 5 }, { "Mana Tide Totem", 1 },                                 // row 4: 39
    { "Healing Way", 3 }, { "Nature's Swiftness", 1 },                                                             // row 5: 43
    { "Purification", 5 },                                                                                         // row 6: 48
    { "Riptide", 1 },                                                                                              // row 7: 49
    { "Improved Reincarnation", 2 },                                                                               // row 2: 51
};

// ---- Mage ----
// Forever launch data (hotfixes 2026_10_30_21 and 2026_11_03_41): Elemental Precision is Precision (3 ranks), Improved Fireball is
// Accelerant, Critical Mass stops at 3 and Incineration goes to 5, and Arcane Resilience and Missile Barrage swapped nodes (Missile
// Barrage takes the Arcane point Arcane Resilience had, so the tab keeps its shape).
// Scoon's DPS patch (2026-11-29): the three mage builds redone row by row on the trait tree of the Forever client data the server loads
// (server\data\dbc TraitNode / TraitNodeEntry / TraitDefinition, client 70959; row N opens after 5*(N-1) points in that tab). Forever has
// no Arcane Focus or Piercing Ice node, Arcane Blast (row 3) and Arcane Wrath (row 4, after Arcane Blast) are Arcane talents, Ice Lance
// (row 3) and Fingers of Frost (row 5, after Ice Lance) are Frost talents, and Shatter needs Improved Frost Nova. The old Arcane build
// stopped at 19 points (no Arcane Blast, no Arcane Wrath: the mage cast only Frostbolt), Frost at 24, and Fire's last 7 points went to
// Arcane row 2 talents that need 5 points in Arcane row 1 first. Running totals per tab in the comments.
constexpr TalentPick kMageArcane[] = {
    // Arcane 32: Arcane Blast stacks, Arcane Wrath, Missile Barrage, Presence of Mind + Arcane Power.
    { "Wand Specialization", 2 }, { "Improved Channeling", 3 },                                        // row 1: 5
    { "Arcane Subtlety", 2 }, { "Arcane Concentration", 5 }, { "Missile Barrage", 2 },                 // row 2: 14
    { "Arcane Impact", 3 }, { "Arcane Blast", 1 },                                                    // row 3: 18
    { "Arcane Meditation", 3 }, { "Arcane Wrath", 1 },                                                // row 4: 22
    { "Presence of Mind", 1 }, { "Arcane Mind", 5 },                                                  // row 5: 28
    { "Arcane Instability", 3 },                                                                      // row 6: 31
    { "Arcane Power", 1 },                                                                            // row 7: 32
    // Fire 19: Pyroblast + Heating Up (Pyroblast at 3 stacks) with Fireball as the filler.
    { "Accelerant|Improved Fireball", 5 }, { "Incineration", 2 },                                     // row 1: 7
    { "Ignite", 5 },                                                                                  // row 2: 12
    { "Pyroblast", 1 }, { "Improved Fire Blast", 2 },                                                 // row 3: 15
    { "Heating Up", 1 }, { "Master of Elements", 3 },                                                 // row 4: 19
};
constexpr TalentPick kMageFire[] = {
    // Every Fire talent of the client list at its full rank (parity 200: the fire mage fell from 743 to 575 when the leftover points that used to
    // finish the Fire tab went to the Arcane tail), the damage ones first. Forever's Fire tab spends 44 of these (Fire Power and Critical Mass
    // stop at 3, Incineration at 5, Impact at 3; a rank above a node's maximum is clamped). The last 7 points: Arcane row 1 (Wand
    // Specialization 2, Improved Channeling 3) and Arcane Concentration 2, what the server's own fill gave the old list. A Frost row 1 tail
    // (Precision 3 + Improved Frostbolt) tested worse twice: -160 (talent codes 2026-11-26) and -204 (scorecard 2026-11-29, 3 runs each).
    { "Accelerant|Improved Fireball", 5 }, { "Ignite", 5 }, { "Fire Power", 5 }, { "Critical Mass", 3 }, { "Improved Scorch", 3 },
    { "Master of Elements", 3 }, { "Incineration", 5 }, { "Pyroblast", 1 }, { "Combustion", 1 }, { "Impact", 3 },
    { "Improved Flamestrike", 3 }, { "Blast Wave", 1 }, { "Burning Soul", 3 }, { "Wake of Fire|Improved Fire Blast", 2 }, { "Heating Up", 1 },
    { "Flamethrowing|Flame Throwing", 2 },
    { "Wand Specialization", 2 }, { "Improved Channeling", 3 }, { "Arcane Concentration", 2 },
};
constexpr TalentPick kMageFrost[] = {
    // Frost 37: Ice Lance + Fingers of Frost (the rotation's Ice Lance on the last charge), Shatter, Winter's Chill, Ice Barrier.
    { "Improved Frostbolt", 5 }, { "Precision|Elemental Precision", 3 },                              // row 1: 8
    { "Ice Shards", 5 }, { "Improved Frost Nova", 2 },                                                // row 2: 15
    { "Frost Channeling", 3 }, { "Ice Lance", 1 },                                                    // row 3: 19
    { "Ice Block", 1 }, { "Shatter", 3 },                                                             // row 4: 23
    { "Cold Snap", 1 }, { "Fingers of Frost", 2 },                                                    // row 5: 26
    { "Winter's Chill", 5 },                                                                          // row 6: 31
    { "Ice Barrier", 1 },                                                                             // row 7: 32
    { "Frostbite", 3 }, { "Arctic Reach", 2 },                                                        // rows 2 and 4: 37
    // Arcane 14: Arcane Concentration (Clearcasting) behind row 1.
    { "Wand Specialization", 2 }, { "Improved Channeling", 3 },                                        // row 1: 5
    { "Arcane Subtlety", 2 }, { "Arcane Concentration", 5 }, { "Magic Absorption", 2 },               // row 2: 14
};

// ---- Warlock ----
// Forever's warlock tree has no Fel Intellect, Fel Stamina, Improved Healthstone, Devastation, Improved Firebolt, Improved Drain Soul, Grim Reach,
// Improved Curse of Weakness, Improved Immolate or Emberstorm (147 log: "build talents not found"); its names are Improved Bane of Agony, Improved Drains,
// Improved Health Funnel, Improved Imp, Fel Vitality, Aftermath, Pyroclasm, Intensity and the others of the client list. Filler picks (third field)
// are bought only with points left over, so an unknown rank cap never starves the core.
constexpr TalentPick kWarlockAffliction[] = {
    // JD 2026-11-26, rebuilt on the Forever tree (talentsforever.com data, client 1.60): row N opens after 5*(N-1) points IN THAT TREE,
    // an arrow talent needs its parent full. Running totals per tree in the comments.
    // Old list spent points on Demonology utility (Fel Domination, Master Summoner refused). 37 Affliction / 14 Destruction = 51:
    // Shadow Bolt is ~half of the affliction bot's damage, so Improved Shadow Bolt, Bane and Ruin take the spare points.
    { "Suppression", 5 }, { "Improved Corruption", 5 }, { "Improved Life Tap", 2 },            // Affl row 1: 12
    { "Improved Bane of Agony", 2 }, { "Amplify Curse", 1 }, { "Pandemic", 3 },                 // row 3: 18
    { "Malediction|Malevolence", 5 }, { "Nightfall", 2 },                                       // row 4: 25
    { "Siphon Life", 1 }, { "Soul Siphon", 3 },                                                 // row 5: 29
    { "Shadow Mastery", 5 },                                                                    // row 6: 34
    { "Improved Drains", 3 },                                                                   // row 2: 37
    { "Improved Shadow Bolt", 5 }, { "Bane", 5 },                                               // Destr row 1: 10
    { "Ruin", 4 },                                                                              // row 3: 14
};
constexpr TalentPick kWarlockDemonology[] = {
    // Scoon 2026-11-29: Ruin (5 ranks) and Cataclysm (3) in full on the Forever tree: the list held 45 points. Intensity 3 of 3 for
    // Pyroclasm (2 ranks), which needs Intensity full.
    // Destruction/Ruin with a sacrificed Imp: the Demonology points that reach Demonic Sacrifice, then Destruction down to Ruin.
    { "Demonic Embrace", 5 }, { "Improved Imp", 3 }, { "Improved Health Funnel", 2 }, { "Fel Domination", 1 },
    { "Master Summoner", 2 }, { "Unholy Power", 5 }, { "Demonic Sacrifice", 1 },
    { "Improved Shadow Bolt", 5 }, { "Bane", 5 }, { "Destructive Reach", 2 }, { "Cataclysm", 3 }, { "Ruin", 5 },
    { "Aftermath", 5 }, { "Intensity", 3 }, { "Pyroclasm", 2 },
    { "Fel Vitality", 3, true }, { "Master Demonologist", 5, true },
};
constexpr TalentPick kWarlockDestruction[] = {
    // Scoon 2026-11-29: Ruin (5 ranks) and Cataclysm (3) in full on the Forever tree: the list held 45 points. Intensity 3 of 3: Pyroclasm
    // (row 5) hangs under it and needs it full (trait edge type 2; client data + hotfixes), at 2 of 3 Pyroclasm was refused (49 points).
    { "Improved Shadow Bolt", 5 }, { "Bane", 5 }, { "Destructive Reach", 2 }, { "Cataclysm", 3 }, { "Intensity", 3 },
    { "Aftermath", 5 }, { "Ruin", 5 }, { "Pyroclasm", 3 }, { "Conflagrate", 1 }, { "Shadowburn", 1 }, { "Decimation", 3 },
    { "Demonic Embrace", 5 }, { "Fel Domination", 1 }, { "Master Summoner", 2 }, { "Unholy Power", 2 },
    { "Improved Imp", 3, true }, { "Improved Health Funnel", 2, true }, { "Fel Vitality", 3, true },
};

// ---- Druid ----
constexpr TalentPick kDruidBalance[] = {
    // Scoon 2026-11-29: on the Forever tree (talentsforever.com, client 1.60) the old list held 13 points: Improved Wrath, Improved Moonfire and
    // Moonfury do not exist, so Vengeance (row 4) and Moonkin Form (row 7) never opened. 40 Balance (Moonkin Form) / 11 Restoration = 51.
    { "Starlight Wrath", 5 }, { "Genesis", 5 },                                                                    // Balance row 1: 10
    { "Moonglow", 3 }, { "Moon and Stars", 2 }, { "Nature's Majesty", 2 }, { "Nature's Reach", 2 },                // row 2: 19
    { "Nature's Splendor", 1 },                                                                                    // row 3: 20
    { "Insect Swarm", 1 }, { "Vengeance", 5 }, { "Improved Starfire", 2 },                                         // row 4: 28
    { "Nature's Grace", 1 }, { "Eclipse", 3 }, { "Overgrowth", 2 },                                                // row 5: 34
    { "Dreamstate", 5 },                                                                                           // row 6: 39
    { "Moonkin Form", 1 },                                                                                         // row 7: 40
    { "Heart of the Wild", 5 }, { "Nature's Focus", 3 },                                                           // Restoration row 1: 8
    { "Reflection", 3 },                                                                                           // row 2: 11
};
// Forever's feral tree names (damage_parity 147 talent list): no Feral Aggression, Improved Shred, Faerie Fire (Feral), Primal Fury or Improved Enrage.
// Forever launch data (hotfixes 2026_11_03_41) swaps spells between nodes: the Feral node that was Heart of the Wild (definition 134400)
// is Furor and the Restoration node that was Furor (134419) is Heart of the Wild; Reflection (134378) and Subtlety (134381) swap the same
// way; Berserk's node (134417) is Primal Bite, Primal Bite's (134410) is Lacerate. The builds name the new spells so that every node
// keeps the points it had, and the tiers below them still open.
constexpr TalentPick kDruidFeralCat[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 50 points (Shifting Power needs Predatory Discipline, which the list did not take; the rotation never casts Shifting Power, and Predatory Discipline keeps the energy a Ferocious Bite would spend on extra damage).
    { "Ferocity", 5 }, { "Furor", 5 },                                                                             // Feral row 1: 10
    { "Feral Instinct", 3 }, { "Feral Swiftness", 2 },                                                             // row 2: 15
    { "Shredding Attacks", 3 }, { "Savage Fury", 2 }, { "Sharpened Claws", 2 },                                    // row 3: 22
    { "Predatory Strikes", 3 }, { "Blood Frenzy", 2 }, { "Predatory Discipline", 1 },                              // row 4: 28
    { "Leader of the Pack", 1 },                                                                                   // row 5: 29
    { "Rend and Tear", 5 },                                                                                        // row 6: 34
    { "Primal Bite", 1 },                                                                                          // row 7: 35
    { "Heart of the Wild", 5 }, { "Nature's Focus", 5 },                                                           // Restoration row 1: 10
    { "Natural Shapeshifter", 3 }, { "Reflection", 3 },                                                            // row 2: 16
};
constexpr TalentPick kDruidFeralBear[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 45 points (Thick Hide, Sharpened Claws and Feral Instinct above their Forever ranks, Subtlety behind 10 Restoration points).
    { "Ferocity", 5 }, { "Furor", 5 },                                                                             // Feral row 1: 10
    { "Feral Instinct", 3 }, { "Thick Hide", 3 }, { "Feral Swiftness", 2 }, { "Brutal Impact", 2 },                // row 2: 20
    { "Savage Fury", 2 }, { "Feral Charge", 1 }, { "Sharpened Claws", 2 },                                         // row 3: 25
    { "Predatory Strikes", 3 }, { "Lacerate", 1 }, { "Blood Frenzy", 2 },                                          // row 4: 31
    { "Leader of the Pack", 1 }, { "Natural Instinct", 2 },                                                        // row 5: 34
    { "Natural Reaction", 5 },                                                                                     // row 6: 39
    { "Primal Bite", 1 },                                                                                          // row 7: 40
    { "Heart of the Wild", 5 },                                                                                    // Restoration row 1: 5
    { "Natural Shapeshifter", 3 }, { "Reflection", 3 },                                                            // row 2: 11
};
constexpr TalentPick kDruidRestoration[] = {
    // Scoon's DPS patch 2026-11-29: rebuilt row by row on the Forever trait tree (client data 70959 + the repack's hotfixes; row N opens
    // after 5*(N-1) points in that tab, a talent under an edge needs its parent in full). Old list: 41 points (Improved Wrath and Improved Moonfire are Starlight Wrath and Moon and Stars now (hotfixes), Reflection above its 3 ranks).
    { "Heart of the Wild", 5 },                                                                                    // Restoration row 1: 5
    { "Naturalist", 5 }, { "Reflection", 3 },                                                                      // row 2: 13
    { "Gift of Nature", 5 }, { "Subtlety", 3 }, { "Bloom", 1 },                                                    // row 3: 22
    { "Tranquil Spirit", 5 }, { "Improved Rejuvenation", 3 }, { "Swiftmend", 1 },                                  // row 4: 31
    { "Nature's Swiftness", 1 }, { "Living Spirit", 3 },                                                           // row 5: 35
    { "Improved Regrowth", 5 },                                                                                    // row 6: 40
    { "Wild Growth", 1 },                                                                                          // row 7: 41
    { "Nature's Focus", 5 },                                                                                       // row 1: 46
    { "Genesis", 5 },                                                                                              // Balance row 1: 5
};

// Class default first: it wins ties when a bot's talents fit several builds.
constexpr std::array<TalentBuild, 28> kBuilds = {{
    { CLASS_WARRIOR, 71,  kWarriorArms },
    { CLASS_WARRIOR, 72,  kWarriorFury },
    { CLASS_WARRIOR, 73,  kWarriorProtection },
    { CLASS_PALADIN, 70,  kPaladinRetribution },
    { CLASS_PALADIN, 65,  kPaladinHoly },
    { CLASS_PALADIN, 66,  kPaladinProtection },
    { CLASS_HUNTER,  254, kHunterMarksmanship },
    { CLASS_HUNTER,  253, kHunterBeastMastery },
    { CLASS_HUNTER,  255, kHunterSurvival },
    { CLASS_ROGUE,   260, kRogueCombat },
    { CLASS_ROGUE,   259, kRogueAssassination },
    { CLASS_ROGUE,   261, kRogueSubtlety },
    { CLASS_PRIEST,  257, kPriestHoly },
    { CLASS_PRIEST,  256, kPriestDiscipline },
    { CLASS_PRIEST,  258, kPriestShadow },
    { CLASS_SHAMAN,  263, kShamanEnhancement },
    { CLASS_SHAMAN,  262, kShamanElemental },
    { CLASS_SHAMAN,  264, kShamanRestoration },
    { CLASS_MAGE,    64,  kMageFrost },
    { CLASS_MAGE,    63,  kMageFire },
    { CLASS_MAGE,    62,  kMageArcane },
    { CLASS_WARLOCK, 265, kWarlockAffliction },
    { CLASS_WARLOCK, 266, kWarlockDemonology },
    { CLASS_WARLOCK, 267, kWarlockDestruction },
    { CLASS_DRUID,   102, kDruidBalance },
    { CLASS_DRUID,   103, kDruidFeralCat },
    { CLASS_DRUID,   104, kDruidFeralBear },
    { CLASS_DRUID,   105, kDruidRestoration },
}};

} // namespace

std::span<TalentBuild const> GetTalentBuilds()
{
    return kBuilds;
}

std::span<TalentPick const> GetTalentBuild(uint8 cls, uint32 spec)
{
    for (TalentBuild const& b : kBuilds)
        if (b.cls == cls && b.spec == spec)
            return b.picks;
    return {};
}

} // namespace Playerbot::Classic
