#pragma once
// F5c: the killstreaks that act in GTA's world while the player keeps playing:
//
//   Attack Helicopter  a GTA Buzzard with a pilot on the player's side circles
//                      the player for 60 s and fires MW2's 20 mm bursts (40
//                      rounds, 1.5 s reload) at the hostile it sees, a new one
//                      every 0.5 s (_helicopter.gsc).
//   Sentry Gun         set down where the player looks; 90 s of MW2's bursts at
//                      hostiles within 1800 units, overheating after 8 s of fire
//                      (_autosentry.gsc); beeps before it goes.
//   Care Package       a red flare where the player aims, a crate dropped on it
//                      4 s later; standing at it, hold E for 0.5 s: MW2's odds
//                      give a killstreak or ammo (_airdrop.gsc).
//   Precision Airstrike after the target map: two jets 1.5..2.5 s apart, each
//                      bomb a fan of 12 blasts along their heading
//                      (_airstrike.gsc).
//   Harrier Strike     the airstrike's two jets, then a Hydra (GTA's Harrier) that hovers over the target
//                      for 45 s with 20 mm bursts and six rockets (_harrier.gsc).
//   Stealth Bomber     a bomber over the target along the picked heading, carpet bombing a long line
//                      (_airstrike.gsc doBomberStrike).
//   Pave Low           a heavy helicopter circling the player for 60 s, its two door miniguns firing
//                      bursts at hostiles (_helicopter.gsc "flares").
//   Emergency Airdrop  a cargo plane drops four crates on the marker, MW2's own odds (airdrop_mega).
//   Tactical Nuke      10 s countdown with MW2's ticks, the blast in slow
//                      motion, then every ped near the player dies and nearby
//                      vehicles blow up (_nuke.gsc). CODV keeps the player alive.
//
// None of them changes the wanted level, and their kills do not count towards
// the streak.
#include "host_util.h"
#include "killstreak_world.h"
#include "runtime_bridge.h"

#include <types.h>

#include <cstdint>
#include <vector>

