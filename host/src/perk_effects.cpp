#include "perk_effects.h"

#include "killstreak_world.h"
#include "natives.h"
#include "perk_rules.h"

#include <windows.h>

#include <main.h>

namespace perkfx {
using gta::Call;

namespace {
constexpr float kDefaultSeeing = 60.0f; // GTA's usual seeing range, put back when a perk lets go

// GTA's explosives that lie in the world (MW2's bomb squad shows its C4, claymores and grenades).
const char* const kExplosives[] = {"w_ex_pe", "w_ex_apmine", "w_ex_grenadefrag", "w_ex_pipebomb", "w_ex_molotov",
                                   "w_ex_grenadesmoke"};

bool g_quiet = false;

void Seeing(Ped p, float range) { Call<void>(gta::SET_PED_SEEING_RANGE, p, range); }
} // namespace

void Tick(Ped player, bool on) {
    const bool alive = on && !Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE);
    const bool cold = alive && perks::g_picks[1] == perks::kColdBlooded;
    const bool ninja = alive && perks::g_picks[2] == perks::kNinja;
    const bool jam = alive && perks::g_picks[2] == perks::kScrambler;
    const bool sitrep = alive && perks::g_picks[2] == perks::kSitRep;

    const Player me = Call<Player>(gta::PLAYER_ID);
    if (ninja != g_quiet) {
        g_quiet = ninja;
        Call<void>(gta::SET_PLAYER_NOISE_MULTIPLIER, me, ninja ? 0.0f : 1.0f);
        Call<void>(gta::SET_PLAYER_SNEAKING_NOISE_MULTIPLIER, me, ninja ? 0.0f : 1.0f);
    }
    if (!alive) return;

    const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    if (cold || jam) {
        // Every few frames is enough: the hostiles round about.
        static int frame = 0;
        if (++frame % 15 == 0) {
            for (Ped p : ksworld::Hostiles(player, ksworld::Of(at), 300.0f, 64)) {
                const bool air = Call<BOOL>(gta::IS_PED_IN_ANY_HELI, p) || Call<BOOL>(gta::IS_PED_IN_ANY_PLANE, p);
                if (cold && air) {
                    Seeing(p, 0.0f);
                } else if (jam) {
                    const Vector3 q = Call<Vector3>(gta::GET_ENTITY_COORDS, p, FALSE);
                    const float dx = q.x - at.x, dy = q.y - at.y, dz = q.z - at.z;
                    Seeing(p, dx * dx + dy * dy + dz * dz > kJamRange * kJamRange ? kJamRange : kDefaultSeeing);
                }
            }
        }
    }
    if (sitrep) {
        for (const char* name : kExplosives) {
            const Hash model = util::Joaat(name);
            const Object o = Call<Object>(gta::GET_CLOSEST_OBJECT_OF_TYPE, at.x, at.y, at.z, kSitRepRange, model,
                                          FALSE, FALSE, FALSE);
            if (!o || !Call<BOOL>(gta::DOES_ENTITY_EXIST, o)) continue;
            const Vector3 e = Call<Vector3>(gta::GET_ENTITY_COORDS, o, FALSE);
            // An upside-down cone over it, MW2's bomb squad red.
            Call<void>(gta::DRAW_MARKER, 0, e.x, e.y, e.z + 0.6f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.3f, 0.3f,
                       0.3f, 230, 40, 40, 200, TRUE, TRUE, 2, FALSE, static_cast<const char*>(nullptr),
                       static_cast<const char*>(nullptr), FALSE);
        }
    }
}

} // namespace perkfx
