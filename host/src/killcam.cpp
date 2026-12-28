#include "killcam.h"

#include "game_probe.h"
#include "killcam_rules.h"
#include "killstreak_world.h"
#include "natives.h"
#include "pose_hook.h"
#include "pose_math.h"
#include "tracer_rules.h"
#include "tracers.h"

#include <windows.h>

#include <main.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <utility>
#include <vector>

namespace killcam {
using gta::Call;
using kcrules::V3;
using posemath::M;

namespace {
constexpr DWORD kSampleMs = 50, kSelectMs = 250;
constexpr float kKeepSeconds = 9.0f; // the longest look back: 5 s before the death, 1.5 s after it, room to spare
constexpr int kMaxPeds = 13, kMaxVehicles = 12, kMaxBones = 256; // (posehook has 14 actor slots)
constexpr float kNear = 60.0f, kFighters = 200.0f; // metres: everyone near, those fighting the player from further
constexpr std::uint16_t kHeadTag = 31086;
constexpr int kUse = 51, kDamageBullet = 3, kDamageExplosive = 5; // INPUT_CONTEXT; eDamageType
constexpr float kDeathCamBack = 3.05f, kDeathCamPitch = -14.0f;   // MW2's cg_thirdPersonRange, 120 units
constexpr DWORD kKillerWaitMs = 500;
constexpr int kFadeMs = 200;       // the killcam's end goes to black before GTA moves the player to its hospital
constexpr DWORD kNewLifeMs = 1000; // GTA's respawn has the player alive, dead and alive again within a moment

struct PedShot {
    Ped ped = 0;
    V3 at, head;
    float heading = 0;
    Hash weapon = 0;
    bool fired = false, seated = false;
    std::uint32_t first = 0, bones = 0; // in Sample::bones
};
struct CarShot {
    Vehicle car = 0;
    V3 at;
    posemath::Q turn{0, 0, 0, 1};
};
struct Sample {
    ULONGLONG t = 0;
    V3 feet, eye;
    float heading = 0, tilt = 0, roll = 0;
    bool fired = false; // the player fired since the last sample
    Hash weapon = 0;
    std::vector<PedShot> peds;
    std::vector<CarShot> cars;
    std::vector<M> bones;
};
struct Tracked {
    Ped ped = 0;
    probe::SkeletonInfo sk;
    int head = -1;
    bool fired = false;
};
struct Actor {
    Ped of = 0, clone = 0;
    int slot = -1;
    std::uintptr_t skeleton = 0, headless = 0;
    bool given = false, shown = false;
};
struct Car {
    Vehicle car = 0;
    V3 at, velocity;
    posemath::Q turn{0, 0, 0, 1};
};
enum class Stage { Idle, Dying, Playing, Waiting };

struct State {
    Stage stage = Stage::Idle;
    std::deque<Sample> samples;
    std::vector<Tracked> peds;
    std::vector<Vehicle> cars;
    DWORD selectedAt = 0;
    bool soldier = false; // the runtime records MW2's
    bool recording = false, wasAlive = false, playerFired = false;
    Ped player = 0;
    // The death.
    ULONGLONG diedAt = 0, stageAt = 0;
    Ped killer = 0;
    Hash cause = 0;
    bool anim = false;     // MW2's soldier plays it
    bool held = false;     // GTA's respawn waits
    bool faded = false;    // GTA faded out meanwhile and was brought back
    bool cancelled = false, wanted = false; // skipped as he died; Killcam was on
    kcrules::Skip skip;
    kcrules::Plan plan;
    float elapsed = 0.0f;
    ULONGLONG shownTo = 0; // the shots up to here were played
    bool blast = false;
    kcrules::Look look;
    bool looked = false;
    float lift = 0, liftTo = 0; // the camera's rise over what he ducks behind
    ULONGLONG liftAt = 0;
    int wasted = 0; // GTA's "WASTED" movie
    ULONGLONG flashUntil = 0;
    V3 flashAt;
    ULONGLONG leavingAt = 0; // the killcam ends: going to black since
    ULONGLONG aliveAt = 0;   // this life began
    std::vector<Ped> cast; // to copy, the killer first
    std::vector<Actor> actors;
    std::vector<Car> restore;
    ksworld::Camera cam;
    bool camOn = false, focus = false;
    worldsoldier::View view{};
};
State g;

V3 Of(const Vector3& v) { return {v.x, v.y, v.z}; }
ksworld::V3 To(V3 v) { return {v.x, v.y, v.z}; }
float Far(V3 a, V3 b) { return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z)); }
bool Exists(Entity e) { return e && Call<BOOL>(gta::DOES_ENTITY_EXIST, e); }
bool Dead(Ped p) { return Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, p, TRUE) != FALSE; }
bool UsePressed() {
    return Call<BOOL>(gta::IS_DISABLED_CONTROL_PRESSED, 0, kUse) || Call<BOOL>(gta::IS_CONTROL_PRESSED, 0, kUse);
}

// An upright placement (what a frozen copy of the ped gets): its axes in the world.
M Upright(V3 at, float heading) {
    const float h = heading * 0.01745329f;
    M m = posemath::Identity();
    m.r[0][0] = std::cos(h), m.r[0][1] = std::sin(h);
    m.r[1][0] = -std::sin(h), m.r[1][1] = std::cos(h);
    m.r[3][0] = at.x, m.r[3][1] = at.y, m.r[3][2] = at.z;
    return m;
}

// ---- the recording -------------------------------------------------------

