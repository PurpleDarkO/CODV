// Host model tests without GTA: the input map, the control policy, the aim
// math, CodVHost.ini parsing, menu stepping, HUD helpers and the ABI header's
// layout (its static_asserts). Builds on Windows (CMake target
// codv_host_tests) and on any C++20 compiler:
//   g++ -std=c++20 -Ihost/include -Ihost/src host/tests/host_tests.cpp host/src/host_data.cpp
#include "aim.h"
#include "cac.h"
#include "perk_rules.h"
#include "deathstreak_rules.h"
#include "world_soldier_math.h"
#include "sun_light_math.h"
#include "blast_shield_rules.h"
#include "perk_change.h"
#include "laststand_rules.h"
#include "dds.h"
#include "codv_runtime.h"
#include "controls.h"
#include "gta_audio_dsp.h"
#include "host_data.h"
#include "hud.h"
#include "hud_render.h"
#include "input.h"
#include "killstreak_rules.h"
#include "menu.h"
#include "surface_map.h"
#include "juggernaut_rules.h"
#include "lifecycle_rules.h"
#include "killcam_rules.h"
#include "pose_math.h"
#include "equipment_rules.h"
#include "flashlight_rules.h"
#include "tactical_rules.h"
#include "tracer_rules.h"
#include "heartbeat_rules.h"
#include "mission_log_rules.h"
#include "door_rules.h"
#include "minimap_rules.h"
#include "radar_box.h"
#include "shield_rules.h"
#include "mw2_input.h"
#include "pad.h"

#include <algorithm>
#include <string>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <vector>

