# Changelog

All notable changes to CODV. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and
versions follow [Semantic Versioning](https://semver.org/). The runtime's C ABI version (`CODV_ABI_VERSION`) is
noted with each release: a host and a runtime only work together on the same ABI.

## [Unreleased]

## [0.9.0] - 2026-12-28

Runtime ABI 10, unchanged in number, but the host and the runtime must come from the same release: there are new
optional exports (`cv_mw2_soldier_record`, `cv_mw2_soldier_death`, `cv_mw2_soldier_replay`). **Run the setup
again** to install it: it now also imports the new killstreaks' sounds, the killcam's texts and the sights' lens
mask (your `CodVLegacy.ini` settings are kept).

### Known issues
- An older `CodVLegacy.ini` keeps `ThirdPersonKey=0`: turn on "View key (C / Back; V in vehicles)" in the menu for C
  to switch to third person.
- The killcam's view holds GTA's gun and arms, not MW2's. GTA's black and white death effect may flash for a frame.
- The weapon swap (hold F) always replaces the primary, comes without the enemy's ammo, and has no pad button.
- A weapon set's second and third guns picked in the class menu last until the next switch-on (not saved).
- One Man Army has no effect: a class picked mid-life always comes in on the spot.
- On foot with MW2 driving, a car no longer knocks the player down (GTA's ragdoll is kept for vehicles, and for
  deaths in the air or in water).
- Cold-Blooded, Ninja, Scrambler and the Counter-UAV are GTA adaptations; their effect is subtle.

### Added
- MW2's killcam (Free Roam): 1.5 s after you die, the last 5 seconds from your killer's eyes and 2 more after the
  death, MW2's own times, with its dark red bars, title, timer and "Press [E] to respawn" (E or D-pad right skips
  it). CODV records the characters around you with every bone, the vehicles that move and who fires, and plays them
  back with copies. GTA adaptations: its respawn waits for the killcam; the killer's view holds GTA's gun and arms;
  what broke stays broken; the camera rises over what the killer ducks behind. None when no one killed you (a fall, your own blast) or in a story mission. `Killcam=0`
  turns it off (menu: Killcam).
- MW2's death animation: dying on foot, MW2's soldier falls as MW2's animation script picks it, from how he moved,
  where he was hit, from which side and by what, and lets go of his gun. In the air, in water or in a vehicle GTA's
  body falls as before. `DeathAnimation=0` turns it off (menu: MW2 death animation).
- The last five of MW2's killstreaks, all fifteen now (MW2's scripts' numbers):
  - Counter-UAV (4 kills): MW2 jams the enemy's radar for 30 s; GTA's hostiles have none, so CODV's adaptation
    has the police lose track of you, searching again every few seconds while it lasts.
  - Harrier Strike (7): picked on the target map, the airstrike's two jets, then a Hydra hovering over the target
    for 45 s with 20 mm bursts and six rockets.
  - Emergency Airdrop (8): a cargo plane drops four crates on the marker, with MW2's own odds for them.
  - Pave Low (9): a Valkyrie circling you for 60 s, twice as tough, a minigun in each door finding its own target.
  - Stealth Bomber (9): picked on the target map, a Volatol carpet bombs a long line along your heading.
  - Care packages now hold them too, with MW2's full odds; picks, menu kill counts and INI keys (`KillsCounterUav`,
    `KillsHarrier`, `KillsEmergencyAirdrop`, `KillsPaveLow`, `KillsStealthBomber`) for each. Spaced kill counts:
    the five fill the gaps (4, 17, 19, 20, 21); the ten before keep theirs. Run the setup again for their sounds.

### Changed
- The third-person key (C, Back on a pad) is on by default (`ThirdPersonKey=1`); it was off. With it on, a ladder
  is climbed with the use key, no longer with C held.
- The menu's killstreak test is two lines now: pick one, then "Test: give it to me" (going through the list used
  to hand over every killstreak on the way).
- The red dot and holographic sights draw as MW2's own reflexsight shader does: the reticle used to cover the
  whole glass, big and blurry; now it is small and sharp, stands on the sight's axis while the gun sways, and
  is drawn crisp at the screen's resolution (`SharpReticles=0`: MW2's own 32-pixel image). Their glass shows too.
  `ReticleSize` (menu: Red dot / holographic size) makes it bigger or smaller. Run the setup again for MW2's lens mask.
- The Attack Helicopter circles and leaves at the same speed whatever the frame rate.

### Fixed
- The build's requirements check no longer reports Python as missing on Windows PowerShell 5.1.

## [0.8.0] - 2026-12-15

