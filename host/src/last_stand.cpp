#include "last_stand.h"

#include "laststand_rules.h"
#include "natives.h"

#include <main.h>

namespace laststand {
using gta::Call;

namespace {
State g_state;
Ped g_ped = 0;
// GTA's own weapon type for HAS_ENTITY_BEEN_DAMAGED_BY_WEAPON: any melee.
constexpr int kAnyMelee = 1;
// A blast this close counts as the hit (MW2: no last stand from explosives).
constexpr float kBlastReach = 12.0f;
} // namespace

int Reserve() { return Reserve(g_state); }
bool Down() { return g_state.down; }

void Tick(RuntimeBridge& runtime, Ped player, bool perk, bool finalStand, bool active, std::uint32_t now, util::LogFn log) {
    if (player != g_ped) {
        // Another ped (a character switch, a new game): nothing of the last one's reserve carries over.
        g_ped = player;
        if (g_state.down) runtime.SetOption(CV_OPT_LAST_STAND, 0.0f);
        g_state = State{};
    }
    Frame f;
    f.perk = perk;
    f.finalStand = finalStand;
    f.dead = Call<BOOL>(gta::IS_ENTITY_DEAD, player, FALSE) || Call<BOOL>(gta::IS_PLAYER_DEAD, Call<Player>(gta::PLAYER_ID));
    f.active = active && !f.dead;
    f.health = Call<int>(gta::GET_ENTITY_HEALTH, player);
    f.maxHealth = Call<int>(gta::GET_ENTITY_MAX_HEALTH, player);
    f.now = now;
    if (g_state.armed && f.health <= kDeadLine + kReserve) {
        const Vector3 p = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
        f.notShot = Call<BOOL>(gta::HAS_ENTITY_BEEN_DAMAGED_BY_WEAPON, player, 0, kAnyMelee) ||
                    Call<BOOL>(gta::IS_ENTITY_ON_FIRE, player) ||
                    Call<BOOL>(gta::IS_EXPLOSION_IN_SPHERE, -1, p.x, p.y, p.z, kBlastReach);
    }
    const bool wasDown = g_state.down;
    const Action a = laststand::Tick(g_state, f);
    if (a.setMax >= 0) Call<void>(gta::SET_ENTITY_MAX_HEALTH, player, a.setMax);
    if (a.setHealth >= 0) Call<void>(gta::SET_ENTITY_HEALTH, player, a.setHealth, 0, 0);
    if (a.goDown) {
        // Final Stand's: the crawl without a weapon (CV_OPT_LAST_STAND 2), to get back up.
        runtime.SetOption(CV_OPT_LAST_STAND, a.final ? 2.0f : 1.0f);
        static const float kRed[4] = {1.0f, 0.0f, 0.0f, 1.0f}; // notifyData.glowColor
        runtime.Splash(a.final ? "Final Stand!" : "Last Stand", "", kRed);
        runtime.PlayAlias("mp_last_stand");
        if (a.final)
            util::Logf(log, "CODV: final stand (%u s to get back up)", kFinalStandMs / 1000);
        else
            util::Logf(log, "CODV: last stand (%u s to bleed out)", kBleedOutMs / 1000);
    }
    if (a.getUp) {
        runtime.SetOption(CV_OPT_LAST_STAND, 0.0f);
        if (wasDown && !f.dead) util::Logf(log, a.setHealth > 0 ? "CODV: final stand: back up" : "CODV: last stand over (CODV off)");
    }
    if (a.setHealth == 0) util::Logf(log, wasDown ? "CODV: last stand: bled out" : "CODV: a blast, a fire or a melee: no last stand");
}

} // namespace laststand
