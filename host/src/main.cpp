// CodVLegacy.asi: the ScriptHookV side of CODV. With CODV mode on (F10 /
// Back + RB) the player's guns handle like Call of Duty: CODV decides fire
// rate, spread, recoil, magazines, reloads, swaps, sprint, ADS movement,
// crouch, quick melee and health regeneration (CodVRuntime.dll), and this host
// applies it to GTA every script frame with natives only.
#include "aim.h"
#include "body_feed.h"
#include "codv_runtime.h"
#include "controls.h"
#include "gta_audio.h"
#include "grenade_feed.h"
#include "gunplay.h"
#include "heartbeat.h"
#include "pack_loader.h"
#include "host_data.h"
#include "host_util.h"
#include "hud.h"
#include "hud_events.h"
#include "shield.h"
#include "shield_rules.h"
#include "input.h"
#include "hud_render.h"
#include "killstreak_feed.h"
#include "killcam.h"
#include "lifecycle.h"
#include "cac.h"
#include "class_pose.h"
#include "deathstreak.h"
#include "world_soldier.h"
#include "weapon_pickup.h"
#include "tactical_insertion.h"
#include "blast_shield.h"
#include "perk_effects.h"
#include "sun_light.h"
#include "deathstreak_rules.h"
#include "depth_probe.h"
#include "last_stand.h"
#include "perk_rules.h"
#include "menu.h"
#include "natives.h"
#include "pad.h"
#include "movers.h"
#include "mw2_driver.h"
#include "physics_level.h"
#include "police_juggernaut.h"
#include "runtime_bridge.h"
#if CODV_EXPERIMENTAL
#include "experimental.h" // experimental/: modes in the works (local only, never published)
#endif
#include "version_guard.h"
#include "equipment.h"
#include "equipment_rules.h"
#include "flashlight_rules.h"
#include "tactical.h"
#include "tactical_rules.h"
#include "tracers.h"
#include "minimap_rules.h"
#include "mission_log.h"
#include "doors.h"
#include "radar_box.h"
#include "viewmodel_feed.h"
#include "viewmodel_render.h"

#include <main.h>
#include <windows.h>
#include <algorithm>
#include <cstring>
#include <atomic>
#include <cstdio>
#include <string>
#include <vector>

