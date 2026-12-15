#pragma once
// MW2's Last Stand on GTA's player (laststand_rules.h): the reserve of health under the bar while the perk
// waits, the fall to the ground with the sidearm (the runtime's crawl, CV_OPT_LAST_STAND), MW2's splash and
// sound, the bleed-out.
#include "host_util.h"
#include "runtime_bridge.h"

#include <types.h>

#include <cstdint>

namespace laststand {

// Script thread, every frame, before anything reads the player's health. `perk`: Last Stand picked;
// `finalStand`: Final Stand earned this life (the deathstreak); `active`: MW2 drives the player on foot (CODV on).
void Tick(RuntimeBridge& runtime, Ped player, bool perk, bool finalStand, bool active, std::uint32_t now, util::LogFn log);

// The GTA health under the bar now (0 without the reserve): what the bar, MW2's health and the regen leave out.
int Reserve();
// On the ground in last stand (no regen: MW2's health 1 until the end).
bool Down();

} // namespace laststand