static int g_failures = 0;
#define CHECK(cond)                                                               \
    do {                                                                          \
        if (!(cond)) {                                                            \
            std::fprintf(stderr, "%s:%d: CHECK(%s)\n", __FILE__, __LINE__, #cond); \
            ++g_failures;                                                         \
        }                                                                         \
    } while (0)

static bool Has(const std::vector<int>& v, int c) { return std::find(v.begin(), v.end(), c) != v.end(); }
static bool Near(float a, float b, float eps = 1e-4f) { return std::fabs(a - b) <= eps; }

static void InputMap() {
    std::set<int> held = {input::kAttack, input::kAim};
    auto pressed = [&](int c) { return held.count(c) > 0; };
    CHECK(input::Buttons(pressed) == (CV_BTN_FIRE | CV_BTN_ADS));
    held = {input::kWheelPrev};
    CHECK(input::Buttons(pressed) == CV_BTN_SWAP); // mouse wheel swaps too
    held = {input::kLookBehind, input::kDuck, input::kJump, input::kSprint, input::kReload};
    CHECK(input::Buttons(pressed) == (CV_BTN_MELEE | CV_BTN_CROUCH | CV_BTN_JUMP | CV_BTN_SPRINT | CV_BTN_RELOAD));
    held = {};
    CHECK(input::Buttons(pressed) == 0);
}

static void ControlPolicy() {
    controls::Frame f;
    f.toggleChord = 0x0220;
    f.onFoot = true;
    CHECK(controls::Suppressed(f).empty()); // mode off: GTA keeps everything
    f.buttons = 0x0220;
    CHECK(Has(controls::Suppressed(f), controls::kNextCamera));
    f.buttons = 0;
    f.modeOn = true;
    auto s = controls::Suppressed(f);
    CHECK(Has(s, input::kDuck) && Has(s, input::kLookBehind) && Has(s, controls::kCover));
    CHECK(!Has(s, input::kAttack)); // unarmed or a non-CODV weapon: GTA fires
    f.weaponActive = true;
    s = controls::Suppressed(f);
    CHECK(Has(s, input::kAttack) && Has(s, input::kReload) && Has(s, input::kSelectWeapon) && Has(s, controls::kMeleeLight));
    CHECK(!Has(s, input::kAim) && !Has(s, input::kSprint) && !Has(s, input::kJump)); // GTA aims, sprints, jumps
    f.blockSprint = true;
    f.quickJump = true;
    s = controls::Suppressed(f);
    CHECK(Has(s, input::kSprint) && Has(s, input::kJump));
    f.onFoot = false; // on the way into a vehicle: GTA's controls
    CHECK(controls::Suppressed(f).empty());
    // In its seat nothing fires: GTA's drive-by and aim, the vehicle's own weapons, an aircraft's, the weapon
    // changes; driving, the camera key and the way out stay GTA's. The camera is never the first-person one.
    f.seated = true;
    s = controls::Suppressed(f);
    CHECK(Has(s, input::kAttack) && Has(s, input::kAim) && Has(s, controls::kVehAttack) && Has(s, controls::kVehAttack2));
    CHECK(Has(s, controls::kVehAim) && Has(s, controls::kVehPassengerAttack) && Has(s, controls::kVehFlyAttack) && Has(s, controls::kVehFlyAttack2));
    CHECK(Has(s, input::kThrowGrenade) && Has(s, controls::kVehSelectNextWeapon));
    CHECK(Has(s, controls::kVehRadioWheel) && Has(s, controls::kVehNextRadio) && Has(s, controls::kVehPrevRadio)); // the radio stays off
    CHECK(!Has(s, controls::kNextCamera) && !Has(s, controls::kEnterVehicle) && !Has(s, controls::kMoveLR) && !Has(s, 71) && !Has(s, 72));
    f.modeOn = false; // mode off: the vehicle's weapons are GTA's
    CHECK(controls::Suppressed(f).empty());
    CHECK(controls::SeatView(4) == 1 && controls::SeatView(0) == 0 && controls::SeatView(1) == 1 && controls::SeatView(2) == 2);
    // MW2 movement: walking, looking, sprint, jump, aim, GTA's trigger and its enter key (F is MW2's knife;
    // CODV enters a vehicle on F held at it) are taken.
    f = controls::Frame{};
    f.modeOn = f.onFoot = f.mw2 = true;
    s = controls::Suppressed(f);
    CHECK(Has(s, controls::kMoveLR) && Has(s, controls::kLookUD) && Has(s, input::kSprint) && Has(s, input::kJump));
    CHECK(Has(s, input::kAim) && Has(s, input::kAttack) && Has(s, controls::kNextCamera) && Has(s, 23));
    CHECK(Has(s, input::kThrowGrenade) && Has(s, controls::kCover)); // G and RB are MW2's frag
    for (int c : input::kSlotKeys) CHECK(Has(s, c)); // keys 1 / 2 / 3 / 5 are CODV's slots
    CHECK(Has(s, input::kEquipmentKey) && Has(s, input::kTacticalKey)); // 6: the C4's detonator, T: the special grenade
    CHECK(Has(s, ksrules::kActionSlotKey) && !Has(s, ksrules::kContext)); // 4 is action slot 4
    f.rewardHeld = true; // a killstreak waits: the D-pad's right (GTA's context) calls it in
    CHECK(Has(controls::Suppressed(f), ksrules::kContext));
    f.prompt = true; // unless GTA asks for it (a shop's "press E")
    CHECK(!Has(controls::Suppressed(f), ksrules::kContext));
    f.prompt = false;
    f.lean = true; // the lean is the keyboard's: a pad's D-pad right stays GTA's without a reward
    f.rewardHeld = false;
    CHECK(!Has(controls::Suppressed(f), ksrules::kContext));
    f.keyboard = true; // on the keyboard E leans right, but a shop's prompt has it back
    CHECK(Has(controls::Suppressed(f), ksrules::kContext));
    f.prompt = true;
    CHECK(!Has(controls::Suppressed(f), ksrules::kContext));
    f.prompt = f.lean = false;
    f.rewardHeld = true; // the keyboard calls a reward in with 4: E stays GTA's
    CHECK(!Has(controls::Suppressed(f), ksrules::kContext));
    f.rewardHeld = f.keyboard = false;
    // E held: GTA has the player (standing still) for its interactions until it gave it back, the player
    // moved, nothing was offered (a prompt keeps it) or it took too long.
    // MW2 finds no ground where a mission stands the player: two quick falls back to the same spot and GTA
    // keeps the player until it walks off or a while has passed.
    CHECK(controls::Bounces(0, 300, 0.1f) == 1 && controls::Bounces(1, 300, 0.1f) == controls::kBouncesToHold);
    CHECK(controls::Bounces(1, 4000, 0.1f) == 0 && controls::Bounces(1, 300, 20.0f) == 0); // a real skydive
    CHECK(!controls::FootingOver(1.0f, 1000) && controls::FootingOver(4.0f, 1000) && controls::FootingOver(0.0f, 6000));
    // After a switch CODV waits for GTA to settle the player: not attached, not in the air, collision loaded,
    // a second standing still; at most a few seconds.
    {
        unsigned still = 0;
        lifecycle::SettleFacts f;
        CHECK(lifecycle::Unsettled(f, 500, 500, still) && still == 500);
        CHECK(!lifecycle::Unsettled(f, 500, 1000, still) && still == 1000);
        f.attached = true;
        CHECK(lifecycle::Unsettled(f, 500, 1500, still));
        f.attached = false, f.moved = 1.0f;
        CHECK(lifecycle::Unsettled(f, 500, 2000, still) && still == 0); // moving: GTA still placing him
        f.collision = false, f.moved = 0.0f;
        CHECK(lifecycle::Unsettled(f, 2000, 3000, still) && !lifecycle::Unsettled(f, 16, lifecycle::kSettleMaxMs, still));
        f.collision = true, f.moved = 5.0f, f.inVehicle = true; // a helicopter flying on: nothing to wait for
        CHECK(!lifecycle::Unsettled(f, 16, 100, still));
    }
    // The gunships' aircraft on the orbit: heading along its tangent (counter-clockwise), the camera at
    // the gun on the aircraft's left (the centre's side), the aircraft banked into the turn.
    {
        const float cam[3] = {100.0f, 0.0f, 190.0f};
        const ksrules::CraftPose p = ksrules::PlaceCraft(cam, 0.0f, ksrules::kAc130Craft);
        CHECK(Near(p.heading, 0.0f) && Near(p.roll, -ksrules::kAc130Craft.bank));
        // At 0 degrees it flies north; right is east, away from the centre: the aircraft is east of the gun.
        CHECK(Near(p.at[0], 100.0f + ksrules::kAc130Craft.side) && Near(p.at[1], 0.0f, 1e-3f) &&
              Near(p.at[2], 190.0f + ksrules::kAc130Craft.below));
        // A quarter turn on: it flies west (GTA heading 90), its middle north of the gun.
        const float north[3] = {0.0f, 100.0f, 190.0f};
        const ksrules::CraftPose q = ksrules::PlaceCraft(north, 90.0f, ksrules::kAc130Craft);
        CHECK(Near(q.heading, 90.0f) && Near(q.at[0], 0.0f, 1e-3f) && Near(q.at[1], 100.0f + ksrules::kAc130Craft.side));
        // The chopper's chin gun is ahead of its middle: the aircraft sits behind the camera.
        const ksrules::CraftPose c = ksrules::PlaceCraft(cam, 0.0f, ksrules::kChopperCraft);
        CHECK(Near(c.at[0], 100.0f, 1e-3f) && Near(c.at[1], -ksrules::kChopperCraft.ahead));
        CHECK(Near(ksrules::PlaceCraft(cam, -30.0f, ksrules::kAc130Craft).heading, 330.0f) &&
              Near(ksrules::PlaceCraft(cam, 400.0f, ksrules::kAc130Craft).heading, 40.0f, 1e-3f));
        CHECK(Near(ksrules::OrbitAngle(-90.0f, 35.0f, 70.0f), 90.0f));
    }
    // CODV's flashlight: GTA's camera rotation to its forward (yaw 0 looks along +y, 90 along -x, pitch up
    // positive); it starts a little ahead of the camera, to the right and below; the key flips it only
    // while MW2 drives the player.
    {
        const flashlight::V3 f = flashlight::Forward(0.0f, 0.0f), l = flashlight::Forward(0.0f, 90.0f);
        const flashlight::V3 u = flashlight::Forward(90.0f, 0.0f);
        CHECK(Near(f.x, 0.0f) && Near(f.y, 1.0f) && Near(f.z, 0.0f));
        CHECK(Near(l.x, -1.0f) && Near(l.y, 0.0f, 1e-3f) && Near(u.z, 1.0f));
        const flashlight::V3 at = flashlight::Origin({10.0f, 20.0f, 30.0f}, 0.0f, 0.0f);
        CHECK(Near(at.x, 10.0f + flashlight::kRight) && Near(at.y, 20.0f + flashlight::kAhead) &&
              Near(at.z, 30.0f - flashlight::kBelow));
        CHECK(flashlight::Toggle(false, true, true) && !flashlight::Toggle(true, true, true));
        CHECK(!flashlight::Toggle(false, true, false) && flashlight::Toggle(true, false, true));
    }
    // A mission's weapon picks MW2's slot: a sniper the sniper, a launcher the launcher, a pistol the secondary.
    CHECK(controls::SlotForGtaGroup(controls::kGroupSniper) == 3 && controls::SlotForGtaGroup(controls::kGroupHeavy) == 4);
    CHECK(controls::SlotForGtaGroup(controls::kGroupPistol) == 2 && controls::SlotForGtaGroup(0x39D5C192u) == 0); // a rifle: kept
    using controls::InteractEnd;
    CHECK(controls::InShop(true, 10.0f, 20.0f, 1.0f) && !controls::InShop(false, 0.0f, 0.0f, 0.0f)); // inside, by its icon
    CHECK(!controls::InShop(true, 25.0f, 25.0f, 0.0f) && !controls::InShop(true, 0.0f, 0.0f, 15.0f)); // too far, another floor
    CHECK(controls::InteractOver(false, true, 0.0f, 0.0f, false, false, false) == InteractEnd::None);
    CHECK(controls::InteractOver(true, false, 0.0f, 1.0f, false, true, true) == InteractEnd::None); // the shop's menu
    CHECK(controls::InteractOver(true, true, 0.0f, 0.0f, true, false, false) == InteractEnd::GaveBack);
    CHECK(controls::InteractOver(false, true, 0.0f, 1.0f, true, false, false) == InteractEnd::Moved); // a move key
    CHECK(controls::InteractOver(false, true, 0.0f, 0.3f, true, false, false) == InteractEnd::None);  // a stick's drift
    CHECK(controls::InteractOver(false, true, 3.0f, 0.0f, true, false, false) == InteractEnd::Moved); // pushed off
    CHECK(controls::InteractOver(false, true, 1.0f, 0.0f, false, true, false) == InteractEnd::NothingOffered);
    CHECK(controls::InteractOver(false, true, 1.0f, 0.0f, true, true, false) == InteractEnd::None); // a prompt on screen
    CHECK(controls::InteractOver(false, true, 1.0f, 0.0f, true, true, true) == InteractEnd::TooLong);
    f.remote = true; // a killstreak's camera: its gun change, thermal and reload keys are ours
    s = controls::Suppressed(f);
    CHECK(Has(s, ksrules::kContext) && Has(s, input::kSelectWeapon) && Has(s, input::kWheelNext) && Has(s, input::kReload));
}

static void KillstreakRules() {
    ksrules::PedFacts civilian;
    CHECK(!ksrules::IsHostile(civilian));
    ksrules::PedFacts cop;
    cop.pedType = ksrules::kPedCop;
    CHECK(ksrules::IsHostile(cop));
    ksrules::PedFacts gang;
    gang.pedType = 7;
    gang.relationship = 4; // dislike: a gang member minding their own business
    CHECK(!ksrules::IsHostile(gang));
    gang.inCombatWithPlayer = true;
    CHECK(ksrules::IsHostile(gang));
    ksrules::PedFacts cougar;
    cougar.pedType = ksrules::kPedAnimal;
    cougar.inCombatWithPlayer = true;
    cougar.relationship = ksrules::kRelationshipHate;
    cougar.damagedPlayer = true;
    CHECK(!ksrules::IsHostile(cougar)); // animals never count
    cougar.scriptedEnemy = true;
    CHECK(ksrules::IsHostile(cougar)); // CODV's own scripted enemies do
    CHECK(Near(ksrules::EmpFlash(0), 1.0f) && Near(ksrules::EmpFlash(1600), 0.5f) && ksrules::EmpFlash(3200) == 0.0f);
    ksrules::Timer t;
    t.Start(1000, ksrules::kUavMs);
    CHECK(!t.Expired(1000 + ksrules::kUavMs - 1) && t.Expired(1000 + ksrules::kUavMs) && !t.on && !t.Expired(99999));
    // Care packages keep MW2's odds over a full cycle of rolls (115 shares), the Emergency Airdrop's its own (100).
    int counts[16] = {};
    for (std::uint32_t r = 0; r < 115; ++r) ++counts[ksrules::CrateContent(r)];
    CHECK(counts[0] == 17 && counts[CV_KS_UAV] == 17 && counts[CV_KS_SENTRY] == 12 && counts[CV_KS_EMP] == 1 && counts[CV_KS_NUKE] == 0);
    CHECK(counts[CV_KS_COUNTER_UAV] == 15 && counts[CV_KS_HARRIER] == 7 && counts[CV_KS_PAVE_LOW] == 5 && counts[CV_KS_STEALTH_BOMBER] == 5);
    int mega[16] = {};
    for (std::uint32_t r = 0; r < 100; ++r) ++mega[ksrules::MegaCrateContent(r)];
    CHECK(mega[0] == 12 && mega[CV_KS_COUNTER_UAV] == 16 && mega[CV_KS_SENTRY] == 16 && mega[CV_KS_EMP] == 0 && mega[CV_KS_NUKE] == 0);
    // Turning takes the short way round, a step at a time; easing covers the same ground at any frame rate.
    CHECK(Near(ksrules::TurnBetween(350.0f, 10.0f), 20.0f, 1e-3f) && Near(ksrules::TurnBetween(10.0f, 350.0f), -20.0f, 1e-3f));
    CHECK(Near(ksrules::TurnTo(0.0f, 90.0f, 5.0f), 5.0f) && Near(ksrules::TurnTo(88.0f, 90.0f, 5.0f), 90.0f, 1e-3f));
    CHECK(Near(ksrules::Ease(0.02f, 1.0f / 60.0f), 0.02f, 1e-4f));
    CHECK(Near(1.0f - std::pow(1.0f - ksrules::Ease(0.02f, 1.0f / 120.0f), 2.0f), 0.02f, 1e-4f));
    CHECK(std::string(ksrules::PickupHint(CV_KS_STEALTH_BOMBER)) == "MP_STEALTH_AIRSTRIKE_PICKUP");
    CHECK(std::string(ksrules::PickupHint(CV_KS_AC130)) == "MP_AC130_PICKUP" && std::string(ksrules::PickupHint(0)) == "MP_AMMO_PICKUP");
    // The Predator: speeds up to 3000 units/s, boosts once on the trigger after it was let go.
    ksrules::Missile m;
    m.pitch = 45.0f;
    ksrules::Steer(m, 0.0f, 0.0f, true, 0.1f); // the trigger still held from the launch: no boost
    CHECK(!m.boosted && m.speed > 10.0f && m.speed < ksrules::kMissileCruise);
    for (int i = 0; i < 20; ++i) ksrules::Steer(m, 1.0f, 1.0f, false, 0.1f);
    CHECK(Near(m.speed, ksrules::kMissileCruise) && Near(m.pitch, 75.0f) && Near(m.heading, -40.0f) && m.armed);
    ksrules::Steer(m, 1.0f, 0.0f, true, 0.1f);
    CHECK(m.boosted && Near(m.speed, ksrules::kMissileBoost) && m.pitch <= 87.0f);
    ksrules::Steer(m, 0.0f, 0.0f, true, 1.0f);
    CHECK(Near(m.speed, ksrules::kMissileBoost - ksrules::kMissileDownRate)); // no second boost
    // The AC-130's orbit: a quarter of the way round after a quarter of its turn.
    const float c[3] = {0.0f, 0.0f, 10.0f};
    float at[3];
    ksrules::Orbit(c, 100.0f, 200.0f, 0.0f, ksrules::kAc130TurnSeconds / 4.0f, ksrules::kAc130TurnSeconds, at);
    CHECK(Near(at[0], 0.0f) && Near(at[1], 100.0f) && Near(at[2], 210.0f));
}

static void AimMath() {
    // A missile's flight sound: full near the player, fading with the distance, never 0 (0 stops it).
    CHECK(Near(aim::MissileLoopLevel(0.0f), 1.0f) && Near(aim::MissileLoopLevel(25.0f), 1.0f));
    CHECK(Near(aim::MissileLoopLevel(100.0f), 0.25f) && aim::MissileLoopLevel(250.0f) < aim::MissileLoopLevel(100.0f));
    CHECK(aim::MissileLoopLevel(3000.0f) > 0.0f);
    // Heading 0 looks along +Y; 90 looks along -X (headings grow to the left).
    aim::Vec d = aim::Direction(0.0f, 0.0f);
    CHECK(Near(d.x, 0.0f) && Near(d.y, 1.0f) && Near(d.z, 0.0f));
    d = aim::Direction(0.0f, 90.0f);
    CHECK(Near(d.x, -1.0f) && Near(d.y, 0.0f));
    // A yaw offset to the right while facing +Y points toward +X; pitch up raises z.
    d = aim::Direction(0.0f, 0.0f, 10.0f, 0.0f);
    CHECK(d.x > 0.1f && d.y > 0.9f);
    d = aim::Direction(0.0f, 0.0f, 0.0f, 30.0f);
    CHECK(Near(d.z, 0.5f) && Near(std::sqrt(d.x * d.x + d.y * d.y + d.z * d.z), 1.0f));
    // Crosshair: a cone as wide as half the FOV reaches the screen edge (0.5).
    CHECK(Near(aim::CrosshairGap(25.0f, 50.0f), 0.5f));
    CHECK(aim::CrosshairGap(1.0f, 50.0f) < aim::CrosshairGap(3.0f, 50.0f));
    CHECK(aim::CrosshairGap(0.0f, 50.0f) == 0.0f);
    CHECK(aim::IsHeadshot({0, 0, 1.7f}, {0, 0.1f, 1.75f}) && !aim::IsHeadshot({0, 0, 1.2f}, {0, 0, 1.75f}));
    // MW2 hit locations from a standing skeleton facing +y (right hand on +x).
    const aim::Vec sk[aim::kJointCount] = {
        {0, 0, 1.65f},     {0, 0, 1.52f},      {0, 0, 1.30f},      {0, 0, 0.98f},  // head neck spine2 pelvis
        {0.20f, 0, 1.45f}, {0.25f, 0, 1.17f},  {0.28f, 0, 0.92f},                  // right arm
        {-0.20f, 0, 1.45f}, {-0.25f, 0, 1.17f}, {-0.28f, 0, 0.92f},                // left arm
        {0.10f, 0, 0.95f}, {0.10f, 0, 0.52f},  {0.10f, 0, 0.08f},                  // right leg
        {-0.10f, 0, 0.95f}, {-0.10f, 0, 0.52f}, {-0.10f, 0, 0.08f},                // left leg
    };
    CHECK(aim::HitLocation({0, -0.1f, 1.66f}, sk) == 2);   // face
    CHECK(aim::HitLocation({0, 0, 1.76f}, sk) == 1);       // top of the head: helmet
    CHECK(aim::HitLocation({0, -0.15f, 1.32f}, sk) == 4);  // chest
    CHECK(aim::HitLocation({0, -0.14f, 1.05f}, sk) == 5);  // belly
    CHECK(aim::HitLocation({0.28f, -0.04f, 1.30f}, sk) == 6); // right upper arm
    CHECK(aim::HitLocation({-0.11f, -0.05f, 0.30f}, sk) == 15); // left shin
    CHECK(aim::HitLocation({0.12f, -0.08f, 0.05f}, sk) == 16);  // right foot
    CHECK(Near(aim::HealthFraction(150, 200), 0.5f) && aim::HealthFraction(90, 200) == 0.0f);
    CHECK(aim::HealthFor(1.0f, 200) == 200 && aim::HealthFor(0.25f, 200) == 125);
}

static void HostData() {
    const auto d = hostdata::Parse(
        "; comment\n[Melee]\nclip = melee@knife@streamed_core_fps, knife_short_range_0\n"
        "[Crouch]\nMovement = move_crouch_proto\nstrafe=move_aim_strafe_crouch_2h\n"
        "[Sounds]\nhit = Target_Hit_Body_Black, DLC_GR_Bunker_Shooting_Range_Sounds\nkill = broken\n");
    CHECK(d.meleeClip.Valid() && d.meleeClip.b == "knife_short_range_0");
    CHECK(d.crouchMovement == "move_crouch_proto" && d.crouchStrafe == "move_aim_strafe_crouch_2h");
    CHECK(d.hitSound.Valid() && d.hitSound.b == "DLC_GR_Bunker_Shooting_Range_Sounds");
    CHECK(!d.killSound.Valid() && !d.headshotSound.Valid());
    CHECK(!hostdata::ParsePair("a, b, c").Valid() && !hostdata::ParsePair(", b").Valid());
}

static void MenuModel() {
    menu::Model m;
    int primary = -1;
    m.items.push_back(menu::Flag("CODV mode", "", false));
    m.items.push_back(menu::Choice("Primary", "Primary", 0, {"Carbine", "SMG", "Sniper"}, [&](float v) { primary = static_cast<int>(v); }));
    m.items.push_back(menu::Number("Recoil", "RecoilScale", 1.0f, 0.25f, 2.0f, 0.25f, "%.2fx"));
    m.Move(1);
    menu::Item* it = m.Change(-1); // wraps to the last weapon
    CHECK(it && it->Text() == "Primary: Sniper" && it->Serialized() == "2");
    if (it && it->apply) it->apply(it->value);
    CHECK(primary == 2);
    m.Move(1);
    CHECK(m.Change(1) && m.items[2].Text() == "Recoil: 1.25x");
    // A label that follows another setting (the attachment rows name the gun they dress).
    m.items[2].title = [&] { return std::string("Recoil (") + (primary == 2 ? "Sniper" : "other") + ")"; };
    CHECK(m.items[2].Shown() == "Recoil (Sniper)" && m.items[2].Text() == "Recoil (Sniper): 1.25x" &&
          m.items[2].label == "Recoil");
    // A choice offering some of its values (an attachment row offers what its gun takes): the others are
    // skipped either way, and one held that is not offered says so.
    m.items[1].allowed = [](int v) { return v != 1; };
    m.items[1].value = 0;
    CHECK(m.items[1].Step(1) && m.items[1].value == 2.0f && m.items[1].Step(-1) && m.items[1].value == 0.0f);
    m.items[1].value = 1;
    CHECK(m.items[1].Value() == "SMG (not offered)");

    // Sections: the first page lists the items before any section and the sections; a section
    // opens on +1 and shows its own items; Back returns to it on the first page, then closes.
    menu::Model p;
    p.items.push_back(menu::Flag("CODV mode", "", false));
    p.items.push_back(menu::Section("Weapons"));
    p.items.push_back(menu::Number("Recoil", "RecoilScale", 1.0f, 0.25f, 2.0f, 0.25f, "%.2fx"));
    p.items.push_back(menu::Section("HUD"));
    p.items.push_back(menu::Flag("Crosshair", "Crosshair", true));
    p.items.push_back(menu::Flag("Hitmarker", "Hitmarker", true));
    CHECK(p.Visible() == std::vector<int>({0, 1, 3}) && p.Title() == "CODV");
    p.Move(2);
    CHECK(p.Change(-1) == nullptr && p.page == -1); // left on a section: nothing
    CHECK(p.Change(1) == nullptr && p.page == 3 && p.Title() == "HUD");
    CHECK(p.Visible() == std::vector<int>({4, 5}) && p.cursor == 0);
    p.Move(1);
    menu::Item* hm = p.Change(1);
    CHECK(hm && hm->key == "Hitmarker" && hm->value == 0.0f);
    CHECK(p.Back() && p.page == -1 && p.cursor == 2 && !p.Back());
    CHECK(p.items[1].Text() == "Weapons  >" && !p.items[1].Step(1));
    CHECK(p.SectionSize(1) == 1 && p.SectionSize(3) == 2);
    CHECK(p.items[4].Value() == "On" && p.items[2].Value() == "1.00x" && p.items[1].Value().empty());

    // Actions: pressed (+1) they run and change nothing; -1 does nothing.
    menu::Model a;
    int pressed = 0;
    a.items.push_back(menu::Action("Test", [&](float) { ++pressed; }));
    CHECK(a.Change(-1) == nullptr);
    menu::Item* act = a.Change(1);
    CHECK(act && act->key.empty() && act->Value().empty());
    if (act && act->apply) act->apply(act->value);
    CHECK(pressed == 1 && a.items[0].value == 0.0f);
}

static void SurfaceMap() {
    CHECK(surfaces::ForMaterial(surfaces::Hash("GRASS_LONG")) == surfaces::kGrass);
    CHECK(surfaces::ForMaterial(surfaces::Hash("METAL_SOLID_SMALL")) == surfaces::kMetal);
    CHECK(surfaces::ForMaterial(surfaces::Hash("TARMAC")) == surfaces::kAsphalt);
    CHECK(surfaces::ForMaterial(0x12345678u) == surfaces::kConcrete);
    CHECK(surfaces::Hash("concrete") == surfaces::Hash("CONCRETE"));
}

static void HudHelpers() {
    CHECK(hud::AmmoText(30, 90) == "30 / 90");
    CHECK(hud::LowAmmo(7, 30) && !hud::LowAmmo(8, 30) && !hud::LowAmmo(0, 0));
    CvOutput o{};
    o.flags = CV_OUT_ACTIVE;
    o.state = CV_STATE_READY;
    CHECK(hud::CrosshairVisible(o));
    o.hud.ads = 0.8f;
    CHECK(!hud::CrosshairVisible(o)); // aiming down sights
    o.hud.ads = 0.0f;
    o.state = CV_STATE_SPRINTING;
    CHECK(!hud::CrosshairVisible(o));
    o.state = CV_STATE_READY;
    o.flags = 0;
    CHECK(!hud::CrosshairVisible(o)); // GTA's own weapon
    pad::Chord chord;
    CHECK(!chord.Pressed(0x0220, 0x0220)); // held while loading: not a press
    CHECK(!chord.Pressed(0, 0x0220) && chord.Pressed(0x0220, 0x0220));
}

static void Mw2Input() {
    using mw2input::Raw;
    using mw2input::Stance;
    mw2input::Mapper m;
    mw2input::Settings st;
    const auto frame = [&](Raw r) {
        r.dt = 1.0f / 60.0f;
        return m.Map(r, st);
    };
    // Move: GTA's y grows backwards; full forward and strafe right.
    Raw r;
    r.moveY = -1.0f, r.moveX = 1.0f;
    CvMoveInput in = frame(r);
    CHECK(in.forward == 127 && in.right == 127 && in.buttons == 0);
    // Caps Lock held: a walk (part of the run, no button); sprint wins over it.
    r.walk = true;
    in = frame(r);
    CHECK(in.forward > 40 && in.forward < 60 && in.right == in.forward && in.buttons == 0);
    r.sprint = true;
    in = frame(r);
    CHECK(in.forward == 127 && (in.buttons & CV_MW2_SPRINT));
    Raw fr;
    fr.frag = true;
    CHECK(frame(fr).buttons == CV_MW2_FRAG);
    Raw sm;
    sm.smoke = true;
    CHECK(frame(sm).buttons == CV_MW2_SMOKE); // T: MW2's smoke button (the special grenade)
    // Number keys: 1 primary, 2 secondary, 3 sniper, 5 launcher (loadout slots 0..3).
    const std::uint32_t want[5] = {0u, 2u, 3u, 4u, 5u};
    for (int k = 1; k <= 4; ++k) {
        Raw sr;
        sr.slot = k;
        CHECK(frame(sr).weapon_request == want[k]);
    }
    // Milliseconds carry their fractions: 60 frames of 1/60 s are 1000 ms.
    m.Reset();
    std::uint32_t total = 0;
    for (int i = 0; i < 60; ++i) total += frame(Raw{}).msec;
    CHECK(total == 999 || total == 1000);
    // Mouse: right and down turn right (yaw left +) and look down (pitch up +).
    r = Raw{};
    r.lookX = 0.1f, r.lookY = 0.1f;
    in = frame(r);
    CHECK(in.yaw_delta < 0.0f && in.pitch_delta < 0.0f);
    st.invertLook = true;
    CHECK(frame(r).pitch_delta > 0.0f);
    st.invertLook = false;
    // Pad: inside the dead zone nothing, full stick the yaw speed.
    r = Raw{};
    r.mouse = false, r.lookX = 0.05f;
    CHECK(frame(r).yaw_delta == 0.0f);
    r.lookX = 1.0f;
    CHECK(std::fabs(frame(r).yaw_delta + st.padYawSpeed / 60.0f) < 1e-3f);
    // Kick: up and right move the view up and right.
    in = m.Map(Raw{}, st, 0.5f, 0.25f);
    CHECK(Near(in.pitch_delta, 0.5f) && Near(in.yaw_delta, -0.25f));
    // Stance: tap duck crouches, tap again stands; hold goes prone.
    m.Reset();
    Raw duck;
    duck.duck = true;
    frame(duck);
    in = frame(Raw{});
    CHECK(m.stance() == Stance::Crouch && (in.buttons & CV_MW2_CROUCH) && !(in.buttons & CV_MW2_PRONE));
    frame(duck);
    frame(Raw{});
    CHECK(m.stance() == Stance::Stand);
    for (int i = 0; i < 30; ++i) frame(duck); // half a second
    in = frame(Raw{});
    CHECK(m.stance() == Stance::Prone && (in.buttons & CV_MW2_PRONE) && !(in.buttons & CV_MW2_CROUCH));
    // Jump while prone: up to crouch, and the jump is eaten until released.
    Raw jump;
    jump.jump = true;
    in = frame(jump);
    CHECK(m.stance() == Stance::Crouch && !(in.buttons & CV_MW2_JUMP));
    CHECK(!(frame(jump).buttons & CV_MW2_JUMP));
    frame(Raw{});
    in = frame(jump);
    CHECK(m.stance() == Stance::Stand && !(in.buttons & CV_MW2_JUMP));
    frame(Raw{});
    CHECK(frame(jump).buttons & CV_MW2_JUMP); // standing: a real jump
    // Sprint forward while crouched stands up and sprints.
    m.Reset(Stance::Crouch);
    Raw run;
    run.sprint = true, run.moveY = -1.0f;
    in = frame(run);
    CHECK(m.stance() == Stance::Stand && (in.buttons & CV_MW2_SPRINT) && !(in.buttons & CV_MW2_CROUCH));
    // Slide: sprinting, the duck press crouches at once (no tap wait) and holding does not go prone;
    // a jump out of the slide stands up and jumps in the same frame.
    m.Reset();
    frame(run); // already sprinting
    m.SetMoveFlags(CV_MOVE_SPRINTING | CV_MOVE_ON_GROUND);
    Raw slide = run;
    slide.duck = true;
    in = frame(slide);
    CHECK(m.stance() == Stance::Crouch && (in.buttons & CV_MW2_CROUCH));
    m.SetMoveFlags(CV_MOVE_SLIDING | CV_MOVE_ON_GROUND);
    st.dive = false; // (the dive is checked below)
    for (int i = 0; i < 30; ++i) frame(slide);
    CHECK(m.stance() == Stance::Crouch);
    st.dive = true;
    Raw slideJump;
    slideJump.jump = true;
    in = frame(slideJump);
    CHECK(m.stance() == Stance::Stand && (in.buttons & CV_MW2_JUMP));
    // Dive: duck held through the slide goes prone after a moment (the runtime dives).
    m.Reset();
    frame(run);
    m.SetMoveFlags(CV_MOVE_SPRINTING | CV_MOVE_ON_GROUND);
    frame(slide);
    m.SetMoveFlags(CV_MOVE_SLIDING | CV_MOVE_ON_GROUND);
    for (int i = 0; i < 6; ++i) frame(slide);
    CHECK(m.stance() == Stance::Crouch);
    for (int i = 0; i < 10; ++i) frame(slide);
    in = frame(slide);
    CHECK(m.stance() == Stance::Prone && (in.buttons & CV_MW2_PRONE));
    m.SetMoveFlags(0);
    st.slide = false;
    m.Reset();
    frame(run);
    m.SetMoveFlags(CV_MOVE_SPRINTING);
    frame(slide);
    CHECK(m.stance() == Stance::Stand); // off: the tap rule (crouch on release)
    st.slide = true;
    m.SetMoveFlags(0);
    // The pad's lean: L3 held with the stick pushed sideways leans (no strafe), and that press
    // neither crouches nor goes prone.
    {
        m.Reset();
        Raw pl;
        pl.mouse = false, pl.duck = true, pl.moveX = 0.9f;
        CvMoveInput li{};
        for (int i = 0; i < 40; ++i) li = frame(pl);
        CHECK((li.buttons & CV_MW2_LEAN_RIGHT) && li.right == 0 && m.stance() == Stance::Stand);
        Raw rel;
        rel.mouse = false;
        frame(rel);
        CHECK(m.stance() == Stance::Stand);
        pl.moveX = -0.9f;
        CHECK(frame(pl).buttons & CV_MW2_LEAN_LEFT);
        m.Reset();
    }
    // Lean: Q / E held send CODV's lean bits; both held, neither.
    {
        Raw l;
        l.leanLeft = true;
        CHECK(frame(l).buttons & CV_MW2_LEAN_LEFT);
        l.leanRight = true;
        CHECK(!(frame(l).buttons & (CV_MW2_LEAN_LEFT | CV_MW2_LEAN_RIGHT)));
        l.leanLeft = false;
        CHECK(frame(l).buttons & CV_MW2_LEAN_RIGHT);
    }
    // Reload, melee and the next-weapon press.
    Raw act;
    act.reload = true, act.melee = true, act.nextWeapon = true;
    in = frame(act);
    CHECK((in.buttons & CV_MW2_RELOAD) && (in.buttons & CV_MW2_MELEE) && in.weapon_request == 1);
    CHECK(frame(Raw{}).weapon_request == 0);
    // ADS narrows MW2's lens towards the weapon's zoom FOV (never widens it).
    CHECK(Near(mw2input::LensFov(65.0f, 50.0f, 0.0f), 65.0f) && Near(mw2input::LensFov(65.0f, 50.0f, 1.0f), 50.0f));
    CHECK(Near(mw2input::LensFov(65.0f, 50.0f, 0.5f), 57.5f) && Near(mw2input::LensFov(65.0f, 80.0f, 1.0f), 65.0f));
    CHECK(Near(mw2input::LensFov(65.0f, 0.0f, 1.0f), 65.0f));
    // View model light: full at noon, dim at midnight, softer indoors.
    const mw2input::Light noon = mw2input::ViewmodelLight(12, 0, false), night = mw2input::ViewmodelLight(0, 30, false);
    CHECK(Near(noon.key, 1.0f) && night.key < 0.2f && mw2input::ViewmodelLight(6, 0, false).key > night.key);
    CHECK(mw2input::ViewmodelLight(12, 0, true).key < noon.key);
    // The frame behind the gun: a dark street darkens it, a bright one keeps it lit; unmeasured: the clock's.
    CHECK(Near(mw2input::SceneLight(noon, -1.0f).key, noon.key));
    CHECK(mw2input::SceneLight(noon, 0.03f).key < 0.25f && mw2input::SceneLight(noon, 0.45f).key > 0.9f);
    CHECK(mw2input::SceneLight(noon, 0.1f).key < 0.35f); // a night street: far darker on screen too
    CHECK(mw2input::SceneLight(night, 0.4f).key > night.key && mw2input::SceneLight(night, 0.4f).ambient > night.ambient);
    // MW2's cg_fov 65 is about 51.1 degrees vertical.
    CHECK(std::fabs(mw2input::VerticalFov(65.0f) - 51.07f) < 0.05f);
}

static void DdsFiles() {
    // An 8x8 DXT1 with its 4x4, 2x2 and 1x1 levels (8 bytes per 4x4 block).
    std::vector<std::uint8_t> f(128, 0);
    std::memcpy(f.data(), "DDS ", 4);
    const auto put = [&](std::size_t at, std::uint32_t v) { std::memcpy(f.data() + at, &v, 4); };
    put(4, 124), put(12, 8), put(16, 8), put(28, 4), put(80, 0x4);
    std::memcpy(f.data() + 84, "DXT1", 4);
    f.resize(128 + 32 + 8 + 8 + 8, 0xAB);
    dds::Texture t;
    std::string error;
    CHECK(dds::Parse(f, t, error) && t.kind == dds::Kind::Bc1 && t.levels == 4 && t.width == 8);
    CHECK(t.offset[1] == 32 && t.pitch[0] == 16 && t.pitch[3] == 8 && t.data.size() == 56);
    // Truncated: levels past the end are dropped; a bad magic is refused.
    f.resize(128 + 32 + 4);
    CHECK(dds::Parse(f, t, error) && t.levels == 1);
    f[0] = 'X';
    CHECK(!dds::Parse(f, t, error));
}

// F5a: the GTA audio bridge's ring and level helpers (ported from SK8V).
void GtaAudioDsp() {
    using namespace gtaaudio;
    GtaRingBuffer* r = NewStreamRing(4096, 960);
    CHECK(r && r->size == 4096 && r->useLock == 1 && r->references == 1);
    CHECK(RingAvailable(r) == 2048); // primed to half the ring: GTA's startup gate
    std::int16_t pcm[512];
    for (int i = 0; i < 512; ++i) pcm[i] = static_cast<std::int16_t>(i);
    PushResult p = RingPush(r, pcm, sizeof(pcm));
    CHECK(p.written == sizeof(pcm) && p.resynced == 0 && RingAvailable(r) == 2048 + 1024);
    p = RingPush(r, pcm, sizeof(pcm));
    CHECK(p.written == 1024 && RingAvailable(r) == 4096); // full: never overwrites unread audio
    CHECK(RingPush(r, pcm, sizeof(pcm)).written == 0);
    r->available = -100; // the reader ran past the writer
    p = RingPush(r, pcm, 64);
    CHECK(p.resynced == 100 && p.written == 64 && RingAvailable(r) == 64);
    CHECK(AudioShouldPause(1000, 900, true) && AudioShouldPause(1300, 1000, false) && !AudioShouldPause(1100, 1000, false));
    const float in[3] = {0.5f, -2.0f, 0.0f};
    std::int16_t out[3];
    FloatToPcm16(in, out, 3, 1.0f, 1.0f);
    CHECK(out[0] == 16384 && out[1] == -32767 && out[2] == 0);
    Limiter lim;
    lim.Init(48000.0);
    float x[4] = {0.5f, 2.0f, 0.5f, 0.1f};
    lim.Process(x, 4, 1.0f);
    CHECK(std::fabs(x[1]) <= 0.892f && x[0] == 0.5f); // the peak meets the -1 dBFS ceiling
}

static void Mw2HudLayout() {
    using namespace hudrender;
    const bool all[3] = {true, true, true};
    CvMw2Hud h{};
    h.size = sizeof(h);
    h.flags = CV_HUD_CROSSHAIR;
    h.crosshair_alpha = 0.5f;
    h.gap[0] = h.gap[1] = 20.0f;
    h.side_size = 8.0f;
    h.center_size = 4.0f;
    // 1920x1080: 2.25 pixels per unit, centre (960, 540).
    std::vector<Quad> q = Layout(h, 1920, 1080, all);
    CHECK(q.size() == 5);
    CHECK(std::fabs(q[0].x0 - (960 - 9)) < 0.01f && std::fabs(q[0].y0 - (540 - 45 - 9)) < 0.01f); // top side
    CHECK(std::fabs(q[1].x0 - (960 + 45 - 9)) < 0.01f && q[1].u[0] == 0 && q[1].v[0] == 1);       // right, turned once
    CHECK(q[0].a == 0.5f && q[4].image == kCenter && std::fabs(q[4].x1 - q[4].x0 - 9) < 0.01f);
    const bool noSide[3] = {false, false, true};
    CHECK(Layout(h, 1920, 1080, noSide).empty());
    // The scope: one 480x480 quad centred, black on both sides at 16:9.
    h.flags = CV_HUD_OVERLAY;
    h.overlay_alpha = 1.0f;
    h.overlay_size[0] = h.overlay_size[1] = 480.0f;
    q = Layout(h, 1920, 1080, all);
    CHECK(q.size() == 3 && q[0].image == kOverlay);
    CHECK(std::fabs(q[0].x0 - 420) < 0.01f && q[0].y0 == 0 && std::fabs(q[0].y1 - 1080) < 0.01f);
    CHECK(q[1].image == kSolid && q[1].r == 0 && q[1].x1 == 420 && q[2].x0 == 1500);
    // Small overlays: four mirrored quarters.
    h.flags = CV_HUD_OVERLAY | CV_HUD_OVERLAY_FOUR_QUADS;
    h.overlay_size[0] = 240.0f, h.overlay_size[1] = 240.0f;
    q = Layout(h, 1920, 1080, all);
    CHECK(q.size() >= 4 && q[1].u[0] == 1 && q[2].v[0] == 1 && q[3].u[0] == 1 && q[3].v[0] == 1);
}


#ifdef CODV_EXPERIMENTAL
// experimental/ (local only, never published): its own rules' checks.
#include "experimental_tests.h"
#endif

static void JuggernautRules() {
    using namespace jugg;
    CHECK(MaxAlive(3) == 0 && MaxAlive(4) == 1 && MaxAlive(5) == 3 && MaxAlive(5) == kMaxJuggernauts);
    CHECK(AfterDeathMs(0.0f) == 45000 && AfterDeathMs(0.5f) == 75000 && AfterDeathMs(0.99f) == 105000);
    CHECK(AfterSpawnMs(0.0f) == 90000 && AfterSpawnMs(0.5f) == 120000 && AfterSpawnMs(0.99f) == 150000);
    CHECK(AfterSpawnMs(0.0f) > AfterDeathMs(0.0f)); // a second one never comes as soon as a replacement
    CHECK(Chance(3) == 0.0f && Chance(4) > 0.0f && Chance(5) > Chance(4) && Chance(5) < 1.0f);
    CHECK(kHealth > 1000 && kArmour > 0 && kMoveRate < 1.0f);
    CHECK(kAccuracy > 0 && kAccuracy < 20 && kShootRate > 0 && kShootRate < 100); // a threat, not a marksman
    CHECK(kMinigunChance > 0.0f && kMinigunChance <= 0.05f && kMinigunAccuracy < kAccuracy); // rare, and looser
    CHECK(IntroShot(0) == 0 && IntroShot(kShotMs) == 1 && IntroShot(kIntroMs - 1) == 2 && IntroShot(99999) == 2);
    float pitch = 0, heading = 0;
    const float o[3] = {0, 0, 0}, north[3] = {0, 10, 0}, west[3] = {-10, 0, 10};
    LookAt(o, north, pitch, heading);
    CHECK(Near(heading, 0.0f) && Near(pitch, 0.0f));
    LookAt(o, west, pitch, heading); // GTA headings grow to the left: west is 90
    CHECK(Near(heading, 90.0f, 0.01f) && Near(pitch, 45.0f, 0.01f));
}

static void EquipmentRules() {
    using namespace equip;
    CHECK(kFrag == 0 && kSemtex == 1 && kC4 == 2 && kClaymore == 3 && kThrowingKnife == 4); // CV_OPT_LETHAL's values
    // The throwing knife strikes whoever stands where it landed (not a step away, not a floor above).
    const float struck[3] = {0.0f, 0.0f, 1.2f}, ped[3] = {0.4f, 0.2f, 1.0f}, aside[3] = {1.5f, 0.0f, 1.0f};
    const float upstairs[3] = {0.0f, 0.0f, 4.0f};
    CHECK(KnifeStruck(struck, ped) && !KnifeStruck(struck, aside) && !KnifeStruck(struck, upstairs));
    CHECK(Near(kRadius, 6.5024f, 0.01f) && kMaxPlaced >= 2);
    CHECK(DoubleTap(200) && !DoubleTap(0) && !DoubleTap(kDoubleTapMs + 1));
    // A Claymore facing north (heading 0) sees ahead, not behind, beside, too far or high above.
    const float at[3] = {0.0f, 0.0f, 0.0f};
    const float ahead[3] = {0.3f, 3.0f, 0.5f}, behind[3] = {0.0f, -2.0f, 0.0f}, side[3] = {3.0f, 0.5f, 0.0f};
    const float distant[3] = {0.0f, 6.0f, 0.0f}, above[3] = {0.0f, 2.0f, 4.0f};
    CHECK(InCone(at, 0.0f, ahead) && !InCone(at, 0.0f, behind) && !InCone(at, 0.0f, side));
    CHECK(!InCone(at, 0.0f, distant) && !InCone(at, 0.0f, above));
    const float west[3] = {-3.0f, 0.0f, 0.0f}; // GTA headings grow to the left: 90 faces west
    CHECK(InCone(at, 90.0f, west) && !InCone(at, 0.0f, west));
}

static void TracerRules() {
    using namespace tracers;
    // Who draws one: off never; MW2's about one shot in five, the heavy guns always; every shot always.
    CHECK(!Draws(kOff, true, 0.0f) && Draws(kMw2, false, 0.1f) && !Draws(kMw2, false, 0.5f) && Draws(kMw2, true, 0.9f));
    CHECK(Draws(kEvery, false, 0.99f) && ClampMode(-1) == kOff && ClampMode(7) == kEvery);
    // The streak: grows from the gun, runs at MW2's speed, never past the end, gone once its tail gets there.
    float head = 0.0f, tail = 0.0f;
    CHECK(Streak(0, 50.0f, false, head, tail) && head == 0.0f && tail == 0.0f);
    CHECK(Streak(100, 50.0f, false, head, tail) && Near(head, kSpeed * 0.1f) && Near(tail, kSpeed * 0.1f - kLength));
    CHECK(Streak(270, 50.0f, false, head, tail) && head == 50.0f && tail < 50.0f);
    CHECK(!Streak(2000, 50.0f, false, head, tail));
    CHECK(Streak(270, 50.0f, true, head, tail) && head - tail > kLength); // the heavy streak is longer
    // The muzzle: low right from the hip, just under the centre aiming down the sights, sliding in between.
    float ahead = 0.0f, right = 0.0f, down = 0.0f;
    Muzzle(0.0f, ahead, right, down);
    CHECK(Near(right, kHipRight) && Near(down, kHipDown) && Near(ahead, kMuzzleAhead));
    Muzzle(1.0f, ahead, right, down);
    CHECK(right == 0.0f && Near(down, kAdsDown));
    Muzzle(0.5f, ahead, right, down);
    CHECK(right > 0.0f && right < kHipRight && down < kHipDown && down > kAdsDown);
    Muzzle(3.0f, ahead, right, down);
    CHECK(right == 0.0f); // past full ADS: still the centre
}

static void HeartbeatRules() {
    using namespace heartbeat;
    // Facing north (heading 0): ahead is north, the right is east; behind, too distant or too wide is off.
    Dot d;
    CHECK(Project(0.0f, 20.0f, 0.0f, d) && Near(d.s, 0.5f) && Near(d.t, 0.5f) && Near(d.d, 0.5f));
    CHECK(Project(10.0f, 10.0f, 0.0f, d) && d.s > 0.5f && Near(d.t, 0.75f));
    CHECK(!Project(0.0f, -5.0f, 0.0f, d) && !Project(0.0f, kRange + 1.0f, 0.0f, d));
    CHECK(!Project(kRange, 5.0f, 0.0f, d));
    // GTA headings grow to the left: facing west (90), west is ahead and north is on the right.
    CHECK(Project(-20.0f, 0.0f, 90.0f, d) && Near(d.s, 0.5f) && Near(d.t, 0.5f));
    CHECK(Project(-10.0f, 10.0f, 90.0f, d) && d.s > 0.5f);
    // The sweep: from the player to the distant corners in kSweepMs; a dot fades to kFadeTo by the next pulse.
    CHECK(Sweep(0) == 0.0f && Near(Sweep(kSweepMs), Reach()) && Reach() > 1.0f);
    CHECK(Fade(0.0f) == 1.0f && Near(Fade(static_cast<float>(kPeriodMs)), kFadeTo) && Near(Fade(1e6f), kFadeTo));
    // A display: a dot shows once the sweep reaches it, an old one until the sweep passes where it was.
    Display screen;
    std::vector<Shown> shown;
    CHECK(screen.Due(100) && screen.Frame(100, shown) == 0.0f && shown.empty());
    Dot close{0.5f, 0.75f, 0.25f}, distant{0.5f, 0.1f, 0.9f};
    screen.Pulse(1000, {close, distant});
    CHECK(!screen.Due(1000 + kPeriodMs - 1) && screen.Due(1000 + kPeriodMs));
    screen.Frame(1000, shown);
    CHECK(shown.empty());
    screen.Frame(1000 + static_cast<std::uint32_t>(FoundAt(0.5f)), shown);
    CHECK(shown.size() == 1 && Near(shown[0].t, 0.75f) && shown[0].alpha > 0.9f);
    screen.Frame(1000 + kSweepMs, shown);
    CHECK(shown.size() == 2);
    // The next pulse finds nobody: the old dots stay until the sweep passes them, faded.
    screen.Pulse(1000 + kPeriodMs, {});
    screen.Frame(1000 + kPeriodMs + static_cast<std::uint32_t>(FoundAt(0.5f)), shown);
    CHECK(shown.size() == 1 && Near(shown[0].t, 0.1f) && shown[0].alpha < 0.5f);
    screen.Frame(1000 + kPeriodMs + kSweepMs, shown);
    CHECK(shown.empty());
    // Never more than kMaxDots.
    screen.Pulse(9000, std::vector<Dot>(40, close));
    screen.Frame(9000 + kSweepMs, shown);
    CHECK(static_cast<int>(shown.size()) == kMaxDots);
    screen.Clear();
    CHECK(screen.Due(9001) && screen.Frame(9001, shown) == 0.0f && shown.empty());
}

static void MissionLogRules() {
    using namespace missionlog;
    Snapshot a, b;
    CHECK(Changes(a, b).empty());
    // The edges, named; ammo and health only in the full line.
    b.mission = b.cutscene = true;
    b.control = false;
    b.ammo = 30, b.health = 150;
    CHECK(Changes(a, b) == "mission started, cutscene on, control taken");
    b = a;
    b.character = kFranklin;
    b.inVehicle = true, b.vehicle = 0xB779A091u;
    b.weapon = 0x1B06D571u, b.wanted = 2, b.blocked = "cutscene";
    CHECK(Changes(a, b) == "now Franklin, in vehicle B779A091, GTA weapon 00000000 -> 1B06D571, wanted 0 -> 2, hands off: cutscene");
    CHECK(Changes(b, a).find("on foot") != std::string::npos && Changes(b, a).find("hands off: none") != std::string::npos);
    // A checkpoint or a scripted move: a teleport; a step is not.
    b = a;
    b.pos[0] = kJump + 5.0f;
    CHECK(Changes(a, b).find("teleported 35 m") != std::string::npos);
    b.pos[0] = 2.0f;
    CHECK(Changes(a, b).empty());
    b.dead = true, b.codv = true;
    CHECK(Changes(a, b) == "player dead, CODV on");
    // The full line: who, where, with what.
    Snapshot s;
    s.character = kTrevor, s.mission = true, s.codv = true, s.blocked = "cutscene", s.health = 200;
    const std::string line = Line(s);
    CHECK(line.find("Trevor in a mission, CODV on (hands off: cutscene), health 200") == 0);
    CHECK(std::string(CharacterName(9)) == "?");
}

static void DoorRules() {
    using namespace doors;
    // A door leaf: door-high, door-wide, thin (either horizontal axis); not a gate, a post or a wardrobe.
    const float lo[3] = {0.0f, -0.05f, 0.0f}, leaf[3] = {0.95f, 0.05f, 2.1f}, turned[3] = {0.1f, 0.9f, 2.1f};
    CHECK(DoorShaped(lo, leaf) && ThinAxis(lo, leaf) == 1);
    const float lo0[3] = {0.0f, 0.0f, 0.0f};
    CHECK(DoorShaped(lo0, turned) && ThinAxis(lo0, turned) == 0);
    const float gate[3] = {4.0f, 0.1f, 2.5f}, post[3] = {0.2f, 0.2f, 2.5f}, wardrobe[3] = {1.0f, 0.6f, 2.0f}, low[3] = {1.0f, 0.1f, 1.0f};
    CHECK(!DoorShaped(lo0, gate) && !DoorShaped(lo0, post) && !DoorShaped(lo0, wardrobe) && !DoorShaped(lo0, low));
    // The game's locks hold; the rest open.
    CHECK(Locked(1) && Locked(2) && Locked(4) && !Locked(0) && !Locked(3) && !Locked(-1));
    // Opens near its plane over the leaf; not beside it or far off; away from the player.
    CHECK(Opens(0.5f, 0.8f, 0.0f, 0.95f) && Opens(-0.3f, -1.0f, 0.0f, 0.95f) && !Opens(1.6f, 0.5f, 0.0f, 0.95f));
    CHECK(!Opens(0.5f, 1.5f, 0.0f, 0.95f) && OpenRatio(0.5f) == -1.0f && OpenRatio(-0.5f) == 1.0f);
    // It swings at kSwingPerSecond, never past where it goes.
    CHECK(Near(Swing(0.0f, 1.0f, 100.0f), 0.3f) && Swing(0.9f, 1.0f, 500.0f) == 1.0f && Swing(-0.5f, 0.0f, 1000.0f) == 0.0f);
}

static void MinimapRules() {
    // The minimap's angle: whole degrees in 0..359 for any heading.
    CHECK(minimap::Angle(0.0f) == 0 && minimap::Angle(90.0f) == (minimap::kFlip ? 270 : 90));
    CHECK(minimap::Angle(359.7f) == 0 && minimap::Angle(-90.0f) == (minimap::kFlip ? 90 : 270));
    CHECK(minimap::Angle(720.0f + 45.0f) == (minimap::kFlip ? 315 : 45));
    for (int h = -720; h <= 720; h += 7) {
        const int a = minimap::Angle(static_cast<float>(h));
        CHECK(a >= 0 && a < 360);
    }
}

static void TacticalRules() {
    using namespace tactical;
    CHECK(kFlash == 1 && kStun == 2 && kSmoke == 3); // CV_OPT_TACTICAL's values
    CHECK(Near(kFlashRange, 20.32f, 0.01f) && kStunRange < kFlashRange);
    // Hostiles cower longer near the bang; a stun is briefer than a flash.
    CHECK(CowerMs(0.0f, false) == kFlashBlindMaxMs && CowerMs(kFlashRange, false) == kFlashBlindMinMs);
    CHECK(CowerMs(2.0f, true) < CowerMs(2.0f, false));
    // The player: near and looking at it is the whole of it, looking away a part.
    CHECK(Near(PlayerAmount(0.0f, kFlashRange, 1.0f), 1.0f) && PlayerAmount(0.0f, kFlashRange, -1.0f) < 0.5f);
    CHECK(Near(PlayerAmount(kFlashRange, kFlashRange, 1.0f), 0.0f));
    // The white holds, then fades away.
    CHECK(Near(Whiteness(1.0f, 100), 1.0f) && Whiteness(1.0f, kFlashHoldMaxMs + kFadeMs / 2) < 1.0f);
    CHECK(Whiteness(1.0f, kFlashHoldMaxMs + kFadeMs + 1) == 0.0f && Whiteness(0.0f, 10) == 0.0f);
}

static void ShieldRules() {
    const float at[2] = {0.0f, 0.0f};
    const float north[2] = {0.0f, 10.0f}, south[2] = {0.0f, -10.0f}, west[2] = {-10.0f, 0.0f};
    const float northEast[2] = {7.0f, 7.0f}; // 45 degrees off north
    // Facing north (heading 0): up in front it takes the shots from the north, not the south or the side.
    CHECK(shield::Stops(shield::kFront, 0.0f, at, north) && !shield::Stops(shield::kFront, 0.0f, at, south));
    CHECK(!shield::Stops(shield::kFront, 0.0f, at, west) && shield::Stops(shield::kFront, 0.0f, at, northEast));
    // On the back: the other way round.
    CHECK(shield::Stops(shield::kBack, 0.0f, at, south) && !shield::Stops(shield::kBack, 0.0f, at, north));
    // GTA's heading turns counter-clockwise: 90 faces west.
    CHECK(shield::Stops(shield::kFront, 90.0f, at, west) && !shield::Stops(shield::kFront, 90.0f, at, north));
    // No shield, or a hit from right on top: nothing stopped.
    CHECK(!shield::Stops(shield::kNone, 0.0f, at, north) && !shield::Stops(shield::kFront, 0.0f, at, at));
    // Bulletproof only while every threat is on the covered side: one behind takes it away.
    const float ahead[2][2] = {{0.0f, 10.0f}, {5.0f, 8.0f}};
    const float mixed[2][2] = {{0.0f, 10.0f}, {0.0f, -10.0f}};
    CHECK(shield::CoversAll(shield::kFront, 0.0f, at, ahead, 2) && !shield::CoversAll(shield::kFront, 0.0f, at, mixed, 2));
    CHECK(shield::CoversAll(shield::kFront, 0.0f, at, ahead, 0) && !shield::CoversAll(shield::kNone, 0.0f, at, ahead, 0));
}

static void RadarBox() {
    // 16:9, the default safe zone: the radar's box in the bottom left, about a seventh wide, a fifth high.
    float b[4];
    radarbox::Box(1.0f, 16.0f / 9.0f, b);
    CHECK(b[0] == 0.0f && b[3] == 1.0f && Near(b[2], 0.1406f + radarbox::kPad, 0.002f) && Near(b[1], 1.0f - 0.1762f - radarbox::kPad, 0.002f));
    float s[4];
    radarbox::Box(0.9f, 16.0f / 9.0f, s); // a smaller safe zone moves it in from the corner
    CHECK(s[2] > b[2] && s[1] < b[1]);
}

// MW2's Create-a-Class popups: groups, guns in MW2's order, attachments one after the other, the lists.
static void ClassScreen() {
    using cac::Key;
    cac::Catalog cat;
    // Guns 0 m4 (assault 1, place 0), 1 famas (assault, 1), 2 riot shield (group 5 alone), 3 usp (handguns 8),
    // 4 a gun MW2's menus do not offer.
    cat.gunGroups = {1u | 0u << 8, 1u | 1u << 8, 5u, 8u, 0u};
    // Bits 16.. name the attachment already on the gun: its pairs (here every other one).
    cat.takes = [](int key) -> std::uint32_t {
        const int gun = key & 0xffff, first = key >> 16;
        const std::uint32_t all = gun == 0 ? (1u << 3 | 1u << 6 | 1u << 9) : gun == 3 ? (1u << 14) : 0u;
        return all & ~(1u << first);
    };
    cat.attachments = 14;
    cat.lethals = {0, 1, 4, 3, 2};
    cat.specials = {1, 2, 3, 0};
    cat.perks[0] = {1, 2, 0};
    CHECK(cat.Guns(1) == (std::vector<int>{0, 1}));
    CHECK(cat.Groups(false) == (std::vector<int>{1, 5}) && cat.Groups(true) == (std::vector<int>{8}));

    cac::Class c;
    c.perks[0] = perks::kBling; // the second attachment is Bling's
    c.primary = 1;
    c.attach[0] = 3;
    cac::Screen s;
    // MW2's list of classes first: the cursor wraps, a class picked opens it on its primary.
    CHECK(s.list && s.cls == 0);
    s.Press(Key::Up, c, cat);
    CHECK(s.cls == cac::kClasses - 1);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    CHECK(s.Press(Key::Accept, c, cat) && !s.list && s.picked == 1 && s.slot == cac::kPrimary);
    s.picked = -1;
    CHECK(s.Press(Key::Accept, c, cat) && s.Top()->kind == cac::kGroups);
    CHECK(s.Top()->items == (std::vector<int>{1, 5}) && s.Top()->cursor == 0); // the famas's group
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top()->kind == cac::kWeapons && s.Top()->arg == 1 && s.Top()->cursor == 1); // on the famas
    s.Press(Key::Up, c, cat);
    s.Press(Key::Accept, c, cat); // the M4: a new gun comes bare, its attachments next
    CHECK(c.primary == 0 && c.attach[0] == 0 && c.attach[1] == 0);
    CHECK(s.Top()->kind == cac::kAttachments && s.Top()->arg == 0);
    CHECK(s.Top()->items == (std::vector<int>{0, 3, 6, 9})); // "none" and what the M4 takes
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat); // ACOG, then the second attachment without it
    CHECK(c.attach[0] == 3 && s.Top()->arg == 1 && s.Top()->items == (std::vector<int>{0, 6, 9}));
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat); // FMJ: done, back on the slots
    CHECK(c.attach[1] == 6 && s.stack.empty() && s.slot == cac::kPrimary);

    // "None" first clears the second; Back closes one popup at a time, then the screen.
    s.Press(Key::Accept, c, cat);
    s.Press(Key::Accept, c, cat);
    s.Press(Key::Accept, c, cat); // the M4 again: kept with its attachments
    CHECK(c.attach[0] == 3 && c.attach[1] == 6 && s.Top()->cursor == 1);
    s.Press(Key::Up, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.attach[0] == 0 && c.attach[1] == 0 && s.stack.empty());
    s.Press(Key::Accept, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat); // the Riot Shield: its group is the gun, and it takes no attachment
    CHECK(c.primary == 2 && s.stack.empty());
    s.Press(Key::Accept, c, cat);
    CHECK(s.Press(Key::Back, c, cat) && s.stack.empty() && !s.list);
    CHECK(s.Press(Key::Back, c, cat) && s.list); // back on the classes
    CHECK(!s.Press(Key::Back, c, cat));          // close
    s.Press(Key::Accept, c, cat);                // the class again, on its primary
    CHECK(!s.list && s.slot == cac::kPrimary && s.picked == 1);

    // The secondary, the equipment, the perks; the slots wrap.
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kSecondary);
    s.Press(Key::Accept, c, cat);
    s.Press(Key::Accept, c, cat); // handguns: the USP alone, then its attachments (the tactical knife)
    CHECK(c.secondary == 3 && s.Top()->arg == 2 && s.Top()->items == (std::vector<int>{0, 14}));
    s.Press(Key::Back, c, cat);
    CHECK(s.Top()->kind == cac::kGroups); // back on the groups, the USP kept
    s.Press(Key::Back, c, cat);
    s.Press(Key::Down, c, cat); // keys 3 and 5's rows, then the equipment
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top()->kind == cac::kEquipmentList && s.Top()->items == cat.lethals);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.lethal == 4 && s.stack.empty()); // the throwing knife
    c.perks[0] = 0; // no perk 1 yet (Bling was only for the attachments above)
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top()->kind == cac::kPerks && s.Top()->arg == 0 && s.Top()->cursor == 2); // on "none"
    s.Press(Key::Up, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.perks[0] == 2);
    s.slot = cac::kPerk3;
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kDeathstreak); // under the perks, as MW2's
    cat.deathstreaks = {0, 1, 2, 3, 4};
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top() && s.Top()->kind == cac::kDeathstreaks && s.Top()->cursor == 0);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.deathstreak == 2 && s.stack.empty()); // Painkiller
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kFaction); // the soldier's faction last
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top() && s.Top()->kind == cac::kFactions && s.Top()->items.size() == cac::kFactionCount);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.faction == 1 && s.stack.empty()); // the Rangers
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kPrimary);
    // CODV's keys 3 and 5 under the secondary: their guns alone, from the sniper rifles and the launchers.
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kSniper);
    s.Press(Key::Accept, c, cat);
    CHECK(s.Top() && s.Top()->kind == cac::kWeapons && s.Top()->arg == cac::kSniperGroup);
    s.Press(Key::Back, c, cat);
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kLauncher);
    s.Press(Key::Down, c, cat);
    CHECK(s.slot == cac::kEquipment);
    s.Press(Key::Up, c, cat);
    s.Press(Key::Up, c, cat);
    s.Press(Key::Up, c, cat);
    CHECK(s.slot == cac::kSecondary);
    s.slot = cac::kPrimary;

    // The primary's camouflage after its attachments (MW2's order: none, desert, arctic, woodland ...); a new
    // primary comes without one, a gun without camouflages skips the popup, the secondary has none.
    cat.camos = [](int gun) -> std::uint32_t { return gun == 0 ? 0x1FEu : 0u; };
    CHECK(cat.Camos(0) == (std::vector<int>{0, 2, 3, 1, 4, 5, 7, 6, 8}) && cat.Camos(3) == (std::vector<int>{0}));
    s.stack.clear();
    s.slot = cac::kPrimary;
    c.primary = 1; // the FAMAS: its group's popup opens on the assault rifles
    s.Press(Key::Accept, c, cat); // the groups
    s.Press(Key::Accept, c, cat); // assault: its guns
    while (s.Top() && s.Top()->kind == cac::kWeapons && s.Top()->items[static_cast<std::size_t>(s.Top()->cursor)] != 0)
        s.Press(Key::Down, c, cat);
    c.camo = 5;
    s.Press(Key::Accept, c, cat); // the m4: its first attachment
    CHECK(c.primary == 0 && c.camo == 0 && s.Top() && s.Top()->kind == cac::kAttachments);
    s.Press(Key::Accept, c, cat); // none: no second, the camouflage next
    CHECK(s.Top() && s.Top()->kind == cac::kCamo && s.Top()->cursor == 0 && s.Top()->items.size() == 9);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Down, c, cat);
    s.Press(Key::Accept, c, cat);
    CHECK(c.camo == 1 && s.stack.empty()); // woodland
    cat.camos = nullptr;

    // Key 3's sniper rifle: its attachments, then its own camouflage; key 5's launcher alone.
    {
        cac::Catalog keys;
        keys.gunGroups = {4u, 9u}; // 0 a sniper rifle, 1 a launcher
        keys.takes = [](int gun) -> std::uint32_t { return gun == 0 ? (1u << 3) : 0u; };
        keys.camos = [](int gun) -> std::uint32_t { return gun == 0 ? 0x1FEu : 0u; };
        keys.attachments = 14;
        cac::Screen k;
        k.list = false;
        cac::Class kc;
        kc.perks[0] = perks::kBling;
        kc.camo = 7;
        k.slot = cac::kSniper;
        k.Press(Key::Accept, kc, keys); // the sniper rifles
        k.Press(Key::Accept, kc, keys); // the one: its attachments
        CHECK(kc.sniper == 0 && k.Top() && k.Top()->kind == cac::kAttachments && k.Top()->arg == 4);
        k.Press(Key::Down, kc, keys);
        k.Press(Key::Accept, kc, keys); // the ACOG: the second attachment
        CHECK(kc.attach[4] == 3 && k.Top() && k.Top()->arg == 5);
        k.Press(Key::Accept, kc, keys); // none: its camouflage next
        CHECK(k.Top() && k.Top()->kind == cac::kCamo && k.Top()->arg == 1);
        k.Press(Key::Down, kc, keys);
        k.Press(Key::Accept, kc, keys);
        CHECK(kc.sniperCamo == 2 && kc.camo == 7 && k.stack.empty()); // desert, the primary's untouched
        k.slot = cac::kLauncher;
        k.Press(Key::Accept, kc, keys);
        k.Press(Key::Accept, kc, keys);
        CHECK(kc.launcher == 1 && k.stack.empty());
    }

    // No catalogue (an import from before it): main.cpp keeps the screen shut.
    cac::Catalog flat;
    flat.gunGroups = {0u, 0u, 0u};
    CHECK(!flat.Grouped() && cat.Grouped() && flat.Guns(0).empty());
}