namespace {
using gta::Call;

std::wstring g_gameDir, g_logDir, g_ini;
FILE* g_log = nullptr;
RuntimeBridge g_runtime;
std::atomic<bool> g_menuToggle{false};
std::atomic<bool> g_modeToggle{false};
std::atomic<bool> g_flashlightPress{false};
std::atomic<unsigned> g_flashlightKey{0x48}; // H: GTA's headlight key, unused on foot
std::atomic<bool> g_classToggle{false};
std::atomic<unsigned> g_classKey{0x42}; // B: the Create-a-Class screen (unused by GTA's story mode)
std::atomic<unsigned> g_toggleKey{0x79}; // VK_F10
std::atomic<unsigned> g_menuKey{0xBB};   // VK_OEM_PLUS: the = / + key (numpad + too)

void Log(const char* message) {
    if (!g_log) return;
    SYSTEMTIME t;
    GetLocalTime(&t);
    std::fprintf(g_log, "%02u:%02u:%02u.%03u %s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, message);
    std::fflush(g_log);
}

template <typename... A>
void Logf(const char* fmt, A... a) {
    util::Logf(Log, fmt, a...);
}

std::wstring GameDir() {
    wchar_t path[MAX_PATH]{};
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    std::wstring p(path);
    return p.substr(0, p.find_last_of(L"\\/") + 1);
}

std::wstring LogDir() {
    wchar_t base[MAX_PATH]{};
    const DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", base, MAX_PATH);
    std::wstring dir = (n > 0 && n < MAX_PATH) ? std::wstring(base) + L"\\CodV\\" : g_gameDir;
    CreateDirectoryW(dir.c_str(), nullptr);
    return dir;
}

// MW2's attachments (CV_OPT_MW2_ATTACH_*: 0 none, 1.. in the runtime's order) and their INI keys.
constexpr int kAttachmentCount = 14;
// Two per gun: the primary's, the secondary's, key 3's sniper rifle's.
constexpr int kAttachSlots = 6;
constexpr const char* kAttachKeys[kAttachSlots] = {"Mw2PrimaryAttach",   "Mw2PrimaryAttach2", "Mw2SecondaryAttach",
                                                   "Mw2SecondaryAttach2", "Mw2SniperAttach",   "Mw2SniperAttach2"};
CvOption AttachOption(int i) {
    return i < 4 ? static_cast<CvOption>(CV_OPT_MW2_ATTACH_PRIMARY_1 + i) : static_cast<CvOption>(CV_OPT_MW2_ATTACH_SNIPER_1 + i - 4);
}

// MW2's perks, one per tier as MW2's create-a-class (CV_OPT_PERK1..3), each with its Pro: INI keys (the picks'
// values are perk_rules.h's).
constexpr const char* kPerkKeys[3] = {"Perk1", "Perk2", "Perk3"};
// MW2's extended melee reach with Commando (EXTENDED_MELEE_TARGET_RANGE, 192 inches), metres.
constexpr float kCommandoMeleeRange = 192.0f * 0.0254f;

// Each reward's own kill count (CV_OPT_KS_KILLS_FIRST): its INI key and menu label, in the spaced counts' order.
struct StreakKills {
    CvKillstreak id;
    const char* key;
    const char* label;
};
constexpr StreakKills kStreakKills[] = {
    {CV_KS_UAV, "KillsUav", "UAV"},
    {CV_KS_COUNTER_UAV, "KillsCounterUav", "Counter-UAV"},
    {CV_KS_CARE_PACKAGE, "KillsCarePackage", "Care Package"},
    {CV_KS_PREDATOR, "KillsPredator", "Predator Missile"},
    {CV_KS_SENTRY, "KillsSentry", "Sentry Gun"},
    {CV_KS_AIRSTRIKE, "KillsAirstrike", "Precision Airstrike"},
    {CV_KS_HARRIER, "KillsHarrier", "Harrier Strike"},
    {CV_KS_HELICOPTER, "KillsHelicopter", "Attack Helicopter"},
    {CV_KS_EMERGENCY_AIRDROP, "KillsEmergencyAirdrop", "Emergency Airdrop"},
    {CV_KS_PAVE_LOW, "KillsPaveLow", "Pave Low"},
    {CV_KS_STEALTH_BOMBER, "KillsStealthBomber", "Stealth Bomber"},
    {CV_KS_AC130, "KillsAc130", "AC-130"},
    {CV_KS_CHOPPER_GUNNER, "KillsChopperGunner", "Chopper Gunner"},
    {CV_KS_EMP, "KillsEmp", "EMP"},
    {CV_KS_NUKE, "KillsNuke", "Tactical Nuke"},
};
constexpr int kStreakKillCount = static_cast<int>(std::size(kStreakKills));
// The option holding reward `id`'s own kill count.
constexpr CvOption KillsOption(CvKillstreak id) {
    return id >= CV_KS_COUNTER_UAV ? static_cast<CvOption>(CV_OPT_KS_KILLS_MORE + (id - CV_KS_COUNTER_UAV))
                                   : static_cast<CvOption>(CV_OPT_KS_KILLS_FIRST + (id - 1));
}

// New rewards go at the end: the INI keeps the index.
constexpr CvKillstreak kRewardChoices[] = {CV_KS_NONE,     CV_KS_UAV,        CV_KS_EMP,   CV_KS_CARE_PACKAGE,
                                           CV_KS_PREDATOR, CV_KS_SENTRY,     CV_KS_AIRSTRIKE, CV_KS_HELICOPTER,
                                           CV_KS_AC130,    CV_KS_CHOPPER_GUNNER, CV_KS_NUKE, CV_KS_COUNTER_UAV,
                                           CV_KS_HARRIER,  CV_KS_EMERGENCY_AIRDROP, CV_KS_PAVE_LOW, CV_KS_STEALTH_BOMBER};
// Kills: MW2's / CODV's spaced counts.
const std::vector<std::string> kRewardNames = {"Off",
                                               "UAV (3)",
                                               "EMP (15 / 30)",
                                               "Care Package (4 / 6)",
                                               "Predator Missile (5 / 9)",
                                               "Sentry Gun (5 / 12)",
                                               "Precision Airstrike (6 / 15)",
                                               "Attack Helicopter (7 / 18)",
                                               "AC-130 (11 / 22)",
                                               "Chopper Gunner (11 / 26)",
                                               "Tactical Nuke (25 / 35)",
                                               "Counter-UAV (4 / 4)",
                                               "Harrier Strike (7 / 17)",
                                               "Emergency Airdrop (8 / 19)",
                                               "Pave Low (9 / 20)",
                                               "Stealth Bomber (9 / 21)"};

struct Config {
    // enabled: CODV mode right now (session only). It starts as StartEnabled
    // and flips with ToggleKey / ToggleChord or the menu's first item.
    bool enabled = false, startEnabled = false, loadRuntime = true, debug = false, verbose = false, liveCollision = true;
    bool strictVersion = false, quickJump = false, regen = true, firstPerson = true, giveLoadout = true;
    bool sounds = true;
    // The "CODV ON / OFF" banner and click when the mode toggles (ModeBanner=1; off by default).
    bool modeBanner = false;
    // The MW2 item in GTA's weapon wheel turns the mode on (needs the setup's pack; F10 always works).
    bool wheelItem = true;
    // F2: MW2's pmove moves the player (MW2Movement=0: GTA's own movement, F1 behaviour).
    bool mw2Movement = true;
    mw2::Settings mw2;
    // F4a: MW2's first-person view model drawn over GTA's frame (needs the MW2 import).
    bool viewmodel = true;
    // The view model's light (ViewmodelLight): 0 fixed daylight, 1 GTA's clock, 2 the scene behind the gun
    // (with the clock; the default).
    int viewmodelLight = 2;
    // MW2's muzzle flash on the gun and its light on the world (MuzzleFlash), and how strong it shows
    // (MuzzleFlashStrength: 1 MW2's own; a little softer by default).
    bool muzzleFlash = true;
    float muzzleFlashStrength = 0.6f;
    // MW2's brass thrown from the gun on every shot (ShellEject).
    bool shellEject = true;
    // The gun higher (+) or lower (-) on screen, in inches (GunHeight; MW2's cg_gun_z).
    float gunHeight = 0.0f;
    // The gun further away (+) or closer (-), in inches (GunDistance; MW2's cg_gun_x).
    float gunDistance = 0.0f;
    // CODV's flashlight (not MW2's): FlashlightKey (H; 0 none) turns it on and off under MW2, at
    // FlashlightBrightness.
    unsigned flashlightKey = 0x48;
    // MW2's Create-a-Class screen: ClassKey (B) on the keyboard, ClassChord (Back + X) on a controller.
    unsigned classKey = 0x42;
    std::uint16_t classChord = 0x4020;
    // Who poses on the Create-a-Class screen with the gun it is on (ClassPose): 0 nobody (MW2's backdrop alone),
    // 1 MW2's soldier with MW2's gun (default) or 2 the GTA character with GTA's gun.
    int classPose = 1;
    // Who stands in the player's place in MW2's third person (ThirdPersonModel): 0 the GTA character, 1 MW2's
    // soldier (the default: his body, his animation, the class's gun; hidden behind GTA's scene).
    int thirdPersonModel = 1;
    // MW2's killcam (Killcam) and death animation (DeathAnimation, for MW2's soldier).
    bool killcam = true;
    bool deathAnimation = true;
    float flashlightBrightness = 4.0f;
    // MW2's gun over GTA's radar (GunOverRadar): 0 drawn over it, 1 a faint ghost under it (the default),
    // 2 hidden under it.
    int gunOverRadar = 1;
    // GTA's minimap turns with CODV's view under MW2 (MinimapFollowsView), like MW2's radar.
    bool minimapFollowsView = true;
    // F4b: MW2's third-person animation on the GTA ped (needs the MW2 import).
    bool bodyPose = true;
    // F5b: MW2's weapon bar, hit marker, damage arrows and grenade indicator (with the import's HUD).
    bool mw2Hud = true;
    // MW2 draws no body in first person: by default the pose shows in third person only.
    bool bodyFirstPerson = false;
    // F5a: MW2's weapon sounds through GTA's audio (gta_audio reads its own keys too).
    float soundGainDb = 0.0f;
    hud::Settings hud;
    int fireMode = 0;          // gunplay::FireMode
    int primary = -1, secondary = -1; // -1: weapons.json's loadout
    // MW2 (with the import): the menu's guns for the two slots (-1: mw2.json's loadout),
    // spare rounds times AmmoScale and Frags carried.
    int mw2Primary = -1, mw2Secondary = -1;
    // Keys 3 and 5's guns (Mw2Sniper, Mw2Launcher; -1: rolled at random).
    int mw2Sniper = -1, mw2Launcher = -1;
    // MW2's attachments: primary 1, 2, secondary 1, 2 (0 none, 1.. kAttachmentCount).
    int mw2Attach[kAttachSlots] = {};
    // The primary's camouflage (Camo; CV_OPT_CAMO: 0 none, 1..8 MW2's camoTable).
    int camo = 0;
    int sniperCamo = 0; // key 3's sniper rifle's (SniperCamo)
    // The deathstreak (Deathstreak: deathstreak_rules.h's picks, 0 none).
    int deathstreak = 0;
    // MW2's soldier's faction (Faction, per class: cac::kFactionCount).
    int faction = 0;
    // A random MW2 primary and secondary each time the mode is switched on (RandomLoadout).
    bool randomLoadout = true;
    // Weapon sets: three random guns behind each number key, new ones at each switch-on (WeaponSets).
    bool weaponSets = true;
    // MW2's launchers fly CODV's own missiles (Mw2Missiles); off: GTA's RPG rocket.
    bool ownMissiles = true;
    // Bullet damage on people (Damage): 0 MW2's, 1 x1.5 (the default), 2 x2.
    int damage = 1;
    float ammoScale = 3.0f;
    int frags = 2;
    // The frag button's (Lethal): 0 MW2's frag, 1 Semtex, 2 C4, 3 Claymore, 4 throwing knife (equipment_rules.h), each
    // thrown with MW2's animation; Frags is how many are carried.
    int lethal = equip::kFrag;
    // MW2's special grenade on T (Tactical): 0 none, 1 flash, 2 stun, 3 smoke (tactical_rules.h); two carried.
    int tactical = tactical::kFlash;
    // MW2's jump height in IW4 units (MW2 = 39, about 1 m); a little higher by default for parkour.
    float jumpHeight = 45.0f;
    // MW2's sprint length in seconds before the weapon's scale (MW2 = 4); twice MW2's by default.
    float sprintTime = 8.0f;
    float sprintRecharge = 1.3f; // the sprint meter refills this much faster than MW2's
    // The game mode: 0 Free Roam, the public build's only one. Experimental builds add others, which have
    // no killstreaks and no kill counter (Scavenger and the kill points stay).
    int gameMode = 0;
    // The mode in play now: the picked one, or for an experimental mode made of others (Police + Zombies)
    // the one under way (Free Roam until the nuke, then Survival). Free Roam's rules follow this one.
    int playMode = 0;
    // F5c: killstreaks (hostile kills only), the three picks (kRewardChoices indices) and each one's kill count.
    bool killstreaks = true;
    // MW2's Scavenger: hostile kills give a magazine more for every gun and a frag.
    bool scavenger = true;
    // MW2's perks, one per tier (CV_OPT_PERK1..3; 0 none; perk_rules.h): Perk1 Marathon / Sleight of Hand /
    // Scavenger, Perk2 Lightweight / Stopping Power / Hardline / Danger Close, Perk3 Commando / Steady Aim /
    // Last Stand.
    int perks[3] = {};
    // MW2's five custom classes (Class: 1..5 equipped; the fields above are the equipped one's): class 1's
    // keys are the ones above, classes 2..5 the same keys after "Class2".."Class5" (ClassSlotKey).
    int classIndex = 0;
    cac::Class classes[cac::kClasses];
    // The player's names for them (Class1Name..Class5Name; empty: MW2's "Custom Class N"), renamed on MW2's list.
    std::string classNames[cac::kClasses];
    int fallDamage = 1; // 0 none, 1 light, 2 MW2's
    int tracers = 1;    // MW2's tracers (Tracers): 0 off, 1 MW2's, 2 every shot
    float sprintSpeed = 1.5f; // MW2 player_sprintSpeedScale
    bool staminaBar = true;
    bool scorebar = true; // the kill counter (session kills, streak, deaths) in MW2's score bar
    bool mw2Blood = true;     // MW2's blood on the screen as health drops (instead of CODV's flash)
    bool killFeedback = true; // MW2's "+100" and kill bonus splashes
    bool spacedKillstreaks = true; // CODV's spaced kill counts (nuke 35); off: MW2's (nuke 25)
    bool allKillstreaks = true;   // every killstreak at its kill count (CODV); off: the three picks (MW2)
    bool keepKillstreaks = false; // unused killstreaks survive a death (MW2); off: a death loses them
    bool killstreaksInMissions = false; // killstreaks in story missions too (a real risk: a strike may fail one)
    bool gunshipAircraft = true;        // the AC-130 and the Chopper Gunner fly GTA's Titan 250 D and Hunter
    bool nukeInMissions = false;        // with them, the Tactical Nuke there too (off: it waits for free roam)
    bool nukeKillsPlayer = false; // the Tactical Nuke kills the player too (MW2); off: CODV spares the player
    bool jumpSlowdown = false; // MW2's (off: a landing keeps the speed)
    bool reloadSprint = true;  // reload while sprinting (a little slower); off: the sprint waits for the reload
    // Free Roam: Juggernauts among the police at 4 and 5 stars (police_juggernaut.h).
    bool policeJuggernauts = true;
    bool juggernautCinematics = true; // his entrance in three cuts, his death in slow motion
    bool autoVault = true, highClimb = true, smoothCollision = true;
    float mantleSpeed = 1.8f; // MW2 1.0
    float slideBoost = 1.3f, slideTime = 0.75f, vaultMinHeight = 0.0f, climbMaxHeight = 2.4f; // metres, seconds
    bool movementSounds = true; // MW2's footsteps (by surface), landings and gear rattle
    float leanReach = 0.4f; // CODV's lean (Q / E), metres; 0 off
    int killstreak[3] = {1, 4, 7}; // UAV, Predator Missile, Attack Helicopter (MW2's default picks)
    // The player's own kill count per reward (kStreakKills order; 0: the table's, spaced or MW2's).
    int streakKills[kStreakKillCount] = {};
    float recoil = 1.0f;
    std::uint16_t menuChord = 0x0120;   // Back + LB; 0 = keyboard MenuKey only
    std::uint16_t toggleChord = 0x0220; // Back + RB; 0 = keyboard only
    std::uint16_t flashlightChord = 0x8020; // Back + Y: the flashlight on a controller; 0 = keyboard only
    unsigned toggleKey = 0x79;          // VK_F10; 0 = controller only
    unsigned menuKey = 0xBB;            // VK_OEM_PLUS (+, and numpad +); MenuKey
    std::string dataRoot;
    lifecycle::Settings life;
};

// Class `cls`'s INI key for `key` (class 1: the key itself; classes 2..5: "Class2Mw2Primary" ...).
std::string ClassNameKey(int cls) { return "Class" + std::to_string(cls + 1) + "Name"; }
std::string ClassSlotKey(int cls, const char* key) { return cls == 0 ? std::string(key) : "Class" + std::to_string(cls + 1) + key; }

// A class as its INI keys have it (raw: -1 guns are the runtime's defaults), the defaults where unset.
cac::Class ReadClass(const std::wstring& ini, int cls) {
    const Config d{};
    const auto get = [&](const char* key, int def, int lo, int hi) {
        return std::clamp(static_cast<int>(util::IniFloat(ini, ClassSlotKey(cls, key), static_cast<float>(def))), lo, hi);
    };
    cac::Class k;
    k.primary = get("Mw2Primary", -1, -1, 1 << 20);
    k.secondary = get("Mw2Secondary", -1, -1, 1 << 20);
    for (int i = 0; i < kAttachSlots; ++i) k.attach[i] = get(kAttachKeys[i], 0, 0, kAttachmentCount);
    k.camo = get("Camo", 0, 0, cac::kCamos);
    k.sniperCamo = get("SniperCamo", 0, 0, cac::kCamos);
    k.lethal = get("Lethal", d.lethal, 0, equip::kBlastShield);
    k.tactical = get("Tactical", d.tactical, 0, 3);
    for (int i = 0; i < 3; ++i) k.perks[i] = get(kPerkKeys[i], d.perks[i], 0, perks::kPicks[i]);
    k.deathstreak = get("Deathstreak", 0, 0, deathstreak::kPicks);
    k.faction = get("Faction", 0, 0, cac::kFactionCount - 1);
    k.sniper = get("Mw2Sniper", -1, -1, 255);
    k.launcher = get("Mw2Launcher", -1, -1, 255);
    return k;
}

// The equipped class's fields from / into a raw class.
void PutClass(Config& c, const cac::Class& k) {
    c.mw2Primary = k.primary;
    c.mw2Secondary = k.secondary;
    for (int i = 0; i < kAttachSlots; ++i) c.mw2Attach[i] = k.attach[i];
    c.camo = k.camo;
    c.sniperCamo = k.sniperCamo;
    c.lethal = k.lethal;
    c.tactical = k.tactical;
    for (int i = 0; i < 3; ++i) c.perks[i] = k.perks[i];
    c.deathstreak = k.deathstreak;
    c.faction = k.faction;
    c.mw2Sniper = k.sniper;
    c.mw2Launcher = k.launcher;
}
cac::Class RawClass(const Config& c) {
    cac::Class k;
    k.primary = c.mw2Primary;
    k.secondary = c.mw2Secondary;
    for (int i = 0; i < kAttachSlots; ++i) k.attach[i] = c.mw2Attach[i];
    k.camo = c.camo;
    k.sniperCamo = c.sniperCamo;
    k.lethal = c.lethal;
    k.tactical = c.tactical;
    for (int i = 0; i < 3; ++i) k.perks[i] = c.perks[i];
    k.deathstreak = c.deathstreak;
    k.faction = c.faction;
    k.sniper = c.mw2Sniper;
    k.launcher = c.mw2Launcher;
    return k;
}

Config LoadConfig() {
    Config c;
    const std::wstring& ini = g_ini;
    c.startEnabled = util::IniFlag(ini, "StartEnabled", c.startEnabled);
    c.enabled = c.startEnabled;
    c.loadRuntime = util::IniFlag(ini, "Runtime", c.loadRuntime);
    c.debug = util::IniFlag(ini, "Debug", c.debug);
    // GTA's scene depth, found and shown over the top-right quarter (depth_probe.h; a check for MW2's third person).
    depthprobe::g_enabled = util::IniFlag(ini, "DepthProbe", false);
    c.liveCollision = util::IniFlag(ini, "LiveCollision", c.liveCollision);
    c.mw2Movement = util::IniFlag(ini, "MW2Movement", c.mw2Movement);
    c.mw2.input.mouseSensitivity = std::clamp(util::IniFloat(ini, "MouseSensitivity", c.mw2.input.mouseSensitivity), 0.05f, 10.0f);
    const float padLook = std::clamp(util::IniFloat(ini, "PadLookSpeed", 1.0f), 0.2f, 3.0f);
    c.mw2.input.padYawSpeed *= padLook;
    c.mw2.input.padPitchSpeed *= padLook;
    c.mw2.input.invertLook = util::IniFlag(ini, "InvertLook", c.mw2.input.invertLook);
    c.mw2.input.slide = util::IniFlag(ini, "Slide", c.mw2.input.slide);
    c.sprintSpeed = std::clamp(util::IniFloat(ini, "SprintSpeed", c.sprintSpeed), 1.0f, 2.5f);
    c.staminaBar = util::IniFlag(ini, "StaminaBar", c.staminaBar);
    c.scorebar = util::IniFlag(ini, "KillCounter", c.scorebar);
    c.mw2Blood = util::IniFlag(ini, "Mw2Blood", c.mw2Blood);
    c.killFeedback = util::IniFlag(ini, "KillFeedback", c.killFeedback);
    c.jumpSlowdown = util::IniFlag(ini, "JumpSlowdown", c.jumpSlowdown);
    c.reloadSprint = util::IniFlag(ini, "ReloadSprint", c.reloadSprint);
    c.policeJuggernauts = util::IniFlag(ini, "PoliceJuggernauts", c.policeJuggernauts);
    c.juggernautCinematics = util::IniFlag(ini, "JuggernautCinematics", c.juggernautCinematics);
    c.autoVault = util::IniFlag(ini, "AutoVault", c.autoVault);
    c.highClimb = util::IniFlag(ini, "HighClimb", c.highClimb);
    c.smoothCollision = util::IniFlag(ini, "SmoothCollision", c.smoothCollision);
    c.mantleSpeed = std::clamp(util::IniFloat(ini, "MantleSpeed", c.mantleSpeed), 0.5f, 3.0f);
    c.mw2.input.dive = util::IniFlag(ini, "Dive", c.mw2.input.dive);
    c.slideBoost = std::clamp(util::IniFloat(ini, "SlideSpeed", c.slideBoost), 1.0f, 2.0f);
    c.slideTime = std::clamp(util::IniFloat(ini, "SlideTime", c.slideTime), 0.2f, 3.0f);
    c.vaultMinHeight = std::clamp(util::IniFloat(ini, "VaultMinHeight", c.vaultMinHeight), 0.0f, 1.5f);
    c.climbMaxHeight = std::clamp(util::IniFloat(ini, "ClimbMaxHeight", c.climbMaxHeight), 1.7f, 3.0f);
    // A new key (on by default): earlier keys for this do not carry over.
    c.movementSounds = util::IniFlag(ini, "Mw2Footsteps", c.movementSounds);
    c.mw2.autoLadder = util::IniFlag(ini, "AutoLadders", c.mw2.autoLadder); // a new key: on by default
    c.mw2.gtaFootsteps = !c.movementSounds;
    c.leanReach = util::IniFloat(ini, "Lean", c.leanReach);
    c.leanReach = c.leanReach < 0.1f ? 0.0f : std::min(c.leanReach, 0.6f);
    c.mw2.fov = std::clamp(util::IniFloat(ini, "Fov", c.mw2.fov), 50.0f, 100.0f);
    c.mw2.showBody = util::IniFlag(ini, "ShowBody", c.mw2.showBody);
    c.mw2.viewBob = std::clamp(util::IniFloat(ini, "ViewBob", c.mw2.viewBob), 0.0f, 1.0f);
    c.mw2.ownShadow = util::IniFlag(ini, "SoldierShadow", c.mw2.ownShadow);
    worldsoldier::g_ownShadow = c.mw2.ownShadow;
    vmrender::g_sharpReticle = util::IniFlag(ini, "SharpReticles", true);
    vmrender::g_reticleSize = std::clamp(util::IniFloat(ini, "ReticleSize", 1.0f), 0.5f, 4.0f);
    c.viewmodel = util::IniFlag(ini, "Viewmodel", c.viewmodel);
    c.viewmodelLight = std::clamp(static_cast<int>(util::IniFloat(ini, "ViewmodelLight", static_cast<float>(c.viewmodelLight))), 0, 2);
    c.muzzleFlash = util::IniFlag(ini, "MuzzleFlash", c.muzzleFlash);
    c.muzzleFlashStrength = std::clamp(util::IniFloat(ini, "MuzzleFlashStrength", c.muzzleFlashStrength), 0.1f, 1.5f);
    c.shellEject = util::IniFlag(ini, "ShellEject", c.shellEject);
    c.gunHeight = std::clamp(util::IniFloat(ini, "GunHeight", c.gunHeight), -4.0f, 4.0f);
    c.gunDistance = std::clamp(util::IniFloat(ini, "GunDistance", c.gunDistance), -4.0f, 6.0f);
    const std::string light = util::IniString(ini, L"CodV", "FlashlightKey");
    if (!light.empty()) c.flashlightKey = static_cast<unsigned>(std::strtoul(light.c_str(), nullptr, 0));
    c.flashlightBrightness = std::clamp(util::IniFloat(ini, "FlashlightBrightness", c.flashlightBrightness),
                                        flashlight::kBrightnessMin, flashlight::kBrightnessMax);
    c.gunOverRadar = std::clamp(static_cast<int>(util::IniFloat(ini, "GunOverRadar", static_cast<float>(c.gunOverRadar))), 0, 2);
    c.minimapFollowsView = util::IniFlag(ini, "MinimapFollowsView", c.minimapFollowsView);
    c.bodyPose = util::IniFlag(ini, "BodyPose", c.bodyPose);
    c.mw2Hud = util::IniFlag(ini, "Mw2Hud", c.mw2Hud);
    c.bodyFirstPerson = util::IniFlag(ini, "BodyInFirstPerson", c.bodyFirstPerson);
    c.soundGainDb = std::clamp(util::IniFloat(ini, "SoundGainDb", c.soundGainDb), -24.0f, 12.0f);
    c.mw2.thirdPerson = util::IniFlag(ini, "ThirdPerson", c.mw2.thirdPerson);
    c.mw2.thirdPersonKey = util::IniFlag(ini, "ThirdPersonKey", c.mw2.thirdPersonKey);
    c.mw2.thirdPersonRange = std::clamp(util::IniFloat(ini, "ThirdPersonRange", c.mw2.thirdPersonRange), 1.0f, 8.0f);
    c.verbose = util::IniFlag(ini, "VerboseLog", c.verbose);
    c.strictVersion = util::IniFlag(ini, "StrictVersion", c.strictVersion);
    c.quickJump = util::IniFlag(ini, "QuickJump", c.quickJump);
    c.regen = util::IniFlag(ini, "RegenHealth", c.regen);
    c.firstPerson = util::IniFlag(ini, "ForceFirstPerson", c.firstPerson);
    c.giveLoadout = util::IniFlag(ini, "GiveLoadout", c.giveLoadout);
    c.sounds = util::IniFlag(ini, "HitSounds", c.sounds);
    c.modeBanner = util::IniFlag(ini, "ModeBanner", c.modeBanner);
    c.wheelItem = util::IniFlag(ini, "WheelItem", c.wheelItem);
    c.hud.crosshair = util::IniFlag(ini, "Crosshair", c.hud.crosshair);
    c.hud.hitmarker = util::IniFlag(ini, "Hitmarker", c.hud.hitmarker);
    c.hud.ammo = util::IniFlag(ini, "AmmoCounter", c.hud.ammo);
    c.hud.damageFlash = util::IniFlag(ini, "DamageFlash", c.hud.damageFlash);
    c.fireMode = static_cast<int>(util::IniFloat(ini, "FireMode", 0.0f)) == 1 ? 1 : 0;
    c.primary = static_cast<int>(util::IniFloat(ini, "Primary", -1.0f));
    c.secondary = static_cast<int>(util::IniFloat(ini, "Secondary", -1.0f));
    c.recoil = std::clamp(util::IniFloat(ini, "RecoilScale", 1.0f), 0.25f, 2.0f);
    c.mw2Primary = static_cast<int>(util::IniFloat(ini, "Mw2Primary", -1.0f));
    c.mw2Secondary = static_cast<int>(util::IniFloat(ini, "Mw2Secondary", -1.0f));
    for (int i = 0; i < kAttachSlots; ++i)
        c.mw2Attach[i] = std::clamp(static_cast<int>(util::IniFloat(ini, kAttachKeys[i], 0.0f)), 0, kAttachmentCount);
    c.randomLoadout = util::IniFlag(ini, "RandomLoadout", c.randomLoadout);
    c.weaponSets = util::IniFlag(ini, "WeaponSets", c.weaponSets);
    c.ownMissiles = util::IniFlag(ini, "Mw2Missiles", c.ownMissiles);
    c.damage = std::clamp(static_cast<int>(util::IniFloat(ini, "Damage", static_cast<float>(c.damage))), 0, 2);
    c.tracers = tracers::ClampMode(static_cast<int>(util::IniFloat(ini, "Tracers", static_cast<float>(c.tracers))));
    tracers::g_mode = c.tracers;
    c.ammoScale = std::clamp(util::IniFloat(ini, "AmmoScale", c.ammoScale), 0.0f, 20.0f);
    c.jumpHeight = std::clamp(util::IniFloat(ini, "JumpHeight", c.jumpHeight), 20.0f, 80.0f);
    c.sprintTime = std::clamp(util::IniFloat(ini, "SprintTime", c.sprintTime), 1.0f, 16.0f);
    c.sprintRecharge = std::clamp(util::IniFloat(ini, "SprintRecharge", c.sprintRecharge), 1.0f, 4.0f);
    c.frags = std::clamp(static_cast<int>(util::IniFloat(ini, "Frags", static_cast<float>(c.frags))), 0, 20);
    c.lethal = std::clamp(static_cast<int>(util::IniFloat(ini, "Lethal", static_cast<float>(c.lethal))), 0,
                          static_cast<int>(equip::kBlastShield));
    c.tactical = std::clamp(static_cast<int>(util::IniFloat(ini, "Tactical", static_cast<float>(c.tactical))), 0, 3);
#if CODV_EXPERIMENTAL
    c.gameMode = experimental::ReadGameMode(ini);
    c.playMode = experimental::FirstPlayMode(c.gameMode);
#endif
    c.killstreaks = util::IniFlag(ini, "Killstreaks", c.killstreaks);
    c.killstreaksInMissions = util::IniFlag(ini, "KillstreaksInMissions", c.killstreaksInMissions);
    c.nukeInMissions = util::IniFlag(ini, "NukeInMissions", c.nukeInMissions);
    c.gunshipAircraft = util::IniFlag(ini, "GunshipAircraft", c.gunshipAircraft);
    c.scavenger = util::IniFlag(ini, "Scavenger", c.scavenger);
    for (int i = 0; i < 3; ++i)
        c.perks[i] = std::clamp(static_cast<int>(util::IniFloat(ini, kPerkKeys[i], static_cast<float>(c.perks[i]))), 0,
                                perks::kPicks[i]);
    // The five classes; the equipped one becomes the fields above.
    for (int k = 0; k < cac::kClasses; ++k) c.classes[k] = ReadClass(ini, k);
    c.classIndex = std::clamp(static_cast<int>(util::IniFloat(ini, "Class", 1.0f)) - 1, 0, cac::kClasses - 1);
    PutClass(c, c.classes[c.classIndex]);
    for (int k = 0; k < cac::kClasses; ++k) c.classNames[k] = util::IniString(ini, L"CodV", ClassNameKey(k)).substr(0, 31);
    c.allKillstreaks = util::IniFlag(ini, "AllKillstreaks", c.allKillstreaks);
    c.spacedKillstreaks = util::IniFlag(ini, "SpacedKillstreaks", c.spacedKillstreaks);
    c.keepKillstreaks = util::IniFlag(ini, "KeepKillstreaksOnDeath", c.keepKillstreaks);
    c.nukeKillsPlayer = util::IniFlag(ini, "NukeKillsPlayer", c.nukeKillsPlayer);
    c.fallDamage = std::clamp(static_cast<int>(util::IniFloat(ini, "FallDamage", static_cast<float>(c.fallDamage))), 0, 2);
    for (int i = 0; i < 3; ++i) {
        const std::string key = "Killstreak" + std::to_string(i + 1);
        c.killstreak[i] = std::clamp(static_cast<int>(util::IniFloat(ini, key.c_str(), static_cast<float>(c.killstreak[i]))), 0, static_cast<int>(std::size(kRewardChoices)) - 1);
    }
    for (int i = 0; i < kStreakKillCount; ++i)
        c.streakKills[i] =
            std::clamp(static_cast<int>(util::IniFloat(ini, kStreakKills[i].key, static_cast<float>(c.streakKills[i]))), 0, 50);
    c.life.inMissions = util::IniFlag(ini, "InMissions", c.life.inMissions);
    const std::string chord = util::IniString(ini, L"CodV", "MenuChord");
    if (!chord.empty()) c.menuChord = static_cast<std::uint16_t>(std::strtoul(chord.c_str(), nullptr, 0));
    const std::string toggle = util::IniString(ini, L"CodV", "ToggleChord");
    if (!toggle.empty()) c.toggleChord = static_cast<std::uint16_t>(std::strtoul(toggle.c_str(), nullptr, 0));
    const std::string classKey = util::IniString(ini, L"CodV", "ClassKey");
    if (!classKey.empty()) c.classKey = static_cast<unsigned>(std::strtoul(classKey.c_str(), nullptr, 0));
    const std::string classChord = util::IniString(ini, L"CodV", "ClassChord");
    if (!classChord.empty()) c.classChord = static_cast<std::uint16_t>(std::strtoul(classChord.c_str(), nullptr, 0));
    c.classPose = std::clamp(static_cast<int>(util::IniFloat(ini, "ClassPose", static_cast<float>(c.classPose))), 0, 2);
    c.thirdPersonModel = util::IniFlag(ini, "ThirdPersonModel", true) ? 1 : 0;
    c.killcam = util::IniFlag(ini, "Killcam", true);
    c.deathAnimation = util::IniFlag(ini, "DeathAnimation", true);
    depthprobe::g_showDepth = depthprobe::g_enabled;
    depthprobe::g_enabled = depthprobe::g_enabled || c.thirdPersonModel != 0;
    const std::string lightChord = util::IniString(ini, L"CodV", "FlashlightChord");
    if (!lightChord.empty()) c.flashlightChord = static_cast<std::uint16_t>(std::strtoul(lightChord.c_str(), nullptr, 0));
    const std::string mkey = util::IniString(ini, L"CodV", "MenuKey");
    if (!mkey.empty()) c.menuKey = static_cast<unsigned>(std::strtoul(mkey.c_str(), nullptr, 0));
    c.mw2.numberKeys = util::IniFlag(ini, "NumberKeys", c.mw2.numberKeys);
    const std::string key = util::IniString(ini, L"CodV", "ToggleKey");
    if (!key.empty()) c.toggleKey = static_cast<unsigned>(std::strtoul(key.c_str(), nullptr, 0));
    std::string root = util::IniString(ini, L"CodV", "DataRoot", "CODV");
    if (root.size() < 2 || root[1] != ':') root = util::Narrow(g_gameDir) + root; // relative to the game folder
    c.dataRoot = root;
    return c;
}

void Keyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    const bool pressed = !isUpNow && !wasDownBefore;
    if (pressed && key != 0 && (key == g_menuKey.load() || (g_menuKey.load() == 0xBB && key == VK_ADD)))
        g_menuToggle = true; // MenuKey (default +, numpad + too)
    if (pressed && key != 0 && key == g_toggleKey.load()) g_modeToggle = true;
    if (pressed && key != 0 && key == g_flashlightKey.load()) g_flashlightPress = true;
    if (pressed && key != 0 && key == g_classKey.load()) g_classToggle = true;
    menu::OnKey(key, pressed);
}

// The killstreak picks the menu offers, by INI index (0..2 kept from stage 1: off, UAV, EMP).

// Bling: the primary's and the secondary's second attachments only with it (_class.gsc giveLoadout).
int BlingAttach(const Config& c, int slot) {
    const bool second = slot == 1 || slot == 3;
    return second && !perks::SecondAttachment(c.perks) ? 0 : c.mw2Attach[slot];
}

// New random guns at each switch-on: RandomLoadout, and always with weapon sets.
bool RandomGuns(const Config& c) { return c.randomLoadout || c.weaponSets; }
// The guns and attachments picked in the menu hold unless RandomLoadout is on (with weapon sets they lead keys
// 1 and 2, the rest of each key's guns rolled at random).
bool ChosenGuns(const Config& c) { return !c.randomLoadout; }
void ApplyChosenGuns(const Config& c) {
    if (!ChosenGuns(c)) return;
    if (c.mw2Primary >= 0) g_runtime.SetOption(CV_OPT_MW2_PRIMARY, static_cast<float>(c.mw2Primary));
    if (c.mw2Secondary >= 0) g_runtime.SetOption(CV_OPT_MW2_SECONDARY, static_cast<float>(c.mw2Secondary));
    if (c.mw2Sniper >= 0) g_runtime.SetOption(CV_OPT_MW2_SNIPER, static_cast<float>(c.mw2Sniper));
    if (c.mw2Launcher >= 0) g_runtime.SetOption(CV_OPT_MW2_LAUNCHER, static_cast<float>(c.mw2Launcher));
    // The attachments after the guns (each dresses the gun in its slot).
    for (int i = 0; i < kAttachSlots; ++i) g_runtime.SetOption(AttachOption(i), static_cast<float>(BlingAttach(c, i)));
}
// New random guns now (weapon sets, RandomLoadout), the menu's picks back on top of them.
void Randomize(const Config& c) {
    g_runtime.SetOption(CV_OPT_MW2_RANDOMIZE, 1.0f);
    ApplyChosenGuns(c);
}

// Killstreaks and the kill counter belong to Free Roam.
bool Streaks(const Config& c) {
    return c.killstreaks && c.playMode == 0;
}

// The custom classes' names, to the runtime (MW2's list and the class's title).
void SendClassNames(const Config& c) {
    char names[cac::kClasses * 32]{};
    for (int k = 0; k < cac::kClasses; ++k) std::strncpy(names + k * 32, c.classNames[k].c_str(), 31);
    g_runtime.ClassNames(names);
}

void ApplyOptions(const Config& c) {
    SendClassNames(c);
    g_runtime.SetOption(CV_OPT_ENABLED, c.enabled ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_QUICK_JUMP, c.quickJump ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_REGEN, c.regen ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_RECOIL_SCALE, c.recoil);
    g_runtime.SetOption(CV_OPT_VERBOSE, c.verbose ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_AMMO_SCALE, c.ammoScale);
    // The Tactical Insertion and the Blast Shield are the host's: no grenade on the frag button with them.
    const bool insertion = equip::HostEquipment(c.lethal);
    g_runtime.SetOption(CV_OPT_LETHAL, insertion ? 0.0f : static_cast<float>(c.lethal)); // before the count
    g_runtime.SetOption(CV_OPT_FRAGS, insertion ? 0.0f : static_cast<float>(c.frags));
    g_runtime.SetOption(CV_OPT_TACTICAL, static_cast<float>(c.tactical));
    g_runtime.SetOption(CV_OPT_JUMP_HEIGHT, c.jumpHeight);
    g_runtime.SetOption(CV_OPT_SPRINT_TIME, c.sprintTime);
    g_runtime.SetOption(CV_OPT_SPRINT_RECHARGE, c.sprintRecharge);
    g_runtime.SetOption(CV_OPT_KILLSTREAKS, Streaks(c) ? 1.0f : 0.0f);
    for (int i = 0; i < 3; ++i) perks::g_picks[i] = c.perks[i];
    g_runtime.SetOption(CV_OPT_SCAVENGER, perks::Scavenger(perks::g_picks, c.scavenger) ? 1.0f : 0.0f);
    for (int i = 0; i < 3; ++i) g_runtime.SetOption(static_cast<CvOption>(CV_OPT_PERK1 + i), static_cast<float>(c.perks[i]));
    g_runtime.SetOption(CV_OPT_CAMO, static_cast<float>(c.camo));
    g_runtime.SetOption(CV_OPT_SOLDIER_FACTION, static_cast<float>(c.faction));
    g_runtime.SetOption(CV_OPT_CAMO_SNIPER, static_cast<float>(c.sniperCamo));
    g_runtime.SetOption(CV_OPT_KS_KEEP_ON_DEATH, c.keepKillstreaks ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_KS_ALL, c.allKillstreaks ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_KS_SPACED, c.spacedKillstreaks ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_FALL_DAMAGE, static_cast<float>(c.fallDamage));
    g_runtime.SetOption(CV_OPT_SLIDE, c.mw2.input.slide ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_SPRINT_SPEED, c.sprintSpeed);
    g_runtime.SetOption(CV_OPT_STAMINA_BAR, c.staminaBar ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_SCOREBAR, c.scorebar && c.playMode == 0 ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_BLOOD, c.mw2Blood ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_KILL_FEEDBACK, c.killFeedback ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_JUMP_SLOWDOWN, c.jumpSlowdown ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_RELOAD_SPRINT, c.reloadSprint ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_AUTO_VAULT, c.autoVault ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_HIGH_CLIMB, c.highClimb ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_SNAG_GUARD, c.smoothCollision ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_MANTLE_SPEED, c.mantleSpeed);
    g_runtime.SetOption(CV_OPT_DIVE, c.mw2.input.dive ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_SLIDE_BOOST, c.slideBoost);
    g_runtime.SetOption(CV_OPT_SLIDE_TIME, c.slideTime);
    g_runtime.SetOption(CV_OPT_VAULT_MIN_HEIGHT, c.vaultMinHeight);
    g_runtime.SetOption(CV_OPT_CLIMB_MAX_HEIGHT, c.climbMaxHeight);
    g_runtime.SetOption(CV_OPT_MOVEMENT_SOUNDS, c.movementSounds ? 1.0f : 0.0f);
    g_runtime.SetOption(CV_OPT_LEAN, c.leanReach);
    for (int i = 0; i < 3; ++i)
        g_runtime.SetOption(static_cast<CvOption>(CV_OPT_KS_SLOT1 + i), static_cast<float>(kRewardChoices[c.killstreak[i]]));
    for (int i = 0; i < kStreakKillCount; ++i) g_runtime.SetOption(KillsOption(kStreakKills[i].id), static_cast<float>(c.streakKills[i]));
    // Weapon sets before the saved guns (a switch lays the loadout out anew).
    g_runtime.SetOption(CV_OPT_WEAPON_SETS, c.weaponSets ? 1.0f : 0.0f);
    // The saved MW2 guns and attachments, unless RandomLoadout rolls them all (random guns come with random
    // attachments; the menu still sets them live).
    ApplyChosenGuns(c);
    if (c.primary >= 0) g_runtime.SetOption(CV_OPT_PRIMARY, static_cast<float>(c.primary));
    if (c.secondary >= 0) g_runtime.SetOption(CV_OPT_SECONDARY, static_cast<float>(c.secondary));
}

// Gives the player the two loadout weapons they do not have yet.
// WEAPON_CODV_MW2 (CODV's pack, tools/build-mw2-weapon.py): the "MW2" item in GTA's weapon
// wheel, a hammer clone whose model is hidden. As SK8V's board item: every character owns it
// (granted, never auto-equipped) and picking it turns the mode on. True on the frame it
// becomes the selected weapon.
constexpr Hash kWheelItem = util::Joaat("WEAPON_CODV_MW2");
// MW2's muzzle flash light (its omni light's scale, 1.5 on a rifle) to DRAW_LIGHT_WITH_RANGE's intensity.
constexpr float kFlashLightScale = 8.0f;

struct WheelItem {
    DWORD grantAt = 0;
    bool was = false;
    bool missingLogged = false;

