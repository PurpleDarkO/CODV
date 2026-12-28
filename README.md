<p align="center"><img src="media/codv-banner.svg" alt="CODV: Modern Warfare 2 gameplay in GTA V Legacy" width="100%"></p>

<p align="center"><img src="media/codv.webp" alt="CODV gameplay: movement, MW2 weapons, the Stinger and killstreaks in Los Santos" width="100%"></p>

# CODV

> **Unofficial fan project.** CODV is not affiliated with, endorsed by or sponsored by Activision, Infinity
> Ward, Rockstar Games or Take-Two Interactive. It contains no Call of Duty or GTA V code, data, models,
> animation, sound or art: you need your own copies of GTA V Legacy and Call of Duty: Modern Warfare 2 (2009,
> PC), and the setup reads MW2's files on your machine only. Story Mode only; never use it online.

Modern Warfare 2 gameplay in **GTA V Legacy** Story Mode, through ScriptHookV. Switch CODV on and you play as an
MW2 soldier in Los Santos: MW2's own movement (sprint, slide, mantle, prone), its weapons with their real fire
rates, spread, kick and reloads, its first-person view models, sounds and HUD, and all fifteen of its killstreaks,
from the UAV to the Tactical Nuke. GTA keeps the world: its traffic, police, vehicles and everything else.

