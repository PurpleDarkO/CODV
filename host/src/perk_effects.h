#pragma once
// The MW2 perks that act on GTA's side of the game, each from MW2's scripts, adapted where GTA has no
// counterpart (each says so):
//   One Man Army (_perkfunctions.gsc giveOneManArmyClass): a class picked mid-life comes in after the bag's
//     change time (3 s with its Pro), the bag sound playing and the gun down. Without it, a class picked
//     mid-life waits for the next life (_class.gsc: the change applies at spawn), but for the first seconds of
//     a life (MW2's grace period, as _menus.gsc allows the change on the spot).
//   Cold-Blooded (_helicopter.gsc / _harrier.gsc / _tank.gsc skip specialty_coldblooded): the enemy's air and
//     ground support do not target you. GTA: hostile helicopter and plane crews cannot see you.
//   Ninja (specialty_heartbreaker, Pro specialty_quieter): invisible to the heartbeat sensor, silent steps.
//     GTA: the player makes no noise for the peds to hear.
//   Scrambler (specialty_localjammer, _perkfunctions.gsc setLocalJammer: RadarJamOn): jams enemy radar near
//     you. GTA has no enemy radar; adaptation: hostile peds cannot spot you from beyond kJamRange.
//   SitRep (specialty_detectexplosive, _weapons.gsc bombSquad models): enemy explosives show through walls.
//     GTA: explosives lying within kSitRepRange get a marker over them.
#include "host_util.h"
#include "perk_change.h"
#include "runtime_bridge.h"

#include <types.h>

namespace perkfx {

inline constexpr float kJamRange = 30.0f;    // metres (MW2's jammer's reach on the minimap, about this)
inline constexpr float kSitRepRange = 40.0f; // metres

// Script thread, every frame: Cold-Blooded, Ninja, Scrambler, SitRep for the picks (perk_rules.h g_picks).
void Tick(Ped player, bool on);

} // namespace perkfx