// MW2's perks on GTA's side: Stopping Power and its Pro, Danger Close and its Pro, Scavenger.
static void PerkRules() {
    int none[3] = {0, 0, 0};
    CHECK(perks::BulletScale(none, false) == 1.0f && perks::ExplosiveScale(none, true) == 1.0f);
    int stopping[3] = {0, perks::kStoppingPower, 0};
    CHECK(Near(perks::BulletScale(stopping, false), 1.4f) && Near(perks::BulletScale(stopping, true), 1.4f));
    CHECK(perks::ExplosiveScale(stopping, false) == 1.0f);
    int danger[3] = {0, perks::kDangerClose, 0};
    CHECK(Near(perks::ExplosiveScale(danger, false), 1.4f) && Near(perks::ExplosiveScale(danger, true), 2.0f));
    CHECK(perks::BulletScale(danger, false) == 1.0f);
    int scavenger[3] = {perks::kScavenger, 0, 0};
    CHECK(perks::Scavenger(scavenger, false) && perks::Scavenger(none, true) && !perks::Scavenger(none, false));
    CHECK(perks::kPicks[0] == 5 && perks::kPicks[1] == 5 && perks::kPicks[2] == 6);
    // Bling: the second attachments only with it.
    int bling[3] = {perks::kBling, 0, 0};
    CHECK(perks::SecondAttachment(bling) && !perks::SecondAttachment(none));
    // A class picked mid-life comes in on the spot (CODV: no wait for the next life).
    CHECK(perkfx::WhenClassChanges(true, 60.0f, false) == perkfx::Change::Now);
    CHECK(perkfx::WhenClassChanges(true, 60.0f, true) == perkfx::Change::Now);
}

