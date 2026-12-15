#pragma once
// MW2's perks the host plays on GTA's side (the rest are MW2's own code in the runtime): Scavenger, Stopping
// Power with its Pro, Danger Close with its Pro (Last Stand: laststand_rules.h). MW2's numbers are _perks.gsc
// initPerkDvars'; pure, tested in tests/host_tests.cpp. Hardline is the runtime's (the killstreaks' counts);
// Scavenger's Pro, Bandolier, too.

namespace perks {

// The options' values per tier (CV_OPT_PERK1..3; 0 none), as the INI keeps them.
constexpr int kMarathon = 1, kSleightOfHand = 2, kScavenger = 3, kBling = 4, kOneManArmy = 5;           // perk 1
constexpr int kLightweight = 1, kStoppingPower = 2, kHardline = 3, kDangerClose = 4, kColdBlooded = 5; // perk 2
constexpr int kCommando = 1, kSteadyAim = 2, kLastStand = 3, kScrambler = 4, kNinja = 5, kSitRep = 6;  // perk 3
constexpr int kPicks[3] = {5, 5, 6};

// Bling (_class.gsc giveLoadout): without it, no second attachment on the primary or the secondary (CODV
// gives every perk its Pro, so Bling's covers the secondary too).
inline bool SecondAttachment(const int (&picks)[3]) { return picks[0] == kBling; }

// One Man Army (_perkfunctions.gsc giveOneManArmyClass): a class change takes 3 s with its Pro (6 without);
// CODV gives every perk its Pro.
constexpr float kOmaChangeSeconds = 3.0f;

// perk_bulletDamage: Stopping Power's bullets do 40% more; perk_armorPiercingDamage: its Pro, 40% more on
// vehicles. perk_explosiveDamage: Danger Close's explosives 40% more; perk_dangerClose: its Pro, the
// killstreaks' 100% more (cac_modified_damage).
constexpr float kBulletDamageMod = 0.40f;
constexpr float kArmorPiercingMod = 0.40f;
constexpr float kExplosiveDamageMod = 0.40f;
constexpr float kDangerCloseMod = 1.00f;

// The picks in play (main.cpp keeps them with the options).
inline int g_picks[3] = {0, 0, 0};

// A bullet's damage scale: on people with Stopping Power, on vehicles with its Pro.
inline float BulletScale(const int (&picks)[3], bool vehicle) {
    if (picks[1] != kStoppingPower) return 1.0f;
    return 1.0f + (vehicle ? kArmorPiercingMod : kBulletDamageMod);
}

// An explosion's damage scale: the player's own (grenades, C4, Claymores, missiles) with Danger Close, a
// killstreak's with its Pro.
inline float ExplosiveScale(const int (&picks)[3], bool killstreak) {
    if (picks[1] != kDangerClose) return 1.0f;
    return 1.0f + (killstreak ? kDangerCloseMod : kExplosiveDamageMod);
}

// Kills give MW2's Scavenger pack: the setting (on by default, CODV's) or the perk.
inline bool Scavenger(const int (&picks)[3], bool setting) { return setting || picks[0] == kScavenger; }

} // namespace perks
