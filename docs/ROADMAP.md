# Roadmap

CODV brings Modern Warfare 2's gameplay into GTA V Legacy the way SK8V brings Skate 3: MW2's own engine code
(iw4L's crates, pinned and patched by `tools/prepare_overlay.py` and `patches/iw4l/`) runs inside the mod, and
GTA is the world. Every MW2 asset is read from the player's own copy at setup time.

## In 0.1.0

| Area | What works |
|---|---|
| Movement | MW2's pmove drives the player in Story Mode (run, sprint, jump, crouch, prone, mantle) against GTA's live collision, vehicles, props and peds; CODV's slide, dive, auto vault, high climb and lean; GTA's ladders and parachute keep MW2's view and HUD |
| Weapons | MW2's multiplayer weapons with their real fire rates, spread, kick, reloads, swaps and melee; weapon sets of three random guns per number key; MW2's frag; the Stinger and the Javelin lock on, with long-range missiles and a proximity fuse |
| View and body | MW2's first-person view models with MW2's animation, bob and sway; MW2's character animation on the GTA ped in third person |
| Sound | MW2's weapon, footstep and killstreak sounds inside GTA's audio engine |
| HUD | MW2's compass, crosshair, scopes, weapon bar, hit marker, damage direction, grenade indicator, kill feedback, blood and score bar |
| Killstreaks | All ten of MW2's rewards, from the UAV to the Tactical Nuke, with their overlays, on spaced kill counts by default |
| Setup | Finds GTA V and MW2, imports MW2 from the player's machine and installs next to `GTA5.exe` |

## In 0.2.0

| Area | What came |
|---|---|
| Movement | Reload while sprinting; sprint and aim, the last pressed wins; no invisible walls from loose debris or broken fences |
| Weapons | A weapon switch cancels a reload at once (MW2's rule) |
| Police | Juggernauts join the police at four and five stars (up to three), with an entrance and a death cinematic |
| Killstreaks | The nuke ends the run (the streak and the held rewards start over), a round counter, an option for the nuke to kill the player; kills count in killstreak views; animals never count |
| Menu | A new look for the CODV menu; CODV stays on while it is open |

## In 0.3.0

| Area | What came |
|---|---|
| Weapons | Lethal on G (frag, Semtex, C4, Claymore, throwing knife) and tactical on T (flashbang, stun, smoke), with MW2's animations and icons; a damage setting |
| View | The gun follows the light around it; it fades under GTA's minimap |
| Police | Juggernauts far apart at five stars; a 30 s head start after the nuke |
| Movement | Ladders by holding C; no invisible walls around sprinklers or people lying down |

## In 0.3.1

| Area | What came |
|---|---|
| Weapons | MW2's bullet tracers: some of your shots, every round of the killstreaks' heavy guns |
| HUD | The minimap turns with where you look, like MW2's radar |
| Setup | Python comes in the release (no download), which ends a Windows Defender false positive |

## In 0.4.0

| Area | What came |
|---|---|
| Weapons | MW2's attachments: sights with their reticles, the thermal scope, silencer, FMJ, extended mags, grip, rapid fire, tactical knife |
| Weapons | The heartbeat sensor's screen shows the hostiles ahead |
| Weapons | The underbarrel grenade launcher and shotgun, switched to and back with X (D-pad down) |
| Weapons | Random guns come with random attachments |

## In 0.5.0

| Area | What came |
|---|---|
| Movement | A quiet walk on Caps Lock; doors swing open as you walk into them |
| Vehicles | Hold F to get in; a vehicle is GTA's alone until you are out |
| Weapons | MW2's own muzzle flash, lighting the world around you |
| Story missions | GTA's shops work (hold E inside one); scripted spots and character switches are left to GTA until the player is settled; MW2 starts on the mission's weapon; killstreaks in missions as an option, the nuke included |
| Menu | The version shows in the menu |

## In 0.6.0

| Area | What came |
|---|---|
| Weapons | MW2's shell casings fly out of the gun on every shot |
| Weapons | A flashlight on the gun (H) |
| Killstreaks | The AC-130 and the Chopper Gunner fly GTA's Titan 250 D and Hunter around you |
| Setup | MW2's sounds and full muzzle flashes with the current Steam build of MW2; a reinstall keeps all your settings |

## In 0.7.0

| Area | What came |
|---|---|
| Weapons | Akimbo: a gun in each hand with its own trigger, magazine, flash, brass and rounds on the HUD |
| Weapons | The Riot Shield: bash with it, stop gunfire from its side, held up or on the back |
| Weapons | Gun height and distance on screen; the attachment rows offer only what the gun takes |
| Killstreaks | Your own kill count for each one; the airstrike flies the B-11 and the Attack Helicopter is the Hunter |
| Controller | The flashlight on Back + Y |
| Story missions | The mission options sit together in the menu's Game section |

## In 0.8.0

| Area | What came |
|---|---|
| Third person | MW2's soldier in place of GTA's character: MW2's animation, lean, factions and his own shadow |
| Create a Class | Every MW2 perk (Bling, One Man Army, Cold-Blooded, Scrambler, Ninja, SitRep added); factions; weapon sets' guns picked per key, applied at once with Space / Y |
| Equipment | Tactical Insertion and Blast Shield |
| Weapons | Take a fallen enemy's gun (hold F); a smooth weapon switch on the run; MW2's view bob |

## In 0.9.0

| Area | What came |
|---|---|
| Killcam | MW2's killcam: the last five seconds from your killer's eyes; MW2's death animation for your soldier |
| Killstreaks | The last five: Counter-UAV, Harrier Strike, Emergency Airdrop, Pave Low, Stealth Bomber; all fifteen now |
| Sights | Red dot and holographic drawn as MW2's reflex sights, sharp, with their size to pick |
| Controller and keys | Third person on C / Back by default |

## Next

- The weapon swap: the held gun, the enemy's ammo, a pad button.
- Movement tuning: the remaining small hitches at car corners and low fences.

## Later

- A Zombies mode.
- Multiplayer.