// MW2's Last Stand: the reserve under the bar, the fall with the sidearm, the bleed-out, no last stand from a blast.
// MW2's deathstreaks: the run of deaths without a kill, what each life starts with, Martyrdom's and Copycat's
// moments, Painkiller's 10 s.
static void DeathstreakRules() {
    using namespace deathstreak;
    State s;
    Frame f;
    f.on = true;
    f.pick = kPainkiller;
    f.now = 1000;
    Tick(s, f);
    const auto die = [&] { f.dead = true, f.now += 100; return Tick(s, f); };
    const auto live = [&] { f.dead = false, f.now += 100; return Tick(s, f); };
    die();
    CHECK(live().earned == kNone);
    die(), live(), die();
    Action a = live();
    CHECK(a.earned == kPainkiller && a.painkillerOn); // the third death in a row
    f.now += kPainkillerMs;
    CHECK(Tick(s, f).painkillerOff);
    f.kills = 1; // a kill: the run starts over
    Tick(s, f);
    f.kills = 0;
    die();
    CHECK(live().earned == kNone);
    State m;
    Frame g;
    g.on = true, g.pick = kMartyrdom;
    Tick(m, g);
    for (int i = 0; i < 4; ++i) g.dead = true, Tick(m, g), g.dead = false, Tick(m, g);
    g.dead = true;
    a = Tick(m, g);
    CHECK(a.martyrdom && a.lifeOver); // the grenade where that life ends
    State c;
    Frame h;
    h.on = true, h.pick = kCopycat;
    Tick(c, h);
    int steals = 0;
    for (int i = 0; i < 4; ++i) h.dead = true, steals += Tick(c, h).copycat ? 1 : 0, h.dead = false, Tick(c, h);
    CHECK(steals == 1 && c.active == kCopycat); // at the fourth death, for the life after it
    State off;
    Frame o; // CODV off: GTA's deaths make no run
    Tick(off, o);
    for (int i = 0; i < 5; ++i) o.dead = true, Tick(off, o), o.dead = false, Tick(off, o);
    CHECK(off.deaths == 0);
}