// Who is worth recording: the player's own body, those fighting him (one of them is the killer to be), then the
// nearest others; and the vehicles that move, or that they sit in.
void Select(Ped player, V3 me) {
    static int found[1024];
    struct Ranked {
        float rank;
        Ped ped;
    };
    std::vector<Ranked> ranked;
    const int n = worldGetAllPeds(found, 1024);
    for (int i = 0; i < n; ++i) {
        const Ped p = found[i];
        if (p == player) continue;
        const float d = Far(Of(Call<Vector3>(gta::GET_ENTITY_COORDS, p, FALSE)), me);
        if (d > kFighters) continue;
        const bool fights = p == g.killer || Call<BOOL>(gta::IS_PED_IN_COMBAT, p, player) != FALSE;
        if (fights || d <= kNear) ranked.push_back({fights ? d - 1000.0f : d, p});
    }
    std::sort(ranked.begin(), ranked.end(), [](const Ranked& a, const Ranked& b) { return a.rank < b.rank; });
    ranked.insert(ranked.begin(), {-10000.0f, player});
    if (ranked.size() > static_cast<std::size_t>(kMaxPeds)) ranked.resize(kMaxPeds);
    std::vector<Tracked> now;
    for (const Ranked& c : ranked) {
        Tracked t;
        t.ped = c.ped;
        for (const Tracked& old : g.peds)
            if (old.ped == c.ped) t.fired = old.fired;
        const char* why = "";
        if (probe::ResolvePedSkeleton(c.ped, t.sk, why) && t.sk.count <= kMaxBones && t.sk.globalMtx && t.sk.parentMtx)
            t.head = probe::BoneIndexByTag(t.sk, kHeadTag);
        else t.sk = probe::SkeletonInfo{};
        now.push_back(t);
    }
    g.peds = std::move(now);
    g.cars.clear();
    const auto add = [](Vehicle v) {
        if (v && g.cars.size() < static_cast<std::size_t>(kMaxVehicles) &&
            std::find(g.cars.begin(), g.cars.end(), v) == g.cars.end())
            g.cars.push_back(v);
    };
    for (const Tracked& t : g.peds)
        if (Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, t.ped, FALSE)) add(Call<Vehicle>(gta::GET_VEHICLE_PED_IS_IN, t.ped, FALSE));
    const int cars = worldGetAllVehicles(found, 1024);
    for (int i = 0; i < cars; ++i)
        if (Far(Of(Call<Vector3>(gta::GET_ENTITY_COORDS, found[i], FALSE)), me) <= kNear &&
            Call<float>(gta::GET_ENTITY_SPEED, found[i]) > 0.5f)
            add(found[i]);
}

// The skeleton as it stands, relative to an upright placement.
bool Bones(const Tracked& t, PedShot& shot, std::vector<M>& out) {
    const int count = t.sk.count;
    if (count <= 0) return false;
    static M object[kMaxBones];
    M parent;
    if (!probe::ReadLive(t.sk.parentMtx, &parent, sizeof(parent)) ||
        !probe::ReadLive(t.sk.globalMtx, object, sizeof(M) * static_cast<std::size_t>(count)))
        return false;
    parent.r[0][3] = parent.r[1][3] = parent.r[2][3] = 0.0f, parent.r[3][3] = 1.0f;
    if (!posemath::Finite(parent)) return false;
    const V3 at{parent.r[3][0], parent.r[3][1], parent.r[3][2]};
    if (Far(at, shot.at) > 3.0f) return false; // another entity's by now
    M inverse;
    if (!posemath::Inverse(Upright(shot.at, shot.heading), inverse)) return false;
    const M toUpright = posemath::Compose(parent, inverse);
    shot.first = static_cast<std::uint32_t>(out.size());
    for (int i = 0; i < count; ++i) {
        object[i].r[0][3] = object[i].r[1][3] = object[i].r[2][3] = 0.0f, object[i].r[3][3] = 1.0f;
        if (!posemath::Finite(object[i])) {
            out.resize(shot.first);
            return false;
        }
        out.push_back(posemath::Compose(object[i], toUpright));
    }
    shot.bones = static_cast<std::uint32_t>(count);
    if (t.head >= 0) {
        const M head = posemath::Compose(object[t.head], parent);
        shot.head = {head.r[3][0], head.r[3][1], head.r[3][2]};
    }
    return true;
}

posemath::Q Turned(Vehicle v) {
    Vector3 f{}, r{}, u{}, p{};
    Call<void>(gta::GET_ENTITY_MATRIX, v, &f, &r, &u, &p);
    M m = posemath::Identity();
    const Vector3* rows[3] = {&r, &f, &u};
    for (int i = 0; i < 3; ++i) m.r[i][0] = rows[i]->x, m.r[i][1] = rows[i]->y, m.r[i][2] = rows[i]->z;
    posemath::Q q{0, 0, 0, 1};
    posemath::RigidQuaternion(m, q);
    return q;
}

void Record(Ped player, const Frame& f, ULONGLONG now) {
    const V3 me = Of(Call<Vector3>(gta::GET_ENTITY_COORDS, player, FALSE));
    const DWORD tick = static_cast<DWORD>(now);
    if (!g.selectedAt || tick - g.selectedAt >= kSelectMs) {
        g.selectedAt = tick ? tick : 1;
        Select(player, me);
    }
    for (Tracked& t : g.peds)
        if (t.ped != player && Exists(t.ped) && Call<BOOL>(gta::IS_PED_SHOOTING, t.ped)) t.fired = true;
    g.playerFired |= f.shot;
    if (!g.samples.empty() && now - g.samples.back().t < kSampleMs) return;
    Sample s;
    // The oldest sample's memory is used again.
    while (!g.samples.empty() && now - g.samples.front().t > static_cast<ULONGLONG>(kKeepSeconds * 1000.0f)) {
        s = std::move(g.samples.front());
        g.samples.pop_front();
    }
    s.t = now;
    s.peds.clear(), s.cars.clear(), s.bones.clear();
    if (f.move) {
        s.feet = {f.move->position[0], f.move->position[1], f.move->position[2]};
        s.eye = {f.move->eye[0], f.move->eye[1], f.move->eye[2]};
        s.heading = f.move->heading;
    } else {
        s.feet = {me.x, me.y, me.z - 1.0f};
        s.eye = {me.x, me.y, me.z + 0.6f};
        s.heading = Call<float>(gta::GET_ENTITY_HEADING, player);
    }
    s.tilt = f.tilt, s.roll = f.roll;
    s.weapon = Call<Hash>(gta::GET_SELECTED_PED_WEAPON, player);
    s.fired = g.playerFired, g.playerFired = false;
    for (Tracked& t : g.peds) {
        if (!Exists(t.ped)) continue;
        PedShot p;
        p.ped = t.ped;
        p.at = Of(Call<Vector3>(gta::GET_ENTITY_COORDS, t.ped, FALSE));
        p.heading = Call<float>(gta::GET_ENTITY_HEADING, t.ped);
        p.head = {p.at.x, p.at.y, p.at.z + 0.65f};
        p.seated = Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, t.ped, FALSE) != FALSE;
        p.weapon = Call<Hash>(gta::GET_SELECTED_PED_WEAPON, t.ped);
        p.fired = t.fired, t.fired = false;
        Bones(t, p, s.bones);
        s.peds.push_back(p);
    }
    for (Vehicle v : g.cars) {
        if (!Exists(v)) continue;
        s.cars.push_back({v, Of(Call<Vector3>(gta::GET_ENTITY_COORDS, v, FALSE)), Turned(v)});
    }
    g.samples.push_back(std::move(s));
}

