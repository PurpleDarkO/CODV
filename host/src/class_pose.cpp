#include "class_pose.h"

#include "natives.h"

#include <main.h>

#include <cmath>

namespace classpose {
using gta::Call;

namespace {
int g_cam = 0;
Vector3 g_at{};
float g_heading = 0.0f, g_pitch = 0.0f;
// The camera: this far in front of the player and this high over its root (about the chest), looking at it.
constexpr float kAhead = 2.6f, kHeight = 0.35f, kLookHeight = 0.15f;
constexpr float kFov = 42.0f;
// GTA's ammo for a stand-in the player lacks (shown, never fired).
constexpr int kStandInAmmo = 1;
} // namespace

bool Active() { return g_cam != 0; }

void Begin(Ped player) {
    if (g_cam) return;
    const Vector3 at = Call<Vector3>(gta::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS, player, 0.0f, kAhead, kHeight);
    const float heading = Call<float>(gta::GET_ENTITY_HEADING, player) + 180.0f;
    const float pitch = std::atan2(kLookHeight - kHeight, kAhead) * 57.29578f;
    g_at = at, g_heading = heading, g_pitch = pitch;
    g_cam = Call<int>(gta::CREATE_CAM_WITH_PARAMS, "DEFAULT_SCRIPTED_CAMERA", at.x, at.y, at.z, pitch, 0.0f, heading, kFov,
                      FALSE, 2);
    Call<void>(gta::SET_CAM_ACTIVE, g_cam, TRUE);
    Call<void>(gta::RENDER_SCRIPT_CAMS, TRUE, FALSE, 0, TRUE, FALSE, 0);
}

void Tick(Ped player, Hash weapon) {
    if (!g_cam || !weapon) return;
    if (Call<Hash>(gta::GET_SELECTED_PED_WEAPON, player) == weapon) return;
    if (!Call<BOOL>(gta::HAS_PED_GOT_WEAPON, player, weapon, FALSE))
        Call<void>(gta::GIVE_WEAPON_TO_PED, player, weapon, kStandInAmmo, FALSE, FALSE);
    Call<void>(gta::SET_CURRENT_PED_WEAPON, player, weapon, TRUE);
}

bool SoldierPlace(Ped player, float place[3], float& fovY) {
    if (!g_cam) return false;
    Vector3 feet = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    feet.z -= Call<float>(gta::GET_ENTITY_HEIGHT_ABOVE_GROUND, player);
    // GTA's camera axes for (pitch, 0, heading): forward, right, up.
    const float h = g_heading * 0.01745329f, p = g_pitch * 0.01745329f;
    const float f[3] = {-std::sin(h) * std::cos(p), std::cos(h) * std::cos(p), std::sin(p)};
    const float r[3] = {std::cos(h), std::sin(h), 0.0f};
    const float u[3] = {std::sin(h) * std::sin(p), -std::cos(h) * std::sin(p), std::cos(p)};
    const float d[3] = {feet.x - g_at.x, feet.y - g_at.y, feet.z - g_at.z};
    constexpr float kInches = 39.3701f;
    place[0] = (d[0] * r[0] + d[1] * r[1] + d[2] * r[2]) * kInches;
    place[1] = (d[0] * u[0] + d[1] * u[1] + d[2] * u[2]) * kInches;
    place[2] = (d[0] * f[0] + d[1] * f[1] + d[2] * f[2]) * kInches;
    fovY = kFov;
    return true;
}

void End() {
    if (!g_cam) return;
    Call<void>(gta::SET_CAM_ACTIVE, g_cam, FALSE);
    Call<void>(gta::DESTROY_CAM, g_cam, FALSE);
    g_cam = 0;
}

} // namespace classpose
