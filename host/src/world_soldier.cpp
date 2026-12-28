#include "world_soldier.h"

#include "natives.h"

#include <windows.h>

#include <cmath>

#include <main.h>

namespace worldsoldier {
using gta::Call;

namespace {
float g_near = 0.15f, g_far = 10000.0f;
float g_plane[4] = {0, 1, 0, 0};
float g_feet[3] = {0, 0, 0};
bool g_logged = false;
ULONGLONG g_wantedSince = 0; // wanted and not shown since (0: shown, or not wanted)
} // namespace

namespace {
// `view` as the runtime takes it, and what the renderer needs of it (the ground under him, GTA's clip planes).
CvWorldSoldier Placed(const View& view) {
    CvWorldSoldier s{};
    s.size = sizeof(s);
    ModelToView(view.feet, view.heading, 0.0f, view.cam, view.rot, s.model_to_view, view.tilt, view.roll);
    s.fov_y = view.fovY;
    // His up (the model's z column) and his feet (the origin) in view space: the ground's plane.
    const float* m = s.model_to_view;
    const float up[3] = {m[2], m[6], m[10]};
    const float len = std::sqrt(up[0] * up[0] + up[1] * up[1] + up[2] * up[2]);
    if (len > 0.0f) {
        for (int a = 0; a < 3; ++a) g_plane[a] = up[a] / len;
        g_plane[3] = g_plane[0] * m[3] + g_plane[1] * m[7] + g_plane[2] * m[11];
        g_feet[0] = m[3], g_feet[1] = m[7], g_feet[2] = m[11];
    }
    g_near = Call<float>(gta::GET_FINAL_RENDERED_CAM_NEAR_CLIP);
    g_far = Call<float>(gta::GET_FINAL_RENDERED_CAM_FAR_CLIP);
    s.on = 1;
    return s;
}
} // namespace

bool Replay(RuntimeBridge& runtime, const View& view, unsigned msAgo) { return runtime.SoldierReplay(msAgo, Placed(view)); }

bool Tick(RuntimeBridge& runtime, const View* view, util::LogFn log) {
    CvWorldSoldier s{};
    s.size = sizeof(s);
    if (view) s = Placed(*view);
    const bool want = view != nullptr;
    const bool shown = runtime.WorldSoldier(s);
    if (shown && !g_logged) {
        util::Logf(log, "CODV: MW2's soldier in third person (camera clip %.2f..%.0f m)", g_near, g_far);
        g_logged = true;
    }
    const ULONGLONG now = GetTickCount64();
    if (!want || shown) {
        g_wantedSince = 0;
    } else if (!g_wantedSince) {
        g_wantedSince = now;
    }
    return shown;
}

bool Failing() {
    // Wanted for a second and never shown (his models missing): GTA's character stands there instead.
    return g_wantedSince && GetTickCount64() - g_wantedSince > 1000;
}

void Feet(float out[3]) {
    for (int a = 0; a < 3; ++a) out[a] = g_feet[a];
}

void Plane(float out[4]) {
    for (int a = 0; a < 4; ++a) out[a] = g_plane[a];
}

void Clip(float& nearM, float& farM) {
    nearM = g_near;
    farM = g_far;
}

} // namespace worldsoldier