Runtime ABI 10, unchanged in number, but the host and the runtime must come from the same release: the class
screen's `CvClassScreen` grew (the weapon sets' line and the soldier's guns) and there are new optional exports
(`cv_mw2_set_gun`) and options (76 and 77 for the class menu's weapon sets). **Run the setup again** to install
it: it now also imports every faction's soldiers (your `CodVLegacy.ini` settings are kept).

### Known issues
- Dying in third person still shows GTA's ragdoll, not MW2's death animation.
- The weapon swap (hold F) always replaces the primary, comes without the enemy's ammo, and has no pad button.
- A weapon set's second and third guns picked in the class menu last until the next switch-on (not saved).
- One Man Army has no effect: a class picked mid-life always comes in on the spot.
- On foot with MW2 driving, a car no longer knocks the player down (GTA's ragdoll is kept for death and vehicles).
- Cold-Blooded, Ninja and Scrambler are GTA adaptations; their effect is subtle.

### Added
- Create-a-Class with weapon sets: on a gun's row, the key's three guns show under the slots and Q / E
  (LB / RB) pick which one the menu changes (the first is the class's own and saved; the second and third
  last until the next switch-on); Space / Y raises the gun of the row at once, in both layouts.
- MW2's remaining perks in Create-a-Class, in MW2's order: Bling (the second attachments on the primary and the
  secondary need it), One Man Army (listed; a class picked mid-life always comes in on the spot, as GTA has no respawn rhythm), Cold-Blooded (hostile helicopter and plane crews cannot see you),
  Ninja (the player makes no noise), Scrambler (GTA adaptation: hostiles cannot spot you from beyond 30 m) and
  SitRep (explosives lying within 40 m get a marker over them).
- MW2's Blast Shield as the class's equipment: G / RB puts it on and off (MW2's sounds); on, explosions do 45%
  of their damage (MW2's own perk_blastShield, read from its scripts).
- MW2's Tactical Insertion as the class's equipment: G / RB sets a flare down at your feet, one a life, and the
  next life starts at it (the flare is spent).
- MW2's weapon swap: at a fallen enemy, hold F (keyboard) to take the MW2 gun that matches the one he carried in
  place of the class's primary, bare of attachments, until the player dies (a tap is still the knife; at a
  vehicle F still gets in).
- MW2's factions on the class screen (B): a FACTION row picks the soldier's faction (Task Force 141, Rangers,
  SEALs, Militia, OpFor, Spetsnaz) per class, and his body follows the class's guns as MW2 dresses a player
  (SMG, LMG, sniper, riot; an assault rifle with a shotgun secondary wears the shotgun body), on the class
  screen and in third person. The setup imports every faction's soldiers the zones hold
  (`viewmodels/soldiers.txt`); run it again to get them.
- MW2's third person with MW2's soldier (`ThirdPersonModel`, on by default): GTA's character and its gun are
  hidden and MW2's soldier stands in their place, posed by MW2's third-person animation with the class's gun
  (attachments and camo), drawn with GTA's camera and hidden behind walls, cars and people through GTA's own
  scene depth. Final Stand now leaves no gun on screen, and Copycat's stolen gun comes without the class's
  attachments. The switch between first and third person never shows GTA's character in between (the MW2
  driver keeps the ped hidden for him), and with `ViewmodelLight=2` MW2's gun and soldier are lit from GTA's
  sun's side and darken in the shade of buildings, trees and cars.
  MW2's soldier is placed from MW2's own movement and camera of the same frame (no more sway against the
  camera, sticking to GTA's ground or lagging behind a fall).
  His legs turn as MW2's do: into a diagonal run under a torso still facing the view, and, standing, they stay
  planted while the view turns until it has turned past MW2's swing tolerance (through tag_origin and the back
  controllers, `codv-engine/src/legs.rs`).
- MW2's soldier leans with CODV's lean in third person (MW2's lean controllers on his torso), and carries the
  Riot Shield as MW2 does: on the left arm when it is out, on his back while another gun is.
- Dead or dying in third person, GTA's own body falls in his place (MW2's soldier no longer vanishes with it).
- MW2's soldier casts his own shadow in third person (`SoldierShadow`, on by default): a shadow map of him seen
  from GTA's sun, laid over GTA's own depth, so it falls on any ground (slopes, steps, walls, roofs) with a soft
  edge, and fades in the shade.
- Prone in third person, MW2's soldier lies along the ground's slope (along and across him) instead of level
  over it.
- VerboseLog adds the soldier's animation and rate once a second and what holds the player when he pushes
  without moving.
- MW2's view bob in first person: the eye rises and falls with every step and sways with the stride (larger
  sprinting, smaller crouched, none scoped), and dips on a landing and comes back, as MW2's camera does, so the
  view no longer glides over the ground.
- MW2's Create a Class screen, MW2's own (B, or Back + X on a controller; `ClassKey`, `ClassChord`): MW2's menu
  background, layout, fonts, names and descriptions, with the pictures of your guns, their attachments, your
  equipment, special grenade and perks. Each pick opens MW2's popup with the choices: the guns by group (Assault
  Rifles, SMGs...) with MW2's picture and bars of the one under the cursor, then its attachments, the first and the
  second; the perks with their Pro. Up / Down move, Enter / A / Right pick, Esc / B / Left go back. Your primary
  and secondary with their attachments, the lethal and tactical and the perks left the settings menu, which keeps
  the rest (random guns, weapon sets, ammo, damage...); your saved picks are the same INI keys. **Run the setup
  again** for it: it now also imports MW2's Create a Class art, names and pictures (your settings are kept).