const PedShot* Of(const Sample& s, Ped ped) {
    for (const PedShot& p : s.peds)
        if (p.ped == ped) return &p;
    return nullptr;
}

// ---- the death -----------------------------------------------------------

// Who did it: the ped GTA names, a vehicle's driver; no one for his own doing, a fall, the world.
Ped Killer(Ped player) {
    Entity e = Call<Entity>(gta::GET_PED_SOURCE_OF_DEATH, player);
    if (!Exists(e)) return 0;
    if (Call<BOOL>(gta::IS_ENTITY_A_VEHICLE, e)) e = Call<Ped>(gta::GET_PED_IN_VEHICLE_SEAT, e, -1, FALSE);
    if (!Exists(e) || e == player || !Call<BOOL>(gta::IS_ENTITY_A_PED, e)) return 0;
    return e;
}

// GTA's respawn waits (and its slow motion, tint and fade), or goes on.
void Hold(bool on) {
    if (on == g.held) return;
    g.held = on;
    Call<void>(gta::PAUSE_DEATH_ARREST_RESTART, on ? TRUE : FALSE);
    Call<void>(gta::SET_FADE_OUT_AFTER_DEATH, on ? FALSE : TRUE);
}
// GTA's "WASTED" (its respawn script's, drawn until the respawn) sits right where the killcam looks. A movie asked
// for by name is the one instance every script shares: emptied here, its script none the wiser.
void HideWasted() {
    if (!g.wasted) g.wasted = Call<int>(gta::REQUEST_SCALEFORM_MOVIE, "MP_BIG_MESSAGE_FREEMODE");
    if (!g.wasted || !Call<BOOL>(gta::HAS_SCALEFORM_MOVIE_LOADED, g.wasted)) return;
    if (Call<BOOL>(gta::BEGIN_SCALEFORM_MOVIE_METHOD, g.wasted, "SHARD_ANIM_OUT")) {
        Call<void>(gta::SCALEFORM_MOVIE_METHOD_ADD_PARAM_INT, 0);
        Call<void>(gta::SCALEFORM_MOVIE_METHOD_ADD_PARAM_FLOAT, 0.0f);
        Call<void>(gta::END_SCALEFORM_MOVIE_METHOD);
    }
    if (Call<BOOL>(gta::BEGIN_SCALEFORM_MOVIE_METHOD, g.wasted, "RESET_MOVIE")) Call<void>(gta::END_SCALEFORM_MOVIE_METHOD);
}
void HoldFrame() {
    if (!g.held) return;
    HideWasted();
    Call<void>(gta::SET_TIME_SCALE, 1.0f);
    Call<void>(gta::ANIMPOSTFX_STOP_ALL);
    Call<void>(gta::SET_CAM_DEATH_FAIL_EFFECT_STATE, 0);
    Call<void>(gta::HIDE_HUD_AND_RADAR_THIS_FRAME);
    if (g.leavingAt) return; // the killcam's own fade
    if (Call<BOOL>(gta::IS_SCREEN_FADED_OUT) || Call<BOOL>(gta::IS_SCREEN_FADING_OUT)) {
        g.faded = true; // GTA's own death script: it gets its black screen back once the killcam is over
        Call<void>(gta::DO_SCREEN_FADE_IN, 0);
    }
}

void EndCamera() {
    if (g.focus) Call<void>(gta::CLEAR_FOCUS);
    g.focus = false;
    if (!g.camOn) return;
    g.camOn = false;
    Call<void>(gta::RENDER_SCRIPT_CAMS, FALSE, FALSE, 0, TRUE, FALSE, 0);
    g.cam.End();
}
void SetCamera(V3 at, float pitch, float heading, float fov) {
    g.cam.Begin(To(at), pitch, heading, fov); // every frame: whatever let go of the view as the player died
    g.camOn = true;
    g.view.cam[0] = at.x, g.view.cam[1] = at.y, g.view.cam[2] = at.z;
    g.view.rot[0] = pitch, g.view.rot[1] = 0.0f, g.view.rot[2] = heading;
    g.view.fovY = fov;
    // GTA streams the world around the player: the killer may stand far off.
    const bool distant = !g.samples.empty() && Far(at, g.samples.back().feet) > 80.0f;
    if (distant) Call<void>(gta::SET_FOCUS_POS_AND_VEL, at.x, at.y, at.z, 0.0f, 0.0f, 0.0f);
    else if (g.focus) Call<void>(gta::CLEAR_FOCUS);
    g.focus = distant;
}

void RemoveActors(util::LogFn log) {
    for (Actor& a : g.actors) {
        if (a.headless) posehook::ShowHead(a.headless, log);
        posehook::EndActor(a.slot, log);
        if (Exists(a.clone)) Call<void>(gta::DELETE_PED, &a.clone);
    }
    g.actors.clear();
    g.cast.clear();
}
void RestoreCars() {
    for (const Car& c : g.restore) {
        if (!Exists(c.car)) continue;
        Call<void>(gta::SET_ENTITY_COORDS_NO_OFFSET, c.car, c.at.x, c.at.y, c.at.z, FALSE, FALSE, FALSE);
        Call<void>(gta::SET_ENTITY_QUATERNION, c.car, c.turn.x, c.turn.y, c.turn.z, c.turn.w);
        Call<void>(gta::FREEZE_ENTITY_POSITION, c.car, FALSE);
        Call<void>(gta::SET_ENTITY_VELOCITY, c.car, c.velocity.x, c.velocity.y, c.velocity.z);
    }
    g.restore.clear();
}