    bool Tick(Ped player) {
        const DWORD now = GetTickCount();
        if (now - grantAt >= 2000) {
            grantAt = now;
            if (!Call<BOOL>(gta::IS_WEAPON_VALID, kWheelItem)) {
                if (!missingLogged) Log("CODV: WEAPON_CODV_MW2 not loaded (CODV pack not installed); F10 turns the mode on");
                missingLogged = true;
            } else if (!Call<BOOL>(gta::HAS_PED_GOT_WEAPON, player, kWheelItem, FALSE)) {
                Call<void>(gta::GIVE_WEAPON_TO_PED, player, kWheelItem, 1, FALSE, FALSE);
                Logf("CODV: MW2 wheel item granted=%d", static_cast<int>(Call<BOOL>(gta::HAS_PED_GOT_WEAPON, player, kWheelItem, FALSE)));
            }
        }
        const bool selected = Call<Hash>(gta::GET_SELECTED_PED_WEAPON, player) == kWheelItem;
        if (selected) {
            const Entity standIn = Call<Entity>(gta::GET_CURRENT_PED_WEAPON_ENTITY_INDEX, player, FALSE);
            if (standIn) Call<void>(gta::SET_ENTITY_VISIBLE, standIn, FALSE, FALSE);
        }
        const bool picked = selected && !was;
        was = selected;
        return picked;
    }
};

void GiveLoadout(Ped player, const std::vector<CvWeaponInfo>& weapons, const CvRules& rules) {
    for (std::uint32_t slot : {rules.primary, rules.secondary}) {
        if (slot >= weapons.size()) continue;
        const CvWeaponInfo& w = weapons[slot];
        if (!Call<BOOL>(gta::HAS_PED_GOT_WEAPON, player, w.gta_hash, FALSE)) {
            Call<void>(gta::GIVE_WEAPON_TO_PED, player, w.gta_hash, static_cast<int>(w.mag + w.reserve), FALSE, FALSE);
            Logf("CODV: gave %s", w.name);
        }
    }
}

int IndexOf(const std::vector<CvWeaponInfo>& list, const char* name, int fallback) {
    for (std::size_t i = 0; i < list.size(); ++i)
        if (std::strcmp(list[i].name, name) == 0) return static_cast<int>(i);
    return fallback;
}

// Each setting's short name in the menu and its line of help (shown while it is selected), by INI key.
struct Description {
    const char* key;
    const char* label;
    const char* help;
};
const Description kDescriptions[] = {
    {"RandomLoadout", "Random guns", "New random MW2 guns each time CODV is switched on."},
    {"WeaponSets", "Weapon sets", "Three random guns behind each number key; press it again for the next one."},
    {"Mw2Missiles", "Long-range missiles", "Locked Stinger and Javelin shots fly CODV's own missiles, about 3 km."},
    {"Mw2Primary", "Primary", "Your primary MW2 gun (with random guns off; with weapon sets it leads key 1)."},
    {"Mw2Secondary", "Secondary", "Your secondary MW2 gun (with random guns off; with weapon sets it leads key 2)."},
    {"AmmoScale", "Spare ammo", "Spare magazines carried, times MW2's (1 = MW2)."},
    {"Frags", "Grenades carried", "How many of the lethal below you carry (G / RB)."},
    {"Lethal", "Lethal", "G / RB: frag (cooks), Semtex (sticks), C4 (6 or R twice sets it off), Claymore or throwing knife."},
    {"Tactical", "Tactical", "T / D-pad left: flashbang (blinds), stun (dazes) or smoke (a cloud); two carried."},
    {"Scavenger", "Scavenger", "Hostile kills give a magazine for every gun and a frag, as MW2's perk."},
    {"Primary", "Primary (GTA weapons)", "Primary of the interim gunplay used without an MW2 import."},
    {"Secondary", "Secondary (GTA weapons)", "Secondary of the interim gunplay used without an MW2 import."},
    {"NumberKeys", "Number keys", "1 primaries, 2 secondaries, 3 snipers, 5 launchers; press again for the group's next gun."},
    {"RecoilScale", "Recoil", "Every weapon's kick, times MW2's."},
    {"Damage", "Damage", "Bullet damage on people: MW2's, x1.5 or x2 (GTA's people take more hits than MW2's)."},
    {"Tracers", "Tracers", "Bullet tracers: off, MW2's (some shots; killstreak guns every round) or every shot."},
    {"FireMode", "Shots", "CODV bullets (MW2 damage and spread) or GTA's trigger at CODV's timing."},
    {"SoundGainDb", "Weapon volume", "MW2 weapon sounds, in dB over GTA's sound effects volume."},
    {"GiveLoadout", "Give loadout", "Give the loadout weapons when CODV is switched on, if you lack them."},
    {"MW2Movement", "MW2 movement", "MW2's own movement drives your character (off: GTA's walk and run)."},
    {"MouseSensitivity", "Mouse sensitivity", "How fast the view turns with the mouse."},
    {"InvertLook", "Invert look", "Up on the mouse or stick looks down."},
    {"Fov", "Field of view", "MW2's horizontal field of view (MW2 = 65)."},
    {"GunHeight", "Gun height", "Moves the gun up or down on screen; it goes back in place when you aim (0 = MW2's)."},
    {"GunDistance", "Gun distance", "Moves the gun further away or closer; it goes back in place when you aim (0 = MW2's)."},
    {"ThirdPerson", "Start in third person", "Begin in MW2's third-person camera."},
    {"ThirdPersonKey", "View key", "C / Back switches first and third person; V changes the view in vehicles."},
    {"SprintSpeed", "Sprint speed", "Sprint speed over running (MW2 = 1.50)."},
    {"SprintTime", "Sprint time", "Seconds of sprint before the meter runs out (MW2 = 4)."},
    {"SprintRecharge", "Sprint refill", "How fast the sprint meter refills, times MW2's."},
    {"JumpHeight", "Jump height", "Jump height in MW2 units (MW2 = 39, about 1 m)."},
    {"JumpSlowdown", "Landing slowdown", "MW2's slowdown when you land a jump (off: you keep your speed)."},
    {"ReloadSprint", "Reload while sprinting", "Keep sprinting while reloading, a little slower. Off: the sprint waits for the reload."},
    {"FallDamage", "Fall damage", "Off, light (from 6 m) or MW2's (from 3 m)."},
    {"Lean", "Lean", "Hold Q / E to lean around corners; how far, in metres (0 = off)."},
    {"SmoothCollision", "Smooth collision", "A run caught on an edge (a car's corner, a fence) keeps its speed."},
    {"QuickJump", "Quick jump", "Jump without GTA's wind-up."},
    {"ForceFirstPerson", "Force first person", "Keep GTA's camera in first person while CODV is on."},
    {"Slide", "Slide", "Crouch while sprinting to slide."},
    {"SlideSpeed", "Slide speed", "The slide's speed over the sprint at its start."},
    {"SlideTime", "Slide length", "How long a slide lasts, in seconds."},
    {"Dive", "Dive", "Hold crouch through a slide to dive and land prone."},
    {"AutoVault", "Auto vault", "Sprint into a low ledge (a car, a wall) to vault it without stopping."},
    {"VaultMinHeight", "Vault from", "Auto vault only over obstacles at least this tall (0 = every ledge)."},
    {"MantleSpeed", "Mantle speed", "How fast mantles and vaults go, times MW2's."},
    {"HighClimb", "High climb", "Jump at a ledge too tall for MW2's mantle to climb it."},
    {"ClimbMaxHeight", "High climb up to", "The tallest ledge the high climb takes, in metres."},
    {"AutoLadders", "Auto ladders", "Walk into a ladder to take it (Y on a pad always works)."},
    {"Mw2Footsteps", "MW2 footsteps", "MW2's footsteps by surface, landings and gear rattle (off: GTA's)."},
    {"Mw2Hud", "MW2 HUD", "MW2's ammo, compass, hit marker and damage arrows."},
    {"StaminaBar", "Stamina bar", "The sprint meter on screen."},
    {"KillCounter", "Kill counter", "Kills, streak and deaths in MW2's score bar (Free Roam)."},
    {"Mw2Blood", "MW2 blood", "MW2's blood on the screen as your health drops."},
    {"ViewmodelLight", "Gun lighting", "Hands and gun: fixed daylight, GTA's time of day, or the light around you."},
    {"MuzzleFlash", "Muzzle flash", "MW2's muzzle flash on every shot, lighting up what is around you."},
    {"SharpReticles", "Sharp red dot / holographic", "The reticle drawn crisp at your resolution. Off: MW2's own small, softer image."},
    {"ReticleSize", "Red dot / holographic size", "How big the red dot's and the holographic's reticle shows (1.0: MW2's own size)."},
    {"ViewBob", "View bob", "How much the first-person view rises and falls with your steps and dips on a landing (1.0: MW2's own, 0: none)."},
    {"MuzzleFlashStrength", "Muzzle flash strength", "How bright the muzzle flash and its light are (1.0: MW2's own)."},
    {"ShellEject", "Shell casings", "MW2's brass flying out of the gun on every shot."},
    {"FlashlightBrightness", "Flashlight brightness", "How bright the flashlight is (H or Back + Y turns it on and off; FlashlightKey and FlashlightChord in the INI)."},
    {"Killcam", "Killcam", "MW2's killcam: the last seconds from your killer's eyes as you die (E or D-pad right skips it)."},
    {"DeathAnimation", "MW2 death animation", "MW2's soldier plays MW2's death animation; off: GTA's body falls."},
    {"ThirdPersonModel", "Third person model", "Who you see in MW2's third person: MW2's soldier with the class's gun, or your GTA character."},
    {"ClassPose", "Class screen pose", "Who poses with your gun on the Create a Class screen: MW2's soldier with MW2's gun, your GTA character, or nobody."},
    {"GunOverRadar", "Gun over radar", "Hands and gun over GTA's minimap: drawn over it, a faint ghost under it, or hidden."},
    {"MinimapFollowsView", "Minimap follows view", "Under MW2 the minimap turns with where you look, like MW2's radar. Off: GTA's own."},
    {"KillFeedback", "Kill points", "The yellow +100 and splashes like Headshot!"},
    {"Crosshair", "Crosshair", "Show the crosshair."},
    {"Hitmarker", "Hit marker", "Show the hit marker."},
    {"HitSounds", "Hit sounds", "Play a sound on each hit."},
    {"BodyPose", "Body animation", "MW2's animations on your character in third person."},
    {"Debug", "Debug overlay", "Diagnostics on screen."},
    {"Killstreaks", "Killstreaks", "Earn MW2's killstreaks from hostile kills; 4 / D-pad right calls one in."},
    {"AllKillstreaks", "All killstreaks", "Every killstreak at its kill count. Off: only the three picks below (MW2)."},
    {"SpacedKillstreaks", "Spaced kill counts", "One reward per count, up to the Nuke at 35. Off: MW2's counts (Nuke 25)."},
    {"Killstreak1", "Killstreak 1", "Your first pick (with all killstreaks off)."},
    {"Killstreak2", "Killstreak 2", "Your second pick (with all killstreaks off)."},
    {"Killstreak3", "Killstreak 3", "Your third pick (with all killstreaks off)."},
    {"KeepKillstreaksOnDeath", "Keep after death", "Unused killstreaks survive a death (MW2's rule)."},
    {"KillstreaksInMissions", "In story missions", "Earn and call killstreaks in story missions too: a strike may kill someone the mission needs and fail it."},
    {"GunshipAircraft", "Gunship aircraft", "The AC-130 and the Chopper Gunner fly GTA's Titan 250 D and Hunter around you, your view at their gun. Off: the camera alone."},
    {"NukeInMissions", "Nuke in missions", "With killstreaks in story missions, the Tactical Nuke there too (it kills the mission's people). Off: it waits for free roam."},
    {"NukeKillsPlayer", "Nuke kills you too", "The Tactical Nuke takes you out as well, with your vehicle (MW2's rule)."},
    {"RegenHealth", "Regenerating health", "Health comes back after a moment out of fire, as in MW2."},
    {"StartEnabled", "Start with CODV on", "Every game session starts with CODV switched on."},
    {"InMissions", "CODV on during story missions", "Keep CODV on while a story mission runs (it steps aside for cutscenes and character switches)."},
    {"PoliceJuggernauts", "Police Juggernauts", "Free Roam: at 4 and 5 stars a heavily armoured Juggernaut may join the police."},
    {"JuggernautCinematics", "Juggernaut cinematics", "His entrance in three cuts and his death in slow motion (you cannot be hurt meanwhile)."},
};

void Describe(menu::Model& m) {
    for (menu::Item& it : m.items) {
        if (it.key.empty()) continue;
        for (const Description& d : kDescriptions)
            if (it.key == d.key) {
                it.label = d.label;
                it.help = d.help;
                break;
            }
    }
}

// MW2's Create-a-Class screen (ClassKey / ClassChord), drawn by the runtime in MW2's own look; cac.h has its
// popups. The class is the INI's guns, attachments, equipment and perks: each change saves its key and applies
// at once, as the settings menu's rows do.
cac::Catalog ClassCatalog(const std::vector<CvWeaponInfo>& mw2Guns) {
    cac::Catalog cat;
    for (std::uint32_t i = 0; i < mw2Guns.size(); ++i) cat.gunGroups.push_back(g_runtime.Mw2GunGroup(i));
    cat.takes = [](int gun) { return g_runtime.Mw2GunAttachments(static_cast<std::uint32_t>(gun)); };
    cat.camos = [](int gun) { return g_runtime.Mw2GunCamos(static_cast<std::uint32_t>(gun)); };
    cat.attachments = kAttachmentCount;
    // MW2's popups' order: the frag, the Semtex, the throwing knife, the Claymore, the C4; the flash, the stun,
    // the smoke (CODV's "none" after them); each tier's perks as MW2's popups have them, then none.
    // MW2's equipment popup order (_class.gsc's list): frag, Semtex, throwing knife, Tactical Insertion, Blast
    // Shield, Claymore, C4.
    cat.lethals = {equip::kFrag,          equip::kSemtex,   equip::kThrowingKnife, equip::kTacticalInsertion,
                   equip::kBlastShield,   equip::kClaymore, equip::kC4};
    cat.specials = {tactical::kFlash, tactical::kStun, tactical::kSmoke, tactical::kNone};
    // MW2's popups' order (_class.gsc isValidPerk1..3).
    cat.perks[0] = {perks::kMarathon, perks::kSleightOfHand, perks::kScavenger, perks::kBling, perks::kOneManArmy, 0};
    cat.perks[1] = {perks::kStoppingPower, perks::kLightweight, perks::kHardline, perks::kColdBlooded, perks::kDangerClose, 0};
    cat.perks[2] = {perks::kCommando,  perks::kSteadyAim, perks::kScrambler, perks::kNinja,
                    perks::kSitRep,    perks::kLastStand, 0};
    cat.deathstreaks = {deathstreak::kNone, deathstreak::kCopycat, deathstreak::kPainkiller, deathstreak::kMartyrdom,
                        deathstreak::kFinalStand};
    return cat;
}

// A raw class as it plays (the guns the runtime starts with when the INI names none).
cac::Class Resolve(cac::Class k, const std::vector<CvWeaponInfo>& mw2Guns) {
    if (k.primary < 0) k.primary = IndexOf(mw2Guns, "m4_mp", 0);
    if (k.secondary < 0) k.secondary = IndexOf(mw2Guns, "usp_mp", 0);
    if (k.sniper < 0) k.sniper = IndexOf(mw2Guns, "cheytac_mp", -1);
    if (k.launcher < 0) k.launcher = IndexOf(mw2Guns, "rpg_mp", -1);
    return k;
}

// The equipped class as it plays.
cac::Class ClassOf(const Config& c, const std::vector<CvWeaponInfo>& mw2Guns) { return Resolve(RawClass(c), mw2Guns); }

// What changed from `was` to `now`: into the config, the INI and the runtime.
void ApplyClass(Config& c, const cac::Class& was, const cac::Class& now,
                const std::function<void(const std::string&, const std::string&)>& save) {
    // The equipped class's keys (class 1: the plain ones).
    const auto put = [&save, &c](const char* key, int v) { save(ClassSlotKey(c.classIndex, key), std::to_string(v)); };
    bool guns = false, options = false;
    if (now.primary != was.primary) {
        c.mw2Primary = now.primary;
        put("Mw2Primary", now.primary);
        g_runtime.SetOption(CV_OPT_MW2_PRIMARY, static_cast<float>(now.primary));
        guns = true;
    }
    if (now.secondary != was.secondary) {
        c.mw2Secondary = now.secondary;
        put("Mw2Secondary", now.secondary);
        g_runtime.SetOption(CV_OPT_MW2_SECONDARY, static_cast<float>(now.secondary));
        guns = true;
    }
    // Keys 3 and 5.
    const auto keyGun = [&](int nowGun, int wasGun, const char* key, CvOption opt, int& field) {
        if (nowGun == wasGun) return;
        field = nowGun;
        put(key, nowGun);
        if (nowGun >= 0) g_runtime.SetOption(opt, static_cast<float>(nowGun));
        guns = true;
    };
    keyGun(now.sniper, was.sniper, "Mw2Sniper", CV_OPT_MW2_SNIPER, c.mw2Sniper);
    keyGun(now.launcher, was.launcher, "Mw2Launcher", CV_OPT_MW2_LAUNCHER, c.mw2Launcher);
    // The attachments after the guns (each dresses the gun in its slot); random guns bring their own.
    for (int i = 0; i < kAttachSlots; ++i) {
        if (now.attach[i] == was.attach[i]) continue;
        c.mw2Attach[i] = now.attach[i];
        put(kAttachKeys[i], now.attach[i]);
        // A pick in the menu dresses its gun even with random guns (they keep their own until then).
        g_runtime.SetOption(AttachOption(i), static_cast<float>(BlingAttach(c, i)));
        guns = true;
    }
    if (now.sniperCamo != was.sniperCamo) {
        c.sniperCamo = now.sniperCamo;
        put("SniperCamo", now.sniperCamo);
        g_runtime.SetOption(CV_OPT_CAMO_SNIPER, static_cast<float>(now.sniperCamo));
    }
    if (now.camo != was.camo) {
        c.camo = now.camo;
        put("Camo", now.camo);
        g_runtime.SetOption(CV_OPT_CAMO, static_cast<float>(now.camo));
    }
    if (now.lethal != was.lethal) c.lethal = now.lethal, put("Lethal", now.lethal), options = true;
    if (now.tactical != was.tactical) c.tactical = now.tactical, put("Tactical", now.tactical), options = true;
    for (int i = 0; i < 3; ++i)
        if (now.perks[i] != was.perks[i]) c.perks[i] = now.perks[i], put(kPerkKeys[i], now.perks[i]), options = true;
    if (now.deathstreak != was.deathstreak) c.deathstreak = now.deathstreak, put("Deathstreak", now.deathstreak);
    if (now.faction != was.faction) {
        c.faction = now.faction;
        put("Faction", now.faction);
        g_runtime.SetOption(CV_OPT_SOLDIER_FACTION, static_cast<float>(now.faction));
    }
    // Bling picked or dropped: the second attachments come or go with it.
    if (now.perks[0] != was.perks[0] && ChosenGuns(c)) {
        for (int i = 0; i < kAttachSlots; ++i) g_runtime.SetOption(AttachOption(i), static_cast<float>(BlingAttach(c, i)));
        guns = true;
    }
    c.classes[c.classIndex] = RawClass(c);
    if (options) ApplyOptions(c);
    if (guns) vmfeed::Prewarm(g_runtime);
}

// Class `cls` equipped (picked on MW2's list): its guns, attachments, equipment and perks into play.
void EquipClass(Config& c, int cls, const std::vector<CvWeaponInfo>& mw2Guns,
                const std::function<void(const std::string&, const std::string&)>& save) {
    cls = std::clamp(cls, 0, cac::kClasses - 1);
    if (cls == c.classIndex) return;
    const cac::Class was = ClassOf(c, mw2Guns);
    c.classes[c.classIndex] = RawClass(c);
    c.classIndex = cls;
    save("Class", std::to_string(cls + 1));
    PutClass(c, c.classes[cls]);
    ApplyClass(c, was, ClassOf(c, mw2Guns), save);
}

// The screen this frame, to the runtime (MW2's look over all of it); false when the runtime cannot draw it.
// The gun the pose holds: the one under the cursor in a gun popup, else the slot's (the secondary's on the
// secondary, the primary's elsewhere).
int PoseGun(const cac::Screen& s, const cac::Class& k) {
    const cac::Level* l = s.Top();
    if (l && l->kind == cac::kWeapons && !l->items.empty())
        return l->items[static_cast<std::size_t>(std::clamp(l->cursor, 0, static_cast<int>(l->items.size()) - 1))];
    return !s.list && s.slot == cac::kSecondary ? k.secondary : k.primary;
}

// Weapon sets: which of each key's three guns the class menu edits, per slot (0 primary, 1 secondary, 2 key 3,
// 3 key 5; 0 the key's first, the class's own and saved), and the line naming them (empty: one gun per key).
int g_setPos[4] = {0, 0, 0, 0};
// The class's own primary and secondary while a weapon set's other gun is shown (-1: the shown ones).
int g_skinGuns[2] = {-1, -1};
std::string g_setLine;

// The menu slot's key (0 primary, 1 secondary, 2 key 3, 3 key 5); -1 for a row without a gun.
int GunSlot(int row) {
    return row == cac::kPrimary ? 0 : row == cac::kSecondary ? 1 : row == cac::kSniper ? 2 : row == cac::kLauncher ? 3 : -1;
}

// The class as the menu edits it: each key's gun at its place (g_setPos), as the runtime carries it (random
// guns and weapon sets: the guns in hand, not the class's saved ones).
cac::Class SetClass(const Config& c, const std::vector<CvWeaponInfo>& mw2Guns) {
    cac::Class k = ClassOf(c, mw2Guns);
    const auto take = [&](int slot, int& gun, int* attach) {
        const std::uint32_t v = g_runtime.Mw2SetGun(static_cast<std::uint32_t>(slot), static_cast<std::uint32_t>(g_setPos[slot]));
        if ((v & 0xffff) == 0) return;
        gun = static_cast<int>(v & 0xffff) - 1;
        if (attach) attach[0] = static_cast<int>(v >> 16 & 0xff), attach[1] = static_cast<int>(v >> 24 & 0xff);
    };
    take(0, k.primary, &k.attach[0]);
    take(1, k.secondary, &k.attach[2]);
    take(2, k.sniper, &k.attach[4]);
    take(3, k.launcher, nullptr);
    return k;
}

// The row's key and which of its guns the menu edits, short enough for the left column ("" off the gun rows
// or with one gun behind the key).
std::string SetLine(int row) {
    const int slot = GunSlot(row);
    if (slot < 0) return {};
    int count = 0;
    for (int p = 0; p < 3; ++p)
        if ((g_runtime.Mw2SetGun(static_cast<std::uint32_t>(slot), static_cast<std::uint32_t>(p)) & 0xffff) != 0) ++count;
    if (count < 2) return {};
    const int key = slot < 2 ? slot + 1 : slot == 2 ? 3 : 5;
    return "Q < KEY " + std::to_string(key) + " - GUN " + std::to_string(g_setPos[slot] + 1) + " / " +
           std::to_string(count) + " > E";
}

// The guns and attachments of `now` against `was` to the runtime only, for the slots edited at a second or
// third place (for this session, never the class's saved guns).
void SendSetGuns(const Config& c, const cac::Class& was, const cac::Class& now) {
    const auto gun = [](int slot, int w, int n, CvOption opt) {
        if (g_setPos[slot] > 0 && n != w && n >= 0) g_runtime.SetOption(opt, static_cast<float>(n));
    };
    gun(0, was.primary, now.primary, CV_OPT_MW2_PRIMARY);
    gun(1, was.secondary, now.secondary, CV_OPT_MW2_SECONDARY);
    gun(2, was.sniper, now.sniper, CV_OPT_MW2_SNIPER);
    gun(3, was.launcher, now.launcher, CV_OPT_MW2_LAUNCHER);
    for (int i = 0; i < kAttachSlots; ++i) {
        if (g_setPos[i / 2] == 0 || now.attach[i] == was.attach[i]) continue;
        const bool second = i == 1 || i == 3;
        const int v = second && !perks::SecondAttachment(c.perks) ? 0 : now.attach[i];
        g_runtime.SetOption(AttachOption(i), static_cast<float>(v));
    }
}

// The class's own part of `now` (every slot at its first place, and the rest of the class) onto the class.
cac::Class ClassPart(const cac::Class& base, const cac::Class& now) {
    cac::Class k = now;
    if (g_setPos[0] > 0) k.primary = base.primary, k.attach[0] = base.attach[0], k.attach[1] = base.attach[1], k.camo = base.camo;
    if (g_setPos[1] > 0) k.secondary = base.secondary, k.attach[2] = base.attach[2], k.attach[3] = base.attach[3];
    if (g_setPos[2] > 0)
        k.sniper = base.sniper, k.attach[4] = base.attach[4], k.attach[5] = base.attach[5], k.sniperCamo = base.sniperCamo;
    if (g_setPos[3] > 0) k.launcher = base.launcher;
    return k;
}

bool SendClassScreen(const cac::Screen& s, const cac::Class& k, int cls, std::uint32_t pose) {
    CvClassScreen sc{};
    sc.size = sizeof(sc);
    sc.pose = pose;
    // MW2's soldier where the player stands, in front of the pose's camera.
    if (pose == CV_CLASS_POSE_SOLDIER) classpose::SoldierPlace(Call<Ped>(gta::PLAYER_PED_ID), sc.soldier_place, sc.soldier_fov_y);
    sc.slot = static_cast<std::uint32_t>(s.list ? s.cls : s.slot);
    sc.class_index = static_cast<std::uint32_t>(cls);
    sc.list = s.list ? 1u : 0u;
    sc.primary = k.primary;
    sc.secondary = k.secondary;
    for (int i = 0; i < 4; ++i) sc.attachments[i] = k.attach[i];
    sc.sniper_attachments[0] = k.attach[4], sc.sniper_attachments[1] = k.attach[5];
    sc.sniper_camo = static_cast<std::uint32_t>(k.sniperCamo);
    sc.faction = static_cast<std::uint32_t>(k.faction);
    sc.set_edit = g_setLine.empty() ? 0u : 1u;
    sc.skin_guns = static_cast<std::uint32_t>(g_skinGuns[0] + 1) & 0xffffu | static_cast<std::uint32_t>(g_skinGuns[1] + 1) << 16;
    std::strncpy(sc.set_line, g_setLine.c_str(), sizeof(sc.set_line) - 1);
    sc.lethal = k.lethal;
    sc.tactical = k.tactical;
    for (int i = 0; i < 3; ++i) sc.perks[i] = k.perks[i];
    sc.camo = static_cast<std::uint32_t>(k.camo) | static_cast<std::uint32_t>(k.deathstreak) << 8 |
              static_cast<std::uint32_t>(std::clamp(k.sniper + 1, 0, 255)) << 16 |
              static_cast<std::uint32_t>(std::clamp(k.launcher + 1, 0, 255)) << 24;
    if (const cac::Level* l = s.Top()) {
        sc.popup = l->kind;
        sc.popup_arg = l->arg;
        sc.popup_count = static_cast<std::uint32_t>(std::min<std::size_t>(l->items.size(), CV_CLASS_POPUP_MAX));
        sc.popup_cursor = static_cast<std::uint32_t>(std::max(l->cursor, 0));
        for (std::uint32_t i = 0; i < sc.popup_count; ++i) {
            sc.popup_items[i] = l->items[i];
            sc.popup_flags[i] = l->flags[i];
        }
    }
    return g_runtime.ClassScreen(&sc);
}

menu::Model BuildMenu(Config& c, const std::vector<CvWeaponInfo>& weapons, const CvRules& rules,
                      const std::vector<CvWeaponInfo>& mw2Guns) {
    menu::Model m;
    std::vector<std::string> names;
    for (const auto& w : weapons) names.emplace_back(w.label);
    if (names.empty()) names.emplace_back("(runtime not loaded)");
    const int primary = c.primary >= 0 ? c.primary : static_cast<int>(rules.primary);
    const int secondary = c.secondary >= 0 ? c.secondary : static_cast<int>(rules.secondary);
    const auto apply = [&c](auto set) { return [&c, set](float v) { set(v); ApplyOptions(c); }; };
    auto& items = m.items;
    // Item 0 is the live mode (not saved; ScriptMain keeps it in sync with the toggle).
    items.push_back(menu::Flag("CODV mode", "", c.enabled, [](float) { g_modeToggle = true; }));
    items.back().help = "Switch CODV on or off (also F10, Back + RB, or MW2 in GTA's weapon wheel).";
#if CODV_EXPERIMENTAL
    // The game mode (experimental builds): Free Roam or a zombie mode, right under the mode switch.
    items.push_back(menu::Choice("Game mode", "GameMode", c.gameMode, experimental::kModeNames,
                                 apply([&c](float v) {
                                     c.gameMode = experimental::ClampMode(static_cast<int>(v));
                                     c.playMode = experimental::FirstPlayMode(c.gameMode);
                                 })));
    items.back().help = experimental::kModeHelp;
#endif
    items.push_back(menu::Section("Weapons"));
    if (!mw2Guns.empty()) {
        // MW2's weapons (the import): how they come (random, sets), the spare rounds, the frags. The class
        // itself (guns, attachments, grenades, perks) is on the Create-a-Class screen (cac.h).
        items.push_back(menu::Flag("Random guns at each switch-on", "RandomLoadout", c.randomLoadout, [&c](float v) {
            c.randomLoadout = v != 0;
            // Turned on with the mode off: roll the next switch-on's guns now. Turned off: the menu's guns and
            // attachments at once.
            if (c.randomLoadout && !c.enabled) {
                Randomize(c);
                vmfeed::Prewarm(g_runtime);
            } else if (!c.randomLoadout) {
                ApplyChosenGuns(c);
                vmfeed::Prewarm(g_runtime);
            }
        }));
        items.push_back(menu::Flag("Weapon sets (3 random guns per number key)", "WeaponSets", c.weaponSets, [&c](float v) {
            c.weaponSets = v != 0;
            ApplyOptions(c); // the runtime lays the loadout out anew (new random guns)
            vmfeed::Prewarm(g_runtime);
        }));
        items.push_back(menu::Flag("Locked Stinger / Javelin: CODV missiles (long range)", "Mw2Missiles", c.ownMissiles,
                                   [&c](float v) { c.ownMissiles = v != 0; }));
        items.push_back(menu::Choice("Damage", "Damage", c.damage, {"MW2", "x1.5", "x2"},
                                     [&c](float v) { c.damage = std::clamp(static_cast<int>(v), 0, 2); }));
        items.push_back(menu::Choice("Tracers", "Tracers", c.tracers, {"Off", "MW2", "Every shot"}, [&c](float v) {
            c.tracers = tracers::ClampMode(static_cast<int>(v));
            tracers::g_mode = c.tracers;
        }));
        items.push_back(menu::Number("Spare ammo", "AmmoScale", c.ammoScale, 1.0f, 10.0f, 1.0f, "x%.0f",
                                     apply([&c](float v) { c.ammoScale = v; })));
        items.push_back(menu::Number("Grenades carried", "Frags", static_cast<float>(c.frags), 0.0f, 10.0f, 1.0f, "%.0f",
                                     apply([&c](float v) { c.frags = static_cast<int>(v); })));
        items.push_back(menu::Flag("Scavenger (kills give ammo)", "Scavenger", c.scavenger,
                                   apply([&c](float v) { c.scavenger = v != 0; })));
    } else {
        items.push_back(menu::Choice("Primary", "Primary", primary, names, apply([&c](float v) { c.primary = static_cast<int>(v); })));
        items.push_back(
            menu::Choice("Secondary", "Secondary", secondary, names, apply([&c](float v) { c.secondary = static_cast<int>(v); })));
    }
    items.push_back(menu::Flag("Number keys (1 primary, 2 secondary, 3 sniper, 5 launcher; again: next)", "NumberKeys", c.mw2.numberKeys,
                               [&c](float v) { c.mw2.numberKeys = v != 0; }));
    items.push_back(menu::Number("Recoil", "RecoilScale", c.recoil, 0.25f, 2.0f, 0.25f, "%.2fx", apply([&c](float v) { c.recoil = v; })));
    items.push_back(menu::Choice("Shots", "FireMode", c.fireMode, {"CODV bullets", "GTA trigger"},
                                 [&c](float v) { c.fireMode = static_cast<int>(v); }));
    items.push_back(menu::Number("MW2 weapon volume", "SoundGainDb", c.soundGainDb, -24.0f, 12.0f, 1.0f, "%+.0f dB", [&c](float v) {
        c.soundGainDb = v;
        gtaaudio::SetGainDb(v);
    }));
    items.push_back(menu::Flag("Give loadout when CODV starts", "GiveLoadout", c.giveLoadout,
                               [&c](float v) { c.giveLoadout = v != 0; }));

    items.push_back(menu::Section("Movement"));
    items.push_back(menu::Flag("MW2 movement", "MW2Movement", c.mw2Movement, [&c](float v) { c.mw2Movement = v != 0; }));
    items.push_back(menu::Number("Mouse sensitivity", "MouseSensitivity", c.mw2.input.mouseSensitivity, 0.1f, 5.0f, 0.1f, "%.1f",
                                 [&c](float v) { c.mw2.input.mouseSensitivity = v; }));
    items.push_back(menu::Flag("Invert look", "InvertLook", c.mw2.input.invertLook, [&c](float v) { c.mw2.input.invertLook = v != 0; }));
    items.push_back(menu::Number("Field of view (MW2)", "Fov", c.mw2.fov, 55.0f, 90.0f, 1.0f, "%.0f", [&c](float v) { c.mw2.fov = v; }));
    items.push_back(menu::Number("Gun height", "GunHeight", c.gunHeight, -4.0f, 4.0f, 0.25f, "%+.2f",
                                 [&c](float v) { c.gunHeight = std::clamp(v, -4.0f, 4.0f); }));
    items.push_back(menu::Number("Gun distance", "GunDistance", c.gunDistance, -4.0f, 6.0f, 0.25f, "%+.2f",
                                 [&c](float v) { c.gunDistance = std::clamp(v, -4.0f, 6.0f); }));
    items.push_back(menu::Flag("Third person at start", "ThirdPerson", c.mw2.thirdPerson,
                               [&c](float v) { c.mw2.thirdPerson = v != 0; }));
    items.push_back(menu::Flag("View key (C / Back; V in vehicles)", "ThirdPersonKey", c.mw2.thirdPersonKey,
                               [&c](float v) { c.mw2.thirdPersonKey = v != 0; }));
    items.push_back(menu::Number("Sprint speed (MW2 = 1.50)", "SprintSpeed", c.sprintSpeed, 1.0f, 2.5f, 0.05f, "%.2f",
                                 apply([&c](float v) { c.sprintSpeed = v; })));
    items.push_back(menu::Number("Sprint time (MW2 = 4 s)", "SprintTime", c.sprintTime, 2.0f, 16.0f, 1.0f, "%.0f s",
                                 apply([&c](float v) { c.sprintTime = v; })));
    items.push_back(menu::Number("Sprint refill (MW2 = 1.0x)", "SprintRecharge", c.sprintRecharge, 1.0f, 4.0f, 0.1f, "%.1fx",
                                 apply([&c](float v) { c.sprintRecharge = v; })));
    items.push_back(menu::Number("Jump height (MW2 = 39)", "JumpHeight", c.jumpHeight, 39.0f, 60.0f, 1.0f, "%.0f",
                                 apply([&c](float v) { c.jumpHeight = v; })));
    items.push_back(menu::Flag("MW2 jump slowdown (landing)", "JumpSlowdown", c.jumpSlowdown,
                               apply([&c](float v) { c.jumpSlowdown = v != 0; })));
    items.push_back(menu::Flag("Reload while sprinting (a little slower)", "ReloadSprint", c.reloadSprint,
                               apply([&c](float v) { c.reloadSprint = v != 0; })));
    items.push_back(menu::Choice("Fall damage", "FallDamage", c.fallDamage, {"Off", "Light", "MW2"},
                                 apply([&c](float v) { c.fallDamage = std::clamp(static_cast<int>(v), 0, 2); })));
    items.push_back(menu::Number("Lean (Q / E; 0 = off)", "Lean", c.leanReach, 0.0f, 0.6f, 0.1f, "%.1f m",
                                 apply([&c](float v) { c.leanReach = v < 0.1f ? 0.0f : v; })));
    items.push_back(menu::Flag("Smooth collision (no catching on edges)", "SmoothCollision", c.smoothCollision,
                               apply([&c](float v) { c.smoothCollision = v != 0; })));
    items.push_back(menu::Flag("Quick jump", "QuickJump", c.quickJump, apply([&c](float v) { c.quickJump = v != 0; })));
    items.push_back(menu::Flag("Force first person", "ForceFirstPerson", c.firstPerson, [&c](float v) { c.firstPerson = v != 0; }));

    items.push_back(menu::Section("Parkour"));
    items.push_back(menu::Flag("Slide (crouch while sprinting)", "Slide", c.mw2.input.slide,
                               apply([&c](float v) { c.mw2.input.slide = v != 0; })));
    items.push_back(menu::Number("Slide speed (x sprint)", "SlideSpeed", c.slideBoost, 1.0f, 2.0f, 0.05f, "%.2f",
                                 apply([&c](float v) { c.slideBoost = v; })));
    items.push_back(menu::Number("Slide length", "SlideTime", c.slideTime, 0.2f, 3.0f, 0.05f, "%.2f s",
                                 apply([&c](float v) { c.slideTime = v; })));
    items.push_back(menu::Flag("Dive (hold crouch while sliding)", "Dive", c.mw2.input.dive,
                               apply([&c](float v) { c.mw2.input.dive = v != 0; })));
    items.push_back(menu::Flag("Auto vault (run into low ledges)", "AutoVault", c.autoVault, apply([&c](float v) { c.autoVault = v != 0; })));
    items.push_back(menu::Number("Auto vault from (height)", "VaultMinHeight", c.vaultMinHeight, 0.0f, 1.5f, 0.1f, "%.1f m",
                                 apply([&c](float v) { c.vaultMinHeight = v; })));
    items.push_back(menu::Number("Mantle speed (MW2 = 1.0)", "MantleSpeed", c.mantleSpeed, 0.5f, 3.0f, 0.1f, "%.1f",
                                 apply([&c](float v) { c.mantleSpeed = v; })));
    items.push_back(menu::Flag("High climb (jump at tall ledges)", "HighClimb", c.highClimb, apply([&c](float v) { c.highClimb = v != 0; })));
    items.push_back(menu::Number("High climb up to", "ClimbMaxHeight", c.climbMaxHeight, 1.7f, 3.0f, 0.1f, "%.1f m",
                                 apply([&c](float v) { c.climbMaxHeight = v; })));
    items.push_back(menu::Flag("Auto ladders (walk into one)", "AutoLadders", c.mw2.autoLadder,
                               [&c](float v) { c.mw2.autoLadder = v != 0; }));
    items.push_back(menu::Flag("MW2 footsteps (off: GTA's)", "Mw2Footsteps", c.movementSounds,
                               apply([&c](float v) {
                                   c.movementSounds = v != 0;
                                   c.mw2.gtaFootsteps = !c.movementSounds;
                               })));

    items.push_back(menu::Section("HUD"));
    items.push_back(menu::Flag("MW2 HUD (ammo, hit marker, damage)", "Mw2Hud", c.mw2Hud, [&c](float v) { c.mw2Hud = v != 0; }));
    items.push_back(menu::Flag("Stamina bar", "StaminaBar", c.staminaBar, apply([&c](float v) { c.staminaBar = v != 0; })));
    items.push_back(menu::Flag("Kill counter (kills, streak, deaths)", "KillCounter", c.scorebar,
                               apply([&c](float v) { c.scorebar = v != 0; })));
    items.push_back(menu::Flag("MW2 blood on damage", "Mw2Blood", c.mw2Blood, apply([&c](float v) { c.mw2Blood = v != 0; })));
    items.push_back(menu::Choice("Gun lighting", "ViewmodelLight", c.viewmodelLight, {"Fixed", "Time of day", "Surroundings"},
                                 [&c](float v) { c.viewmodelLight = std::clamp(static_cast<int>(v), 0, 2); }));
    items.push_back(menu::Flag("Muzzle flash", "MuzzleFlash", c.muzzleFlash, [&c](float v) { c.muzzleFlash = v != 0; }));
    items.push_back(menu::Flag("Sharp red dot / holographic", "SharpReticles", vmrender::g_sharpReticle,
                               [](float v) { vmrender::g_sharpReticle = v != 0; }));
    items.push_back(menu::Number("Red dot / holographic size", "ReticleSize", vmrender::g_reticleSize, 0.5f, 4.0f, 0.25f, "%.2fx",
                                 [](float v) { vmrender::g_reticleSize = std::clamp(v, 0.5f, 4.0f); }));
    items.push_back(menu::Number("View bob", "ViewBob", c.mw2.viewBob, 0.0f, 1.0f, 0.05f,
                                 "%.2fx", [&c](float v) { c.mw2.viewBob = std::clamp(v, 0.0f, 1.0f); }));
    items.push_back(menu::Number("Muzzle flash strength", "MuzzleFlashStrength", c.muzzleFlashStrength, 0.1f, 1.5f, 0.1f,
                                 "%.1fx", [&c](float v) { c.muzzleFlashStrength = std::clamp(v, 0.1f, 1.5f); }));
    items.push_back(menu::Flag("Shell casings", "ShellEject", c.shellEject, [&c](float v) { c.shellEject = v != 0; }));
    items.push_back(menu::Number("Flashlight brightness", "FlashlightBrightness", c.flashlightBrightness,
                                 flashlight::kBrightnessMin, flashlight::kBrightnessMax, 1.0f, "%.0f", [&c](float v) {
                                     c.flashlightBrightness = std::clamp(v, flashlight::kBrightnessMin, flashlight::kBrightnessMax);
                                 }));
    items.push_back(menu::Flag("Killcam", "Killcam", c.killcam, [&c](float v) { c.killcam = v != 0.0f; }));
    items.push_back(menu::Flag("MW2 death animation", "DeathAnimation", c.deathAnimation,
                                 [&c](float v) { c.deathAnimation = v != 0.0f; }));
    items.push_back(menu::Choice("Third person model", "ThirdPersonModel", c.thirdPersonModel, {"GTA character", "MW2 soldier"},
                                 [&c](float v) {
                                     c.thirdPersonModel = std::clamp(static_cast<int>(v), 0, 1);
                                     if (c.thirdPersonModel) depthprobe::g_enabled = true;
                                 }));
    items.push_back(menu::Choice("Class screen pose", "ClassPose", c.classPose, {"Off", "MW2 soldier", "GTA character"},
                                 [&c](float v) { c.classPose = std::clamp(static_cast<int>(v), 0, 2); }));
    items.push_back(menu::Choice("Gun over radar", "GunOverRadar", c.gunOverRadar, {"Over", "Ghost", "Hidden"},
                                 [&c](float v) { c.gunOverRadar = std::clamp(static_cast<int>(v), 0, 2); }));
    items.push_back(menu::Flag("Minimap follows view", "MinimapFollowsView", c.minimapFollowsView,
                               [&c](float v) { c.minimapFollowsView = v != 0; }));
    items.push_back(menu::Flag("Kill points and splashes (+100, Headshot!)", "KillFeedback", c.killFeedback,
                               apply([&c](float v) { c.killFeedback = v != 0; })));
    items.push_back(menu::Flag("Crosshair", "Crosshair", c.hud.crosshair, [&c](float v) { c.hud.crosshair = v != 0; }));
    items.push_back(menu::Flag("Hitmarker", "Hitmarker", c.hud.hitmarker, [&c](float v) { c.hud.hitmarker = v != 0; }));
    items.push_back(menu::Flag("Hit sounds", "HitSounds", c.sounds, [&c](float v) { c.sounds = v != 0; }));
    items.push_back(menu::Flag("MW2 body animation", "BodyPose", c.bodyPose, [&c](float v) { c.bodyPose = v != 0; }));
    items.push_back(menu::Flag("Debug overlay", "Debug", c.debug, [&c](float v) { c.debug = v != 0; }));

    items.push_back(menu::Section("Killstreaks"));
    items.push_back(menu::Flag("Killstreaks (hostile kills; 4 / D-pad right)", "Killstreaks", c.killstreaks,
                               apply([&c](float v) { c.killstreaks = v != 0; })));
    items.push_back(menu::Flag("All killstreaks (off: the 3 picks below, MW2)", "AllKillstreaks", c.allKillstreaks,
                               apply([&c](float v) { c.allKillstreaks = v != 0; })));
    items.push_back(menu::Flag("Spaced kill counts (nuke 35; off: MW2's, nuke 25)", "SpacedKillstreaks", c.spacedKillstreaks,
                               apply([&c](float v) { c.spacedKillstreaks = v != 0; })));
    for (int i = 0; i < 3; ++i) {
        const std::string key = "Killstreak" + std::to_string(i + 1);
        items.push_back(menu::Choice("Killstreak " + std::to_string(i + 1), key, c.killstreak[i], kRewardNames,
                                     apply([&c, i](float v) { c.killstreak[i] = std::clamp(static_cast<int>(v), 0, static_cast<int>(std::size(kRewardChoices)) - 1); })));
    }
    items.push_back(menu::Flag("Keep unused killstreaks after death (MW2)", "KeepKillstreaksOnDeath", c.keepKillstreaks,
                               apply([&c](float v) { c.keepKillstreaks = v != 0; })));
    items.push_back(menu::Flag("Gunship aircraft", "GunshipAircraft", c.gunshipAircraft, [&c](float v) { c.gunshipAircraft = v != 0; }));
    items.push_back(menu::Flag("Tactical Nuke kills you too (MW2)", "NukeKillsPlayer", c.nukeKillsPlayer,
                               [&c](float v) { c.nukeKillsPlayer = v != 0; }));
    // Each reward's own kill count (Default: the counts above, spaced or MW2's).
    static const std::vector<std::string> kKillCounts = [] {
        std::vector<std::string> names = {"Default"};
        for (int k = 1; k <= 50; ++k) names.push_back(std::to_string(k));
        return names;
    }();
    for (int i = 0; i < kStreakKillCount; ++i) {
        items.push_back(menu::Choice(std::string(kStreakKills[i].label) + " kills", kStreakKills[i].key, c.streakKills[i],
                                     kKillCounts, apply([&c, i](float v) { c.streakKills[i] = std::clamp(static_cast<int>(v), 0, 50); })));
        items.back().help = "Kills in a row this one needs. Default: the counts above (spaced, or MW2's with spaced off).";
    }
    // Testing: the picked killstreak goes straight into the player's hand (4 / D-pad right calls it in).
    // Picked first, then given: going through the list must not hand over every one on the way.
    static int testReward = 0;
    items.push_back(menu::Choice("Test: killstreak", "", testReward, kRewardNames, [](float v) { testReward = static_cast<int>(v); }));
    items.back().help = "The killstreak the next line gives you.";
    items.push_back(menu::Action("Test: give it to me", [](float) {
        if (testReward > 0 && testReward < static_cast<int>(std::size(kRewardChoices)))
            ksfeed::GrantForTest(kRewardChoices[testReward]);
    }));
    items.back().help = "Puts the killstreak above in your hand (4 / D-pad right calls it in).";

    items.push_back(menu::Section("Game"));
    items.push_back(menu::Flag("Regenerating health", "RegenHealth", c.regen, apply([&c](float v) { c.regen = v != 0; })));
    items.push_back(menu::Flag("Start the game with CODV on", "StartEnabled", c.startEnabled,
                               [&c](float v) { c.startEnabled = v != 0; }));
    // The story mission options together: CODV itself, then its killstreaks there.
    items.push_back(menu::Flag("CODV on during story missions", "InMissions", c.life.inMissions,
                               [&c](float v) { c.life.inMissions = v != 0; }));
    items.push_back(menu::Flag("Killstreaks in story missions (may fail them)", "KillstreaksInMissions", c.killstreaksInMissions,
                               [&c](float v) { c.killstreaksInMissions = v != 0; }));
    items.push_back(menu::Flag("Tactical Nuke in story missions too", "NukeInMissions", c.nukeInMissions,
                               [&c](float v) { c.nukeInMissions = v != 0; }));
    items.push_back(menu::Flag("Police Juggernauts (4-5 stars, Free Roam)", "PoliceJuggernauts", c.policeJuggernauts,
                               [&c](float v) { c.policeJuggernauts = v != 0; }));
    items.push_back(menu::Flag("Juggernaut cinematics (entrance, death)", "JuggernautCinematics", c.juggernautCinematics,
                               [&c](float v) { c.juggernautCinematics = v != 0; }));
    // Testing: a Juggernaut ahead of the player (each press), cinematics included.
    items.push_back(menu::Action("Test: spawn a Juggernaut", [](float) { jugg::RequestTestSpawn(); }));
    items.back().help = "Puts a Juggernaut ahead of you now (Free Roam, CODV on), cinematics included.";
    items.push_back(menu::Action("Test: spawn a minigun Juggernaut", [](float) { jugg::RequestTestSpawn(true); }));
    items.back().help = "The rare one (1% of Juggernauts): a minigun instead of the heavy machine gun.";
#if CODV_EXPERIMENTAL
    // Zombies (experimental builds): everything about the zombie modes in one page (the game mode is at the top).
    items.push_back(menu::Section("Zombies"));
    items.push_back(menu::Choice("Wrecked streets", "Wrecks", wrecks::g_density, experimental::kWreckNames,
                                 [](float v) { wrecks::g_density = wrecks::ClampDensity(static_cast<int>(v)); }));
    items.back().help = experimental::kWreckHelp;
    items.push_back(menu::Number("Zombie Waves: start wave", "SurvivalStartWave", static_cast<float>(survival::g_startWave), 1.0f, 20.0f, 1.0f,
                                 "%.0f", [](float v) { survival::g_startWave = static_cast<int>(v); }));
    items.back().help = "The wave a Survival run starts at (the next run; capped at the final wave).";
    // Testing: each zombie mode's moments on demand.
    items.push_back(menu::Action("Test: zombie climbers", [](float) { survival::RequestClimbTest(); }));
    items.back().help = "In Survival: stand on something 2 to 5 m high; 8 climbing zombies come at you from below.";
    items.push_back(menu::Action("Test: supply drop", [](float) { survival::RequestEventTest(survival::Extra::Supply); }));
    items.back().help = "In Survival: a supply crate comes down on a parachute ahead of you now.";
    items.push_back(menu::Action("Test: survivor to rescue", [](float) { survival::RequestEventTest(survival::Extra::Rescue); }));
    items.back().help = "In Survival: a survivor cornered by zombies calls for help nearby now (green dot on the radar).";
    items.push_back(menu::Action("Test: fuel tanker", [](float) { survival::RequestEventTest(survival::Extra::Tanker); }));
    items.back().help = "In Survival: a leaking fuel tanker stands on a road 130 to 190 m off now (red dot): lure them in, shoot it.";
    items.push_back(menu::Action("Test: raiders", [](float) { survival::RequestEventTest(survival::Extra::Raiders); }));
    items.back().help = "In Survival: raiders come for you now (a biker gang, armed hillbillies or scavengers; pink dots). In a run they "
                        "are rare: from wave 3, 8 minutes at least between two bands.";
    items.push_back(menu::Action("Test: special horde", [](float) { survival::RequestTwistTest(survival::Twist::Horde); }));
    items.back().help = "In a Survival wave: a horde of one kind (sprinters, dogs, leapers or brutes) comes a few seconds from now.";
    items.push_back(menu::Action("Test: fog / blood night", [](float) { survival::RequestTwistTest(survival::Twist::Fog); }));
    items.back().help = "In a Survival wave: a thick fog rolls in, then a blood night the next time (100 s each).";
    items.push_back(menu::Action("Test: headshot gore", [](float) { survival::RequestGoreTest(); }));
    items.back().help = "In Survival, for 60 s: every head shot that kills a zombie takes its head off (the log says whether it held).";
#endif
    Describe(m);
    return m;
}

// Debug overlay: the MW2 meshes of GTA's map under the player, against
// GTA's own idea of where the feet are (phase F1 check: the two agree).
void DebugGround(Ped player) {
    const Vector3 p = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
    // GTA's ped origin is about 1 m above the feet; sweep the MW2 hull (0.38 m radius, 1.78 m) down 4 m from there.
    CvTraceQuery q{};
    q.start[0] = p.x, q.start[1] = p.y, q.start[2] = p.z + 1.0f;
    q.end[0] = p.x, q.end[1] = p.y, q.end[2] = p.z - 3.0f;
    q.mins[0] = q.mins[1] = -15.0f * 0.0254f, q.mins[2] = 0.0f;
    q.maxs[0] = q.maxs[1] = 15.0f * 0.0254f, q.maxs[2] = 70.0f * 0.0254f;
    q.mask = 0x02810011u;
    CvTraceResult r{};
    char line[256];
    if (g_runtime.WorldTrace(q, r)) {
        const float ground = q.start[2] + (q.end[2] - q.start[2]) * r.fraction;
        float gtaGround = 0.0f;
        const bool haveGta = Call<BOOL>(gta::GET_GROUND_Z_FOR_3D_COORD, p.x, p.y, p.z + 1.0f, &gtaGround, FALSE, FALSE) != FALSE;
        char on[32] = "map";
        if (r.entity) std::snprintf(on, sizeof(on), "entity %u", r.entity);
        std::snprintf(line, sizeof(line), "MW2 ground %.2f on %s (normal z %.2f%s) | GTA ground %s%.2f | ped z %.2f", ground, on,
                      r.normal[2], r.start_solid ? ", start solid" : "", haveGta ? "" : "? ", gtaGround, p.z);
    } else {
        std::snprintf(line, sizeof(line), "MW2 ground: no area here yet (%s)", g_runtime.StatusText().c_str());
    }
    hud::DrawText(line, 0.01f, 0.04f, 0.3f, 160, 255, 160, false);
}

void ScriptMain() {
    Log("CODV: ScriptMain start");
    const GameVersion v = ReadHostVersion();
    Logf("CODV: GTA5.exe %u.%u.%u.%u (tested %u.%u.%u.%u)", v.major, v.minor, v.build, v.revision, kTestedVersion.major,
         kTestedVersion.minor, kTestedVersion.build, kTestedVersion.revision);
    Config cfg = LoadConfig();
    if (!IsLegacyFamily(v) || (cfg.strictVersion && !IsTestedLegacy(v))) {
        Log("CODV: unsupported game build; staying inert");
        for (;;) WAIT(1000);
    }
    if (!IsTestedLegacy(v)) Log("CODV: untested Legacy build; natives only, continuing (StrictVersion=1 to refuse)");

    util::g_verbose = cfg.verbose;
    const hostdata::Data data = hostdata::Load(g_gameDir + L"CodVHost.ini");
    Logf("CODV: melee clip %s, crouch %s, hit sound %s", data.meleeClip.Valid() ? data.meleeClip.b.c_str() : "-",
         data.crouchMovement.empty() ? "-" : data.crouchMovement.c_str(), data.hitSound.Valid() ? data.hitSound.a.c_str() : "-");

    std::string error;
    if (!cfg.loadRuntime) {
        Log("CODV: Runtime=0, runtime not loaded");
    } else if (!g_runtime.Load((g_gameDir + L"CodVRuntime.dll").c_str(), cfg.dataRoot,
                               util::Narrow(g_logDir + L"CodVRuntime.log"), GetTickCount(), error)) {
        Logf("CODV: runtime unavailable: %s", error.c_str());
    } else {
        Logf("CODV: runtime ABI %u loaded; data %s", g_runtime.ApiVersion(), cfg.dataRoot.c_str());
        ApplyOptions(cfg);
        if (RandomGuns(cfg)) Randomize(cfg);
    }
    // GTA's loaded collision for the MW2 player's world (Sol4ra's reader, via SK8V).
    const bool liveCollision = cfg.liveCollision && g_runtime.IsLoaded();
    if (liveCollision)
        physlevel::Start(Log, [](std::uintptr_t table, std::uintptr_t lo, std::uintptr_t hi) { g_runtime.SetPhysicsLevel(table, lo, hi); });
    else
        Log("CODV: LiveCollision=0 or no runtime: GTA's collision is not read");
    if (cfg.viewmodel && g_runtime.IsLoaded()) {
        vmfeed::Start(Log, cfg.dataRoot);
        vmfeed::Prewarm(g_runtime); // the first loadout's images, read while the mode is still off
    }
    // F5a: MW2's weapon sounds inside GTA's audio engine (SK8V's bridge).
    if (g_runtime.IsLoaded()) gtaaudio::Start(g_ini, g_runtime.Module(), g_runtime.Handle(), Log);
    const std::vector<CvWeaponInfo> weapons = g_runtime.Weapons();
    CvRules rules{};
    g_runtime.Rules(rules);
    Logf("CODV: %zu weapons", weapons.size());

    gunplay::Driver drive(data, g_runtime, Log);
    // A throwing knife's victim is the player's hit (a kill if they die), as a bullet's.
    static gunplay::Driver* knifeDrive = nullptr;
    knifeDrive = &drive;
    equip::SetHitHook([](Ped target) { knifeDrive->Hit(Call<Ped>(gta::PLAYER_PED_ID), target, GetTickCount()); });
    movers::Gatherer gatherer;
    mw2::Driver mw2drv(g_runtime, Log);
    lifecycle::ReasonLog reasons;
    lifecycle::Settle settle;
#if CODV_EXPERIMENTAL
    experimental::Modes experimentalModes;
    // tools/build-release.py refuses a binary that holds this line.
    Log("CODV: experimental build (not for release)");
#endif
    jugg::Squad juggernauts;
    int lastGameMode = cfg.playMode;
    const std::vector<CvWeaponInfo> mw2Guns = g_runtime.Mw2Guns();
    Logf("CODV: %zu MW2 guns in the menu", mw2Guns.size());
    menu::Model settingsMenu = BuildMenu(cfg, weapons, rules, mw2Guns);
    const cac::Catalog classCatalog = ClassCatalog(mw2Guns);
    cac::Screen classScreen;
    bool classOpen = false;
    bool applyHold = false; // apply-now's key still down
    int lastEdited = 0;     // the gun slot (0..3) the class menu changed last
    int classAsked = -1;   // a class picked on MW2's list, not yet equipped
    int classPending = -1; // waiting for the bag (One Man Army) or the next life
    DWORD classAt = 0;     // when the bag's change is done
    DWORD lifeStart = GetTickCount();
    bool wasAlive = true;
    int classShownGun = -1; // the gun the Create-a-Class pose holds
    pad::Chord chord, toggleChord, flashlightChord, classChord;
    g_toggleKey = cfg.toggleKey;
    g_menuKey = cfg.menuKey;
    g_flashlightKey = cfg.flashlightKey;
    g_classKey = cfg.classKey;
    bool flashlightOn = false;
    std::string banner;
    DWORD bannerUntil = 0;
    WheelItem wheel;
    bool driving = false;   // CODV currently owns the player (mode on, not blocked)
    bool modeSwitchedOff = false; // this frame: the killstreak count restarts
    bool remoteView = false;      // a killstreak's camera had the view last frame
    bool minimapLocked = false;   // GTA's minimap held to CODV's view (MinimapFollowsView)
    bool thermalScope = false;    // GTA's thermal view on for MW2's thermal scope
    // MW2's thermal scope: GTA's thermal view while scoped through it (off again as the scope goes).
    auto ThermalScope = [&](bool on) {
        if (on == thermalScope) return;
        thermalScope = on;
        Call<void>(gta::SET_SEETHROUGH, on ? TRUE : FALSE);
        Log(on ? "CODV: thermal scope on" : "CODV: thermal scope off");
    };
    // GTA's light on what the view model's renderer draws (the gun, MW2's soldier).
    const auto lightInput = [&cfg](vmfeed::Input& vi, Ped player) {
        const mw2input::Light light = mw2input::ViewmodelLight(Call<int>(gta::GET_CLOCK_HOURS), Call<int>(gta::GET_CLOCK_MINUTES),
                                                               Call<int>(gta::GET_INTERIOR_FROM_ENTITY, player) != 0);
        vi.key = light.key, vi.ambient = light.ambient;
        if (cfg.viewmodelLight == 0) vi.key = 1.0f, vi.ambient = 0.35f; // fixed daylight
        vi.scene = cfg.viewmodelLight == 2;
        // GTA's sun and its shade on MW2's gun and soldier (with the scene's light).
        if (vi.scene && Call<int>(gta::GET_INTERIOR_FROM_ENTITY, player) == 0) {
            const sunlight::Sun sun = sunlight::Tick(player);
            vi.sun = true;
            for (int a = 0; a < 3; ++a) vi.sunView[a] = sun.view[a];
            vi.key *= sun.lit;
        }
    };
    CvOutput last{};        // last frame's output (control policy)
    const auto save = [](const std::string& key, const std::string& value) {
        if (key.empty()) return; // live-only item
        if (!util::IniWrite(g_ini, key, value)) Logf("CODV: could not save %s to CodVLegacy.ini", key.c_str());
    };
    const auto stopDriving = [&](Ped player, const char* why) {
        mw2drv.Stop(player, why);
        if (!driving) return;
        driving = false;
        drive.End(player);
        g_runtime.Reset(); // the rounds carried are kept for the same guns
        // A new life starts with full ammo, as MW2's respawn.
        if (std::strcmp(why, "player dead") == 0) g_runtime.Refill();
        last = CvOutput{};
        Logf("CODV: hands off (%s)", why);
    };
    const auto setMode = [&](bool on, Ped player, const char* why) {
        cfg.enabled = on;
        settingsMenu.items[0].value = on ? 1.0f : 0.0f;
        ApplyOptions(cfg);
        if (!on) {
            stopDriving(player, "mode off");
            modeSwitchedOff = true;
            // The next switch-on's random guns are rolled now, so their view models, sounds and
            // images are read in the background while the mode is off (no hitch when it comes on).
            if (RandomGuns(cfg)) {
                Randomize(cfg);
                vmfeed::Prewarm(g_runtime);
            }
        }
        // Random guns: the ones rolled at load or at the last switch-off (already read).
        else if (!RandomGuns(cfg) && cfg.giveLoadout) {
            CvRules now{};
            if (g_runtime.Rules(now)) GiveLoadout(player, weapons, now);
        }
        if (cfg.modeBanner) {
            banner = on ? "CODV ON  -  Call of Duty gunplay" : "CODV OFF  -  GTA gunplay";
            bannerUntil = GetTickCount() + 2500;
            Call<void>(gta::PLAY_SOUND_FRONTEND, -1, on ? "SELECT" : "BACK", "HUD_FRONTEND_DEFAULT_SOUNDSET", TRUE);
        }
        Logf("CODV: mode %s (%s)", on ? "on" : "off", why);
    };
    Logf("CODV: mode %s at start; toggle with key 0x%02X or chord 0x%04X", cfg.enabled ? "on" : "off", cfg.toggleKey,
         cfg.toggleChord);

    for (;;) {
        const DWORD now = GetTickCount();
        const std::uint16_t buttons = pad::Buttons();
        mw2drv.SetPadButtons(buttons);
        mw2drv.SetInteractBlocked(ksfeed::AtCrate() || (!Call<BOOL>(gta::IS_USING_KEYBOARD_AND_MOUSE, 2) && ksfeed::Holding()));
        if (chord.Pressed(buttons, cfg.menuChord) || g_menuToggle.exchange(false)) settingsMenu.open = !settingsMenu.open;
        if (flashlightChord.Pressed(buttons, cfg.flashlightChord)) g_flashlightPress = true;
        // The Create-a-Class screen (MW2's look, drawn by the runtime over it all) while CODV is on: one of the
        // two menus open at a time; the open one takes the keys. It opens on the slots, as MW2's does.
        const bool classPress = classChord.Pressed(buttons, cfg.classChord) | g_classToggle.exchange(false);
        if (classPress && cfg.enabled && !mw2Guns.empty() && !classCatalog.Grouped()) {
            Log("CODV: the Create-a-Class screen needs MW2's menus from the setup");
            banner = "Create a Class: run CODV Setup again to import MW2's menus";
            bannerUntil = GetTickCount() + 3000;
        } else if (classPress && cfg.enabled && !mw2Guns.empty()) {
            classOpen = !classOpen;
            if (classOpen) {
                settingsMenu.open = false;
                // It opens on the equipped class's guns; Back from there shows MW2's list of the five.
                classScreen = cac::Screen{};
                classScreen.cls = cfg.classIndex;
                classScreen.list = false;
                // Weapon sets: it edits each key's first gun (the class's own) until Q / E pick another.
                for (int& p : g_setPos) p = 0;
                for (int k = 0; k < 4; ++k) g_runtime.SetOption(CV_OPT_SET_EDIT, static_cast<float>(k * 3));
                menu::Drain();
                menu::Sound("SELECT");
            }
        }
        if (settingsMenu.open || !cfg.enabled) classOpen = false;
        if (!classOpen && (g_setPos[0] | g_setPos[1] | g_setPos[2] | g_setPos[3])) {
            for (int k = 0; k < 4; ++k) g_setPos[k] = 0, g_runtime.SetOption(CV_OPT_SET_EDIT, static_cast<float>(k * 3));
        }
        static bool classShown = false;
        if (classOpen) {
            // Right, A and Enter pick; left goes back a popup; B, Escape and Backspace go back (on the slots: close).
            const menu::Nav nav = menu::Read(buttons);
            // Weapon sets or random guns: the guns carried, each key's at its place (a weapon set's second or
            // third: this session's, not saved).
            const bool sets = (cfg.weaponSets || !ChosenGuns(cfg)) && !classScreen.list;
            cac::Class cls = sets ? SetClass(cfg, mw2Guns) : ClassOf(cfg, mw2Guns);
            const cac::Class was = cls;
            // Renaming a class (X / R on MW2's list): GTA's keyboard, the screen waiting under it.
            static int renaming = -1;
            bool typing = false;
            if (renaming >= 0) {
                const int state = Call<int>(gta::UPDATE_ONSCREEN_KEYBOARD);
                if (state == 0) {
                    typing = true;
                } else {
                    if (state == 1) {
                        const char* typed = Call<const char*>(gta::GET_ONSCREEN_KEYBOARD_RESULT);
                        std::string name = typed ? typed : "";
                        name.erase(0, name.find_first_not_of(' '));
                        name.erase(name.find_last_not_of(' ') + 1);
                        cfg.classNames[renaming] = name.substr(0, 31);
                        save(ClassNameKey(renaming), cfg.classNames[renaming]);
                        SendClassNames(cfg);
                        menu::Sound("SELECT");
                    }
                    renaming = -1;
                    typing = true; // this frame's keys were the keyboard's
                }
                menu::Drain();
            } else if (nav.rename && classScreen.list && !classScreen.Top()) {
                renaming = classScreen.cls;
                Call<void>(gta::DISPLAY_ONSCREEN_KEYBOARD, 0, "FMMC_KEY_TIP8", "", cfg.classNames[renaming].c_str(), "", "", "", 31);
                typing = true;
            }
            if (typing) {
            } else if (nav.back || (nav.change < 0 && classScreen.Top())) {
                classOpen = classScreen.Press(cac::Key::Back, cls, classCatalog);
                menu::Sound("BACK");
            } else if (nav.change > 0) {
                classScreen.Press(cac::Key::Accept, cls, classCatalog);
                menu::Sound("SELECT");
            }
            // Q / E, LB / RB on a gun's row (weapon sets): which of its key's three guns the menu edits.
            if (classOpen && !typing && sets && cfg.weaponSets && nav.set != 0 && !classScreen.Top() && GunSlot(classScreen.slot) >= 0) {
                const int slot = GunSlot(classScreen.slot);
                g_setPos[slot] = (g_setPos[slot] + nav.set + 3) % 3;
                g_runtime.SetOption(CV_OPT_SET_EDIT, static_cast<float>(slot * 3 + g_setPos[slot]));
                cls = SetClass(cfg, mw2Guns);
                menu::Sound("NAV_LEFT_RIGHT");
            }
            if (classOpen && !typing && nav.apply && !classScreen.list && !classScreen.Top()) {
                // The gun of the row under the cursor; off the gun rows, the one edited last.
                const int slot = GunSlot(classScreen.slot) >= 0 ? GunSlot(classScreen.slot) : lastEdited;
                g_runtime.SetOption(CV_OPT_APPLY_NOW, static_cast<float>(slot));
                Logf("CODV: apply now: slot %d, gun %d of its key", slot, g_setPos[slot] + 1);
                menu::Sound("SELECT");
                classOpen = false; // back to the game, the gun coming up
                applyHold = true;  // Space / Y still down: no jump from it
            }
            if (classOpen && !typing && nav.vertical) {
                classScreen.Press(nav.vertical < 0 ? cac::Key::Up : cac::Key::Down, cls, classCatalog);
                menu::Sound("NAV_UP_DOWN");
            }
            const bool classPicked = classScreen.picked >= 0;
            if (classPicked) {
                // A class picked on MW2's list: equipped (and edited from here on).
                // When it comes in: MW2's One Man Army rules (perk_effects.h), settled with the player below.
                classAsked = classScreen.picked;
                classScreen.picked = -1;
            }
            if (!classPicked && !(cls == was)) {
                // Which gun changed last (apply-now's gun off the gun rows).
                if (cls.primary != was.primary || cls.attach[0] != was.attach[0] || cls.attach[1] != was.attach[1]) lastEdited = 0;
                if (cls.secondary != was.secondary || cls.attach[2] != was.attach[2] || cls.attach[3] != was.attach[3])
                    lastEdited = 1;
                if (cls.sniper != was.sniper || cls.attach[4] != was.attach[4] || cls.attach[5] != was.attach[5]) lastEdited = 2;
                if (cls.launcher != was.launcher) lastEdited = 3;
            }
            if (classPicked) {
            } else if (!(cls == was) && sets) {
                // The second and third places to the runtime alone; the rest to the class (saved).
                SendSetGuns(cfg, was, cls);
                const cac::Class base = ClassOf(cfg, mw2Guns);
                const cac::Class own = ClassPart(base, cls);
                if (!(own == base)) ApplyClass(cfg, base, own, save);
            } else if (!(cls == was)) {
                ApplyClass(cfg, was, cls, save);
            }
            // On the list, the class under the cursor; else the equipped one being edited.
            const cac::Class shown = classScreen.list ? Resolve(cfg.classes[classScreen.cls], mw2Guns)
                                     : sets           ? SetClass(cfg, mw2Guns)
                                                      : ClassOf(cfg, mw2Guns);
            g_setLine = sets && !classScreen.Top() ? SetLine(classScreen.slot) : std::string{};
            {
                // The body by each key's first gun as carried (the class's, or the random ones).
                const auto first = [](int slot) { return static_cast<int>(g_runtime.Mw2SetGun(static_cast<std::uint32_t>(slot), 0) & 0xffff) - 1; };
                g_skinGuns[0] = sets ? first(0) : -1;
                g_skinGuns[1] = sets ? first(1) : -1;
            }
            classShownGun = PoseGun(classScreen, shown);
            if (classOpen && !SendClassScreen(classScreen, shown, classScreen.list ? classScreen.cls : cfg.classIndex,
                                              cfg.classPose == 1     ? CV_CLASS_POSE_SOLDIER
                                              : classpose::Active() ? CV_CLASS_POSE_CHARACTER
                                                                    : 0u)) {
                classOpen = false;
                Log("CODV: the Create-a-Class screen needs MW2's HUD from the setup");
                banner = "Create a Class: run CODV Setup again to import MW2's menus";
                bannerUntil = GetTickCount() + 3000;
            }
        } else {
            menu::Tick(settingsMenu, buttons, save);
        }
        if (classShown && !classOpen) g_runtime.ClassScreen(nullptr);
        classShown = classOpen;
        // After the menu's apply-now, the player's keys wait for Space / Y to come up (Space is MW2's jump).
        if (applyHold && (GetAsyncKeyState(VK_SPACE) & 0x8000) == 0 && (buttons & pad::kY) == 0) applyHold = false;
        if (applyHold) {
            // GTA's own jump (Space) and enter (Y) too: the ped is GTA's for the frame the menu hands it back.
            Call<void>(gta::DISABLE_CONTROL_ACTION, 0, 22, TRUE);
            Call<void>(gta::DISABLE_CONTROL_ACTION, 0, 23, TRUE);
        }
        const bool anyMenu = settingsMenu.open || classOpen || applyHold;

        const Ped player = Call<Ped>(gta::PLAYER_PED_ID);
        // MW2's class change mid-life (One Man Army), and the perks acting on GTA's side.
        {
            const bool alive = !Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE);
            const DWORD now = GetTickCount();
            if (alive && !wasAlive) lifeStart = now;
            if (!alive && classPending >= 0) { // the next life comes with it
                EquipClass(cfg, classPending, mw2Guns, save);
                classPending = -1;
            }
            wasAlive = alive;
            if (classAsked >= 0) {
                const float life = static_cast<float>(now - lifeStart) / 1000.0f;
                const bool oma = perks::g_picks[0] == perks::kOneManArmy;
                switch (perkfx::WhenClassChanges(alive && cfg.enabled, life, oma)) {
                case perkfx::Change::Now:
                    EquipClass(cfg, classAsked, mw2Guns, save);
                    classPending = -1;
                    break;
                case perkfx::Change::AfterBag:
                    classPending = classAsked;
                    classAt = now + static_cast<DWORD>(perks::kOmaChangeSeconds * 1000.0f);
                    g_runtime.PlayAlias("foly_onemanarmy_bag3_plr");
                    Logf("CODV: One Man Army: class %d in %.0f s", classAsked + 1, perks::kOmaChangeSeconds);
                    break;
                case perkfx::Change::NextLife:
                    classPending = classAsked;
                    classAt = 0;
                    banner = "The class comes in with the next life";
                    bannerUntil = now + 2500;
                    break;
                }
                classAsked = -1;
            }
            if (classPending >= 0 && classAt) {
                if (now >= classAt) {
                    EquipClass(cfg, classPending, mw2Guns, save);
                    classPending = -1;
                    classAt = 0;
                } else {
                    Call<void>(gta::DISABLE_PLAYER_FIRING, Call<Player>(gta::PLAYER_ID), TRUE); // the bag in hand
                }
            }
            perkfx::Tick(player, cfg.enabled);
            // MW2's soldier takes his hits standing: GTA's bullet and blast stumbles (a ragdoll) would hand
            // the ped back to GTA, his MW2 legs sliding on. GTA's ragdoll stays for death and vehicles.
            const bool onFoot = !Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, player, FALSE);
            Call<void>(gta::SET_PED_CAN_RAGDOLL, player, !(cfg.enabled && alive && onFoot));
        }
        // MW2's Last Stand: its reserve under the health bar, before anything reads the health this frame.
        // MW2's deathstreaks (Final Stand through the Last Stand's ground), before the health is read too.
        {
            deathstreak::Hooks hooks;
            hooks.gunFor = [&mw2Guns](Hash weapon) {
                for (std::size_t i = 0; i < mw2Guns.size(); ++i)
                    if (static_cast<Hash>(mw2Guns[i].gta_hash) == weapon) return static_cast<int>(i);
                return -1;
            };
            hooks.primary = [&cfg](int gun) {
                const int g = gun >= 0 ? gun : cfg.mw2Primary;
                // Copycat's gun comes bare (the killer's attachments are not the class's); the class's own
                // attachments come back with its primary.
                for (int i = 0; i < 2; ++i)
                    g_runtime.SetOption(AttachOption(i), gun >= 0 ? 0.0f : static_cast<float>(cfg.mw2Attach[i]));
                if (g >= 0) g_runtime.SetOption(CV_OPT_MW2_PRIMARY, static_cast<float>(g));
            };
            // The mode, not MW2's hands: those let go the moment the player starts dying.
            deathstreak::Tick(g_runtime, player, cfg.deathstreak, cfg.enabled, now, hooks, Log);
        }
        laststand::Tick(g_runtime, player, cfg.perks[2] == perks::kLastStand, deathstreak::FinalStand(),
                        cfg.enabled && driving, now, Log);
        if (liveCollision) physlevel::Tick();
        tracers::Tick(); // MW2's tracers in flight, every frame (the player's shots and the killstreaks')
        // Movers for the MW2 world every frame it may be used (the mode, or the debug probe).
        if (liveCollision && (cfg.enabled || cfg.debug))
            g_runtime.SetMovers(gatherer.Gather(player, Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE), 30.0f));
        if (cfg.debug && liveCollision) DebugGround(player);
        if (!Call<BOOL>(gta::GET_IS_LOADING_SCREEN_ACTIVE) &&
            Call<BOOL>(gta::IS_PLAYER_CONTROL_ON, Call<Player>(gta::PLAYER_ID)))
            drive.Preload(now);
        const char* blocked = lifecycle::Blocked(player, cfg.life);
        // MW2's killcam and death animation: before CODV lets go of a dead player. Free Roam only: a story mission
        // has its own fail screen (its flag drops as the player dies: one seen moments ago still counts).
        {
            static DWORD missionAt = 0;
            if (Call<BOOL>(gta::GET_MISSION_FLAG)) missionAt = now ? now : 1;
            killcam::Frame kc;
            kc.killcam = cfg.killcam;
            kc.deathAnim = cfg.deathAnimation && cfg.thirdPersonModel != 0 && cfg.viewmodel && cfg.mw2Movement;
            kc.on = cfg.enabled && cfg.playMode == 0 && g_runtime.IsLoaded() && (!missionAt || now - missionAt > 5000) &&
                    !Call<BOOL>(gta::NETWORK_IS_GAME_IN_PROGRESS) && !Call<BOOL>(gta::IS_CUTSCENE_ACTIVE);
            kc.move = mw2drv.Active() ? &mw2drv.Last() : nullptr;
            kc.tilt = mw2drv.ThirdPerson() ? mw2drv.ProneTilt() : 0.0f;
            kc.roll = mw2drv.ThirdPerson() ? mw2drv.ProneRoll() : 0.0f;
            kc.shot = last.shot_count > 0;
            kc.fov = mw2input::VerticalFov(mw2input::LensFov(cfg.mw2.fov, 0.0f, 0.0f));
            kc.dt = Call<float>(gta::GET_FRAME_TIME);
            killcam::Tick(g_runtime, player, kc, Log);
        }
        // After a character switch (or a mission placing the player far off): GTA settles him first.
        {
            std::string note;
            const char* settling = settle.Update(player, now, note);
            if (!note.empty()) Logf("%s", note.c_str());
            if (!blocked) blocked = settling;
        }
        // The CODV menu open: CODV stays on (view, gun, HUD), the player stands still while the keys drive the menu.
        mw2drv.FreezeInput(anyMenu);
        reasons.Update(blocked, [](const char* r) { Logf("CODV: %s", r); });
        // Story missions and cutscenes: what changes for the player, in the log (mission_log.h).
        missionlog::Tick(player, cfg.enabled, blocked, Log);

        // The MW2 item picked in GTA's weapon wheel turns the mode on (off: F10, the chord or the menu).
        if (cfg.wheelItem && wheel.Tick(player) && !cfg.enabled && g_runtime.IsLoaded())
            setMode(true, player, "weapon wheel");
        const bool chordToggle = toggleChord.Pressed(buttons, cfg.toggleChord);
        if (g_modeToggle.exchange(false) || chordToggle) {
            if (g_runtime.IsLoaded()) setMode(!cfg.enabled, player, chordToggle ? "controller chord" : "key or menu");
            else {
                banner = "CODV unavailable: runtime not loaded (see CodVLegacy.log)";
                bannerUntil = now + 3000;
            }
        }
        if (static_cast<int>(bannerUntil - now) > 0) hud::DrawText(banner.c_str(), 0.5f, 0.06f, 0.5f, 240, 200, 40, true);

        const bool want = cfg.enabled && g_runtime.IsLoaded() && !blocked;
        if (!want) stopDriving(player, blocked ? blocked : "mode off");
        controls::Frame cf;
        cf.modeOn = want;
        cf.onFoot = Call<BOOL>(gta::IS_PED_ON_FOOT, player) && !Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, player, TRUE);
        // The zombie modes: a vehicle is for getting about (third person, nothing fires from its seat, no
        // radio). Free Roam: a vehicle is GTA's as the player has it (its camera, weapons and radio).
        cfg.mw2.seatRules = cfg.gameMode != 0;
        cf.seated = cfg.mw2.seatRules && Call<BOOL>(gta::IS_PED_IN_ANY_VEHICLE, player, FALSE) != FALSE;
        controls::SeatRules(want && cf.seated ? Call<int>(gta::GET_VEHICLE_PED_IS_IN, player, FALSE) : 0);
        cf.weaponActive = (last.flags & CV_OUT_ACTIVE) != 0;
        cf.blockSprint = (last.flags & CV_OUT_BLOCK_SPRINT) != 0;
        cf.quickJump = cfg.quickJump;
        cf.mw2 = want && mw2drv.Active();
        cf.rewardHeld = Streaks(cfg) && ksfeed::Holding();
        cf.remote = remoteView;
        cf.lean = cfg.leanReach > 0.0f;
        cf.keyboard = Call<BOOL>(gta::IS_USING_KEYBOARD_AND_MOUSE, 2) != FALSE;
        cf.prompt = Call<BOOL>(gta::IS_HELP_MESSAGE_BEING_DISPLAYED) != FALSE;
        cf.buttons = buttons;
        cf.toggleChord = cfg.toggleChord;
        controls::Apply(cf);
        // F5c: the killstreaks (counted while MW2 drives the player; in a story mission only with
        // KillstreaksInMissions=1, a real risk: a strike that kills the mission's people fails it; the Tactical
        // Nuke there only with NukeInMissions=1).
        {
            const bool mission = Call<BOOL>(gta::GET_MISSION_FLAG) != FALSE;
            // `noStreaks`: a story mission without KillstreaksInMissions (no kills counted, nothing called in).
            const bool noStreaks = mission && !cfg.killstreaksInMissions;
            // In a mission, its scripted moments (a cutscene, a character switch, a fade, the control taken)
            // end whatever killstreak runs (the pause menu and GTA's alerts do not).
            const bool scripted = mission && blocked && std::strcmp(blocked, "pause menu") != 0 && std::strcmp(blocked, "warning screen") != 0 &&
                                  std::strcmp(blocked, "player dead") != 0;
#if CODV_EXPERIMENTAL
            // A mode made of others (Police + Zombies) moves from one to the next: Free Roam's rules follow.
            if (const int play = experimentalModes.PlayMode(cfg.gameMode, Log); play != cfg.playMode) {
                cfg.playMode = play;
                ApplyOptions(cfg);
            }
#endif
            // A new game mode: the streak count restarts and a killstreak still running ends.
            const bool modeChanged = cfg.playMode != lastGameMode;
            if (modeChanged) {
                Logf("CODV: game mode %d", cfg.playMode);
                lastGameMode = cfg.playMode;
            }
            // Another game mode than Free Roam (experimental builds): the feed still runs for Scavenger and the
            // kill points (the runtime earns no streak), and the Juggernauts stay away.
            const bool otherMode = cfg.playMode != 0;
            ksfeed::Frame kf;
            kf.enabled = cfg.killstreaks || otherMode;
            kf.allowed = want && mw2drv.Active() && !noStreaks;
            kf.stopEffects = !cfg.enabled || noStreaks || scripted || otherMode;
            kf.noNuke = mission && !cfg.nukeInMissions;
            kf.modeOff = modeSwitchedOff || modeChanged;
            // A death counts as kills do: the mode on and no story mission (its flag drops as the player dies
            // in one, so a mission seen in the last few seconds still holds). Before, a death with the mode off
            // (a failed mission) showed MW2's "Round Over" once the mode came on.
            static DWORD missionSeenAt = 0;
            if (mission) missionSeenAt = now ? now : 1;
            kf.deathCounts = cfg.enabled && (cfg.killstreaksInMissions || (!mission && (!missionSeenAt || now - missionSeenAt > 5000)));
            kf.menuOpen = anyMenu;
            kf.buttons = buttons;
            // Hostile kills count while the mode is on (on foot, in a vehicle, in a killstreak's view), in a
            // story mission only with KillstreaksInMissions.
            const std::uint32_t kills = drive.TakeHostileKills();
            kf.hostileKills = want && !noStreaks ? kills : 0u;
            drive.TakeKillBonuses(kf.headshots, kf.longshots);
            if (!kf.hostileKills) kf.headshots = kf.longshots = 0;
            kf.dt = Call<float>(gta::GET_FRAME_TIME);
            kf.look.mouseSensitivity = cfg.mw2.input.mouseSensitivity;
            kf.look.invertLook = cfg.mw2.input.invertLook;
            kf.look.aircraft = cfg.gunshipAircraft;
            kf.nukeKillsPlayer = cfg.nukeKillsPlayer;
            ksfeed::Tick(g_runtime, player, kf, Log);
            modeSwitchedOff = false;
            const float view = mw2drv.CurrentView().active ? mw2drv.CurrentView().heading
                                                           : Call<Vector3>(gta::GET_GAMEPLAY_CAM_ROT, 2).z;
#if CODV_EXPERIMENTAL
            experimentalModes.Tick(g_runtime, player, cfg.playMode, cfg.enabled && g_runtime.IsLoaded() && !mission, view, Log);
#endif
            // Free Roam: Juggernauts join the police at four and five stars.
            const bool juggOn = !otherMode && cfg.policeJuggernauts && cfg.enabled && g_runtime.IsLoaded() && !mission;
            juggernauts.SetPoliceGrace(ksfeed::PoliceGrace());
            juggernauts.Tick(g_runtime, player, juggOn, view, cfg.juggernautCinematics, cfg.mw2Hud && want, Log);
        }
        // The Create-a-Class pose (class_pose.h): on foot under MW2, a camera in front of the player shows it (or
        // MW2's soldier in its place) with the gun the screen is on; MW2's eye steps aside meanwhile.
        const bool posing = classOpen && cfg.classPose != 0 && mw2drv.Active() && !mw2drv.InVehicle() &&
                            !ksfeed::RemoteActive() && !juggernauts.CinematicActive();
        if (posing != classpose::Active()) {
            if (posing) {
                mw2drv.Suspend(true);
                if (cfg.classPose == 2) mw2drv.Reveal(player); // MW2's soldier: the player stays hidden
                classpose::Begin(player);
            } else {
                classpose::End();
                mw2drv.Suspend(false);
                if (!mw2drv.Active()) Call<void>(gta::RENDER_SCRIPT_CAMS, FALSE, FALSE, 0, TRUE, FALSE, 0);
            }
        }
        // A killstreak's camera (or a Juggernaut cinematic) has the view: MW2's eye steps aside, then comes back.
        const bool cinematic = juggernauts.CinematicActive();
        const bool remote = ksfeed::RemoteActive() || cinematic;
        if (remote != remoteView) {
            remoteView = remote;
            mw2drv.Suspend(remote);
            // Not under MW2 (a vehicle, GTA's camera): GTA's own camera back.
            if (!remote && !mw2drv.Active()) Call<void>(gta::RENDER_SCRIPT_CAMS, FALSE, FALSE, 0, TRUE, FALSE, 0);
        }
        if (!want) {
            ThermalScope(false);
            doors::CloseAll();
            {
                // The player's death: MW2's soldier dying, then the killcam with MW2's HUD for it.
                vmfeed::Input vi;
                vmfeed::HudInput hi;
                if (killcam::Active()) {
                    worldsoldier::View wv{};
                    unsigned msAgo = 0;
                    if (killcam::Soldier(wv, msAgo) && worldsoldier::Replay(g_runtime, wv, msAgo)) {
                        vi.active = true;
                        vi.cgFov = cfg.mw2.fov;
                        lightInput(vi, player);
                    }
                    CvStreakView kv{};
                    if (killcam::Hud(kv)) {
                        g_runtime.KillstreakView(kv);
                        hi.active = true;
                        hi.crosshair = false;
                        hi.weaponBar = true;
                    }
                }
                vmfeed::Update(g_runtime, vi);
                vmfeed::UpdateHud(g_runtime, hi);
            }
            bodyfeed::Tick(g_runtime, player, false, 0.0f, Log);
            grenadefeed::Tick(g_runtime, player, false, Log);
            equip::Tick(g_runtime, player, equip::Frame{}, Log);
            tactical::Tick(player, false, 0.0f, 0.0f, equip::Frame{}.eye);
            gtaaudio::Tick(false);
            if (minimapLocked) {
                Call<void>(gta::UNLOCK_MINIMAP_ANGLE);
                minimapLocked = false;
            }
            WAIT(0);
            continue;
        }
        if (!driving) {
            driving = true;
            drive.Begin(player);
            Log("CODV: driving the player");
        }
        if (remoteView) {
            // The killstreak's camera has its own thermal view: the scope's is forgotten, not switched off.
            thermalScope = false;
            // Kills while a camera has the view count too: the Juggernaut dying in his cinematic, a gunship's.
            drive.Scan(player, now, ksfeed::Attacking());
            // The MW2 player waits frozen where it stands; only MW2's HUD (the killstreak's overlay) and sounds run.
            vmfeed::Update(g_runtime, vmfeed::Input{});
            vmfeed::HudInput hi;
            hi.active = true;
            hi.fovY = 50.0f;
            hi.crosshair = false;
            hi.weaponBar = cfg.mw2Hud || classOpen;
            hi.cinematic = cinematic; // a cinematic: MW2's splash (his title) alone
            vmfeed::UpdateHud(g_runtime, hi);
            bodyfeed::Tick(g_runtime, player, false, 0.0f, Log);
            gtaaudio::Tick(true);
            WAIT(0);
            continue;
        }
        if (posing) {
            // The player stands frozen in the pose with the gun's GTA stand-in; only MW2's HUD (the screen) runs.
            const Hash gun = classShownGun >= 0 && classShownGun < static_cast<int>(mw2Guns.size())
                                 ? static_cast<Hash>(mw2Guns[static_cast<std::size_t>(classShownGun)].gta_hash)
                                 : 0u;
            vmfeed::Input soldier;
            if (cfg.classPose == 2) {
                classpose::Tick(player, gun);
            } else {
                // MW2's soldier in the player's place, lit as MW2's menu lights him: a steady key light, never the
                // frame behind (by then the menu's dimmed backdrop) nor the night.
                soldier.active = true;
                soldier.cgFov = cfg.mw2.fov;
                soldier.key = 1.0f, soldier.ambient = 0.45f;
                soldier.scene = false;
            }
            vmfeed::Update(g_runtime, soldier);
            vmfeed::HudInput hi;
            hi.active = true;
            hi.fovY = 42.0f;
            hi.crosshair = false;
            hi.weaponBar = true;
            vmfeed::UpdateHud(g_runtime, hi);
            bodyfeed::Tick(g_runtime, player, false, 0.0f, Log);
            gtaaudio::Tick(true);
            WAIT(0);
            continue;
        }

        const float dt = Call<float>(gta::GET_FRAME_TIME);
        // F2: MW2 moves the player first, so this frame's shots leave from where it now looks.
        bool mw2On = false, mw2Crosshair = false, mw2Bar = false;
        if (cfg.mw2Movement) {
            float kickPitch = 0.0f, kickYaw = 0.0f;
            drive.TakeKick(kickPitch, kickYaw);
            mw2On = mw2drv.Tick(player, cfg.mw2, dt, kickPitch, kickYaw, now);
        }
        // Doors: left out of the MW2 world, opened as the player walks into them (doors.h).
        static const std::vector<movers::Door> kNoDoors;
        doors::Tick(player, mw2On && !mw2drv.InVehicle(), liveCollision ? gatherer.Doors() : kNoDoors, dt * 1000.0f, Log);
        {
            // GTA's minimap turns with CODV's view while MW2 has the player on foot (MW2's radar); GTA's own
            // in a vehicle, in a killstreak's camera, or with the option off.
            const bool follow = cfg.minimapFollowsView && mw2On && !remote && mw2drv.CurrentView().active;
            if (follow) {
                const int angle = minimap::Angle(mw2drv.CurrentView().heading);
                Call<void>(gta::LOCK_MINIMAP_ANGLE, angle);
                if (!minimapLocked) Logf("CODV: minimap follows the view (heading %.0f, minimap angle %d)", mw2drv.CurrentView().heading, angle);
                minimapLocked = true;
            } else if (minimapLocked) {
                Call<void>(gta::UNLOCK_MINIMAP_ANGLE);
                minimapLocked = false;
                Log("CODV: minimap back to GTA's");
            }
        }
        if (cfg.mw2Movement) {
            // F4a: the view model of this step, and MW2's lens (ADS zoom) for the camera too.
            vmfeed::Input vi;
            // A ladder try keeps the gun on screen (the last frame: GTA has the player for a moment).
            // MW2's gun: on foot and a ladder try (a vehicle is GTA's alone).
            vi.active = (mw2On || mw2drv.LadderTrying()) && cfg.viewmodel && !mw2drv.ThirdPerson() && !mw2drv.EasingIn(now);
            // GTA's HUD over the gun: no gun while the phone or the weapon wheel is up, and never over the radar.
            if (Call<BOOL>(gta::IS_PED_RUNNING_MOBILE_PHONE_TASK, player) || Call<BOOL>(gta::IS_HUD_COMPONENT_ACTIVE, 19))
                vi.active = false;
            if (cfg.gunOverRadar != 0 && !Call<BOOL>(gta::IS_RADAR_HIDDEN))
                radarbox::Box(Call<float>(gta::GET_SAFE_ZONE_SIZE), Call<float>(gta::GET_ASPECT_RATIO, FALSE), vi.keepOut);
            vi.keepOutAlpha = cfg.gunOverRadar == 2 ? 0.0f : 0.18f;
            // MW2's soldier on the Create-a-Class screen: drawn by the gun's renderer, over the whole screen.
            if (classOpen && cfg.classPose == 1 && mw2On) {
                vi.active = true;
                for (float& k : vi.keepOut) k = 0.0f;
            }
            // MW2's soldier in the player's place in third person, drawn by the same renderer.
            // Dead or dying, GTA's own body falls (its ragdoll): MW2's soldier steps aside for it.
            const bool alive = !Call<BOOL>(gta::IS_PED_DEAD_OR_DYING, player, TRUE);
            // Hurt (health and armour down since the last frame): MW2's soldier flinches.
            {
                static int lastHp = -1;
                const int hp = Call<int>(gta::GET_ENTITY_HEALTH, player) + Call<int>(gta::GET_PED_ARMOUR, player);
                if (alive && lastHp >= 0 && hp < lastHp) g_runtime.SetOption(CV_OPT_PLAYER_HURT, 1.0f);
                lastHp = alive ? hp : -1;
            }
            mw2drv.SetWorldBody(cfg.thirdPersonModel != 0 && cfg.viewmodel && alive && !worldsoldier::Failing());
            const bool worldWant = alive && cfg.thirdPersonModel != 0 && cfg.viewmodel && mw2On && mw2drv.ThirdPerson() &&
                                   !mw2drv.InVehicle() && !classpose::Active() && !classOpen;
            // MW2's Tactical Insertion: the frag button sets the flare down; the next life starts at it.
            {
                const bool fragPressed = Call<BOOL>(gta::IS_DISABLED_CONTROL_JUST_PRESSED, 0, 58) ||
                                         Call<BOOL>(gta::IS_DISABLED_CONTROL_JUST_PRESSED, 0, 44);
                const bool onFoot = Call<BOOL>(gta::IS_PED_ON_FOOT, player) != FALSE;
                const bool use = fragPressed && mw2On && onFoot && !anyMenu;
                insertion::Tick(player, cfg.enabled && cfg.lethal == equip::kTacticalInsertion, use, Log);
                blastshield::Tick(g_runtime, player, cfg.enabled && cfg.lethal == equip::kBlastShield, use, Log);
            }
            // MW2's weapon swap: a fallen enemy's gun for the one in hand (F held at his body).
            {
                const int attach[2] = {cfg.mw2Attach[0], cfg.mw2Attach[1]};
                const bool onFoot = Call<BOOL>(gta::IS_PED_ON_FOOT, player) != FALSE;
                mw2drv.SetPickupNear(pickup::Tick(g_runtime, player, mw2On && onFoot && !anyMenu, mw2drv.TakePickup(),
                                                  mw2Guns, cfg.mw2Primary, attach, Log));
            }
            worldsoldier::View wv{};
            const bool worldView =
                worldWant && mw2drv.WorldView(wv.feet, wv.heading, wv.cam, wv.rot, wv.fovY, wv.tilt, wv.roll);
            if (worldsoldier::Tick(g_runtime, worldView ? &wv : nullptr, Log)) {
                vi.active = true;
                for (float& k : vi.keepOut) k = 0.0f;
            }
            vi.cgFov = cfg.mw2.fov;
            lightInput(vi, player);
            // The heartbeat sensor's display, while the gun shown carries one.
            heartbeat::Tick(player, vi.active && vmfeed::TrackerShown(),
                            mw2drv.CurrentView().active ? mw2drv.CurrentView().heading
                                                        : Call<Vector3>(gta::GET_GAMEPLAY_CAM_ROT, 2).z,
                            vi.tracker);
            vi.muzzleFlash = cfg.muzzleFlash;
            vi.muzzleFlashStrength = cfg.muzzleFlashStrength;
            vi.shellEject = cfg.shellEject;
            vi.gunHeight = cfg.gunHeight;
            vi.gunDistance = cfg.gunDistance;
            mw2drv.SetLens(vmfeed::Update(g_runtime, vi));
            // The muzzle flash's light on GTA's world (MW2's radius; its intensity scaled to GTA's lights).
            for (const CvVmFxLight& l : vmfeed::FlashLights()) {
                const auto byte = [](float c) { return static_cast<int>(std::clamp(c, 0.0f, 1.0f) * 255.0f + 0.5f); };
                Call<void>(gta::DRAW_LIGHT_WITH_RANGE, l.position[0], l.position[1], l.position[2], byte(l.color[0]),
                           byte(l.color[1]), byte(l.color[2]), std::clamp(l.range, 0.5f, 12.0f), l.intensity * kFlashLightScale * cfg.muzzleFlashStrength);
            }
            // CODV's flashlight: FlashlightKey flips it while MW2 drives the player on foot (not in a
            // killstreak's camera or the menu); a spot light from the gun along the view.
            {
                const bool driving = mw2On && !remote && !anyMenu;
                const bool was = flashlightOn;
                flashlightOn = flashlight::Toggle(flashlightOn, g_flashlightPress.exchange(false), driving);
                if (flashlightOn != was) {
                    Call<void>(gta::PLAY_SOUND_FRONTEND, -1, "TOGGLE_ON", "HUD_FRONTEND_DEFAULT_SOUNDSET", TRUE);
                    Logf("CODV: flashlight %s", flashlightOn ? "on" : "off");
                }
                if (flashlightOn && driving) {
                    const Vector3 cam = Call<Vector3>(gta::GET_FINAL_RENDERED_CAM_COORD);
                    const Vector3 rot = Call<Vector3>(gta::GET_FINAL_RENDERED_CAM_ROT, 2);
                    const flashlight::V3 at = flashlight::Origin({cam.x, cam.y, cam.z}, rot.x, rot.z);
                    const flashlight::V3 dir = flashlight::Forward(rot.x, rot.z);
                    Call<void>(gta::DRAW_SHADOWED_SPOT_LIGHT, at.x, at.y, at.z, dir.x, dir.y, dir.z,
                               flashlight::kColor[0], flashlight::kColor[1], flashlight::kColor[2], flashlight::kReach,
                               cfg.flashlightBrightness, flashlight::kHardness, flashlight::kCone, flashlight::kFalloff,
                               flashlight::kShadowId);
                }
            }
            // MW2's own crosshair (it opens with the spread) and sniper scope, with its images.
            vmfeed::HudInput hi;
            // A ladder or a skydive keeps MW2's HUD (ammo, compass, killstreaks), without the crosshair.
            // A ladder or a skydive keeps MW2's HUD; a vehicle is GTA's alone (GTA's HUD).
            // The Create-a-Class screen is MW2's HUD too, wherever the player is.
            hi.active = mw2On || (mw2drv.Borrowed() && !mw2drv.InVehicle()) || classOpen;
            hi.fovY = mw2On ? mw2drv.CurrentView().fov : Call<float>(gta::GET_GAMEPLAY_CAM_FOV);
            hi.thirdPerson = mw2drv.ThirdPerson();
            hi.crosshair = cfg.hud.crosshair && (mw2On || mw2drv.LadderTrying()) && !mw2drv.EasingIn(now) && !classOpen;
            hi.weaponBar = cfg.mw2Hud || classOpen;
            hi.grenades = hudevents::Tick(g_runtime, player, mw2On && cfg.mw2Hud);
            {
                // MW2's Riot Shield: bulletproof while it covers every armed hostile in sight (shield.h).
                const CvMoveOutput& mo = mw2drv.Last();
                const int shieldAt = !mw2On                                ? shield::kNone
                                     : (mo.flags & CV_MOVE_SHIELD_FRONT) ? shield::kFront
                                     : (mo.flags & CV_MOVE_SHIELD_BACK)  ? shield::kBack
                                                                         : shield::kNone;
                shieldguard::Tick(g_runtime, player, shieldAt, mo.heading);
            }
            // The care package and the sentry gun on screen, with MW2's D-pad images (faded with distance).
            if (hi.active && cfg.mw2Hud) {
                std::vector<ksunits::Marker> marks;
                ksfeed::Markers(marks);
                float bw = 0, bh = 0;
                hudrender::LastBackbuffer(bw, bh);
                const Vector3 me = Call<Vector3>(gta::GET_ENTITY_COORDS, player, TRUE);
                const float viewHeading = mw2On ? mw2drv.CurrentView().heading : Call<Vector3>(gta::GET_GAMEPLAY_CAM_ROT, 2).z;
                for (const auto& mk : marks) {
                    if (bw < 8.0f) break;
                    float sx = 0, sy = 0;
                    const float dx = mk.at.x - me.x, dy = mk.at.y - me.y;
                    const float d = std::sqrt(dx * dx + dy * dy);
                    vmfeed::HudInput::Marker m;
                    m.alpha = std::clamp(1.2f - d / 250.0f, 0.35f, 1.0f);
                    m.image = mk.image;
                    if (Call<BOOL>(gta::GET_SCREEN_COORD_FROM_WORLD_COORD, mk.at.x, mk.at.y, mk.at.z, &sx, &sy)) {
                        m.x = sx * bw, m.y = sy * bh;
                        m.size = bh * 0.035f;
                        hi.markers.push_back(m);
                        continue;
                    }
                    // Off screen: an arrow at the edge of the view towards it, its icon just inside.
                    const float bearing = std::atan2(-dx, dy) * 57.29578f; // GTA heading of the target
                    float rel = bearing - viewHeading;
                    while (rel > 180.0f) rel -= 360.0f;
                    while (rel < -180.0f) rel += 360.0f;
                    const float a = -rel * 0.0174533f; // clockwise from up on screen
                    const float ex = std::sin(a), ey = -std::cos(a);
                    vmfeed::HudInput::Marker arrow;
                    arrow.image = "grenadepointer_white";
                    arrow.angle = a;
                    arrow.size = bh * 0.03f;
                    arrow.alpha = 0.9f;
                    arrow.x = bw * 0.5f + ex * bw * 0.44f, arrow.y = bh * 0.5f + ey * bh * 0.42f;
                    hi.markers.push_back(arrow);
                    m.size = bh * 0.028f;
                    m.x = bw * 0.5f + ex * bw * 0.40f, m.y = bh * 0.5f + ey * bh * 0.36f;
                    hi.markers.push_back(m);
                }
                // A launcher's lock on a vehicle (MW2's lock boxes): blinking while it locks, steady once locked.
                float lockAt[3];
                bool locked = false, tooClose = false;
                float lx = 0, ly = 0;
                if (bw >= 8.0f && drive.Lock(lockAt, locked, &tooClose) &&
                    Call<BOOL>(gta::GET_SCREEN_COORD_FROM_WORLD_COORD, lockAt[0], lockAt[1], lockAt[2], &lx, &ly)) {
                    vmfeed::HudInput::Marker box;
                    box.image = locked ? "viper_locked_box" : "viper_locking_box";
                    box.x = lx * bw, box.y = ly * bh;
                    box.size = bh * (locked ? 0.08f : 0.1f);
                    box.alpha = locked ? 1.0f : ((now / 120) % 2 ? 1.0f : 0.35f);
                    hi.markers.push_back(box);
                    hi.lock = (locked ? CV_HUD_LOCK_LOCKED : CV_HUD_LOCK_LOCKING) | (tooClose ? CV_HUD_LOCK_TOO_CLOSE : 0u);
                    hi.lockXY[0] = box.x, hi.lockXY[1] = box.y;
                }
            }
            const vmfeed::HudResult hr = vmfeed::UpdateHud(g_runtime, hi);
            mw2Crosshair = hr.crosshair;
            mw2Bar = hr.weaponBar;
            ThermalScope(hr.thermal);
            // F4b: the ped wears MW2's third-person animation of this step.
            // In first person the (hidden) body still runs MW2's animation when GTA's footsteps are wanted:
            // its feet make GTA's step sounds.
            bodyfeed::Tick(g_runtime, player,
                           mw2On && cfg.bodyPose && (mw2drv.ThirdPerson() || cfg.bodyFirstPerson || cfg.mw2.gtaFootsteps),
                           mw2drv.PedOffset(), Log);
        } else {
            mw2drv.Stop(player, "MW2Movement off");
            ThermalScope(false);
            vmfeed::Update(g_runtime, vmfeed::Input{});
            vmfeed::UpdateHud(g_runtime, vmfeed::HudInput{});
            bodyfeed::Tick(g_runtime, player, false, 0.0f, Log);
        }
        // MW2's thrown grenades: models in flight, GTA explosions where they go off.
        grenadefeed::Tick(g_runtime, player, mw2On, Log);
        // The C4 and the Claymore once they land: key 6 or MW2's double tap of reload sets the C4s off.
        {
            static DWORD reloadTapAt = 0;
            equip::Frame ef;
            ef.on = true; // the mode is on and nothing blocks it (else the branch above)
            const bool menu = anyMenu;
            ef.detonate = !menu && Call<BOOL>(gta::IS_DISABLED_CONTROL_PRESSED, 0, input::kEquipmentKey) != FALSE;
            if (!menu && equip::C4Out() && Call<BOOL>(gta::IS_DISABLED_CONTROL_JUST_PRESSED, 0, input::kReload)) {
                ef.detonate |= equip::DoubleTap(now - reloadTapAt);
                reloadTapAt = now;
            }
            const Vector3 cam = Call<Vector3>(gta::GET_GAMEPLAY_CAM_COORD);
            const mw2::View& v = mw2drv.CurrentView();
            ef.eye[0] = v.active ? v.pos[0] : cam.x, ef.eye[1] = v.active ? v.pos[1] : cam.y, ef.eye[2] = v.active ? v.pos[2] : cam.z;
            const Vector3 camRot = Call<Vector3>(gta::GET_GAMEPLAY_CAM_ROT, 2);
            ef.pitch = v.active ? v.pitch : camRot.x, ef.heading = v.active ? v.heading : camRot.z;
            equip::Tick(g_runtime, player, ef, Log);
            // MW2's special grenades: the dazed screen, the smoke's next puffs.
            const Vector3 rot = Call<Vector3>(gta::GET_GAMEPLAY_CAM_ROT, 2);
            tactical::Tick(player, true, v.active ? v.pitch : rot.x, v.active ? v.heading : rot.z, ef.eye);
            if (mw2On && equip::C4Out() && cfg.mw2Hud) hud::DrawText("C4 READY   [6] or R R", 0.86f, 0.80f, 0.34f, 235, 235, 225, false);
        }
        // MW2's weapon sounds on foot.
        gtaaudio::Tick(mw2On);
        std::uint32_t held =
            input::Buttons([](int control) { return Call<BOOL>(gta::IS_DISABLED_CONTROL_PRESSED, 0, control) != FALSE; });
        // MW2 owns stance and jumping; the gunplay must not toggle its own crouch or quick jump.
        if (mw2On) held &= ~(CV_BTN_CROUCH | CV_BTN_JUMP);
        const CvInput in = drive.Gather(player, dt, held, mw2On ? &mw2drv.Last() : nullptr);
        CvOutput out{};
        if (g_runtime.Step(in, out)) {
            gunplay::Settings gs;
            gs.fire = cfg.fireMode == 1 ? gunplay::FireMode::Ped : gunplay::FireMode::Bullet;
            gs.forceFirstPerson = cfg.firstPerson;
            gs.sounds = cfg.sounds;
            gs.gtaGunSound = !(mw2On && gtaaudio::Live());
            gs.streakAttacking = cfg.killstreaks && ksfeed::Attacking();
            gs.ownMissiles = cfg.ownMissiles;
            gs.pedDamage = cfg.damage == 0 ? 1.0f : (cfg.damage == 2 ? 2.0f : 1.5f);
            // MW2's Riot Shield in hand: its bash (MW2's meleeDamage, 50: two bring someone down).
            if (mw2On && (mw2drv.Last().flags & CV_MOVE_SHIELD_FRONT)) {
                gs.meleeDamage = g_runtime.MeleeDamage("riotshield_mp") * gs.pedDamage;
            }
            // MW2's Commando: the knife reaches as far as MW2's lunge.
            if (mw2On && cfg.perks[2] == perks::kCommando) gs.meleeRange = kCommandoMeleeRange;
            if (mw2On) {
                const mw2::View& v = mw2drv.CurrentView();
                gs.camera.active = true;
                std::copy(v.pos, v.pos + 3, gs.camera.pos);
                gs.camera.pitch = v.pitch, gs.camera.heading = v.heading;
            }
            drive.Apply(player, in, out, gs, now);
            const std::uint32_t magSize =
                out.mag_size ? out.mag_size
                : out.hud.weapon >= 0 && static_cast<std::size_t>(out.hud.weapon) < weapons.size() ? weapons[out.hud.weapon].mag
                                                                                                    : 0;
#if CODV_EXPERIMENTAL
            {
                // The zombies' senses: this frame's shots (a silenced gun's carry a few metres), MW2's stance and sprint;
                // Survivor's scarce supplies: the held gun's rounds.
                survival::PlayerFacts facts;
                facts.shots = static_cast<int>(out.shot_count);
                facts.silenced = (out.flags & CV_OUT_SILENCED) != 0;
                if (mw2On) {
                    facts.stance = static_cast<int>(mw2drv.Last().stance);
                    facts.sprinting = (mw2drv.Last().flags & CV_MOVE_SPRINTING) != 0;
                }
                facts.mag = static_cast<int>(out.hud.mag);
                facts.reserve = static_cast<int>(out.hud.reserve);
                facts.magSize = static_cast<int>(magSize); // 0: no gun in hand
                survival::NotePlayer(facts);
            }
#endif
            hud::Settings hs = cfg.hud;
            if (mw2Crosshair) hs.crosshair = false; // MW2's reticle (hud_render) draws it
            hs.mw2Hud = mw2Bar;
            if (mw2Bar && cfg.mw2Blood) hs.damageFlash = false; // MW2's blood shows the damage
            hud::Draw(out, mw2On ? mw2drv.CurrentView().fov : Call<float>(gta::GET_GAMEPLAY_CAM_FOV), magSize, hs);
            last = out;
        }
        if (cfg.debug) {
            char line[512];
            std::snprintf(line, sizeof(line), "CODV %s | %s", g_runtime.StatusText().c_str(), drive.Status().c_str());
            hud::DrawText(line, 0.01f, 0.01f, 0.3f, 255, 255, 255, false);
            std::string mw2Line =
                mw2drv.Status() + " | " + vmfeed::Status() + " | " + bodyfeed::Status() + " | " + gtaaudio::Status() + " | " + grenadefeed::Status() + " | " + equip::Status() + " | " + tactical::Status() + " | " + killcam::Status() + " | " + ksfeed::Status() + " | " + juggernauts.Status();
#if CODV_EXPERIMENTAL
            mw2Line += " | " + experimentalModes.Status();
#endif
            hud::DrawText(mw2Line.c_str(), 0.01f, 0.07f, 0.3f, 160, 200, 255, false);
            if (cfg.enabled) mw2drv.DrawDebug(player, GetTickCount());
        }
        WAIT(0);
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID reserved) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_gameDir = GameDir();
        g_logDir = LogDir();
        g_ini = g_gameDir + L"CodVLegacy.ini";
        for (const wchar_t* name : {L"CodVLegacy", L"CodVRuntime"})
            MoveFileExW((g_logDir + name + L".log").c_str(), (g_logDir + name + L".prev.log").c_str(),
                        MOVEFILE_REPLACE_EXISTING);
        g_log = _wfopen((g_logDir + L"CodVLegacy.log").c_str(), L"w");
        DisableThreadLibraryCalls(module);
        // CODV's pack (the MW2 wheel item) must be mounted before GTA reads its DLC list.
        packloader::Install(g_gameDir, Log);
        keyboardHandlerRegister(Keyboard);
        scriptRegister(module, ScriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(Keyboard);
        scriptUnregister(module);
        // reserved != nullptr: the process is exiting; let the OS reclaim.
        if (reserved == nullptr) {
            vmfeed::Stop();
            killcam::Stop(Log);
            bodyfeed::Stop(Log);
            gtaaudio::Stop(); // the feeder thread pulls from the runtime handle
            g_runtime.Release();
            Log("CODV: detached");
        }
        if (g_log) {
            std::fclose(g_log);
            g_log = nullptr;
        }
    }
    return TRUE;
}
