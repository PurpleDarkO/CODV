#pragma once
// MW2's deathstreaks on GTA's player (deathstreak_rules.h): the run of deaths, MW2's splash when a life starts
// with one, Painkiller's tougher skin, Martyrdom's grenade, Copycat's stolen gun. Final Stand goes through
// last_stand.h (FinalStand()).
#include "host_util.h"
#include "runtime_bridge.h"

#include <types.h>

#include <atomic>
#include <cstdint>
#include <functional>

namespace deathstreak {

// Kills by the player since the last Tick (gunplay.cpp counts them as it reports them).
inline std::atomic<int> g_kills{0};

// What the host does for Copycat: the MW2 menu gun closest to GTA weapon `hash` (-1 none), and the primary for
// the coming life (a menu gun; -1 back to the class's).
struct Hooks {
    std::function<int(Hash)> gunFor;
    std::function<void(int)> primary;
};

// Script thread, every frame. `pick`: the class's deathstreak (deathstreak_rules.h); `on`: CODV's mode is on.
void Tick(RuntimeBridge& runtime, Ped player, int pick, bool on, std::uint32_t now, const Hooks& hooks, util::LogFn log);

// Final Stand earned for this life.
bool FinalStand();

} // namespace deathstreak
