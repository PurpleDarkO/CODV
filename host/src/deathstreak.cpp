#include "deathstreak.h"

#include "deathstreak_rules.h"
#include "natives.h"

#include <main.h>

namespace deathstreak {
using gta::Call;

namespace {
State g_state;
Ped g_ped = 0;
int g_stolen = -1;            // Copycat's gun for the coming life
bool g_copied = false;        // that gun is the primary now
Vector3 g_dropAt{};           // Martyrdom's grenade
std::uint32_t g_dropTime = 0; // when it goes off (0: none)
constexpr int kGrenade = 0;   // GTA's EXPLOSION_GRENADE

const char* Name(int pick) {
    switch (pick) {
    case kCopycat: return "Copycat";
    case kPainkiller: return "Painkiller";
    case kMartyrdom: return "Martyrdom";
    case kFinalStand: return "Final Stand";
    default: return "";
    }
}

void Toughen(Player p, float scale) {
    Call<void>(gta::SET_PLAYER_WEAPON_DEFENSE_MODIFIER, p, scale);
    Call<void>(gta::SET_PLAYER_MELEE_WEAPON_DEFENSE_MODIFIER, p, scale);
}
} // namespace

bool FinalStand() { return g_state.active == kFinalStand; }

void Tick(RuntimeBridge& runtime, Ped player, int pick, bool on, std::uint32_t now, const Hooks& hooks, util::LogFn log) {
    if (player != g_ped) {
        // Another ped: a run of its own.
        if (g_state.painkillerUntil) Toughen(Call<Player>(gta::PLAYER_ID), 1.0f);
        g_ped = player;
        g_state = State{};
    }
    Frame f;
    f.pick = pick;
    f.on = on;
    // Dying counts (GTA's death animation before IS_ENTITY_DEAD), as CODV's lifecycle has it.
    f.dead = Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE) || Call<BOOL>(gta::IS_PLAYER_DEAD, Call<Player>(gta::PLAYER_ID));
    f.kills = g_kills.exchange(0);
    f.now = now;
    const Action a = deathstreak::Tick(g_state, f);
    const Player p = Call<Player>(gta::PLAYER_ID);
    if (a.painkillerOff) Toughen(p, 1.0f);
    if (a.lifeOver && g_copied) {
        g_copied = false;
        if (hooks.primary) hooks.primary(-1);
    }
    if (a.martyrdom) {
        g_dropAt = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
        g_dropTime = now + kMartyrdomFuseMs;
        if (g_dropTime == 0) g_dropTime = 1;
        util::Logf(log, "CODV: martyrdom: a live grenade dropped");
    }
    if (a.copycat) {
        g_stolen = -1;
        const Entity killer = Call<Entity>(gta::GET_PED_SOURCE_OF_DEATH, player);
        if (killer && killer != player && Call<BOOL>(gta::DOES_ENTITY_EXIST, killer) && Call<BOOL>(gta::IS_ENTITY_A_PED, killer)) {
            const Hash weapon = Call<Hash>(gta::GET_SELECTED_PED_WEAPON, killer);
            if (hooks.gunFor) g_stolen = hooks.gunFor(weapon);
        }
        util::Logf(log, g_stolen >= 0 ? "CODV: copycat: the killer's gun (menu gun %d) for the next life"
                                      : "CODV: copycat: the killer carried no gun CODV has", g_stolen);
    }
    if (a.earned != kNone) {
        static const float kGlow[4] = {1.0f, 0.0f, 0.0f, 1.0f};
        runtime.Splash(Name(a.earned), "", kGlow);
        util::Logf(log, "CODV: deathstreak: %s", Name(a.earned));
        if (a.painkillerOn) Toughen(p, kPainkillerScale);
        if (a.earned == kCopycat && g_stolen >= 0 && hooks.primary) {
            hooks.primary(g_stolen);
            g_copied = true;
        }
        g_stolen = -1;
    }
    // Martyrdom's grenade goes off where the player fell, the player's own.
    if (g_dropTime && static_cast<std::int32_t>(now - g_dropTime) >= 0) {
        g_dropTime = 0;
        Call<void>(gta::ADD_OWNED_EXPLOSION, player, g_dropAt.x, g_dropAt.y, g_dropAt.z, kGrenade, 1.0f, TRUE, FALSE, 1.0f);
    }
}

} // namespace deathstreak