// The player's death is over (a new life, or CODV no longer has it).
void Forget(RuntimeBridge& runtime, util::LogFn log) {
    RemoveActors(log);
    RestoreCars();
    EndCamera();
    Hold(false);
    if (g.wasted) Call<void>(gta::SET_SCALEFORM_MOVIE_AS_NO_LONGER_NEEDED, &g.wasted);
    if (g.anim && Exists(g.player)) Call<void>(gta::RESET_ENTITY_ALPHA, g.player);
    runtime.SoldierRecord(false);
    const Ped player = g.player;
    g = State{};
    g.player = player;
}

// The killcam is over (or there is none): GTA's respawn takes it from here.
void Release(util::LogFn log, const char* why) {
    if (g.held) util::Logf(log, "CODV: killcam: %s; GTA's respawn goes on", why);
    const bool played = g.stage == Stage::Playing;
    RemoveActors(log);
    RestoreCars();
    if (g.held && (g.faded || played)) Call<void>(gta::DO_SCREEN_FADE_OUT, 0);
    if (!played) EndCamera();
    Hold(false);
    g.stage = Stage::Waiting;
    g.stageAt = GetTickCount64();
}

void Die(RuntimeBridge& runtime, Ped player, const Frame& f, ULONGLONG now, util::LogFn log) {
    g.stage = Stage::Dying;
    g.diedAt = g.stageAt = now;
    g.killer = Killer(player);
    g.cause = Call<Hash>(gta::GET_PED_CAUSE_OF_DEATH, player);
    g.skip.Reset();
    const bool explosive = Call<int>(gta::GET_WEAPON_DAMAGE_TYPE, g.cause) == kDamageExplosive;
    const bool onFoot = !Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, player, TRUE) &&
                        f.move && (f.move->flags & CV_MOVE_ON_GROUND) && !Call<BOOL>(gta::IS_ENTITY_IN_WATER, player);
    if (f.deathAnim && onFoot && !g.samples.empty()) {
        const Sample& last = g.samples.back();
        CvSoldierDeath d{};
        d.size = sizeof(d);
        d.begin = 1;
        d.damage = explosive ? 2u : 0u;
        int bone = 0;
        if (Call<BOOL>(gta::GET_PED_LAST_DAMAGE_BONE, player, &bone)) d.location = kcrules::HitLocation(bone);
        if (g.killer) {
            const V3 from = Of(Call<Vector3>(gta::GET_ENTITY_COORDS, g.killer, FALSE));
            d.travel[0] = last.feet.x - from.x, d.travel[1] = last.feet.y - from.y;
        }
        g.anim = runtime.SoldierDeath(d);
    }
    if (f.killcam && g.killer) Hold(true);
    g.wanted = f.killcam;
    util::Logf(log, "CODV: the player died (killer %d, cause 0x%08X%s, %s)", g.killer, g.cause, explosive ? ", a blast" : "",
               g.anim ? "MW2's death animation" : "GTA's body");
}

// Who is in the scene: the killer, the player's own body when MW2's soldier is not there for it, the others.
void Cast() {
    g.cast = {g.killer};
    if (!g.anim) g.cast.push_back(g.player);
    for (auto s = g.samples.rbegin(); s != g.samples.rend(); ++s)
        for (const PedShot& p : s->peds)
            if (p.ped != g.player && p.bones && !p.seated && std::find(g.cast.begin(), g.cast.end(), p.ped) == g.cast.end() &&
                g.cast.size() < static_cast<std::size_t>(kMaxPeds))
                g.cast.push_back(p.ped);
}

// The copies are made one a frame while the player watches himself die (hidden, where the original stands).
void MakeActor() {
    if (g.cast.empty()) return;
    const Ped of = g.cast.front();
    g.cast.erase(g.cast.begin());
    if (!Exists(of)) return;
    const Ped clone = Call<Ped>(gta::CLONE_PED, of, FALSE, FALSE, TRUE);
    if (!Exists(clone)) return;
    Call<void>(gta::SET_ENTITY_AS_MISSION_ENTITY, clone, TRUE, TRUE);
    Call<void>(gta::SET_ENTITY_VISIBLE, clone, FALSE, FALSE);
    Call<void>(gta::SET_ENTITY_COLLISION, clone, FALSE, FALSE);
    Call<void>(gta::FREEZE_ENTITY_POSITION, clone, TRUE);
    Call<void>(gta::SET_ENTITY_INVINCIBLE, clone, TRUE, FALSE);
    Call<void>(gta::SET_BLOCKING_OF_NON_TEMPORARY_EVENTS, clone, TRUE);
    Call<void>(gta::SET_PED_CAN_RAGDOLL, clone, FALSE);
    Call<void>(gta::STOP_PED_SPEAKING, clone, TRUE);
    Call<void>(gta::RESET_ENTITY_ALPHA, clone);
    if (of == g.killer) Call<void>(gta::CLEAR_ALL_PED_PROPS, clone, FALSE); // no hat over the camera
    Actor a;
    a.of = of, a.clone = clone;
    g.actors.push_back(a);
}

