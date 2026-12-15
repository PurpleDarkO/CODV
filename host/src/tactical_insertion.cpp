#include "tactical_insertion.h"

#include "killstreak_world.h"
#include "natives.h"

#include <windows.h>

#include <main.h>

namespace insertion {
using gta::Call;

namespace {
constexpr Hash kFlareModel = util::Joaat("w_am_flare"); // GTA's flare (the nearest to MW2's mil_emergency_flare_mp)
Object g_flare = 0;
int g_fx = 0;
Vector3 g_at{};
bool g_placed = false; // a flare down for the next life
bool g_spent = false;  // this life's flare is down (one a life)
bool g_dead = false;

void Drop() {
    if (g_fx) Call<void>(gta::STOP_PARTICLE_FX_LOOPED, g_fx, FALSE);
    g_fx = 0;
    if (g_flare && Call<BOOL>(gta::DOES_ENTITY_EXIST, g_flare)) Call<void>(gta::DELETE_OBJECT, &g_flare);
    g_flare = 0;
    g_placed = false;
}

void Light() {
    if (g_fx || !g_placed || !ksworld::Ptfx("core")) return;
    Call<void>(gta::USE_PARTICLE_FX_ASSET, "core");
    g_fx = Call<int>(gta::START_PARTICLE_FX_LOOPED_AT_COORD, "exp_grd_flare", g_at.x, g_at.y, g_at.z, 0.0f, 0.0f, 0.0f,
                     0.6f, FALSE, FALSE, FALSE, FALSE);
    // MW2 shows its owner the green glow (_perks.gsc: misc/flare_ambient_green).
    if (g_fx) Call<void>(gta::SET_PARTICLE_FX_LOOPED_COLOUR, g_fx, 0.1f, 1.0f, 0.2f, FALSE);
}
} // namespace

void Clear() {
    Drop();
    g_spent = false;
}

void Tick(Ped player, bool equipped, bool place, util::LogFn log) {
    const bool dead = Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE) != FALSE;
    if (dead) {
        g_dead = true;
        return;
    }
    if (g_dead) {
        // A new life: at the flare, which is spent.
        g_dead = false;
        g_spent = false;
        if (g_placed) {
            Call<void>(gta::SET_ENTITY_COORDS, player, g_at.x, g_at.y, g_at.z + 0.5f, FALSE, FALSE, FALSE, FALSE);
            util::Logf(log, "CODV: tactical insertion: the new life starts at the flare (%.1f %.1f %.1f)", g_at.x, g_at.y,
                       g_at.z);
            Drop();
        }
    }
    if (!equipped) {
        if (g_placed) Drop();
        return;
    }
    Light();
    if (!place || g_spent) return;
    if (!ksworld::Model(kFlareModel)) return;
    Drop();
    const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    float ground = at.z - 1.0f;
    Call<BOOL>(gta::GET_GROUND_Z_FOR_3D_COORD, at.x, at.y, at.z + 0.5f, &ground, FALSE, FALSE);
    g_at = at; // Vector3 carries padding words: set its fields, not an initializer list
    g_at.z = ground;
    g_flare = Call<Object>(gta::CREATE_OBJECT_NO_OFFSET, kFlareModel, g_at.x, g_at.y, g_at.z, FALSE, FALSE, FALSE, 0);
    if (g_flare) {
        Call<void>(gta::SET_ENTITY_COLLISION, g_flare, FALSE, FALSE);
        Call<void>(gta::FREEZE_ENTITY_POSITION, g_flare, TRUE);
    }
    g_placed = true;
    g_spent = true;
    Light();
    util::Logf(log, "CODV: tactical insertion: a flare down (%.1f %.1f %.1f)", g_at.x, g_at.y, g_at.z);
}

} // namespace insertion
