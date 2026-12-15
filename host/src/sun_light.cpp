#include "sun_light.h"

#include "natives.h"

#include <windows.h>

#include <main.h>

namespace sunlight {
using gta::Call;

namespace {
constexpr float kShade = 0.3f;   // the key light left in the shade (the sky still lights him)
constexpr float kReach = 150.0f; // metres towards the sun a blocker is looked for
constexpr int kEvery = 4;        // frames between the looks (the light eases between them)
int g_frame = 0;
float g_target = 1.0f, g_lit = 1.0f;
} // namespace

Sun Tick(Ped player) {
    Sun out;
    const int hours = Call<int>(gta::GET_CLOCK_HOURS), minutes = Call<int>(gta::GET_CLOCK_MINUTES);
    float w[3];
    Direction(hours, minutes, w);
    const Vector3 rot = Call<Vector3>(gta::GET_FINAL_RENDERED_CAM_ROT, 2);
    const float r[3] = {rot.x, rot.y, rot.z};
    ToView(w, r, out.view);
    // The shade: a line from the chest (and then the head) towards the sun, the player left out.
    if (++g_frame >= kEvery) {
        g_frame = 0;
        bool blocked = true;
        for (const float up : {0.2f, 0.7f}) {
            const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
            const float a[3] = {at.x, at.y, at.z + up};
            const int test = Call<int>(gta::START_EXPENSIVE_SYNCHRONOUS_SHAPE_TEST_LOS_PROBE, a[0], a[1], a[2],
                                       a[0] + w[0] * kReach, a[1] + w[1] * kReach, a[2] + w[2] * kReach,
                                       1 | 2 | 16 | 256, player, 7);
            BOOL hit = FALSE;
            Vector3 end{}, normal{};
            Entity entity = 0;
            Call<int>(gta::GET_SHAPE_TEST_RESULT, test, &hit, &end, &normal, &entity);
            if (!hit) {
                blocked = false; // the chest or the head in the sun is enough
                break;
            }
        }
        g_target = blocked ? kShade : 1.0f;
    }
    const float k = std::min(1.0f, Call<float>(gta::GET_FRAME_TIME) * 6.0f);
    g_lit += (g_target - g_lit) * k;
    out.lit = g_lit;
    return out;
}

} // namespace sunlight