void Dress(Actor& a, util::LogFn log) {
    const Sample& last = g.samples.back();
    if (!a.given) {
        a.given = true;
        Hash weapon = 0;
        for (auto s = g.samples.rbegin(); s != g.samples.rend() && !weapon; ++s)
            if (const PedShot* p = Of(*s, a.of); p && s->t <= g.diedAt) weapon = p->weapon;
        if (!weapon) weapon = last.weapon;
        Call<void>(gta::GIVE_WEAPON_TO_PED, a.clone, weapon, 100, FALSE, TRUE);
        Call<void>(gta::SET_CURRENT_PED_WEAPON, a.clone, weapon, TRUE);
    }
    // GTA may give the copy another skeleton as it comes into view.
    probe::SkeletonInfo sk;
    const char* why = "";
    if (!probe::ResolvePedSkeleton(a.clone, sk, why) || sk.skeleton == a.skeleton) return;
    if (a.headless) posehook::ShowHead(a.headless, log);
    posehook::EndActor(a.slot, log);
    a.headless = 0;
    a.skeleton = sk.skeleton;
    a.slot = posehook::BeginActor(sk, log);
    // The camera sits in the killer's head.
    int hidden = 0;
    if (a.of == g.killer && posehook::HideHead(sk, kHeadTag, hidden, log)) a.headless = sk.skeleton;
}

// ---- the replay ----------------------------------------------------------

M Between(const M& a, const M& b, float t) {
    // A bone GTA scales to nothing has no axes to turn: it goes as it is.
    const auto unit = [](const M& m) {
        for (int r = 0; r < 3; ++r) {
            const float l = m.r[r][0] * m.r[r][0] + m.r[r][1] * m.r[r][1] + m.r[r][2] * m.r[r][2];
            if (l < 0.8f || l > 1.25f) return false;
        }
        return true;
    };
    return unit(a) && unit(b) ? posemath::Blend(a, b, t) : t < 0.5f ? a : b;
}

// `ka`..`kt`: the killer's own moment. GTA's people put the gun away as their target dies; MW2's killer keeps it up:
// he stays as he was at the death.
void PlaceActors(const Sample& sa, const Sample& sb, float st, const Sample& ka, const Sample& kb, float kt) {
    static M pose[kMaxBones];
    for (Actor& actor : g.actors) {
        const bool killer = actor.of == g.killer;
        const Sample& a = killer ? ka : sa;
        const Sample& b = killer ? kb : sb;
        const float t = killer ? kt : st;
        const PedShot* p = Of(a, actor.of);
        const PedShot* q = Of(b, actor.of);
        if (!p) p = q;
        if (!q) q = p;
        // In a vehicle he is there himself, in his seat; else the original steps aside for the copy.
        if (Exists(actor.of) && !(p && p->seated)) {
            Call<void>(gta::SET_ENTITY_LOCALLY_INVISIBLE, actor.of);
            if (const Entity gun = Call<Entity>(gta::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, actor.of, FALSE))
                Call<void>(gta::SET_ENTITY_LOCALLY_INVISIBLE, gun);
        }
        if (!Exists(actor.clone)) continue;
        const bool show = p && !p->seated && p->bones && actor.slot >= 0;
        if (show != actor.shown) Call<void>(gta::SET_ENTITY_VISIBLE, actor.clone, show ? TRUE : FALSE, FALSE);
        actor.shown = show;
        if (!show) continue;
        const V3 at = kcrules::Lerp(p->at, q->at, t);
        const float heading = kcrules::LerpAngle(p->heading, q->heading, t);
        Call<void>(gta::SET_ENTITY_COORDS_NO_OFFSET, actor.clone, at.x, at.y, at.z, FALSE, FALSE, FALSE);
        Call<void>(gta::SET_ENTITY_HEADING, actor.clone, heading);
        const Sample& sp = p == Of(a, actor.of) ? a : b;
        const Sample& sq = q == Of(b, actor.of) ? b : a;
        const bool pair = q->bones == p->bones;
        for (std::uint32_t i = 0; i < p->bones; ++i) {
            const M& m = sp.bones[p->first + i];
            pose[i] = pair ? Between(m, sq.bones[q->first + i], t) : m;
        }
        posehook::PoseActor(actor.slot, &pose[0].r[0][0], static_cast<int>(p->bones));
    }
}

void PlaceCars(const Sample& a, const Sample& b, float t) {
    for (const CarShot& c : a.cars) {
        if (!Exists(c.car)) continue;
        if (std::none_of(g.restore.begin(), g.restore.end(), [&](const Car& r) { return r.car == c.car; })) {
            g.restore.push_back({c.car, Of(Call<Vector3>(gta::GET_ENTITY_COORDS, c.car, FALSE)),
                                 Of(Call<Vector3>(gta::GET_ENTITY_VELOCITY, c.car)), Turned(c.car)});
            Call<void>(gta::FREEZE_ENTITY_POSITION, c.car, TRUE);
        }
        CarShot to = c;
        for (const CarShot& d : b.cars)
            if (d.car == c.car) to = d;
        const V3 at = kcrules::Lerp(c.at, to.at, t);
        posemath::Q q = to.turn;
        const float dot = c.turn.x * q.x + c.turn.y * q.y + c.turn.z * q.z + c.turn.w * q.w;
        const float s = dot < 0.0f ? -1.0f : 1.0f;
        q = {kcrules::Lerp(c.turn.x, q.x * s, t), kcrules::Lerp(c.turn.y, q.y * s, t), kcrules::Lerp(c.turn.z, q.z * s, t),
             kcrules::Lerp(c.turn.w, q.w * s, t)};
        const float l = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
        if (l < 1e-3f) continue;
        Call<void>(gta::SET_ENTITY_COORDS_NO_OFFSET, c.car, at.x, at.y, at.z, FALSE, FALSE, FALSE);
        Call<void>(gta::SET_ENTITY_QUATERNION, c.car, q.x / l, q.y / l, q.z / l, q.w / l);
    }
}

// The mouth of the gun `ped` shows, or (none known) low and to the right of his eye, as MW2's sits from the hip.
V3 MuzzleOf(const PedShot& p, kcrules::Look look) {
    for (const Actor& a : g.actors) {
        if (a.of != p.ped || !a.shown) continue;
        const Entity gun = Call<Entity>(gta::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, a.clone, FALSE);
        if (!Exists(gun)) break;
        const int bone = Call<int>(gta::GET_ENTITY_BONE_INDEX_BY_NAME, gun, "gun_muzzle");
        if (bone < 0) break;
        const V3 at = Of(Call<Vector3>(gta::GET_WORLD_POSITION_OF_ENTITY_BONE, gun, bone));
        if (Far(at, p.head) < 2.5f) return at;
        break;
    }
    float ahead = 0, right = 0, down = 0;
    tracers::Muzzle(0.0f, ahead, right, down);
    const ksworld::V3 d = ksworld::Direction(look.pitch, look.heading), r = ksworld::Direction(0.0f, look.heading - 90.0f);
    return {p.head.x + d.x * ahead + r.x * right, p.head.y + d.y * ahead + r.y * right, p.head.z + d.z * ahead - down};
}