// MW2's soldier in third person: his model space (inches; x forward, y left) in the camera's view.
static void WorldSoldierPlacement() {
    const auto apply = [](const float m[12], const float v[3], float o[3]) {
        for (int r = 0; r < 3; ++r) o[r] = m[r * 4] * v[0] + m[r * 4 + 1] * v[1] + m[r * 4 + 2] * v[2] + m[r * 4 + 3];
    };
    const auto close = [](float a, float b) { return std::fabs(a - b) < 0.05f; };
    float m[12], o[3];
    const float pos[3] = {10, 20, 1.0f}, cam[3] = {10, 17, 1.5f}, rot[3] = {0, 0, 0};
    worldsoldier::ModelToView(pos, 0.0f, 1.0f, cam, rot, m);
    const float feet[3] = {0, 0, 0}, ahead[3] = {39.37f, 0, 0}, left[3] = {0, 39.37f, 0};
    apply(m, feet, o);
    CHECK(close(o[0], 0) && close(o[1], -1.5f * 39.37f) && close(o[2], 3 * 39.37f)); // 3 m ahead, under the eye
    apply(m, ahead, o);
    CHECK(close(o[2], 4 * 39.37f)); // facing away
    apply(m, left, o);
    CHECK(close(o[0], -39.37f)); // his left on the camera's left
    const float cam2[3] = {13, 20, 1.5f}, rot2[3] = {0, 0, 90};
    worldsoldier::ModelToView(pos, 90.0f, 1.0f, cam2, rot2, m); // facing west, the camera behind him
    apply(m, ahead, o);
    CHECK(close(o[2], 4 * 39.37f) && close(o[0], 0));
    // Prone up a 20 degree slope: a point 1 m ahead of his feet rises with it.
    worldsoldier::ModelToView(pos, 0.0f, 1.0f, cam, rot, m, 20.0f);
    apply(m, ahead, o);
    CHECK(close(o[1], (-1.5f + std::sin(20.0f * 0.01745329f)) * 39.37f));
    // Lying across a slope rising to his left: his left side rises with it.
    worldsoldier::ModelToView(pos, 0.0f, 1.0f, cam, rot, m, 0.0f, 20.0f);
    apply(m, left, o);
    CHECK(close(o[1], (-1.5f + std::sin(20.0f * 0.01745329f)) * 39.37f));
}

