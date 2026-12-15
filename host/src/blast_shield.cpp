#include "blast_shield.h"

#include "natives.h"

#include <windows.h>

#include <main.h>

namespace blastshield {
using gta::Call;

namespace {
bool g_on = false;
int g_health = -1; // last frame's health
constexpr float kNear = 25.0f; // metres: an explosion this close is what hurt the player this frame
} // namespace

void Tick(RuntimeBridge& runtime, Ped player, bool equipped, bool toggle, util::LogFn log) {
    const bool dead = Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE) != FALSE;
    if (dead || !equipped) {
        g_on = false;
        g_health = -1;
        return;
    }
    if (toggle) {
        g_on = !g_on;
        runtime.PlayAlias(g_on ? "item_blast_shield_on" : "item_blast_shield_off");
        util::Logf(log, "CODV: blast shield %s", g_on ? "on" : "off");
    }
    const int hp = Call<int>(gta::GET_ENTITY_HEALTH, player);
    if (g_on && g_health >= 0 && hp < g_health) {
        const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
        if (Call<BOOL>(gta::IS_EXPLOSION_IN_SPHERE, -1, at.x, at.y, at.z, kNear)) {
            const int keep = Shielded(g_health, hp);
            Call<void>(gta::SET_ENTITY_HEALTH, player, keep, 0, 0);
            util::Logf(log, "CODV: blast shield: an explosion took %d, %d of it kept off", g_health - hp, keep - hp);
            g_health = keep;
            return;
        }
    }
    g_health = hp;
}

} // namespace blastshield