// A recorded shot again, from the gun's mouth to what he looks at: its flash, tracer, sound and mark, and no harm.
// (Not from the eye: the killcam looks out of it, and a streak down its axis is a dot.)
void Shoot(V3 eye, V3 muzzle, kcrules::Look look, float reach, Hash weapon) {
    if (Call<int>(gta::GET_WEAPON_DAMAGE_TYPE, weapon) != kDamageBullet) return; // never a real rocket
    const ksworld::V3 aim = ksworld::Add(To(eye), ksworld::Scale(ksworld::Direction(look.pitch, look.heading), std::max(reach, 5.0f)));
    const V3 way{aim.x - muzzle.x, aim.y - muzzle.y, aim.z - muzzle.z};
    const kcrules::Look line = kcrules::LookFrom(muzzle, look.heading, {aim.x, aim.y, aim.z}, 180.0f);
    // On past him, to whatever stands behind.
    const float on = 1.0f + 60.0f / std::max(1.0f, Far({}, way));
    ksworld::Bullet(To(muzzle), {muzzle.x + way.x * on, muzzle.y + way.y * on, muzzle.z + way.z * on}, 0, weapon);
    const Hash group = Call<Hash>(gta::GET_WEAPONTYPE_GROUP, weapon);
    const bool shotgun = group == util::Joaat("GROUP_SHOTGUN");
    if (shotgun) // its other pellets, as streaks alone
        for (const auto& off : {std::pair{-1.6f, 0.7f}, std::pair{1.4f, 1.1f}, std::pair{-0.8f, -1.2f}, std::pair{1.9f, -0.6f}}) {
            const ksworld::V3 d = ksworld::Direction(line.pitch + off.second, line.heading + off.first);
            const float from[3] = {muzzle.x, muzzle.y, muzzle.z}, r = reach + 20.0f;
            const float to[3] = {muzzle.x + d.x * r, muzzle.y + d.y * r, muzzle.z + d.z * r};
            tracers::Shot(from, to, true);
        }
    if (ksworld::Ptfx("core")) {
        const char* const flash = shotgun                                  ? "muz_shotgun"
                                  : group == util::Joaat("GROUP_PISTOL") ? "muz_pistol"
                                  : group == util::Joaat("GROUP_SMG")    ? "muz_smg"
                                                                         : "muz_assault_rifle";
        Call<void>(gta::USE_PARTICLE_FX_ASSET, "core");
        // Its axis is x: turned from GTA's forward (y).
        Call<BOOL>(gta::START_PARTICLE_FX_NON_LOOPED_AT_COORD, flash, muzzle.x, muzzle.y, muzzle.z, 0.0f, -line.pitch,
                   line.heading + 90.0f, 1.0f, FALSE, FALSE, FALSE);
    }
}

// The shots recorded up to `to` that were not played yet.
void PlayShots(ULONGLONG to, ULONGLONG now) {
    for (const Sample& s : g.samples) {
        if (s.t <= g.shownTo || s.t > to) continue;
        for (const PedShot& p : s.peds) {
            if (!p.fired || p.ped == g.player) continue;
            const bool own = p.ped == g.killer && g.looked;
            const kcrules::Look look = own ? g.look : kcrules::LookFrom(p.head, p.heading, s.eye, 180.0f);
            const V3 eye = own ? V3{g.view.cam[0], g.view.cam[1], g.view.cam[2]} : p.head;
            const V3 muzzle = MuzzleOf(p, look);
            Shoot(eye, muzzle, look, Far(eye, s.eye), p.weapon);
            if (own) g.flashUntil = now + 45, g.flashAt = muzzle;
        }
        if (s.fired) {
            const ksworld::V3 d = ksworld::Direction(0.0f, s.heading);
            Shoot(s.eye, {s.eye.x + d.x * 0.8f, s.eye.y + d.y * 0.8f, s.eye.z - 0.2f}, {0.0f, s.heading}, 60.0f, s.weapon);
        }
    }
    g.shownTo = std::max(g.shownTo, to);
}