// GTA's sun for MW2's models: east in the morning, high and south at midday, west in the evening; into the view.
static void SunLight() {
    float d[3], v[3];
    sunlight::Direction(7, 0, d);
    CHECK(d[0] > 0.5f && d[2] > 0.0f); // the east, low
    sunlight::Direction(13, 0, d);
    CHECK(d[2] > 0.85f && d[1] < 0.0f); // high, from the south
    sunlight::Direction(19, 30, d);
    CHECK(d[0] < -0.5f && d[2] > 0.0f); // the west
    sunlight::Direction(2, 0, d);
    CHECK(d[2] > 0.0f); // the moon, above
    const float east[3] = {1, 0, 0}, north[3] = {0, 1, 0};
    const float facingNorth[3] = {0, 0, 0}, facingWest[3] = {0, 0, 90};
    sunlight::ToView(east, facingNorth, v);
    CHECK(std::fabs(v[0] - 1) < 1e-3f); // east on the right looking north
    sunlight::ToView(north, facingNorth, v);
    CHECK(std::fabs(v[2] - 1) < 1e-3f); // ahead
    sunlight::ToView(north, facingWest, v);
    CHECK(std::fabs(v[0] - 1) < 1e-3f); // north on the right looking west
}

// MW2's Blast Shield: 45 percent of an explosion's damage (perk_blastShield).
static void BlastShield() {
    CHECK(blastshield::Shielded(200, 100) == 155); // 100 taken -> 45
    CHECK(blastshield::Shielded(200, 200) == 200);
    CHECK(blastshield::Shielded(150, 160) == 160); // healed: as it is
}

