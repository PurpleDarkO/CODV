#pragma once
// MW2's Blast Shield (the class's equipment, on the frag button), as maps/mp/perks/_perkfunctions.gsc has it:
// the button puts it on and takes it off (item_blast_shield_on / _off), and while it is on, explosions do
// level.blastShieldMod of their damage (_perks.gsc: perk_blastShield, 45 percent). Off at the start of a life.
#include "blast_shield_rules.h"
#include "host_util.h"
#include "runtime_bridge.h"

#include <types.h>

namespace blastshield {

// Script thread, every frame. `equipped`: the class carries it; `toggle`: the frag button pressed this frame
// (MW2 driving the player on foot).
void Tick(RuntimeBridge& runtime, Ped player, bool equipped, bool toggle, util::LogFn log);

} // namespace blastshield
