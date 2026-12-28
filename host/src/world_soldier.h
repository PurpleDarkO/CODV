#pragma once
// MW2's soldier in the world (third person): GTA's ped hidden, MW2's soldier (his body, head and the gun in hand
// as the class dresses it, posed by MW2's third-person animation) drawn in its place by the view model's
// renderer, behind what GTA's scene puts in front of him (depth_probe.h). The runtime poses him
// (cv_mw2_world_soldier); this places him in the camera's view every frame.
#include "host_util.h"
#include "runtime_bridge.h"

#include <types.h>

namespace worldsoldier {

// Script thread, every frame after the MW2 step. `view`: MW2's third person this frame with the soldier wanted
// (ThirdPersonModel=1; null: not). Returns true when he is shown. The ped's visibility is the MW2 driver's
// (Driver::SetWorldBody).
struct View {
    float feet[3];  // the player's feet, GTA world (metres)
    float heading;  // degrees
    float cam[3];   // the camera
    float rot[3];   // its pitch, roll, heading (degrees)
    float fovY;     // its vertical FOV (degrees)
    float tilt;     // prone: degrees his body pitches along the ground (nose up positive)
    float roll;     // prone: degrees his left side rises with the ground
};
bool Tick(RuntimeBridge& runtime, const View* view, util::LogFn log);
// The killcam's: him as he was `msAgo` (cv_mw2_soldier_replay), placed the same way. Returns true when he is shown.
bool Replay(RuntimeBridge& runtime, const View& view, unsigned msAgo);

// Wanted for a while and not shown: the ped should show instead (Driver::SetWorldBody).
bool Failing();

// The ground under him this frame in the camera's view space (inches: xyz his up, w its distance from the eye
// along it), for his own shadow.
void Plane(float out[4]);
// His feet in the camera's view space (inches).
void Feet(float out[3]);

// SoldierShadow=1 (default): his own shadow drawn (a shadow map from the sun over GTA's depth).
inline bool g_ownShadow = true;

// The camera's clip planes this frame (metres): GTA's depth is read against them.
void Clip(float& nearM, float& farM);

// Pure: his model space (MW2's: inches, x forward, y left, z up, feet at the origin) to the camera's D3D view
// space (inches: x right, y up, z forward), 3x4 row-major. The ped at `pos` turned `heading` degrees (GTA's: 0
// north, counter-clockwise), its feet `pedOffset` below; the camera at `cam` with GTA's rotation `rot` (degrees:
// x pitch, z heading; roll left out).
// (world_soldier_math.h)

} // namespace worldsoldier

#include "world_soldier_math.h"