static void LastStandRules() {
    using namespace laststand;
    State s;
    Frame f;
    f.perk = f.active = true;
    f.health = 200, f.maxHealth = 200;
    Action a = Tick(s, f); // armed: the reserve under the bar
    CHECK(s.armed && a.setMax == 200 + kReserve && a.setHealth == 200 + kReserve && Reserve(s) == kReserve);
    f.health = 120 + kReserve, f.maxHealth = 200 + kReserve;
    a = Tick(s, f);
    CHECK(a.setMax < 0 && a.setHealth < 0 && !s.down); // hurt, still up
    f.health = 80 + kReserve, f.now = 1000; // the shot that would have killed
    a = Tick(s, f);
    CHECK(a.goDown && s.down && !s.armed && a.setMax == 200 && a.setHealth == kDownHealth && Reserve(s) == 0);
    f.health = kDownHealth, f.maxHealth = 200, f.now = 1000 + kBleedOutMs - 1;
    a = Tick(s, f);
    CHECK(a.setHealth < 0 && s.down);
    f.now = 1000 + kBleedOutMs;
    a = Tick(s, f);
    CHECK(a.setHealth == 0); // bled out
    f.dead = true;
    a = Tick(s, f);
    CHECK(a.getUp && !s.down && !s.armed && a.setMax < 0);

    // A blast past the bar: no last stand (MW2's: bullets and falls only).
    State b;
    Frame g;
    g.perk = g.active = true, g.health = 200, g.maxHealth = 200;
    Tick(b, g);
    g.health = 60 + kReserve, g.maxHealth = 200 + kReserve, g.notShot = true;
    a = Tick(b, g);
    CHECK(a.setHealth == 0 && !a.goDown && a.setMax == 200);
    // Dead while armed (past the whole reserve): the max goes back.
    State c;
    Frame h;
    h.perk = h.active = true, h.health = 180, h.maxHealth = 200;
    Tick(c, h);
    h.dead = true;
    a = Tick(c, h);
    CHECK(a.setMax == 200 && !c.armed);
    // CODV off (or the perk dropped): the reserve comes off, the health left kept.
    State d;
    Frame k;
    k.perk = k.active = true, k.health = 150, k.maxHealth = 200;
    Tick(d, k);
    k.active = false, k.health = 150 + kReserve, k.maxHealth = 200 + kReserve;
    a = Tick(d, k);
    CHECK(a.setMax == 200 && a.setHealth == 150 && !d.armed);
    // Down and CODV off: up again, no bleed-out.
    State e;
    Frame m;
    m.perk = m.active = true, m.health = 200, m.maxHealth = 200;
    Tick(e, m);
    m.health = 90 + kReserve, m.maxHealth = 200 + kReserve;
    Tick(e, m);
    m.active = false;
    a = Tick(e, m);
    CHECK(a.getUp && !e.down && a.setHealth < 0);
    // Final Stand (the deathstreak): down without the perk, no bleed-out, back up after 20 s with a new life's health.
    {
        State fs;
        Frame ff;
        ff.finalStand = true, ff.active = true, ff.health = 200, ff.maxHealth = 200, ff.now = 0;
        Tick(fs, ff); // armed
        ff.health = 120, ff.maxHealth = 350;
        Action fa = Tick(fs, ff);
        CHECK(fa.goDown && fa.final && fa.setHealth == kDownHealth);
        ff.health = kDownHealth, ff.now = kBleedOutMs + 1;
        CHECK(Tick(fs, ff).setHealth == -1); // no bleed-out
        ff.now = kFinalStandMs;
        fa = Tick(fs, ff);
        CHECK(fa.getUp && fa.setHealth == 200 && !fs.down);
    }
}