- MW2's perks, one per tier as in MW2's create-a-class, each with its Pro (Create a Class, `Perk1` .. `Perk3`, none by
  default): Marathon (unlimited sprint, faster climbing) or Sleight of Hand (reloads in half the time, faster
  aiming); Lightweight (faster moving, aiming sooner after a sprint); Commando (the knife reaches as far as MW2's
  lunge) or Steady Aim (tighter hip fire, a longer held breath). MW2's own code reads them, with MW2's numbers.
- The Create a Class screen shows MW2's soldier where you stand, holding the gun under the cursor (MW2's own
  model of it) in MW2's stand pose, the world dimmed behind MW2's menu, as in MW2 Remastered (in a vehicle, in
  front of MW2's menu backdrop). "Class screen pose" in the menu (`ClassPose` in the INI) picks who poses: MW2's
  soldier (1, default), your GTA character with GTA's gun (2, on foot only), or nobody (0). Run the setup again
  for the soldier.
- MW2's camouflages for the primary: the Create a Class screen asks for one after the attachments, as MW2 does
  (Woodland, Desert, Arctic, Digital, Urban, Red Tiger, Blue Tiger, Fall), and the gun wears it in your hands and
  on the class screen's soldier, with MW2's own camouflage skins. MW2's paint detail now shows on every gun.
  `Camo` in the INI (`Class2Camo` .. `Class5Camo` for the other classes). Run the setup again.
- The attachment list shows what each attachment does to the gun's bars, in yellow, as MW2 does (the ACOG's range,
  the grip's accuracy, the silencer's lost range ...), from MW2's attachment table.
- The Create a Class screen picks the guns on keys 3 and 5 too, on two rows under the secondary, each class its
  own: the sniper rifle with its attachments and camouflage (as the primary's), the launcher (MW2's launchers are
  in the secondary's list too, as in MW2). The soldier holds the row's gun; the panel's last lines show them.
- MW2's deathstreaks, a slot under the perks on the Create a Class screen: Copycat (4 deaths in a row without a
  kill: the next life with your killer's gun), Painkiller (3: hits land a third as hard for 10 s after the spawn),
  Martyrdom (4: a live grenade dropped where you die), Final Stand (4: the wound that would kill puts you on the
  ground without a weapon, and back up after 20 s). MW2's splash when a life starts with one. Run the setup again.
- Rename your classes: R (or the pad's X) on MW2's list of classes opens GTA's keyboard; `Class1Name`..`Class5Name`
  in the INI.
- The class screen's soldier holds the gun with its attachments (sights, silencer, grenade launcher ...), and an
  akimbo pair in both hands.
- MW2's five custom classes: the Create a Class screen opens on the equipped class; Esc / B there shows MW2's
  list (Custom Class 1 to 5, the class under the cursor pictured on the right), where picking one equips it and
  opens it to edit. Each keeps its own guns, attachments, equipment and perks; your current picks are Custom
  Class 1.
- More of MW2's perks, with MW2's numbers: Scavenger (kills give ammo even with the setting off; Pro: you spawn
  with max ammo), Stopping Power (your bullets do 40% more; Pro: 40% more on vehicles too), Hardline (every
  killstreak one kill sooner) and Danger Close (your grenades, C4, Claymores and Stinger / Javelin missiles do 40%
  more; Pro: the killstreaks' blasts twice as much). GTA's own rockets and the grenade launcher's grenades keep
  their damage.
- MW2's Last Stand (perk 3): a shot that would kill drops you to the ground with your handgun or machine pistol
  (its max ammo) for 10 seconds, crawling, with MW2's splash; any hit then, or the 10 seconds, and it is over.
  Its Pro keeps your equipment in hand. As in MW2, a blast, a fire or a melee hit kills outright. While the perk
  waits, GTA's health bar shows a little more than your health (CODV keeps a reserve under it). **Run the setup
  again** for its sound.

## [0.7.0] - 2026-11-30

Runtime ABI 10, unchanged (new optional exports `cv_mw2_gun_attachments`, `cv_mw2_melee_damage` and
`cv_mw2_shield_hit`; `CvOutput`'s reserved field now marks the akimbo left gun's shots; two new move flags for the
Riot Shield; options 60 to 69 for the killstreak kill counts; an older host leaves them alone). **Run the setup
again** to install it: it now also imports the Riot Shield, both hands' akimbo animations and the shield's hit
effect and sounds (your `CodVLegacy.ini` settings are kept).

### Added
- The Riot Shield, MW2's last missing weapon: pick it as the primary (with weapon sets it sits on 3 with the sniper
  rifles) or get it now and then from random guns. The trigger bashes with it (MW2's damage: two bashes). Held up,
  it stops gunfire while every armed enemy in sight is in front of you; carried on the back with another weapon
  in hand, while they are all behind you. Bullets it stops spark on it with MW2's hit and sound. Run the setup
  again to import it. Third person does not show it yet.
- Akimbo: a gun in each hand, as MW2's dual wield (pistols, machine pistols, SMGs and the Ranger and Model 1887
  shotguns). The attack button (RT, left mouse) fires the left gun and the aim button (LT, right mouse) the right
  one; each has its own magazine, reload, muzzle flash, brass, tracer side and row of rounds on the HUD, and the
  spare rounds are shared. There is no aiming down the sights with a pair, as in MW2. Random guns can now come
  akimbo too. Run the setup again to import both hands' animations.
- Your own kill count for each killstreak (menu Killstreaks, `KillsUav` .. `KillsNuke`, 1 to 50). "Default" keeps
  the spaced counts, or MW2's with them off. It replaces the EMP-only setting (`EmpKills`).
- The flashlight on a controller: Back + Y turns it on and off (`FlashlightChord`).
- Gun height: the gun higher or lower on screen, as MW2's `cg_gun_z` (menu Movement, `GunHeight`, -4 to 4 inches,
  0 by default). It goes back in place as you aim, so the sights still line up; the muzzle flash follows it.
- Gun distance: the gun further away or closer, as MW2's `cg_gun_x` (menu Movement, `GunDistance`, -4 to 6 inches,
  0 by default). Like the height, it goes back in place as you aim.