void Play(const Frame& f, ULONGLONG now, util::LogFn log) {
    if (g.leavingAt) {
        if (now - g.leavingAt >= static_cast<ULONGLONG>(kFadeMs)) return Release(log, g.cancelled ? "skipped" : "over");
    } else if ((g.cancelled = g.skip.Update(UsePressed())) || g.elapsed >= g.plan.Length()) {
        g.leavingAt = now;
        Call<void>(gta::DO_SCREEN_FADE_OUT, kFadeMs);
    }
    const float moment = kcrules::Moment(g.plan, g.elapsed);
    const ULONGLONG at = g.diedAt + static_cast<LONGLONG>(moment * 1000.0f);
    const ULONGLONG base = g.samples.front().t;
    const auto find = [&](ULONGLONG when) {
        return kcrules::Find(
            g.samples.size(), [&](std::size_t i) { return static_cast<float>(g.samples[i].t - base); },
            static_cast<float>(when > base ? when - base : 0));
    };
    const kcrules::Spot spot = find(at), own = find(std::min(at, g.diedAt));
    const Sample& ka = g.samples[own.i];
    const Sample& kb = g.samples[own.j];
    const Sample& a = g.samples[spot.i];
    const Sample& b = g.samples[spot.j];
    for (Actor& actor : g.actors) Dress(actor, log);
    PlaceActors(a, b, spot.t, ka, kb, own.t);
    PlaceCars(a, b, spot.t);
    PlayShots(at, now);
    if (!g.blast && moment >= 0.0f) {
        g.blast = true;
        if (Call<int>(gta::GET_WEAPON_DAMAGE_TYPE, g.cause) == kDamageExplosive) {
            const V3 where = kcrules::Lerp(a.feet, b.feet, spot.t);
            Call<void>(gta::ADD_EXPLOSION, where.x, where.y, where.z + 0.3f, ksworld::kExpGrenade, 0.0f, TRUE, FALSE, 0.6f, TRUE);
        }
    }
    // MW2's soldier, where the player stood (the death holds the last place).
    g.view.feet[0] = kcrules::Lerp(a.feet.x, b.feet.x, spot.t);
    g.view.feet[1] = kcrules::Lerp(a.feet.y, b.feet.y, spot.t);
    g.view.feet[2] = kcrules::Lerp(a.feet.z, b.feet.z, spot.t);
    g.view.heading = kcrules::LerpAngle(a.heading, b.heading, spot.t);
    g.view.tilt = kcrules::Lerp(a.tilt, b.tilt, spot.t), g.view.roll = kcrules::Lerp(a.roll, b.roll, spot.t);
    // The killer's eyes.
    const PedShot* p = Of(ka, g.killer);
    const PedShot* q = Of(kb, g.killer);
    if (!p) p = q;
    if (!q) q = p;
    if (p) {
        const V3 head = kcrules::Lerp(p->head, q->head, own.t);
        const float body = kcrules::LerpAngle(p->heading, q->heading, own.t);
        // After the death he looks down with the falling body.
        V3 target = kcrules::Lerp(a.eye, b.eye, spot.t);
        if (moment > 0.0f && g.anim)
            target = {g.view.feet[0], g.view.feet[1], kcrules::Lerp(target.z, g.view.feet[2] + 0.4f, std::min(moment, 1.0f))};
        const float span = static_cast<float>(kb.t - ka.t) / 1000.0f;
        const float speed = span > 0.0f ? Far(p->at, q->at) / span : 0.0f;
        if (now - g.liftAt >= 100) {
            g.liftAt = now;
            g.liftTo = p->seated ? 0.0f : kcrules::LiftOver([&](float lift) {
                const V3 from{head.x, head.y, head.z + 0.08f + lift};
                ksworld::V3 hit;
                return !ksworld::LineHit(To(from), To(target), g.player, hit) ||
                       ksworld::Distance(To(from), hit) > std::min(kcrules::kBlocked, Far(from, target) - 0.8f);
            });
        }
        if (!g.looked) g.lift = g.liftTo;
        g.lift = kcrules::Lerp(g.lift, g.liftTo, kcrules::Ease(f.dt, 0.18f));
        const V3 from{head.x, head.y, head.z + 0.08f + g.lift};
        const kcrules::Look want = kcrules::LookFrom(from, body, target, kcrules::LookLimit(speed));
        const float k = g.looked ? kcrules::Ease(f.dt, 0.16f) : 1.0f;
        g.looked = true;
        g.look.pitch = kcrules::Lerp(g.look.pitch, want.pitch, k);
        g.look.heading = kcrules::LerpAngle(g.look.heading, want.heading, k);
        const ksworld::V3 ahead = ksworld::Direction(g.look.pitch, g.look.heading);
        const V3 eye{head.x + ahead.x * 0.12f, head.y + ahead.y * 0.12f, from.z + ahead.z * 0.12f};
        SetCamera(eye, g.look.pitch, g.look.heading, f.fov);
        if (now < g.flashUntil)
            Call<void>(gta::DRAW_LIGHT_WITH_RANGE, g.flashAt.x, g.flashAt.y, g.flashAt.z, 255, 190, 110, 6.0f, 4.0f);
    }
    g.elapsed += std::clamp(f.dt, 0.0f, 0.1f);
}

// The player watches himself die: MW2's third-person view of the body, from where the killer is not.
void DeathView(const Frame& f) {
    const Sample& s = g.samples.back();
    const V3 body{g.view.feet[0], g.view.feet[1], g.view.feet[2] + 0.7f};
    const float heading = s.heading;
    const ksworld::V3 dir = ksworld::Direction(kDeathCamPitch, heading);
    const ksworld::V3 want = ksworld::Add(To(body), ksworld::Scale(dir, -kDeathCamBack));
    ksworld::V3 at;
    const bool hit = ksworld::LineHit(To(body), want, g.player, at);
    const float reach = hit ? std::max(0.6f, ksworld::Distance(To(body), at) - 0.2f) : kDeathCamBack;
    const ksworld::V3 eye = ksworld::Add(To(body), ksworld::Scale(dir, -reach));
    SetCamera({eye.x, eye.y, eye.z}, kDeathCamPitch, heading, f.fov);
}

void HidePlayer() {
    if (!g.anim || !Exists(g.player)) return;
    Call<void>(gta::SET_ENTITY_ALPHA, g.player, 0, FALSE);
    Call<void>(gta::SET_ENTITY_LOCALLY_INVISIBLE, g.player);
    if (const Entity gun = Call<Entity>(gta::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, g.player, FALSE))
        Call<void>(gta::SET_ENTITY_LOCALLY_INVISIBLE, gun);
}
} // namespace

