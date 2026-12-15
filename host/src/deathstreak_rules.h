#pragma once
// MW2's deathstreaks (the class's perk4, perkTable's): deaths in a row without a kill earn the class's
// deathstreak for the next life. Copycat (specialty_copycat, 4 deaths): that life with the killer's gun (MW2
// steals the killer's class in the killcam; GTA's people carry a gun, not a class). Painkiller
// (specialty_combathigh, 3): hits land a third as hard for 10 s from the spawn. Martyrdom
// (specialty_grenadepulldeath, 4): a live grenade dropped where that life ends. Final Stand
// (specialty_finalstand, 4): the wound that would kill drops the player to the ground without a weapon, to get
// back up after it (last_stand.h). A kill ends the run of deaths. Pure: tests/host_tests.cpp.
#include <cstdint>

namespace deathstreak {

enum Pick : int { kNone = 0, kCopycat, kPainkiller, kMartyrdom, kFinalStand, kPicks = kFinalStand };

// The deaths in a row each takes (perkTable column 6).
constexpr int kDeaths[kPicks + 1] = {0, 4, 3, 4, 4};
// Painkiller: how long and how much of a hit still lands.
constexpr std::uint32_t kPainkillerMs = 10000;
constexpr float kPainkillerScale = 1.0f / 3.0f;
// Martyrdom: the dropped grenade's fuse.
constexpr std::uint32_t kMartyrdomFuseMs = 3000;

struct State {
    bool seen = false; // a frame seen (the first one's life is not a respawn)
    bool dead = false;
    int deaths = 0;    // in a row without a kill
    int active = kNone; // this life's deathstreak
    std::uint32_t painkillerUntil = 0;
};

struct Frame {
    int pick = kNone;   // the class's deathstreak
    bool on = false;    // CODV drives the player (MW2's rules apply)
    bool dead = false;
    int kills = 0;      // kills this frame
    std::uint32_t now = 0;
};

struct Action {
    int earned = kNone;        // this life starts with it (MW2's splash)
    bool painkillerOn = false, painkillerOff = false;
    bool martyrdom = false;    // drop the grenade where the player died
    bool copycat = false;      // take the killer's gun for the next life
    bool lifeOver = false;     // a deathstreak's life ended (undo what it changed)
};

inline Action Tick(State& s, const Frame& f) {
    Action a;
    if (f.kills > 0) s.deaths = 0;
    if (s.active == kPainkiller && s.painkillerUntil != 0 && (f.dead || static_cast<std::int32_t>(f.now - s.painkillerUntil) >= 0)) {
        s.painkillerUntil = 0;
        a.painkillerOff = true;
    }
    if (!s.seen) {
        s.seen = true;
        s.dead = f.dead;
        return a;
    }
    if (f.dead && !s.dead) {
        // The life ends: Martyrdom's grenade, Copycat's theft, one more death in the run (counted while CODV is on).
        a.martyrdom = f.on && s.active == kMartyrdom;
        a.lifeOver = s.active != kNone;
        if (f.on) ++s.deaths;
        // Copycat steals at the death that completes the run (MW2's killcam), for the life to come.
        a.copycat = f.on && f.pick == kCopycat && s.deaths >= kDeaths[kCopycat];
        s.active = kNone;
    } else if (!f.dead && s.dead) {
        // A new life: the deathstreak when the run is long enough.
        if (f.on && f.pick > kNone && f.pick <= kPicks && s.deaths >= kDeaths[f.pick]) {
            s.active = f.pick;
            a.earned = f.pick;
            if (f.pick == kPainkiller) {
                s.painkillerUntil = f.now + kPainkillerMs;
                if (s.painkillerUntil == 0) s.painkillerUntil = 1;
                a.painkillerOn = true;
            }
        }
    }
    s.dead = f.dead;
    return a;
}

} // namespace deathstreak