namespace ksunits {

// Where a killstreak waits in the world, for MW2's HUD: an image (an MW2 HUD image stem) over it.
struct Marker {
    ksworld::V3 at;
    const char* image = "";
};

class Units {
public:
    // The care package (dropping or down) and the sentry gun, while they last.
    void Markers(std::vector<Marker>& out) const;
    void CallHelicopter(Ped player, util::LogFn log);
    void CallPaveLow(Ped player, util::LogFn log);
    void PlaceSentry(RuntimeBridge& runtime, Ped player, util::LogFn log);
    void DropCarePackage(Ped player, util::LogFn log);
    void EmergencyAirdrop(Ped player, util::LogFn log);
    // The strikes picked on the target map: MW2's Precision Airstrike, Harrier Strike and Stealth Bomber.
    enum class Strike { Precision, Harrier, Stealth };
    void Airstrike(RuntimeBridge& runtime, ksworld::V3 at, float heading, util::LogFn log, Strike kind = Strike::Precision);
    void Nuke(RuntimeBridge& runtime, util::LogFn log);
    // One frame; `give`: a care package's reward to hand to the runtime (0 none).
    void Tick(RuntimeBridge& runtime, Ped player, CvStreakView& view, std::uint32_t& give);
    void Stop();
    bool NukeInbound() const { return nuke_.on; }
    bool AtCrate() const;
    // A while after the nuke's blast no police are sent (the player may get away; the stars run out).
    bool PoliceGrace() const { return grace_; }
    // MW2's nuke kills its caller too (NukeKillsPlayer=1); CODV spares the player by default.
    void SetNukeKillsPlayer(bool on) { nukeKillsPlayer_ = on; }
    // The helicopter, the sentry, the airstrike's jets or the nuke is out (their kills are the player's;
    // the nuke's are counted before the streak starts over, CV_STREAK_NUKE_OVER).
    bool Attacking() const {
        return heli_.on || pave_.on || sentry_.on || strikePending_ || !jets_.empty() || harrier_.on || bomber_.on || nuke_.on;
    }

private:
    struct Heli {
        bool on = false, leaving = false;
        bool pave = false; // the Pave Low: door miniguns in bursts, not the chin gun
        // Each door's gun (left, right) finds its own target on its side.
        struct Door {
            Ped target = 0;
            std::uint32_t burst = 0, nextShot = 0, pauseUntil = 0;
        } doors[2];
        Vehicle vehicle = 0;
        Hash model = 0; // the Hunter, or the Buzzard
        Ped pilot = 0;
        int blip = 0;
        std::uint32_t until = 0, nextTarget = 0, nextShot = 0, reloadUntil = 0;
        std::uint32_t rounds = 0;
        Ped target = 0;
    };
    struct Sentry {
        bool on = false;
        Object base = 0, gun = 0;
        ksworld::V3 muzzle;
        std::uint32_t until = 0, nextShot = 0, pauseUntil = 0, heat = 0, lastBeep = 0;
        std::uint32_t burst = 0;
        bool overheated = false;
    };
    struct Crate {
        bool on = false, landed = false, dropped = false;
        ksworld::V3 at;
        Object object = 0;
        int blip = 0, flare = 0;
        std::uint32_t dropAt = 0, until = 0, holdSince = 0;
        std::uint32_t content = 0;
        bool reach = false; // the player is at it (E held opens it)
    };
    struct Jet {
        Vehicle vehicle = 0;
        ksworld::V3 from, to;
        std::uint32_t start = 0, flyMs = 0, bombAt = 0;
        int blasts = 0;
        std::uint32_t nextBlast = 0;
        bool bombed = false;
    };
    // The Harrier Strike's jet that stays over the target.
    struct Harrier {
        bool on = false, spawned = false, leaving = false;
        Vehicle vehicle = 0;
        Hash model = 0;
        int blip = 0;
        ksworld::V3 from, at;
        std::uint32_t spawnAt = 0, until = 0, nextTarget = 0, nextShot = 0, pauseUntil = 0, nextRocket = 0;
        int burst = 0, rockets = 0;
        Ped target = 0;
    };
    // A plane on a straight line (the Stealth Bomber, the Emergency Airdrop's cargo plane).
    struct Flyby {
        bool on = false;
        Vehicle vehicle = 0;
        Hash model = 0;
        ksworld::V3 from, to, target;
        float heading = 0.0f;
        std::uint32_t start = 0, flyMs = 0, nextBomb = 0;
        bool boom = false;
    };
    struct NukeState {
        bool on = false, blasted = false, killed = false;
        std::uint32_t start = 0;
        int ticks = 0;
        bool incoming = false;
    };
    // After the blast: the orange smoky sky, the smoke columns where it hit, a light orange tint and an
    // emptied city, for a minute and more, then back to the weather before.
    struct Aftermath {
        bool on = false, weatherBack = false;
        std::uint32_t start = 0;
        ksworld::V3 at{};
        const char* weather = nullptr; // the weather before the blast (nullptr: let GTA's cycle pick)
        int smoke[5] = {};
        bool smoked = false;
    };
    void TickAftermath();
    void EndAftermath();
    // The police's breather after the blast: no dispatch (cars, helicopters, SWAT, roadblocks) nor random cops.
    void Grace(bool on);
    bool grace_ = false;
    std::uint32_t graceUntil_ = 0;

    void TickHeli(Heli& h, Ped player);
    void TickHarrier(RuntimeBridge& runtime, Ped player);
    void TickBomber(RuntimeBridge& runtime);
    void TickCargo(RuntimeBridge& runtime);
    void FirePaveLow(Heli& h, ksworld::V3 at, Ped player);
    void EndHarrier();
    void TickSentry(RuntimeBridge& runtime, Ped player);
    void TickCrate(Crate& c, RuntimeBridge& runtime, Ped player, CvStreakView& view, std::uint32_t& give);
    void TickJets(RuntimeBridge& runtime);
    void TickNuke(RuntimeBridge& runtime, Ped player, CvStreakView& view);
    void EndHeli(Heli& h);
    void EndSentry();
    void EndCrate(Crate& c);
    void EndCrates();
    // A crate marked at `at`, falling `delayMs` from now, holding `content`.
    void MarkCrate(ksworld::V3 at, std::uint32_t delayMs, std::uint32_t content);

    util::LogFn log_ = nullptr;
    Heli heli_, pave_;
    Sentry sentry_;
    std::vector<Crate> crates_;
    Harrier harrier_;
    Flyby bomber_, cargo_;
    std::vector<Jet> jets_;
    ksworld::V3 strikeAt_;
    float strikeHeading_ = 0.0f;
    Hash jetModel_ = 0; // the airstrike's jet (the B-11, or the Lazer)
    std::uint32_t secondJetAt_ = 0;
    bool strikePending_ = false;
    NukeState nuke_;
    Aftermath after_;
    bool nukeKillsPlayer_ = false;
};

} // namespace ksunits