CODV is built the way SK8V brings Skate 3 to GTA: Modern Warfare 2's own engine code, from
[iw4L](https://github.com/vladtrc/iw4L) (Apache-2.0), runs inside the mod, with GTA as the world. What is in
each phase: docs/ROADMAP.md. What changed in each release: CHANGELOG.md.

## Requirements

- **Windows x64** and **GTA V Legacy 1.0.3889.0**, Story Mode, BattlEye off. GTA V Enhanced, GTA Online and FiveM
  are not supported.
- [ScriptHookV](https://www.dev-c.com/gtav/scripthookv/) **v3889.0 / 1158.13** with its ASI loader, in the GTA folder.
- Your own **Call of Duty: Modern Warfare 2 (2009, PC)** installed: setup imports its weapons, view models,
  animation, sounds and HUD from your copy (without it, CODV runs its interim gunplay only).
- About **300 MB** free on the GTA drive for the imported MW2 data.

## Install

1. Download and extract the latest **CODV release ZIP** from [Releases](../../releases/latest), **not** GitHub's
   "Source code" ZIP.
2. Close GTA V and run **`CODV Setup.cmd`**.
3. Check the **GTA V Legacy** and **Modern Warfare 2** folders (setup finds them on Steam, the Rockstar Games
   Launcher or Epic when it can) and press **Install**. If the GTA folder is protected (Program Files and
   similar), setup offers to restart as administrator; if it stops, pressing Install again picks up where it left
   off. Setup runs on the private Python that comes in the release (python.org's embeddable one, in `python\`):
   nothing is downloaded and nothing is installed on your PC.
4. Start GTA V Legacy Story Mode with BattlEye off and pick **MW2** in the weapon wheel (or press F10).

Setup writes `CodVLegacy.asi`, `CodVRuntime.dll`, `CodVHost.ini` and `CodVLegacy.ini` next to `GTA5.exe`, CODV's
weapon wheel item under `update\x64\dlcpacks\codv\`, and the imported MW2 data into `CODV\`. Nothing of GTA's
own files is modified.

From source (Windows): `INSTALL.bat` builds and installs, finding GTA V and MW2 the same way (or
`INSTALL.bat "<GTA V folder>" -Mw2 "<MW2 folder>"`). See BUILDING.md.

## Playing

CODV loads with the game but starts **off**. Open GTA's weapon wheel and pick **MW2** (next to fists, with a rifle
icon), or press **F10** (keyboard) or **Back + RB** (controller), to switch it on. F10 / Back + RB again (or the
menu) hands everything back to GTA. Each switch-on brings new random MW2 guns (below).

| | Keyboard and mouse | Controller |
|---|---|---|
| Fire | Left mouse | RT |
| Aim down sights | Right mouse | LT |
| Sprint | Shift | A |
| Walk (quiet) | Caps Lock (hold) | Left stick part of the way |
| Reload | R | B |
| Next weapon | Tab or mouse wheel | LB |
| Knife | F | R3 |
| Crouch (tap) / prone (hold) | Ctrl | L3 |
| Slide (while sprinting) / dive (hold through the slide) | Ctrl | L3 |
| Jump / mantle / climb a tall ledge (at a wall) | Space | X |
| Frag grenade (hold to cook, release to throw) | G | RB |
| Weapon groups: primaries / secondaries / snipers / launchers (again: the group's next gun) | 1 / 2 / 3 / 5 | |
| Killstreak | 4 | D-pad right |
| Lean left / right (hold) | Q / E | |
| Flashlight on / off (`FlashlightKey`, `FlashlightChord`) | H | Back + Y |
| In a shop (Ammu-Nation, clothes, barber, tattoo, masks): GTA has you, then its "press E" | hold E, then E | hold D-pad right, then D-pad right |
| Take a ladder | walk into it | Y |
| Third-person camera (`ThirdPersonKey=0` turns the key off) | C | Back |
| Create a Class: guns, attachments, grenades, perks (`ClassKey`, `ClassChord`) | B | Back + X |
| CODV menu | + (or numpad +; `MenuKey`) | Back + LB |

These are GTA's own control actions, so your GTA key bindings carry over. While CODV drives you, F is the knife
and E leans right. GTA offers a shop's "press E" only to its own player, so in a shop hold E a moment where you
stand: GTA has you (its camera and body, standing still), its prompt shows and E is GTA's; move, or leave the
shop, and CODV takes you back. Outside the shops E held is only the lean. Next to a vehicle a tap of F is still the knife and holding F gets into the vehicle you look at (on a
controller, Y enters it). A vehicle is GTA's alone: its camera, HUD and weapons until you get out, when MW2's gun
and HUD come back.

## Features

**Movement.** MW2's own movement through Los Santos, against GTA's collision, cars, props and people, with
CODV's additions (each one a menu setting): a slide when you crouch while sprinting (hold crouch to dive and
land prone), a sprint meter, landings that keep your speed, an auto vault over low ledges (a car, a wall up to
1.5 m) without stopping, a climb up ledges of 1.5 to 2.4 m, a reload that carries on while you sprint (a little slower), lighter fall damage than MW2's and a lean around
corners. Ladders and parachutes are GTA's, with MW2's view and HUD kept. Footsteps and landings are MW2's,
chosen by the ground's material.

**Weapons.** MW2's multiplayer weapons, imported from your copy, fire, aim, spread, kick, reload and swap with
MW2's own numbers, and hits do MW2's damage with its range falloff and hit locations. Each switch-on puts three
different random guns behind each number key (`WeaponSets`): key 1 primaries (assault rifles, SMGs, LMGs), key 2
secondaries (shotguns, machine pistols, handguns), key 3 sniper rifles, key 5 launchers (RPG-7, AT4, Stinger,
Javelin, Thumper). Every gun keeps its own rounds; MW2's Scavenger gives a magazine for each gun and a frag on
every hostile kill. The Stinger locks on to aircraft (up to 2500 m) and the Javelin to ground vehicles (it climbs
over its target and dives on top); a locked missile flies about 3 km and goes off near its target, so aircraft
crossing the sky come down (`Mw2Missiles`). The RPG-7, the AT4 and the Thumper fire straight.
MW2's attachments go on the guns (menu Weapons; random guns come with random ones): sights, silencer, FMJ,
extended mags, the heartbeat sensor (its screen shows the hostiles ahead) and the underbarrel grenade launcher or
shotgun, which X (D-pad down) switches to and back, with MW2's animations and their own rounds. Akimbo puts a
gun in each hand, as MW2's dual wield: the attack button (RT, left mouse) fires the left one, the aim button (LT,
right mouse) the right one, each with its own magazine, muzzle flash, brass and row of rounds on the HUD (no
aiming down the sights). On the Create a Class screen each gun offers only the attachments it takes in MW2.
Its perks, each with its Pro: Marathon, Sleight of Hand or Scavenger; Lightweight, Stopping Power, Hardline or
Danger Close; Commando, Steady Aim or Last Stand. Five custom classes, as MW2's: the screen opens on the equipped
one; Esc / B shows the list to pick another.
The Riot Shield is a primary (on 3 with the sniper rifles when weapon sets are on): the trigger bashes, and it
stops gunfire while every armed enemy in sight is on its side (in front with it in hand, behind with it on your
back). GTA cannot tell where a bullet came from, so one enemy elsewhere and every shot hurts.
Every shot shows MW2's own muzzle flash for that gun (its flares, sparks and smoke; a silencer's is smaller) and
lights up what is around you (`MuzzleFlash`, its brightness `MuzzleFlashStrength`). It also throws the gun's
brass from its ejection port, MW2's own shell eject for that gun (`ShellEject`). H (Back + Y) turns a flashlight on the gun
on and off: CODV's own, as MW2's guns have none (`FlashlightKey`, its brightness `FlashlightBrightness`).

**Explosives.** G (RB) throws what you pick in the menu (`Lethal`), with MW2's own animation and HUD icon:
the frag; the Semtex, which sticks to whatever it hits, a car or a person included, and goes off two seconds
later; the C4, which sticks where it lands until key 6 or a double tap of R sets them all off, even from a car;
or the Claymore, put down ahead of you, its red lasers watching for a hostile to walk in;
or the throwing knife, one hit to kill, silent.
T throws MW2's special grenade (`Tactical`, two carried): the flashbang (the hostiles who see it cower, blinded,
and your own screen goes white if you look at it), the stun (shorter) or the smoke (a cloud to get away in).

**View, body and sound.** MW2's first-person arms and guns, animated by MW2's own animation code (raise, fire,
aim, reload, sprint, melee, with MW2's bob, sway and kick). In third person (C) MW2's soldier stands in for
your character, with his faction, MW2's animations and the class's gun (`ThirdPersonModel=0`: your GTA character). Weapon sounds are MW2's, played inside GTA's own audio, so GTA's volume
settings and pause apply.

**Killcam.** In Free Roam, die by someone's hand and MW2's killcam plays the last five seconds from your killer's
eyes, your soldier falling with MW2's death animation; E (D-pad right) skips it. `Killcam=0` and `DeathAnimation=0`
turn them off.

**HUD.** MW2's compass, crosshair, sniper scopes and the Javelin's CLU view, the weapon bar with rounds, spare
ammo and frags, the hit marker, damage direction arrows, the grenade indicator, the yellow "+100" kill feedback
and bonus splashes, MW2's blood as your health drops, and MW2's score bar with your kills and deaths.

**Killstreaks.** Kill hostile people in a row (police, military, anyone fighting you; civilians neither count
nor reset the streak) and MW2's killstreaks come in with MW2's splash and announcer. Press 4 (D-pad right) to call
in the top one. All fifteen are in play by default, one per kill count in one life:

| Kills | Reward |
|---|---|
| 3 | **UAV**: hostile people on the radar for 30 s |
| 4 | **Counter-UAV**: the police lose track of you, again and again for 30 s (GTA's hostiles have no radar to jam) |
| 6 | **Care Package**: a crate dropped on a flare where you aim; hold E at it for a killstreak or ammo |
| 9 | **Predator Missile**: ride the missile down in MW2's thermal view |
| 12 | **Sentry Gun**: fires at hostiles for 90 s |
| 15 | **Precision Airstrike**: pick the target from above; two of GTA's B-11 Strikeforce jets carpet it |
| 17 | **Harrier Strike**: pick the target from above; two jets bomb it, then GTA's Hydra hovers over it for 45 s, firing at hostiles |
| 18 | **Attack Helicopter**: GTA's Hunter circles you for 60 s, firing at hostiles |
| 19 | **Emergency Airdrop**: a cargo plane drops four crates where you aim |
| 20 | **Pave Low**: GTA's Valkyrie circles you for 60 s, a minigun in each door |
| 21 | **Stealth Bomber**: pick the target from above; GTA's Volatol bombs a long line across it |
| 22 | **AC-130**: 40 s on the gunship's guns, with MW2's HUD, from GTA's Titan 250 D circling above you |
| 26 | **Chopper Gunner**: 40 s on the helicopter's turret, with MW2's HUD, from GTA's Hunter circling low |
| 30 | **EMP**: the city's lights out, engines dead and aircraft down near you for 60 s |
| 35 | **Tactical Nuke**: MW2's countdown and blast, then a long aftermath (orange sky, smoke, empty streets, no police sent for 30 s); you survive (`NukeKillsPlayer=1`: MW2's rule, it takes you too) |

The streak counts per life, and rewards you have not used are lost when you die (`KeepKillstreaksOnDeath=1`
keeps them). The Tactical Nuke ends the run: its blast's kills count, then the streak starts over from zero and the
rewards still held are cleared (nothing else can be called in while it is inbound). Each nuke also starts a new round: the score bar shows
"Round N", one more after every nuke. "Spaced kill counts" off in the menu uses MW2's own counts (UAV 3 to Nuke 25); "All killstreaks" off
uses MW2's rule of three picks (`Killstreak1..3`). Each one can also have your own kill count, 1 to 50
(menu Killstreaks, `KillsUav` .. `KillsNuke`; "Default" keeps the counts above). Killstreaks never change your wanted level. In story missions
they stay off unless "Killstreaks in story missions" is on (`KillstreaksInMissions=1`): then they count and can be
called in there too, as a real risk: a strike or the EMP may kill someone the mission needs and fail it. The
Tactical Nuke waits for free roam unless `NukeInMissions=1` ("Tactical Nuke in story missions too"). A cutscene
or a character switch ends the one running.

**Police Juggernauts.** In Free Roam, at four stars a Juggernaut may join the police hunting you, and at five
up to three, minutes apart (the next at least 1:30 to 2:30 after one joins, 45 s to 1:45 after one dies; none while the stars flash): heavy armour, a heavy machine gun, much more health, no head shot kill and a slow, steady advance
(a bigger orange dot on the radar). His entrance plays as a short cinematic in three cuts and his death in slow
motion, and you cannot be hurt while they play. The menu's Game section turns them (or just the cinematics)
off, and "Test: spawn a Juggernaut" puts one in front of you, handy for recording.

**Without MW2.** When the setup finds no Modern Warfare 2, CODV runs its own interim gunplay on ten GTA weapons
(fire rates, spread, kick, reloads, regenerating health); docs/WEAPONS.md has their numbers and how to tune them.

## Settings

The in-game menu (+ or Back + LB) saves each change to `CodVLegacy.ini` at once. Its first page holds the mode
switch and six sections (right / A / Enter opens one, B / Backspace goes back):

| Section | Settings |
|---|---|
| Weapons | weapon sets, random guns, Stinger / Javelin missiles, spare ammo, grenades carried, Scavenger, number keys, recoil, damage, tracers, shots (below), weapon volume (your guns, attachments, grenades and perks are on the Create a Class screen: B or Back + X) |
| Movement | reload while sprinting, MW2 movement, mouse sensitivity, invert look, field of view, gun height and distance, third person, killcam, death animation, sprint speed and time, jump height, MW2's jump slowdown, fall damage, smooth collision, quick jump, forced first person |
| Parkour | slide (speed, length), dive, auto vault (from what height), mantle speed, high climb (up to what height), movement sounds |
| HUD | MW2's HUD, stamina bar, crosshair, hitmarker, hit sounds, gun lighting, gun over radar, minimap follows view, body animation, debug overlay |
| Killstreaks | killstreaks on / off, all fifteen or three picks, the three rewards, each one's own kill count |
| Game | regenerating health, starting with CODV on, missions, police Juggernauts |

Pausing, a cutscene or the menu keep the rounds you carry; a new life starts with full ammo.

**Shots.** By default CODV fires its own bullets: it times every shot, picks where it lands inside the spread
cone, works out the range damage, and fires a GTA bullet along that exact line so impacts, blood, reactions and
the wanted level are GTA's. In this mode the gun in your hands does not show a muzzle flash. The other mode lets
GTA pull its own trigger at CODV's timing and aim point (GTA's flash and damage, CODV's rate, spread and recoil).

Weapons are data. Edit `<GTA>\CODV\weapons.json` (fire rate, damage and ranges, spread, recoil, reloads, handling
times, movement) and `CodVHost.ini` (melee clip, crouch clipsets, hitmarker sounds), then restart the game. A
broken weapon table is reported in `CodVRuntime.log` and the built-in copy is used. Reinstalling restores the
shipped table.

## Logs

`%LOCALAPPDATA%\CodV\CodVLegacy.log` (host) and `CodVRuntime.log` (gunplay core; state changes with
VerboseLog=1). The previous session's are kept as `*.prev.log`. The **Debug overlay** shows the weapon,
magazine, state, spread, ADS and sprint values live.

## Support

[<img src="https://storage.ko-fi.com/cdn/kofi3.png?v=3" height="36" alt="Support PurpleDarkO on Ko-fi">](https://ko-fi.com/purpledarko)

CODV is free and always will be. If you enjoy it, or the development series on YouTube, you can support
PurpleDarkO on [Ko-fi](https://ko-fi.com/purpledarko). It is never required, and supporting unlocks nothing: every
feature is in the public release for everyone.

## Uninstall

With GTA V closed, remove these from its folder:

- `CodVLegacy.asi`, `CodVRuntime.dll`, `CodVHost.ini`, `CodVLegacy.ini`, `CodVLegacy.installed.json`
- `CODV\` (CODV's data and the MW2 data imported from your copy)
- `update\x64\dlcpacks\codv\` (the MW2 item in the weapon wheel)

`CodVLegacy.installed.json` lists every file setup wrote. Logs are in `%LOCALAPPDATA%\CodV` and can be deleted
separately. ScriptHookV is left untouched.

## Known limitations

- Small hitches remain in some movement cases (car corners, low fences); tuning continues.
- GTA's phone shows under MW2's HUD and gun.
- The RPG-7's rocket shows on the launcher only after the setup has imported MW2 with this version.
- GTA V Enhanced, GTA Online and FiveM are not supported.
- Now and then a rifle-armed NPC (SWAT, soldiers) fires a burst at a minigun's rate and can take most of your
  health at once. This is a known GTA V bug (two of its NPC rifle fire animations have a broken fire rate),
  not CODV's; CODV does not change it.

## License

CODV's own code is [Apache-2.0](LICENSE); third-party components keep their own licenses and are credited in
[NOTICE](NOTICE). CODV is an unofficial fan project; see the notice at the top of this page.