// MW2's killcam: its times, the button, the recording's lookup, the killer's view, the hit's place.
void KillcamRules() {
    using namespace kcrules;
    const auto Close = [](float a, float b) { return std::fabs(a - b) < 0.01f; };
    Plan p = PlanFor(8.0f);
    CHECK(p.Runs() && p.cam == 5.0f && p.post == 2.0f && p.Length() == 7.0f); // MW2's 5 s and 2 s after
    CHECK(PlanFor(3.0f).cam == 3.0f && !PlanFor(0.9f).Runs() && !PlanFor(0.0f).Runs()); // never more than was recorded
    CHECK(Moment(p, 0.0f) == -5.0f && Moment(p, 5.0f) == 0.0f && Moment(p, 99.0f) == 2.0f); // the moment shown
    CHECK(Close(Timer(p, 1.25f), 3.75f) && Timer(p, 6.0f) == 0.0f); // the timer stops at the death
    Skip skip;
    CHECK(!skip.Update(true) && !skip.Update(true)); // held as it starts: not a skip
    CHECK(!skip.Update(false) && skip.Update(true)); // let go, then pressed
    const float times[] = {0, 50, 100, 200};
    const auto time = [&](std::size_t i) { return times[i]; };
    Spot s = Find(4, time, 125.0f);
    CHECK(s.i == 2 && s.j == 3 && Close(s.t, 0.25f)); // between two samples
    CHECK(Find(4, time, -5.0f).i == 0 && Find(4, time, 500.0f).i == 3 && Find(4, time, 500.0f).t == 0.0f); // the ends hold
    CHECK(Find(4, time, 50.0f).i == 1 && Find(4, time, 50.0f).t == 0.0f && Find(1, time, 9.0f).j == 0); // on a sample
    CHECK(Close(LerpAngle(350.0f, 10.0f, 0.5f), 360.0f) && Close(Turn(10.0f, 350.0f), -20.0f)); // the short way round
    Look l = LookFrom({0, 0, 1.7f}, 0.0f, {0, 10, 1.7f});
    CHECK(Close(l.heading, 0.0f) && Close(l.pitch, 0.0f)); // north, level
    l = LookFrom({0, 0, 0}, 80.0f, {-10, 0, 10});
    CHECK(Close(l.heading, 90.0f) && Close(l.pitch, 45.0f)); // west and up
    CHECK(LookFrom({0, 0, 0}, 180.0f, {0, 10, 0}).heading == 180.0f); // behind him: where he faces
    CHECK(Close(LookFrom({0, 0, 0}, 180.0f, {0, 10, 0}, LookLimit(0.2f)).heading, 0.0f)); // in cover: still at the player
    CHECK(LookLimit(4.0f) == kLookAside);
    CHECK(LiftOver([](float) { return true; }) == 0.0f && LiftOver([](float) { return false; }) == 0.0f);
    CHECK(Close(LiftOver([](float l) { return l > 0.5f; }), 0.6f) && Close(LiftOver([](float l) { return l > 0.85f; }), 0.9f));
    CHECK(HitLocation(31086) == 1 && HitLocation(39317) == 2 && HitLocation(58271) == 3 && HitLocation(24818) == 0); // the hit
    // A bone taken relative to an upright placement and put back is where it was.
    posemath::M parent = posemath::Identity(), bone = posemath::Identity(), inverse;
    parent.r[0][0] = 0, parent.r[0][1] = 1, parent.r[1][0] = -1, parent.r[1][1] = 0, parent.r[3][0] = 100, parent.r[3][2] = 7;
    bone.r[3][1] = 0.5f;
    CHECK(posemath::Inverse(parent, inverse)); // invertible
    const posemath::M back = posemath::Compose(posemath::Compose(posemath::Compose(bone, parent), inverse), parent);
    CHECK(Close(back.r[3][0], 99.5f) && Close(back.r[3][1], 0.0f) && Close(back.r[3][2], 7.0f)); // the round trip
}

int main() {
    KillcamRules();
    ClassScreen();
    PerkRules();
    LastStandRules();
    DeathstreakRules();
    WorldSoldierPlacement();
    SunLight();
    BlastShield();
    ShieldRules();
    RadarBox();
    TacticalRules();
    TracerRules();
    HeartbeatRules();
    MissionLogRules();
    DoorRules();
    MinimapRules();
    EquipmentRules();
    InputMap();
    ControlPolicy();
    KillstreakRules();
    AimMath();
    HostData();
    MenuModel();
    HudHelpers();
    SurfaceMap();
    Mw2Input();
    DdsFiles();
    Mw2HudLayout();
    GtaAudioDsp();
#ifdef CODV_EXPERIMENTAL
    ExperimentalTests();
#endif
    JuggernautRules();
    if (g_failures) {
        std::fprintf(stderr, "%d check(s) failed\n", g_failures);
        return EXIT_FAILURE;
    }
    std::puts("host tests: ok");
    return EXIT_SUCCESS;
}
