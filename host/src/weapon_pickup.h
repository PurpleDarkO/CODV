#pragma once
// MW2's weapon swap: a fallen enemy's gun picked up for the one in hand (MW2's "hold to swap" for a dropped
// weapon). GTA's peds carry GTA's guns: the one an enemy held when he fell becomes the MW2 gun CODV pairs with
// it (CvWeaponInfo::gta_hash), offered while the player stands by his body; F held swaps it in for the class's
// primary, bare of attachments, for the rest of this life.
#include "host_util.h"
#include "runtime_bridge.h"

#include <types.h>

#include <vector>

namespace pickup {

// Script thread, every frame. `active`: MW2 drives the player on foot (no menu). `asked`: F was held for the
// swap (Driver::TakePickup). Returns whether a gun is within reach (Driver::SetPickupNear); shows its prompt.
bool Tick(RuntimeBridge& runtime, Ped player, bool active, bool asked, const std::vector<CvWeaponInfo>& guns,
          int classPrimary, const int classAttach[2], util::LogFn log);

} // namespace pickup