### Changed
- The Attack Helicopter is GTA's Hunter (its attack helicopter) instead of the Buzzard. On a game without it, or
  when it does not spawn, the Buzzard comes.
- The Precision Airstrike flies GTA's B-11 Strikeforce (an A-10 with a bomb bay) instead of the Lazer. On a game
  without it, or when it does not spawn, the Lazer flies the strike.
- The story mission options sit together in the menu's Game section: "CODV on during story missions" (was
  "Active during missions"), "Killstreaks in story missions" and "Tactical Nuke in story missions too" (were in
  Killstreaks). The INI keys are the same.
- The menu's attachment rows name the gun they go on ("Secondary attachment (Glock 18)") and offer only what that
  gun takes in your MW2, so an attachment can no longer land on a gun without it (an older pick it lacks shows
  "not offered").

### Known issues
- The Riot Shield does not show in third person yet.
- GTA cannot tell where a bullet came from, so the Riot Shield only protects while every armed enemy in sight is
  on its side; with one elsewhere, every shot hurts.

## [0.6.0] - 2026-11-25

Runtime ABI 10, unchanged (the view model frame's first reserved field now names the brass bones; an older host
leaves it alone). **Run the setup again** to install it: it now also imports MW2's shell eject effects and their
models, and reads the current Steam build of MW2 (your `CodVLegacy.ini` settings are kept).

