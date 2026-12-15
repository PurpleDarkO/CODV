#include "weapon_pickup.h"

#include "hud.h"
#include "natives.h"

#include <windows.h>

#include <main.h>

#include <cstdio>
#include <cstring>
#include <map>

namespace pickup {
using gta::Call;

namespace {
constexpr float kReach = 2.0f;     // metres from the body
constexpr DWORD kScanMs = 250;     // how often the living peds' guns are noted
std::map<Ped, Hash> g_held;        // each ped's gun while alive (a dead ped has let go of it)
std::map<Ped, bool> g_taken;       // bodies whose gun was picked up
DWORD g_scanAt = 0;
bool g_swapped = false;            // the primary is a picked-up gun (until death)
int g_offer = -1;                  // the menu gun offered this frame

int GunFor(const std::vector<CvWeaponInfo>& guns, Hash weapon) {
    for (std::size_t i = 0; i < guns.size(); ++i)
        if (static_cast<Hash>(guns[i].gta_hash) == weapon) return static_cast<int>(i);
    return -1;
}

void SetPrimary(RuntimeBridge& runtime, int gun, const int attach[2], bool bare) {
    for (int i = 0; i < 2; ++i)
        runtime.SetOption(i == 0 ? CV_OPT_MW2_ATTACH_PRIMARY_1 : CV_OPT_MW2_ATTACH_PRIMARY_2,
                          bare ? 0.0f : static_cast<float>(attach[i]));
    if (gun >= 0) runtime.SetOption(CV_OPT_MW2_PRIMARY, static_cast<float>(gun));
}
} // namespace

bool Tick(RuntimeBridge& runtime, Ped player, bool active, bool asked, const std::vector<CvWeaponInfo>& guns,
          int classPrimary, const int classAttach[2], util::LogFn log) {
    // A life over: the class's own primary back.
    if (Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE)) {
        if (g_swapped) {
            SetPrimary(runtime, classPrimary, classAttach, false);
            g_swapped = false;
            util::Logf(log, "CODV: weapon swap: the class's primary back");
        }
        return false;
    }
    if (!active) return false;
    const DWORD now = GetTickCount();
    const Vector3 me = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    Ped peds[512];
    int n = 0;
    if (now - g_scanAt >= kScanMs) {
        g_scanAt = now;
        n = worldGetAllPeds(peds, 512);
        std::map<Ped, Hash> held;
        for (int i = 0; i < n; ++i) {
            const Ped p = peds[i];
            if (p == player || Call<BOOL>(gta::IS_PED_A_PLAYER, p)) continue;
            if (!Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, p, TRUE)) {
                const Hash w = Call<Hash>(gta::GET_SELECTED_PED_WEAPON, p);
                if (GunFor(guns, w) >= 0) held[p] = w;
            } else if (auto it = g_held.find(p); it != g_held.end()) {
                held[p] = it->second; // fallen: keeps what he held
            }
        }
        g_held.swap(held);
        for (auto it = g_taken.begin(); it != g_taken.end();)
            it = g_held.count(it->first) ? std::next(it) : g_taken.erase(it);
    }
    // The nearest fallen body with a gun CODV has, not yet taken.
    g_offer = -1;
    Ped body = 0;
    float best = kReach * kReach;
    for (const auto& [p, w] : g_held) {
        if (g_taken.count(p) || !Call<BOOL>(gta::DOES_ENTITY_EXIST, p) || !Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, p, TRUE))
            continue;
        const Vector3 at = Call<Vector3>(gta::GET_ENTITY_COORDS, p, FALSE);
        const float dx = at.x - me.x, dy = at.y - me.y, dz = at.z - me.z;
        const float d = dx * dx + dy * dy + dz * dz;
        if (d < best) best = d, body = p, g_offer = GunFor(guns, w);
    }
    if (g_offer < 0) return false;
    if (asked) {
        SetPrimary(runtime, g_offer, classAttach, true);
        g_swapped = true;
        g_taken[body] = true;
        util::Logf(log, "CODV: weapon swap: %s picked up", guns[static_cast<std::size_t>(g_offer)].name);
        return false;
    }
    char text[96];
    std::snprintf(text, sizeof(text), "Hold F to swap for the %s", guns[static_cast<std::size_t>(g_offer)].label);
    hud::DrawText(text, 0.5f, 0.78f, 0.45f, 255, 255, 255, true);
    return true;
}

} // namespace pickup
