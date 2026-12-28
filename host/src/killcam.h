#pragma once
// MW2's killcam (killcam_rules.h: _killcam.gsc's times), and MW2's death animation for the player.
//
// GTA has nothing to play back, so CODV records: twenty times a second (MW2 archives its own at the server's
// rate) where the characters and moving vehicles around the player are, every bone of theirs, who fires, and the
// player's feet; the runtime keeps MW2's soldier as he was posed. When the player dies:
//
//   * MW2's soldier plays MW2's death animation in his place (DeathAnimation; on foot and on the ground: in the
//     air, in water or in a vehicle GTA's own body falls);
//   * after 1.5 s the last 5 s (and the 2 s after the death) play from the killer's eyes, with MW2's bars,
//     title, timer and message; use (E, D-pad right) skips it. The characters are copies wearing the recorded
//     bones, the vehicles are GTA's own put back where they were, then returned.
//
// GTA adaptations: its hospital respawn waits for the killcam to end; the killer's view holds GTA's gun and arms
// (MW2 draws the killer's view model, which GTA's people have none of); breakage and bodies stay as they are now.
// No killcam without a killer (a fall, his own blast), as in MW2, nor in a story mission (its fail screen).
#include "host_util.h"
#include "runtime_bridge.h"
#include "world_soldier.h"

#include <types.h>

namespace killcam {

struct Frame {
    bool killcam = true;   // Killcam
    bool deathAnim = true; // DeathAnimation
    bool on = false;       // CODV is on in Free Roam (no story mission): records, and takes the player's death
    const CvMoveOutput* move = nullptr; // MW2's player this frame (null: GTA has him)
    float tilt = 0, roll = 0;           // prone on a slope (Driver)
    bool shot = false;                  // the player fired
    float fov = 50.0f;                  // the lens, vertical degrees
    float dt = 0.0f;                    // seconds
};

// Script thread, every frame, before CODV lets go of a dead player.
void Tick(RuntimeBridge& runtime, Ped player, const Frame& f, util::LogFn log);
// The player is dead and CODV shows something of it (the death animation, the killcam).
bool Active();
// While Active: MW2's soldier, and how long ago he was as he shows now (false: GTA's body shows).
bool Soldier(worldsoldier::View& view, unsigned& msAgo);
// While the killcam plays: MW2's HUD for it.
bool Hud(CvStreakView& view);
// Everything back (the DLL unloads).
void Stop(util::LogFn log);
std::string Status();

} // namespace killcam
