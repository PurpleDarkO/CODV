#pragma once
// MW2's Last Stand (perk 3, specialty_pistoldeath with its Pro, specialty_laststandoffhand), the host's half.
// A shot that would kill drops the player to the ground with the sidearm for 10 s instead (_damage.gsc
// PlayerLastStand / lastStandTimer( 10 )): crawling, the equipment still in hand (the Pro), any hit then the
// end (MW2's health 1). Not from a blast, a fire or a melee hit (mayDoLastStand: bullets and falls only).
//
// GTA kills a ped the moment its health runs out, so while the perk waits the player carries a reserve of GTA
// health under the bar: the bar's empty is GTA's 100 + kReserve, and going under it is the shot that would
// have killed. Damage past the whole reserve at once still kills (a blast's). Pure: tests/host_tests.cpp.
#include <algorithm>
#include <cstdint>

namespace laststand {

// The GTA health kept under the bar while the perk waits (GTA's people hit the player for well under it).
constexpr int kReserve = 150;
// MW2's lastStandTimer( 10, false ): the bleed-out.
constexpr std::uint32_t kBleedOutMs = 10000;
// Final Stand (the deathstreak, deathstreak_rules.h): lastStandTimer( 20, true ), then back up.
constexpr std::uint32_t kFinalStandMs = 20000;
// GTA's dead line (a player's health at or under it is dead) and MW2's health 1 on the ground.
constexpr int kDeadLine = 100;
constexpr int kDownHealth = kDeadLine + 1;

struct State {
    bool armed = false;   // the reserve is under the bar
    int baseMax = 0;      // GTA's max health before the reserve
    bool down = false;    // in last stand
    bool final = false;   // Final Stand's (no weapon; back up at the end)
    std::uint32_t since = 0;
};

// What the player is this frame.
struct Frame {
    bool perk = false;    // Last Stand picked
    bool finalStand = false; // Final Stand earned this life (it takes Last Stand's place)
    bool active = false;  // MW2 drives the player on foot (CODV on), alive
    bool dead = false;
    int health = 0, maxHealth = 0; // GTA's
    bool notShot = false; // the hit came from a blast, a fire or a melee (no last stand in MW2)
    std::uint32_t now = 0;
};

// What to do this frame: -1 leaves a value alone.
struct Action {
    int setMax = -1, setHealth = -1;
    bool goDown = false; // in last stand from now (the runtime's crawl and sidearm, MW2's splash)
    bool final = false;  // that last stand is Final Stand's
    bool getUp = false;  // out of it (the runtime's normal movement back)
};

// The reserve not counted: the health and max health the player has (the bar, MW2's health, the regen).
inline int Reserve(const State& s) { return s.armed ? kReserve : 0; }

inline Action Tick(State& s, const Frame& f) {
    Action a;
    if (f.dead) {
        // Dead (shot down, bled out, or past the whole reserve): the reserve goes with the life.
        if (s.armed) a.setMax = s.baseMax;
        a.getUp = s.down;
        s = State{};
        return a;
    }
    const bool perk = f.perk || f.finalStand;
    if (s.down) {
        if (s.final && f.now - s.since >= kFinalStandMs) {
            // Final Stand lived through: back up with the health of a new life.
            a.setHealth = s.baseMax;
            a.getUp = true;
            s = State{};
        } else if (!s.final && f.now - s.since >= kBleedOutMs) {
            a.setHealth = 0; // bled out
        } else if (!perk || !f.active) {
            // CODV off (or the perk dropped) on the ground: back up as GTA's player, with what was left.
            s.down = false;
            a.getUp = true;
        }
        return a;
    }
    if (!perk || !f.active) {
        if (s.armed) {
            a.setMax = s.baseMax;
            a.setHealth = std::clamp(f.health - kReserve, kDownHealth, s.baseMax);
            s.armed = false;
        }
        return a;
    }
    if (!s.armed) {
        s.armed = true;
        s.baseMax = f.maxHealth;
        a.setMax = f.maxHealth + kReserve;
        a.setHealth = f.health + kReserve;
        return a;
    }
    if (f.health > kDeadLine + kReserve) return a;
    // The shot that would have killed: down with the sidearm, MW2's health 1 (any hit now ends it); a blast's,
    // a fire's or a melee's kills, as in MW2.
    a.setMax = s.baseMax;
    s.armed = false;
    if (f.notShot) {
        a.setHealth = 0;
        return a;
    }
    a.setHealth = kDownHealth;
    a.goDown = true;
    a.final = f.finalStand;
    s.down = true;
    s.final = f.finalStand;
    s.since = f.now;
    return a;
}

} // namespace laststand
