#pragma once
// The Create-a-Class screen's pose: while it is open on foot, a camera in front of the player shows who poses
// with the gun the screen is on, MW2's menu over the world: the character with the gun's GTA stand-in, or MW2's
// soldier (drawn by the runtime where the player stands, the player hidden).
#include <types.h>

#include <cstdint>

namespace classpose {

// The pose starts: the camera set in front of the player, as it stands now.
void Begin(Ped player);
// Every frame while it lasts: the gun in the hands (`weapon`, a GTA weapon hash; 0 keeps the one held).
void Tick(Ped player, Hash weapon);
// Over: the camera gone (MW2's eye, or GTA's, takes the view back).
void End();
bool Active();
// MW2's soldier in the pose: where the player's feet are in the camera's view (D3D axes x right, y up, z forward,
// inches) and the camera's vertical field of view. False without the camera.
bool SoldierPlace(Ped player, float place[3], float& fovY);

} // namespace classpose