void Tick(RuntimeBridge& runtime, Ped player, const Frame& f, util::LogFn log) {
    const ULONGLONG now = GetTickCount64();
    const bool dead = Dead(player);
    if (player != g.player) { // a character switch
        if (g.recording || g.stage != Stage::Idle) Forget(runtime, log);
        g.player = player;
    }
    if (g.stage == Stage::Idle) {
        const bool wanted = f.on && (f.killcam || f.deathAnim);
        if (!wanted) {
            if (g.recording) Forget(runtime, log);
            return;
        }
        if (!dead) {
            if (g.soldier != f.deathAnim) runtime.SoldierRecord(g.soldier = f.deathAnim);
            if (!g.aliveAt) g.aliveAt = now;
            g.recording = true;
            g.wasAlive = now - g.aliveAt >= kNewLifeMs;
            Record(player, f, now);
            return;
        }
        g.aliveAt = 0;
        if (!g.wasAlive || g.samples.empty()) return; // already dead as CODV came on, or GTA still respawning him
        g.wasAlive = false;
        Die(runtime, player, f, now, log);
        const Sample& s = g.samples.back();
        g.view.feet[0] = s.feet.x, g.view.feet[1] = s.feet.y, g.view.feet[2] = s.feet.z;
        g.view.heading = s.heading, g.view.tilt = s.tilt, g.view.roll = s.roll;
        return; // MW2's driver lets go of the player (and the view) this frame
    }
    if (!dead) return Forget(runtime, log); // the new life
    if (!f.on && g.stage != Stage::Waiting) return Forget(runtime, log);
    if (g.anim) {
        CvSoldierDeath d{};
        d.size = sizeof(d);
        d.dt = f.dt;
        runtime.SoldierDeath(d);
    }
    HidePlayer();
    HoldFrame();
    const float since = static_cast<float>(now - g.diedAt) / 1000.0f;
    if (g.stage == Stage::Dying) {
        if (!g.held) {
            // GTA may name the killer a moment later; else the death animation alone, in GTA's own death view.
            if (g.wanted && !g.killer && now - g.diedAt < kKillerWaitMs && (g.killer = Killer(player)) != 0) Hold(true);
            return;
        }
        Record(player, f, now);
        // The recording's player stays where he fell: only GTA's body moved since.
        Sample& s = g.samples.back();
        if (g.anim && s.t > g.diedAt)
            s.feet = {g.view.feet[0], g.view.feet[1], g.view.feet[2]}, s.heading = g.view.heading, s.tilt = g.view.tilt,
            s.roll = g.view.roll;
        DeathView(f);
        g.cancelled |= g.skip.Update(UsePressed());
        if (g.cast.empty() && g.actors.empty()) Cast();
        MakeActor();
        for (Actor& a : g.actors) Dress(a, log);
        if (since < kcrules::kDeathDelay) return;
        if (g.cancelled) return Release(log, "skipped");
        float seen = 0.0f; // since when the killer is in the recording
        for (const Sample& x : g.samples)
            if (Of(x, g.killer)) {
                seen = g.diedAt > x.t ? static_cast<float>(g.diedAt - x.t) / 1000.0f : 0.0f;
                break;
            }
        g.plan = kcrules::PlanFor(seen);
        if (!g.plan.Runs()) return Release(log, "the killer was not recorded long enough");
        while (!g.cast.empty()) MakeActor();
        g.stage = Stage::Playing;
        g.stageAt = now;
        g.elapsed = 0.0f;
        g.shownTo = g.diedAt - static_cast<ULONGLONG>(g.plan.cam * 1000.0f);
        g.skip.Reset();
        util::Logf(log, "CODV: killcam: %.1f s from ped %d's eyes (%zu characters, %zu samples)", g.plan.cam, g.killer,
                   g.actors.size(), g.samples.size());
    }
    if (g.stage == Stage::Playing) Play(f, now, log);
    if (g.stage == Stage::Waiting && now - g.stageAt > 20000 && (g.camOn || g.faded)) {
        // GTA never came back for him: its screen again, whatever holds it.
        util::Logf(log, "CODV: killcam: GTA's respawn has not come in 20 s; the screen is given back");
        EndCamera();
        g.faded = false;
        Call<void>(gta::DO_SCREEN_FADE_IN, 500);
    }
}

bool Active() { return g.stage != Stage::Idle && (g.anim || g.camOn); }

bool Soldier(worldsoldier::View& view, unsigned& msAgo) {
    if (!g.anim) return false;
    // He is drawn over GTA's frame, its fade to black included: gone half-way into it.
    if (g.leavingAt && GetTickCount64() - g.leavingAt > static_cast<ULONGLONG>(kFadeMs / 2)) return false;
    view = g.view;
    msAgo = 30; // as he is now, a sample behind: blended between two
    if (g.camOn && g.stage == Stage::Playing) {
        const ULONGLONG at = g.diedAt + static_cast<LONGLONG>(kcrules::Moment(g.plan, g.elapsed) * 1000.0f);
        const ULONGLONG now = GetTickCount64();
        msAgo = now > at ? static_cast<unsigned>(now - at) : 0;
        return true;
    }
    if (g.camOn) return true;
    // GTA's own death view.
    const Vector3 cam = Call<Vector3>(gta::GET_FINAL_RENDERED_CAM_COORD);
    const Vector3 rot = Call<Vector3>(gta::GET_FINAL_RENDERED_CAM_ROT, 2);
    view.cam[0] = cam.x, view.cam[1] = cam.y, view.cam[2] = cam.z;
    view.rot[0] = rot.x, view.rot[1] = rot.y, view.rot[2] = rot.z;
    view.fovY = Call<float>(gta::GET_FINAL_RENDERED_CAM_FOV);
    return true;
}

bool Hud(CvStreakView& view) {
    if (g.stage != Stage::Playing || g.leavingAt) return false;
    view = CvStreakView{};
    view.size = sizeof(view);
    view.kind = CV_VIEW_KILLCAM;
    view.seconds_left = kcrules::Timer(g.plan, g.elapsed);
    std::snprintf(view.hint, sizeof(view.hint), "PLATFORM_PRESS_TO_RESPAWN");
    return true;
}

void Stop(util::LogFn log) {
    // The game may be going: the hooks alone (no natives from the unload).
    for (Actor& a : g.actors) {
        if (a.headless) posehook::ShowHead(a.headless, log);
        posehook::EndActor(a.slot, log);
    }
    g.actors.clear();
}

std::string Status() {
    static const char* const kNames[] = {"recording", "dying", "playing", "waiting"};
    if (!g.recording && g.stage == Stage::Idle) return "killcam: off";
    unsigned writes = 0;
    for (const Actor& a : g.actors) writes += posehook::ActorWrites(a.slot);
    char line[128];
    std::snprintf(line, sizeof(line), "killcam: %s, %zu samples, %zu characters (%u poses)", kNames[static_cast<int>(g.stage)],
                  g.samples.size(), g.actors.size(), writes);
    return line;
}

} // namespace killcam
