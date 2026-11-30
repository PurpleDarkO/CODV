#pragma once
// MW2's Riot Shield against GTA's gunfire (shield_rules.h): the player bulletproof while the shield covers
// every armed hostile that can see them.
#include "runtime_bridge.h"

#include <types.h>

namespace shieldguard {

// Script thread, every frame. `where`: shield_rules.h's Where (kNone: the shield's proofing is taken off);
// `heading`: the player's GTA heading, degrees. A shot the shield stops (a covered shooter firing, as often
// as their aim lands) plays MW2's hit on it through `runtime`.
void Tick(RuntimeBridge& runtime, Ped player, int where, float heading);

} // namespace shieldguard
