#pragma once
// MW2's Tactical Insertion (the class's equipment, on the frag button): a flare set down at the player's feet,
// one a life; the next life starts at it instead of where GTA would put the player, and the flare is spent.
#include "host_util.h"

#include <types.h>

namespace insertion {

// Script thread, every frame. `equipped`: the class carries it; `place`: the frag button pressed this frame
// (MW2 driving the player on foot). Places, keeps alight and uses the flare.
void Tick(Ped player, bool equipped, bool place, util::LogFn log);

// Drops a placed flare (CODV off, the class changed).
void Clear();

} // namespace insertion
