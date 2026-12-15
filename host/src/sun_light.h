#pragma once
// GTA's sun on MW2's models (ViewmodelLight=2): the key light comes from the sun's side of the camera, and goes
// out when something stands between the player and the sun (the ped in a building's, a tree's or a car's shade),
// so the gun in first person and MW2's soldier in third person sit in the light GTA's scene has around them.
#include "sun_light_math.h"

#include <types.h>

namespace sunlight {

struct Sun {
    float view[3] = {0.35f, 0.8f, -0.45f}; // to the light, the camera's view space
    float lit = 1.0f;                      // 1 in the sun, down to kShade in the shade (eased)
};

// Script thread, every frame: the sun for the rendered camera this frame, around the player.
Sun Tick(Ped player);

} // namespace sunlight
