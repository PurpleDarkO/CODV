#include "shield.h"

#include "natives.h"
#include "shield_rules.h"

#include <main.h>

#include <cstdint>
#include <vector>

namespace shieldguard {
using gta::Call;

namespace {
constexpr float kThreatRange = 120.0f;   // metres: GTA's guns reach about this far at the player
constexpr int kArmedGuns = 4;            // IS_PED_ARMED: guns
constexpr int kLosMapAndObjects = 17;    // HAS_ENTITY_CLEAR_LOS_TO_ENTITY trace flags
constexpr int kPedCop = 6, kPedSwat = 27, kPedArmy = 29;
bool g_proof = false; // the bulletproofing this module put on (taken off by it only)
std::uint32_t g_rng = 0x9E3779B9u;

// 0..99, for a shooter's aim (GTA's accuracy) on the shots the shield takes.
int Roll() {
    g_rng ^= g_rng << 13, g_rng ^= g_rng >> 17, g_rng ^= g_rng << 5;
    return static_cast<int>(g_rng % 100u);
}

void Proof(Ped player, bool on) {
    if (on == g_proof) return;
    g_proof = on;
    Call<void>(gta::SET_ENTITY_PROOFS, player, on ? TRUE : FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE, FALSE);
}

// A ped that would shoot the player now: armed with a gun, alive, near, fighting the player (or the police
// while the player is wanted), and with a clear line of sight to them.
bool Threat(Ped p, Ped player, const Vector3& at, bool wanted) {
    if (p == player || Call<BOOL>(gta::IS_PED_A_PLAYER, p) || Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, p, TRUE)) return false;
    if (!Call<BOOL>(gta::IS_PED_ARMED, p, kArmedGuns)) return false;
    const Vector3 v = Call<Vector3>(gta::GET_ENTITY_COORDS, p, FALSE);
    const float dx = v.x - at.x, dy = v.y - at.y, dz = v.z - at.z;
    if (dx * dx + dy * dy + dz * dz > kThreatRange * kThreatRange) return false;
    const int type = Call<int>(gta::GET_PED_TYPE, p);
    const bool police = type == kPedCop || type == kPedSwat || type == kPedArmy;
    if (!Call<BOOL>(gta::IS_PED_IN_COMBAT, p, player) && !(wanted && police)) return false;
    return Call<BOOL>(gta::HAS_ENTITY_CLEAR_LOS_TO_ENTITY, p, player, kLosMapAndObjects) != FALSE;
}
} // namespace

void Tick(RuntimeBridge& runtime, Ped player, int where, float heading) {
    if (where == shield::kNone) {
        Proof(player, false);
        return;
    }
    const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    const bool wanted = Call<int>(gta::GET_PLAYER_WANTED_LEVEL, Call<Player>(gta::PLAYER_ID)) > 0;
    static int peds[1024];
    const int n = worldGetAllPeds(peds, 1024);
    std::vector<float> from;
    int hits = 0; // threats firing this frame whose shot lands (GTA's accuracy)
    for (int i = 0; i < n; ++i) {
        if (!Threat(peds[i], player, at, wanted)) continue;
        const Vector3 v = Call<Vector3>(gta::GET_ENTITY_COORDS, peds[i], FALSE);
        from.push_back(v.x);
        from.push_back(v.y);
        if (Call<BOOL>(gta::IS_PED_SHOOTING, peds[i]) && Roll() < Call<int>(gta::GET_PED_ACCURACY, peds[i])) ++hits;
    }
    const float a[2] = {at.x, at.y};
    const bool covered = shield::CoversAll(where, heading, a, reinterpret_cast<const float (*)[2]>(from.data()),
                                           static_cast<int>(from.size() / 2));
    Proof(player, covered);
    // The shots it stopped: MW2's bullet on the shield (the effect in first person with it in hand, the sound).
    if (covered)
        for (int k = 0; k < hits && k < 3; ++k) runtime.ShieldHit();
}

} // namespace shieldguard