### Added
- MW2's shell casings: every shot throws the gun's brass from its ejection port (its `viewShellEjectEffect`,
  read from your MW2 at setup, with the effect's own models), spinning and falling as MW2's effect has it, until
  it reaches the floor. Menu HUD, `ShellEject` (on by default).
- A flashlight on the gun, CODV's own (MW2's guns have none): H turns it on and off while MW2 drives you
  (`FlashlightKey`; not in a killstreak's camera). Menu HUD, `FlashlightBrightness` (1 to 12, 4 by default).
- The AC-130 and the Chopper Gunner fly a GTA aircraft on their orbit, your view at its gun: the Titan 250 D
  (GTA's AC-130 gunship, its guns on the left, the side facing the centre) and the Hunter (its chin gun),
  banked into the turn. Before, they were the camera alone. On a game without them, the Titan and the Buzzard.
  Killstreaks menu, `GunshipAircraft` (on by default).

### Fixed
- The Key 3 sniper's attachments and camouflage, the Key 5 launcher and the soldier's faction were read as
  killstreak kill counts (their option ids overlapped those) and never applied; they now have their own ids.
- Back in first person after third person, the gun is no longer cut by MW2's soldier's depth test, and it
  now takes GTA's sun light as the soldier does.
- MW2's soldier no longer blinks out while a grenade or a knife is thrown in third person.
- No MW2 sounds with the current Steam build of MW2 (setup said "0 files"), and only part of its muzzle
  flashes: its zones use the x64 layout, which the sound and effect readers did not follow (models and the
  HUD already did). Both layouts now read the same sounds and effects. Run the setup again.
- A reinstall keeps every setting of `CodVLegacy.ini`, whether the menu saved it or you edited it. Before, it
  kept only a fixed list, and some menu options went back to their defaults: field of view, mouse sensitivity,
  invert look, MW2 movement, body pose and the muzzle flash options, among others.

## [0.5.0] - 2026-11-21

Runtime ABI 10, unchanged (the runtime's additions are optional options and requests). **Run the setup again**
to install it: it now also imports MW2's muzzle flash effects, and writes the new options (your `CodVLegacy.ini`
settings are kept).

### Added
- Walk: hold Caps Lock and MW2's player walks instead of running (40% of the run, MW2's own walking scale); on a
  controller the stick pushed part of the way already does. At a walk (slower than 2.6 m/s, aiming down the
  sights too) the steps make no sound. Under MW2's movement Caps Lock no longer triggers
  GTA's special ability.
- MW2's muzzle flash: every shot plays the gun's own view flash from MW2 (its `viewFlashEffect`, read from your
  MW2 at setup) at the barrel's tip, with MW2's flares, star spikes, glow and smoke, its atlas animation and
  blend, and the silencer's own smaller flash at the silencer's tip. Its light flashes on the world around you
  through GTA's lights. Menu HUD, `MuzzleFlash` (on by default) and `MuzzleFlashStrength` (0.1 to 1.5; 1.0 is
  MW2's own, 0.6 by default). Needs the MW2 import run again
  (INSTALL.bat), which now also writes the effects (`viewmodels/fx`).
- Next to a vehicle, hold F to get in (a tap is still the knife; before, the mode had to be switched off).
- Doors open under MW2's movement: walk into one and it swings away from you (through GTA's door system), and
  shuts again once you are past. They were walls before (GTA's doors swing when the ped's body pushes them; under
  MW2 the ped is placed, not pushed), except the few the game registers. A door the game locked (a mission's)
  stays shut and solid. The log names each door it opens.
- GTA's shops under MW2's movement: in one (Ammu-Nation, clothes, barber, tattoo, masks: an interior with the
  shop's radar icon near, or GTA's shop script running, as in a story mission that hides the icons), hold E a
  moment (D-pad right on a controller) and GTA has the player (its camera and body; the ped stands still
  meanwhile), so GTA offers its "press E" and a tap of E uses it. CODV takes the player back once GTA gives it
  back (the shop closed), as soon as the player moves, or when nothing was offered within 2.5 s. Elsewhere E
  held is only the lean. GTA offered none of them before: its scripts look for its own camera and a ped it
  moves. Not at a care package (E held opens it), nor on a controller while a killstreak waits. The log notes
  each hand-over.
- Killstreaks in story missions, as an option (Killstreaks menu, `KillstreaksInMissions=1`; off by default): the
  kills count and the killstreaks can be called in during a mission, as a real risk (a strike that kills the
  mission's allies or targets fails it). The Tactical Nuke there too with `NukeInMissions=1` (off: it waits
  for free roam). A death there ends the streak; a cutscene, a character switch or a fade ends the one
  running.
- The CODV menu shows the mod's version in its header's corner.
- A mission log for debugging story missions: during a mission or a cutscene, `CodVLegacy.log` notes what changes
  for the player as it happens (a cutscene, control taken and back, a screen fade, a character switch, a
  checkpoint teleport, a weapon or vehicle the mission gives, the wanted level, CODV's state and why it keeps
  its hands off), with a full line at the mission's start and every 30 s, and who killed the player. Free roam
  stays quiet.

### Fixed
- Franklin's sniper nest in Three's Company: the mission holds him there (attached to a prop) behind GTA's own
  scope, and CODV took him: he fell, GTA had him standing again, over and over, and MW2's gun and HUD showed
  inside GTA's scope. A player held on foot by a mission (attached to something) is GTA's now; CODV takes him
  back once the mission lets go. After a character switch, or the player placed far off at once, CODV also
  waits for GTA to settle him (not in the air, the collision around him loaded, a second standing still; 8 s
  at most). As a last resort, two quick falls back to the same spot leave the player to GTA until he walks
  3 m off or 6 s have passed.
- In a story mission MW2 starts on the slot matching the GTA weapon the mission gave (after a character switch
  or a new weapon while CODV's hands were off): a sniper rifle on the sniper (3), a launcher on the launcher
  (5), a pistol on the secondary (2); anything else keeps MW2's.
- A death with the mode off (a failed story mission, say) showed MW2's "Round Over" once the mode came on, and
  counted in the kill counter's deaths. A death counts now as a kill does: the mode on, and no story mission
  unless killstreaks count there.
- On a controller D-pad right (GTA's context action) is GTA's again under MW2's movement, unless a killstreak
  waits to be called in; it was taken whenever the lean was on (the lean is the keyboard's).

### Changed
- A vehicle is GTA's alone: its camera, HUD, body and weapons from the walk to the door until you are out again
  (MW2's player, gun and magazine wait for the way out). MW2's gun and HUD no longer stay on screen in the seat,
  and GTA's first-person vehicle camera is no longer forced. MW2 takes the player back once GTA's exit
  animation is over, the camera eases into the eye, and the gun comes on screen when it is there. Getting out
  no longer starts a ladder try (it left MW2's gun and HUD frozen over GTA's exit animation for up to three
  seconds), and the vehicle just left is solid again (the player walked through it).

## [0.4.0] - 2026-11-13

Runtime ABI 10, unchanged (the runtime's additions are optional options, flags and requests). **Run the setup
again** to install it: it now imports MW2's underbarrel weapons too (your `CodVLegacy.ini` settings are kept).

### Added
- MW2's attachments (menu Weapons, `Mw2PrimaryAttach` / `Mw2PrimaryAttach2` / `Mw2SecondaryAttach` /
  `Mw2SecondaryAttach2`): two per gun, as MW2 offers them (red dot, holographic, ACOG, thermal, silencer, FMJ,
  extended mags, heartbeat sensor, grenade launcher, shotgun, rapid fire, grip, akimbo, tactical knife). The gun
  becomes MW2's own variant with them, imported from your copy: the parts on the gun, its numbers (the silencer's
  shorter range, the extended mags) and its sounds. A gun without an attachment (or that pair) keeps the closest
  variant it has. Akimbo shows one gun for now.
- The sights' reticles: the red dot's dot, the holographic's ring and the ACOG's chevron are drawn as light on the
  gun as MW2 draws them (unlit, MW2's red for the red dot and the holographic, still visible against a bright
  sky); the built-in red dots (the TAR-21's) too.
- The thermal scope goes thermal: scoped through it, GTA's thermal view is on (off again as the scope goes; a
  killstreak's camera keeps its own).
- The heartbeat sensor works: its screen on the gun shows the ground ahead as MW2's does (you at the bottom, 40 m
  ahead at the top, range rings), and every 3 s a sweep runs up it and shows the hostiles there as red dots
  (police after you, anyone fighting you), fading until the next sweep.
- The underbarrel grenade launcher and shotgun: X (D-pad down) switches to them and back as MW2 does (its switch
  animations and times), each with its own rounds (the launcher's grenades go off as GTA's grenade launcher's,
  the shotgun fires MW2's pellets).
- Random guns (`RandomLoadout`, weapon sets) come with random attachments: each gun is one of MW2's variants of
  it, bare now and then, mostly with one or two attachments (not akimbo yet).

### Changed
- The menu's guns and attachments hold whenever random guns (`RandomLoadout`) is off, weapon sets included: they
  lead keys 1 and 2 (the other guns of each key are rolled, with random attachments). Turning random guns off in
  the menu puts them on at once.

### Fixed
- Attachment variants that sound as their base gun (a red dot or ACOG M4, for one) were silent: MW2's zones leave
  their sounds to the base gun's, which the import does not follow. The runtime now takes them from the base gun
  (from `<gun>_silencer_mp` for a silenced variant).

## [0.3.1] - 2026-11-10

Runtime ABI 10, unchanged. Run the setup again to install it (your `CodVLegacy.ini` settings are kept).

### Added
- Tracers (menu Weapons, `Tracers`): MW2's bullet tracers, a short bright streak racing from the gun to where
  the shot struck (from the muzzle's side of the view from the hip, just under the centre aiming down the
  sights), on about one shot in five like MW2, and on every round of the AC-130, the Chopper Gunner, the
  Attack Helicopter and the Sentry Gun (longer, hotter). Off, MW2's (the default) or every shot.

### Changed
- The minimap turns with where you look under MW2's movement, like MW2's radar (menu HUD, `MinimapFollowsView`):
  it followed GTA's camera, which CODV's view no longer matches, so up on the map was not always ahead. GTA's
  own minimap in a vehicle, in a killstreak's camera, or with the option off.
- The release carries its own Python (python.org's embeddable one, in `python\`): setup downloads nothing.

### Fixed
- Windows Defender flagged the 0.3.0 zip as `Trojan:Script/Sabsik.FL.A!ml` (a false positive of its
  machine-learning heuristic) and blocked the setup, which closed at once. The setup no longer downloads Python, the
  pattern the heuristic took for a trojan.

## [0.3.0] - 2026-11-05

Runtime ABI 10, unchanged (the runtime's additions are optional exports, options and flags). Run the setup
again: it imports the new equipment's animations and icons from your MW2.

### Added
- Lethal on G / RB (menu Weapons, `Lethal`), with MW2's throw animation and HUD icon: the frag, the Semtex
  (sticks to what it hits, cars and people too, and goes off 2 s later), the C4 (sticks where it lands; key 6
  or a double tap of reload sets them all off, even from a vehicle), the Claymore (put down ahead of you; goes
  off when a hostile walks into its lasers) or the throwing knife (kills in one hit, silently). "Grenades
  carried" (`Frags`) sets how many; Scavenger gives one back.
- Tactical on T / D-pad left (menu Weapons, `Tactical`), two carried, with MW2's animation and icon: the
  flashbang (hostiles who see it cower, blinded; your screen goes white if you look at it), the stun (shorter)
  or the smoke (a cloud for about 16 s).
- Damage (menu Weapons, `Damage`): CODV's bullets do x1.5 MW2's damage to people by default (GTA's people,
  with armour and limb hits, took more shots than MW2's players); MW2's numbers or x2 to choose.
- Gun lighting (menu HUD, `ViewmodelLight`): the hands and gun follow the light around you (a dark alley, a
  night street, a tunnel), the time of day only, or fixed daylight.
- Gun over radar (menu HUD, `GunOverRadar`): under GTA's minimap the gun fades to a faint ghost by default, so
  the map stays readable; drawn over it, or hidden, to choose.
- Locked Stinger and Javelin missiles fly with a sound, loud at the launcher and fading as they fly off.
- Ladders by holding C: standing still right at a ladder and facing it.
- "JUGGERNAUT DOWN" shows over the score bar once his death's cinematic is over.
- The log names what holds the player still (a vehicle, a person, an object or a map triangle).
- Runtime (optional exports): `cv_mw2_text`, `cv_mw2_scorebar`, `cv_mw2_board_notice`, `cv_mw2_blocked_why`,
  `cv_alias_loop`, `cv_alias_level`; options `CV_OPT_LETHAL`, `CV_OPT_TACTICAL`; `CV_GRENADE_LANDED` and
  `CV_MW2_SMOKE`.

### Changed
- Police Juggernauts come far less often at five stars: after one joins, the next waits 1:30 to 2:30 at
  least; up to three can still be up at once, but over minutes.
- After a Tactical Nuke's blast no police are sent for 30 s, and no Juggernaut joins: a head start while the
  stars run out.

### Fixed
- An invisible wall tens of metres wide around some props (a park sprinkler).
- Invisible walls where a person lies or crawls on the ground.

### Known issues
- GTA's phone shows under MW2's HUD and gun.

## [0.2.0] - 2026-10-30

Runtime ABI 10, unchanged (the runtime's additions are an optional export and optional flags).

### Added
- Reload while sprinting (menu Movement, `ReloadSprint`, on by default): a sprint no longer waits for the
  reload; the reload goes on at a slightly slower sprint, and the gun comes up for the sprint once it ends.
  A reload pressed mid-sprint reloads on the run. Off: the sprint waits for the reload, as in 0.1.0.
  Runtime option 46 (`CV_OPT_RELOAD_SPRINT`); ABI 10 unchanged.
- Sprint and aim, the last pressed wins while both are held (MW2 walked with neither): sprinting, an aim
  press aims, and the held sprint is back when the aim is let go; aiming, a sprint press sprints, and the
  held aim is back when the sprint is let go (or ends).
- The Tactical Nuke can kill the player too, with their vehicle (menu Killstreaks, `NukeKillsPlayer`;
  MW2's rule). Off by default: CODV spares the player, as in 0.1.0.
- The Tactical Nuke starts the streak over (MW2 ends the match on it): its blast's kills count, then, once
  it is over, the count goes back to zero and the rewards still held are cleared. Nothing else can be called
  in while it is inbound. Runtime: `CV_STREAK_NUKE_OVER` (an optional flag); ABI 10 unchanged.
- Rounds: each run a Tactical Nuke ends is a round. The score bar shows "Round N" in small under the kill count, one
  more after every nuke. Switching the mode off starts again at Round 1.
- Police Juggernauts (Free Roam; menu Game, `PoliceJuggernauts`, on by default): at four stars a Juggernaut
  may join the police (one at a time), at five up to three at once; every one still alive counts, one
  left far behind too, so a long chase never piles them up. After one dies the next waits 45 s, 1:15 or 1:45 at least (at random),
  and none comes while the stars flash (the police searching). Heavy armour and a heavy machine gun in bursts (a loose aim), slow, 1500
  health, no ragdoll and no head shot kill; a bigger orange dot on the radar. His entrance plays in three
  cuts (4 s, with a pose picked at random: a knuckle crunch, a slow clap, a taunt, a salute, a flex, a
  bouncer's stance) and his death in
  slow motion around him, with a letterbox; the player is frozen and
  cannot be hurt meanwhile (`JuggernautCinematics`, on by default). The menu's "Test: spawn a Juggernaut"
  puts one ahead of the player, cinematics included.
- A new look for the CODV menu: the CODV mark on black with the green rule, a bar with where you are and
  the position in the list, short setting names with the value on the right (ON in green, the selected row
  in green with < > around its value), each section's size, a scroll bar, a line of help for the selected
  setting, and the controls for the keyboard or the pad. Tests are actions now ("Test: spawn a
  Juggernaut" no longer shows On / Off).
- The Juggernaut now and then (30%) skips the pose and just comes on, gun up.
- The Juggernaut's entrance plays without words; his death shows "JUGGERNAUT DOWN" in MW2's own killstreak
  splash, with its fonts and glow (GTA's text only with MW2's HUD off). Runtime: `cv_mw2_splash` (an
  optional export) and `CV_HUD_CINEMATIC`; ABI 10 unchanged.
- A rare Juggernaut (1%) carries a minigun instead, sprayed even looser; the menu
  has a test for him too.

### Fixed
- Opening the CODV menu no longer hands the player back to GTA: CODV stays on (view, gun, HUD) and the
  player stands still while the keys drive the menu.
- Kills while a camera has the view count again: the Juggernaut dying in his cinematic, and anything killed
  from a killstreak's view (Predator, AC-130, Chopper Gunner). A view longer than 2 s made the next scan skip
  the deaths in it. Who counts is unchanged: hostile people only, never civilians or animals.
- Invisible obstacles: a loose object GTA lets people walk through (a dropped weapon, debris after an
  explosion) was a solid box under MW2 movement; it is passable now, as in GTA. Vehicles always keep their
  collision, and an object whose collision cannot be read keeps its box.
- Invisible walls where a breakable prop stood: a fence blown apart by a frag or a rocket still blocked the
  player (and was mantled) where it had been; a broken prop is passable now, its pieces on the ground
  as before.
- Animals no longer count as hostile kills (a mountain lion or a dog going for the player added to the
  streak and showed on the UAV).
- A weapon switch mid-reload waits no more: the reload is cancelled and the other gun comes up at once
  (MW2's rule; a reload cut short before its add point puts no rounds in). GTA's own reload task is no
  longer started on the character under MW2.

### Known issues
- Now and then a rifle-armed NPC (SWAT, soldiers) fires a burst at a minigun's rate. This is a GTA V bug in
  two of its NPC rifle fire animations, not CODV's.

## [0.1.0] - 2026-10-26

First public release. Runtime ABI 10.

### Movement
- MW2's player movement (`movement_iw4`) drives the GTA player in Story Mode: run, sprint, jump, crouch, prone
  and mantle, with MW2's eye height, field of view and camera.
- GTA's loaded collision becomes the MW2 world, read live (credit Sol4ra, via SK8V); vehicles, props and peds
  collide with their own GTA bounds.
- CODV's additions: slide, dive, auto vault, high climb, lean (Q / E), a sprint meter that refills 30% faster
  than MW2's, lighter fall damage, MW2's footstep and landing sounds.
- GTA's ladders and parachute hand the player to GTA with MW2's view and HUD kept.
- A real-time debug overlay (`Debug=1` or the menu) shows what the movement meets.

### Weapons
- The setup imports MW2's multiplayer weapons from the player's own copy; `weapon_iw4` runs fire, aim down
  sights, spread, view kick, reloads, swaps and melee with MW2's numbers and hit locations.
- Weapon sets (`WeaponSets=1`, default): three different random guns behind each number key, rolled anew at
  each switch-on: key 1 primaries, key 2 secondaries, key 3 sniper rifles, key 5 launchers. The same key
  again takes the group's next gun; every gun keeps its own rounds. `WeaponSets=0`: one gun per key.
- The knife is on F (every press, sprinting too) and ends with the gun's quick raise, as in MW2. F never
  enters a vehicle while MW2 drives; GTA's own enter key is off in the mode.
- MW2's frag on G / RB: pin, cook, throw and cook-off, with MW2's bounce rules.
- Launchers: the Stinger locks on aircraft up to 2500 m, the Javelin on ground vehicles with its top attack.
  A locked Stinger or Javelin flies CODV's own missile (about 3 km, MW2's proximity fuse; `Mw2Missiles=1`);
  the RPG-7, the AT4 and unlocked shots fire GTA's rocket.
- The RPG-7 shows its rocket while loaded and gets it back during the reload (after the setup imports MW2 again).
- Shooting from a vehicle's seat with MW2's HUD and gun; GTA's arms hidden in first person.

### View, sound and HUD
- MW2's first-person view models (hands and gun) posed by iw4L's animation code, with MW2's bob, sway and kick.
- MW2's character animation retargeted onto the GTA ped (third person and other cameras).
- MW2's weapon sounds inside GTA's audio engine (SK8V's bridge), with MW2's alias rules.
- MW2's HUD: compass, crosshair, sniper scope, weapon bar, hit marker, damage direction, grenade indicator,
  kill feedback and blood.
- The view model and HUD hide under GTA's pause menu, its warning screens and while the game window is in
  the background.

### Killstreaks
- All ten of MW2's killstreaks for hostile kills: UAV, Care Package, Predator Missile, Sentry Gun, Precision
  Airstrike, Attack Helicopter, AC-130, Chopper Gunner, EMP and the Tactical Nuke, with MW2's splashes,
  overlays and sounds. Key 4 / D-pad right calls in the top reward.
- All ten in play by default (`AllKillstreaks=1`), on spaced kill counts (`SpacedKillstreaks=1`): UAV 3, Care
  Package 6, Predator Missile 9, Sentry Gun 12, Precision Airstrike 15, Attack Helicopter 18, AC-130 22,
  Chopper Gunner 26, EMP 30, Tactical Nuke 35. Off: MW2's three picks and kill counts.
- The streak counts per life; unused rewards are lost on death (`KeepKillstreaksOnDeath=0`).
- The Tactical Nuke leaves a long aftermath (orange sky, smoke, empty streets) without killing the player or
  ending anything.
- Never in story missions, never raising the wanted level.

### Setup
- `CODV Setup.cmd` opens CODV's setup window: it finds GTA V (Steam, Rockstar Games Launcher, Epic) and MW2
  (Steam), imports MW2 from the player's own copy with a progress bar and installs next to `GTA5.exe`.
  `INSTALL.bat` does the same from source.
- The release carries `THIRD-PARTY-NOTICES.txt` (every Rust crate in the shipped binaries with its license)
  and `SHA256SUMS.txt`.

### Known issues
- Small hitches remain in some movement cases (car corners, low fences); tuning continues.
- CODV's own missiles have no in-flight sound yet.
- GTA V Enhanced and GTA Online are not supported.

[Unreleased]: https://github.com/PurpleDarkO/CODV/compare/v0.9.0...HEAD
[0.9.0]: https://github.com/PurpleDarkO/CODV/compare/v0.8.0...v0.9.0
[0.8.0]: https://github.com/PurpleDarkO/CODV/compare/v0.7.0...v0.8.0
[0.7.0]: https://github.com/PurpleDarkO/CODV/compare/v0.6.0...v0.7.0
[0.6.0]: https://github.com/PurpleDarkO/CODV/compare/v0.5.0...v0.6.0
[0.5.0]: https://github.com/PurpleDarkO/CODV/compare/v0.4.0...v0.5.0
[0.4.0]: https://github.com/PurpleDarkO/CODV/compare/v0.3.1...v0.4.0
[0.3.1]: https://github.com/PurpleDarkO/CODV/compare/v0.3.0...v0.3.1
[0.3.0]: https://github.com/PurpleDarkO/CODV/compare/v0.2.0...v0.3.0
[0.2.0]: https://github.com/PurpleDarkO/CODV/compare/v0.1.0...v0.2.0
[0.1.0]: https://github.com/PurpleDarkO/CODV/releases/tag/v0.1.0
