//! Modern Warfare 2's weapons behind the runtime's gunplay ABI: the table the
//! setup imported from the player's own MW2 (`<data>/mw2/weapons.json`) and
//! CODV's settings for it (`<data>/mw2.json`: loadout, the GTA weapon each
//! MW2 weapon borrows for its impacts and model until F4/F5, damage scale).
//! While MW2 movement drives the player, `cv_mw2_step` ticks the weapon
//! after pmove and `cv_step` / `cv_report_hits` answer from it instead of
//! the interim gunplay.
use crate::{CV_HIT_HEAD, CV_HIT_PED, CV_MAX_SHOTS, copy_str};
use crate::{
    CV_HUD_HEADSHOT, CV_HUD_KILL, CV_OUT_ACTIVE, CV_OUT_EQUIP, CV_OUT_MELEE, CV_OUT_RELOAD, CV_OUT_SILENCED, CvHit,
    CvOutput, CvShot,
};
use codv_core::json::{self, Value};
use codv_engine::arms::{Arsenal, Gun, GunFrame, Gunner};
use codv_engine::units::METRES_PER_UNIT;
use std::path::Path;

/// CODV's own defaults for MW2 (data/mw2.json), used when the installed copy is missing.
const DEFAULT_CONFIG: &str = include_str!("../../../data/mw2.json");

/// codv_core::State values for CvOutput::state.
const STATE_READY: u32 = 1;
const STATE_FIRING: u32 = 2;
const STATE_RELOADING: u32 = 3;
const STATE_RAISING: u32 = 4;
const STATE_DROPPING: u32 = 5;
const STATE_MELEE: u32 = 6;
const STATE_SPRINTING: u32 = 7;
/// MW2 hit locations used when the host names none.
const HITLOC_HEAD: usize = 2;
const HITLOC_TORSO_UPPER: usize = 4;

/// The base guns CODV offers in the menu (MW2 multiplayer names without
/// attachments), in MW2's class order: assault rifles, SMGs, LMGs, snipers,
/// shotguns, machine pistols, handguns.
pub const MENU_GUNS: &[&str] = &[
    "m4",
    "famas",
    "scar",
    "tavor",
    "fal",
    "m16",
    "masada",
    "fn2000",
    "ak47",
    "mp5k",
    "ump45",
    "kriss",
    "p90",
    "uzi",
    "sa80",
    "rpd",
    "mg4",
    "aug",
    "m240",
    "cheytac",
    "barrett",
    "wa2000",
    "m21",
    "spas12",
    "aa12",
    "striker",
    "ranger",
    "m1014",
    "model1887",
    "pp2000",
    "glock",
    "beretta393",
    "tmp",
    "usp",
    "coltanaconda",
    "beretta",
    "deserteagle",
    "deserteaglegold",
    // MW2's Riot Shield, a primary: after the guns (MENU_RANDOM_END); random picks bring it now and then
    // among the sniper rifles (SHIELD_ODDS).
    "riotshield",
];
/// The end of the MENU_GUNS random guns come from (the Riot Shield after it).
pub const MENU_RANDOM_END: usize = 38;
/// Random guns: one roll in this many brings MW2's Riot Shield, in place of one of the sniper rifles (key 3).
pub const SHIELD_ODDS: u32 = 4;
/// MW2's attachments, as its multiplayer weapon names spell them, in the menu's order
/// (CV_OPT_MW2_ATTACH_*: 0 none, then 1.. these). A gun with attachments is its own weapon in MW2:
/// the base name, the attachments in alphabetical order, "_mp" (m4_acog_heartbeat_mp), with its own
/// numbers, sounds and the same view model showing the attachments' parts (hide_tags).
pub const ATTACHMENTS: &[&str] = &[
    "reflex",
    "eotech",
    "acog",
    "thermal",
    "silencer",
    "fmj",
    "xmags",
    "heartbeat",
    "gl",
    "shotgun",
    "rof",
    "grip",
    "akimbo",
    "tactical",
];

/// MW2's weapon name for `base` with `parts` (any order; empties and repeats left out).
pub fn variant_name(base: &str, parts: &[&str]) -> String {
    let mut p: Vec<&str> = parts.iter().copied().filter(|s| !s.is_empty()).collect();
    p.sort_unstable();
    p.dedup();
    if p.is_empty() { format!("{base}_mp") } else { format!("{base}_{}_mp", p.join("_")) }
}

/// The attachments in MW2 weapon `name` of gun `base` (none for the bare gun; None: not a variant of it, or
/// a part that is no attachment).
pub fn attachment_parts<'a>(base: &str, name: &'a str) -> Option<Vec<&'a str>> {
    let rest = name.strip_prefix(base)?.strip_suffix("_mp")?;
    if rest.is_empty() {
        return Some(Vec::new());
    }
    let parts: Vec<&str> = rest.strip_prefix('_')?.split('_').collect();
    parts.iter().all(|p| ATTACHMENTS.contains(p)).then_some(parts)
}

/// Whether MW2 weapon `name` is an akimbo pair (a gun in each hand).
pub fn is_akimbo(name: &str) -> bool {
    name.split('_').any(|p| p == "akimbo")
}

/// How a random gun comes, as a roll of 0..100: bare below this, one attachment below the next, else two
/// (the most a gun takes in MW2).
const RANDOM_BARE: u32 = 15;
const RANDOM_ONE: u32 = 55;

/// A random gun's variant from `variants` (weapon id, attachment count): the bare gun, one attachment or
/// two (RANDOM_BARE, RANDOM_ONE), the next fewer when the gun has none with that many.
fn pick_variant(rng: &mut u32, variants: &[(u32, usize)]) -> Option<u32> {
    let roll = xorshift(rng) % 100;
    let want = if roll < RANDOM_BARE {
        0
    } else if roll < RANDOM_ONE {
        1
    } else {
        2
    };
    for count in (0..=want).rev() {
        let pool: Vec<u32> = variants.iter().filter(|v| v.1 == count).map(|v| v.0).collect();
        if !pool.is_empty() {
            return Some(pick(rng, &pool));
        }
    }
    None
}

/// A gun's base name: m4 for m4_acog_heartbeat_mp.
pub fn base_name(name: &str) -> &str {
    name.split('_').next().unwrap_or(name)
}

/// How many of MENU_GUNS are primaries (assault rifles to snipers); the rest
/// (shotguns, machine pistols, handguns) are MW2's secondaries.
pub const MENU_PRIMARIES: usize = 23;
/// Where MW2's sniper rifles start in MENU_GUNS (cheytac .. m21): the third slot's pool; the
/// random primary comes from the guns before them (assault rifles, SMGs, LMGs).
pub const MENU_SNIPERS: usize = 19;
/// Where MW2's machine pistols and handguns start in MENU_GUNS (the shotguns come before them, from
/// MENU_PRIMARIES on). The machine pistols' start only the tests check (the pools need no split there).
#[cfg(test)]
pub const MENU_MACHINE_PISTOLS: usize = 29;
pub const MENU_HANDGUNS: usize = 33;
/// Where the SMGs and the LMGs start (the assault rifles come first).
const MENU_SMGS: usize = 9;
const MENU_LMGS: usize = 14;
/// The most frags a found-guns run carries.
pub const FOUND_FRAGS: i32 = 2;

/// Whether a MENU_GUNS base name is one of MW2's primaries (key 1: assault rifles, SMGs, LMGs, sniper rifles);
/// the others are secondaries (key 2: shotguns, machine pistols, handguns).
pub fn is_primary(base: &str) -> bool {
    base == "riotshield" || MENU_GUNS.iter().position(|&b| b == base).is_some_and(|i| i < MENU_PRIMARIES)
}

/// MW2's weapon class (statsTable's `weapon_*`) of a MENU_GUNS base name, from its place in MW2's class order.
pub fn weapon_class(base: &str) -> &'static str {
    if base == "riotshield" {
        return "weapon_riot";
    }
    match MENU_GUNS.iter().position(|&b| b == base) {
        Some(i) if i < MENU_SMGS => "weapon_assault",
        Some(i) if i < MENU_LMGS => "weapon_smg",
        Some(i) if i < MENU_SNIPERS => "weapon_lmg",
        Some(i) if i < MENU_PRIMARIES => "weapon_sniper",
        Some(i) if i < MENU_MACHINE_PISTOLS_AT => "weapon_shotgun",
        Some(i) if i < MENU_HANDGUNS => "weapon_machine_pistol",
        Some(_) => "weapon_pistol",
        None => "",
    }
}
/// Where the machine pistols start (MENU_MACHINE_PISTOLS, for weapon_class).
const MENU_MACHINE_PISTOLS_AT: usize = 29;

/// A found-guns run (CV_SUPPLY_SCARCE until CV_OPT_SCARCE goes off): the loadout is what the player found, not
/// what the options ask for. Holds what the options had set, put back when the run ends, and the grenades
/// carried across a pause.
struct Found {
    loadout: Vec<u32>,
    sets: bool,
    set_len: [usize; SETS],
    frags: i32,
    tacticals: i32,
    /// The last gun found (its base, as the menu has it), for the host's notice.
    last: Option<u32>,
}

/// MW2's launchers (RPG-7, AT4, Stinger, Javelin, Thumper): the fourth slot's pool (key 5).
pub const MENU_LAUNCHERS: &[&str] = &["rpg", "at4", "stinger", "javelin", "m79"];
/// CODV's weapon sets (CV_OPT_WEAPON_SETS): up to this many guns behind each number key.
pub const SET_SIZE: usize = 3;
/// The number keys' groups (keys 1, 2, 3 and 5): primaries, secondaries, snipers, launchers.
pub const SETS: usize = 4;
/// The snipers' group (key 3), where a Riot Shield picked as the primary goes with weapon sets.
const SET_SNIPERS: usize = 2;
/// The thrown grenade on MW2's frag button by default.
pub const FRAG: &str = "frag_grenade_mp";
/// What the frag button can carry (CV_OPT_LETHAL's index): MW2's frag, or the Semtex, the C4 or the
/// Claymore (codv_engine::arms::EQUIPMENT), each thrown with its own animation.
/// The last two, MW2's Tactical Insertion and Blast Shield (their Create-a-Class names, _class.gsc), are the
/// host's: never carried as a grenade (set_lethal refuses them).
pub const LETHALS: [&str; 7] = [
    FRAG,
    "semtex_mp",
    "c4_mp",
    "claymore_mp",
    "throwingknife_mp",
    "specialty_tacticalinsertion",
    "specialty_blastshield",
];
/// The HUD's label for each.
const LETHAL_LABELS: [&str; 7] = ["FRAG", "SEMTEX", "C4", "CLAYMORE", "KNIFE", "TAC INSERT", "BLAST SHIELD"];
/// MW2's special grenades on the smoke button (CV_OPT_TACTICAL's index - 1; 0: none).
pub use codv_engine::arms::TACTICALS;
/// How many special grenades are carried (MW2's two flashbangs or stuns; the smoke too, CODV's).
pub const TACTICAL_COUNT: i32 = 2;

/// Weapon requests beyond MW2's (CvMoveInput::weapon_request, number keys):
/// the knife (melee on the trigger) and the frag in hand (thrown on the trigger).
pub const REQUEST_KNIFE: u32 = 0x100;
pub const REQUEST_GRENADE: u32 = 0x101;
/// MW2's switch to the held gun's underbarrel weapon (the grenade launcher, the shotgun) and back.
pub const REQUEST_ALTERNATE: u32 = 0x102;
/// Retail button bits (playerstate_iw4::buttons).
const BUTTON_ATTACK: u32 = 0x1;
const BUTTON_MELEE: u32 = 0x4;
const BUTTON_ADS: u32 = 0x800;
const BUTTON_FRAG: u32 = 0x4000;
const BUTTON_THROW: u32 = 0x80000;
/// MW2's weapon type of the Riot Shield (weapon_iw4::WEAPTYPE_SHIELD).
const WEAPTYPE_SHIELD: i32 = 3;
/// MW2's weapon class of the sidearms (weapon_iw4's WEAPCLASS_PISTOL): the handguns and machine pistols.
const WEAPCLASS_PISTOL: i32 = 5;

/// What the trigger does (CS-style number keys): the gun, the knife, the frag.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Hand {
    #[default]
    Gun,
    Knife,
    Grenade,
}

fn xorshift(state: &mut u32) -> u32 {
    let mut x = *state;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    *state = x.max(1);
    x
}

/// MW2's Riot Shield among the menu's guns (None: the player's MW2 has none).
fn at_shield(menu: &[u32], arsenal: &Arsenal) -> Option<u32> {
    menu.iter().copied().find(|&id| arsenal.gun(id).is_some_and(|g| g.facts.weap_type == WEAPTYPE_SHIELD))
}

fn pick(rng: &mut u32, list: &[u32]) -> u32 {
    list[(xorshift(rng) as usize) % list.len()]
}

/// Up to `n` different picks from `list`, in random order.
fn pick_n(rng: &mut u32, list: &[u32], n: usize) -> Vec<u32> {
    let mut pool = list.to_vec();
    let mut out = Vec::new();
    while out.len() < n && !pool.is_empty() {
        let i = (xorshift(rng) as usize) % pool.len();
        out.push(pool.swap_remove(i));
    }
    out
}

/// GTA's joaat (atStringHash).
pub fn joaat(s: &str) -> u32 {
    let mut h: u32 = 0;
    for c in s.bytes() {
        let c = c.to_ascii_lowercase();
        h = h.wrapping_add(u32::from(c));
        h = h.wrapping_add(h << 10);
        h ^= h >> 6;
    }
    h = h.wrapping_add(h << 3);
    h ^= h >> 11;
    h.wrapping_add(h << 15)
}

/// "WEAPON_M4_CARBINE" -> "M4 CARBINE".
pub fn label(display: &str, name: &str) -> String {
    let base = if display.is_empty() { name.trim_end_matches("_mp") } else { display.trim_start_matches("WEAPON_") };
    base.replace('_', " ").to_uppercase()
}

/// The rounds carried: each weapon's (id, clip, stock), and the frags.
type KeptAmmo = (Vec<(u32, i32, i32)>, i32);

pub struct Arms {
    pub arsenal: Arsenal,
    /// The imported table (viewmodel names and placement facts per weapon).
    pub table: codv_mw2data::table::Table,
    pub gunner: Option<Gunner>,
    /// The rounds carried when the mode last stopped (restored for the same guns).
    kept: Option<KeptAmmo>,
    loadout: Vec<u32>,
    /// Per weapon id - 1: the GTA weapon it borrows.
    gta: Vec<u32>,
    labels: Vec<String>,
    pub damage_scale: f32,
    /// Spare rounds times this (AmmoScale; MW2 is 1) and frags carried.
    pub ammo_scale: f32,
    /// MW2's Bandolier (Scavenger Pro, CV_OPT_PERK1): the guns spawn with their max ammo.
    bandolier: bool,
    pub frags: i32,
    /// LETHALS' index on the frag button (CV_OPT_LETHAL).
    pub lethal: usize,
    /// The smoke button's special grenade (CV_OPT_TACTICAL: 0 none, 1.. TACTICALS).
    pub tactical: usize,
    /// Weapon ids of MENU_GUNS the player's MW2 has (the menu's list).
    pub menu: Vec<u32>,
    /// The knife or the frag on the trigger (number keys 1 / 4).
    pub hand: Hand,
    /// xorshift state for random loadouts.
    rng: u32,
    /// The attachments asked for, primary [0] and secondary [1], two each (0 none, 1.. ATTACHMENTS).
    attach: [[usize; 2]; 3],
    /// The primary's camouflage (0 none, 1.. codv_mw2data::viewmodels::CAMOS; MW2's secondaries have none).
    pub camo: usize,
    /// Key 3's sniper rifle's camouflage.
    pub sniper_camo: usize,
    /// MW2's Riot Shield is the primary picked (with weapon sets it leads key 3; it takes no attachment).
    shield_picked: bool,
    /// CODV's weapon sets: the loadout is SETS groups back to back (`set_len` guns each), a number
    /// key takes its group's last gun and, pressed again, the group's next one.
    pub sets: bool,
    /// CODV's reload while sprinting (CV_OPT_RELOAD_SPRINT), handed to the gunner each tick.
    pub reload_sprint: bool,
    set_len: [usize; SETS],
    /// The loadout index asked for last, and each group's last one.
    selected: usize,
    set_last: [usize; SETS],
    /// Weapon sets: which of each key's guns the class menu edits, per slot (0 primary, 1 secondary, 2 key 3,
    /// 3 key 5; 0 the key's first, the class's own; CV_OPT_SET_EDIT).
    pub edit_pos: [usize; 4],
    /// A loadout index to raise at the next step (CV_OPT_APPLY_NOW).
    raise: Option<usize>,
    /// For the log: what the last apply-now did (taken by the runtime after the step).
    pub raise_note: Option<String>,
    /// Table row index by weapon name (the HUD's per-weapon facts).
    rows: std::collections::HashMap<String, usize>,
    /// The weapon the view shows after the last tick (the grenade mid-throw).
    pub shown: u32,
    /// The last tick, for the next `encode` (taken once).
    pub last: Option<GunFrame>,
    /// The last tick, kept for MW2's HUD (clip, stock, frags, weapon state).
    pub latest: GunFrame,
    /// Peds hit and killed so far (MW2's hit marker starts on each change).
    pub hits: u32,
    pub kills: u32,
    equipped: u32,
    reload_total: i32,
    hitmarker: f32,
    kill: bool,
    headshot: bool,
    /// One line about what was loaded (the menu's status).
    pub summary: String,
    /// A found-guns run is on (scarce_start .. scarce_end).
    found: Option<Found>,
}

impl Arms {
    /// The imported table and CODV's settings under `root`; None (logged)
    /// when the setup imported no MW2.
    pub fn load(root: Option<&Path>, log: &dyn Fn(&str)) -> Option<Arms> {
        let root = root?;
        let path = root.join("mw2").join("weapons.json");
        let text = std::fs::read_to_string(&path).ok()?;
        let mut table = match codv_mw2data::table::from_json(&text) {
            Ok(t) => t,
            Err(e) => {
                log(&format!("mw2: {} unreadable ({e}); interim gunplay", path.display()));
                return None;
            }
        };
        // Attachment variants that sound as their gun: the sounds MW2's zones leave to the base.
        let filled = codv_mw2data::table::fill_variant_sounds(&mut table);
        if filled > 0 {
            log(&format!("mw2: {filled} attachment variant sounds taken from their base guns"));
        }
        let config_text = std::fs::read_to_string(root.join("mw2.json")).unwrap_or_else(|_| DEFAULT_CONFIG.to_owned());
        let config = json::parse(&config_text).or_else(|_| json::parse(DEFAULT_CONFIG)).ok()?;
        let (arsenal, refused) = Arsenal::from_table(&table);
        if arsenal.is_empty() {
            log("mw2: the imported table holds no usable guns; interim gunplay");
            return None;
        }
        let by_base = config.get("gta_by_base").and_then(Value::as_object).unwrap_or(&[]);
        let by_class = config.get("gta_by_class").and_then(Value::as_object).unwrap_or(&[]);
        let find = |list: &[(String, Value)], key: &str| {
            list.iter().find(|(k, _)| k == key).and_then(|(_, v)| v.as_str()).map(joaat)
        };
        // An underbarrel weapon borrows its class's GTA weapon (the grenade launcher, a shotgun), not its gun's.
        let gta = arsenal
            .guns()
            .iter()
            .enumerate()
            .map(|(i, g)| {
                let base = g.name.split('_').next().unwrap_or("");
                let class = || find(by_class, &g.facts.weap_class.to_string());
                if arsenal.is_underbarrel(i as u32 + 1) {
                    class().or_else(|| find(by_base, base))
                } else {
                    find(by_base, base).or_else(class)
                }
                .unwrap_or_else(|| joaat("weapon_carbinerifle"))
            })
            .collect();
        let labels = arsenal.guns().iter().map(|g| label(&g.display_name, &g.name)).collect();
        let mut loadout: Vec<u32> = config
            .get("loadout")
            .and_then(Value::as_array)
            .unwrap_or(&[])
            .iter()
            .filter_map(|v| v.as_str().and_then(|n| arsenal.id(n)))
            .collect();
        if loadout.is_empty() {
            loadout = ["m4_mp", "usp_mp"].iter().filter_map(|n| arsenal.id(n)).collect();
        }
        if loadout.is_empty() {
            loadout.push(1);
        }
        let mut rng = std::time::SystemTime::now()
            .duration_since(std::time::UNIX_EPOCH)
            .map_or(0x9E37_79B9, |d| d.subsec_nanos() ^ d.as_secs() as u32)
            | 1;
        // Slot 3 (key 3): always one of MW2's sniper rifles, picked at random.
        let snipers: Vec<u32> =
            MENU_GUNS[MENU_SNIPERS..MENU_PRIMARIES].iter().filter_map(|b| arsenal.id(&format!("{b}_mp"))).collect();
        if loadout.len() < 3 && !snipers.is_empty() {
            while loadout.len() < 2 {
                loadout.push(loadout[0]);
            }
            loadout.push(snipers[(xorshift(&mut rng) as usize) % snipers.len()]);
        }
        // Slot 4 (key 5): always one of MW2's launchers, picked at random.
        let launchers: Vec<u32> = MENU_LAUNCHERS.iter().filter_map(|b| arsenal.id(&format!("{b}_mp"))).collect();
        if loadout.len() == 3 && !launchers.is_empty() {
            loadout.push(launchers[(xorshift(&mut rng) as usize) % launchers.len()]);
        }
        let damage_scale = config.get("damage_scale").and_then(Value::as_f64).unwrap_or(1.0).clamp(0.1, 10.0) as f32;
        let ammo_scale = config.get("ammo_scale").and_then(Value::as_f64).unwrap_or(3.0).clamp(0.0, 20.0) as f32;
        let frags = config.get("frags").and_then(Value::as_f64).unwrap_or(2.0).clamp(0.0, 20.0) as i32;
        // The menu: the base guns, then the launchers (key 5's; MW2's secondaries too).
        let menu: Vec<u32> =
            MENU_GUNS.iter().chain(MENU_LAUNCHERS).filter_map(|b| arsenal.id(&format!("{b}_mp"))).collect();
        let names: Vec<&str> = loadout.iter().filter_map(|&id| arsenal.gun(id)).map(|g| g.name.as_str()).collect();
        let summary = format!(
            "mw2: {} guns from {} ({} refused); loadout {}; damage x{damage_scale}; spare rounds x{ammo_scale}; {frags} {}; {} guns in the menu",
            arsenal.len(),
            table.source,
            refused.len(),
            names.join(" / "),
            if arsenal.offhand_id(FRAG).is_some() { "frags" } else { "frags (none imported)" },
            menu.len()
        );
        log(&summary);
        let rows = table.weapons.iter().enumerate().map(|(i, r)| (r.name.clone(), i)).collect();
        Some(Arms {
            arsenal,
            table,
            gunner: None,
            kept: None,
            loadout,
            gta,
            labels,
            damage_scale,
            ammo_scale,
            bandolier: false,
            frags,
            lethal: 0,
            tactical: 0,
            menu,
            hand: Hand::Gun,
            rows,
            shown: 0,
            latest: GunFrame::default(),
            hits: 0,
            kills: 0,
            rng,
            attach: [[0; 2]; 3],
            camo: 0,
            sniper_camo: 0,
            shield_picked: false,
            sets: false,
            reload_sprint: false,
            set_len: [0; SETS],
            selected: 0,
            set_last: [0; SETS],
            edit_pos: [0; 4],
            raise: None,
            raise_note: None,
            last: None,
            equipped: 0,
            reload_total: 0,
            hitmarker: 0.0,
            kill: false,
            headshot: false,
            summary,
            found: None,
        })
    }

    /// The gunner, created with the loadout the first time it is needed.
    pub fn gunner(&mut self) -> &mut Gunner {
        if self.gunner.is_none() {
            let mut g = Gunner::new(&self.arsenal, &self.loadout)
                .with_bandolier(self.bandolier)
                .with_reserve_scale(&self.arsenal, self.ammo_scale);
            let kept = self.kept.take();
            g = match self.found.as_ref() {
                // A found-guns run: only what was found. Anew (a new life), each gun has its magazine and one
                // spare and there are no grenades.
                Some(f) => {
                    let (frags, tacticals) = if kept.is_some() { (f.frags, f.tacticals) } else { (0, 0) };
                    g.scarce(&self.arsenal);
                    g.with_frags(&self.arsenal, self.lethal_name(), frags).with_tacticals(
                        &self.arsenal,
                        self.tactical_name(),
                        tacticals,
                    )
                }
                None => g.with_frags(&self.arsenal, self.lethal_name(), self.frags).with_tacticals(
                    &self.arsenal,
                    self.tactical_name(),
                    TACTICAL_COUNT,
                ),
            };
            // Back after a pause, a menu or a cutscene: the rounds the player had.
            if let Some((ammo, frags)) = kept {
                g.restore_ammo(&ammo, frags);
            }
            self.gunner = Some(g);
            self.equipped = 0;
            self.selected = 0;
            self.set_last = [0; SETS];
        }
        self.gunner.as_mut().unwrap()
    }

    /// Before pmove: a weapon request (0 none, 1 next, 2 + n slot n) and the
    /// held weapon's facts into the player's context.
    pub fn before_step(&mut self, player: &mut codv_engine::Mw2Player, request: u32) {
        self.gunner();
        // The menu's apply-now: the edited gun up at once (as a number key would raise it).
        if let Some(i) = self.raise.take() {
            self.selected = i;
            if let Some(s) = self.set_of(i) {
                self.set_last[s] = i - self.set_start(s);
            }
            self.hand = Hand::Gun;
            let ids = self.gunner.as_mut().map(|g| {
                g.select(i);
                (g.wanted(), g.held())
            });
            if let Some((want, held)) = ids {
                let name = |id: u32| self.arsenal.gun(id).map_or_else(|| "nothing".to_owned(), |g| g.name.clone());
                self.raise_note = Some(format!(
                    "mw2: apply now: place {i} -> {} (holding {}, request {request})",
                    name(want),
                    name(held)
                ));
            }
        }
        let pick = match request {
            n if self.sets && (2..REQUEST_KNIFE).contains(&n) => self.set_pick((n - 2) as usize),
            1 if self.sets => {
                let len = self.loadout.len().max(1);
                Some((self.selected + 1) % len)
            }
            _ => None,
        };
        if let Some(i) = pick {
            self.selected = i;
            if let Some(s) = self.set_of(i) {
                self.set_last[s] = i - self.set_start(s);
            }
        }
        let (Some(g), arsenal) = (self.gunner.as_mut(), &self.arsenal) else { return };
        match request {
            0 => {}
            REQUEST_KNIFE => self.hand = Hand::Knife,
            // The frag in hand only while there is one (and not mid-throw).
            REQUEST_GRENADE if g.frags() > 0 => self.hand = Hand::Grenade,
            REQUEST_GRENADE => {}
            REQUEST_ALTERNATE => {
                self.hand = Hand::Gun;
                g.switch_alternate();
            }
            _ if pick.is_some() => {
                self.hand = Hand::Gun;
                g.select(self.selected)
            }
            1 => {
                self.hand = Hand::Gun;
                g.cycle()
            }
            // A number key with an empty group: nothing changes.
            _ if self.sets => {}
            n => {
                self.hand = Hand::Gun;
                g.select((n - 2) as usize)
            }
        }
        g.reload_sprint = self.reload_sprint;
        g.arm(player, arsenal);
    }

    /// The underbarrel switch just asked for, for the log: from what to what, or why nothing.
    pub fn alternate_note(&self) -> String {
        let name = |id: u32| self.arsenal.gun(id).map_or_else(|| "nothing".to_owned(), |g| g.name.clone());
        let Some(g) = self.gunner.as_ref() else { return "mw2: underbarrel: no gunner".into() };
        let held = g.held();
        let want = g.wanted();
        if want != held {
            format!("mw2: underbarrel: {} -> {}", name(held), name(want))
        } else {
            format!("mw2: underbarrel: {} has none (the grenade launcher or the shotgun attachment)", name(held))
        }
    }

    /// Every gun of the loadout by name, in order (tests).
    #[cfg(test)]
    pub fn flat_names(&self) -> Vec<String> {
        self.loadout.iter().filter_map(|&id| self.arsenal.gun(id)).map(|g| g.name.clone()).collect()
    }

    /// The gun last asked for by name (weapon sets' tests).
    #[cfg(test)]
    pub fn selected_name(&self) -> String {
        self.loadout
            .get(self.selected)
            .and_then(|&id| self.arsenal.gun(id))
            .map_or_else(String::new, |g| g.name.clone())
    }

    /// The loadout place the class menu edits for slot `slot` (weapon sets: its group's gun at `edit_pos`).
    fn edit_place(&self, slot: usize) -> usize {
        if !self.sets {
            return slot;
        }
        let len = self.set_len.get(slot).copied().unwrap_or(0);
        let pos = self.edit_pos.get(slot).copied().unwrap_or(0);
        self.set_start(slot) + pos.min(len.saturating_sub(1))
    }

    /// Weapon sets: the gun at place `pos` of slot `slot`'s key as the menu's (menu gun index, attachment values
    /// 1.. ATTACHMENTS or 0); None without one.
    /// One gun per key: place 0 is the key's gun (random guns included).
    pub fn set_gun(&self, slot: usize, pos: usize) -> Option<(usize, [usize; 2])> {
        let at = if self.sets {
            if pos >= self.set_len.get(slot).copied().unwrap_or(0) {
                return None;
            }
            self.set_start(slot) + pos
        } else if pos == 0 && slot < 4 {
            slot
        } else {
            return None;
        };
        let id = *self.loadout.get(at)?;
        let name = &self.arsenal.gun(id)?.name;
        let base = base_name(name);
        let index = self.menu.iter().position(|&m| self.arsenal.gun(m).is_some_and(|g| base_name(&g.name) == base))?;
        let mut values = [0; 2];
        for (k, part) in attachment_parts(base, name).unwrap_or_default().into_iter().take(2).enumerate() {
            values[k] = ATTACHMENTS.iter().position(|a| *a == part).map_or(0, |i| i + 1);
        }
        Some((index, values))
    }

    /// The menu's apply-now: the gun the class menu edits for `slot` (0..3, keys 1, 2, 3, 5) raised now.
    /// The gun's name, None when there is none to raise.
    pub fn raise_slot(&mut self, slot: usize) -> Option<String> {
        if self.found.is_some() || (self.sets && self.set_len.get(slot).is_none_or(|&l| l == 0)) {
            return None;
        }
        let at = self.edit_place(slot);
        let id = *self.loadout.get(at)?;
        self.raise = Some(at);
        self.arsenal.gun(id).map(|g| g.name.clone())
    }

    /// Where group `s` starts in the loadout (weapon sets).
    fn set_start(&self, s: usize) -> usize {
        self.set_len[..s.min(SETS)].iter().sum()
    }

    /// The group of loadout index `i` (weapon sets).
    fn set_of(&self, i: usize) -> Option<usize> {
        let mut start = 0;
        for (s, &len) in self.set_len.iter().enumerate() {
            if i < start + len {
                return Some(s);
            }
            start += len;
        }
        None
    }

    /// A number key with weapon sets: its group's last gun, or the group's next one when the
    /// last pick was already in it (None: an empty group).
    fn set_pick(&self, s: usize) -> Option<usize> {
        let len = *self.set_len.get(s)?;
        if len == 0 {
            return None;
        }
        let start = self.set_start(s);
        let k = if self.set_of(self.selected) == Some(s) {
            (self.selected - start + 1) % len
        } else {
            self.set_last[s] % len
        };
        Some(start + k)
    }

    /// Weapon sets on or off: a new random loadout in the layout asked for (names, as randomize).
    pub fn set_sets(&mut self, on: bool) -> Option<Vec<String>> {
        if self.sets == on || self.found.is_some() {
            return None;
        }
        self.sets = on;
        self.randomize()
    }

    /// Whether weapon `id` is MW2's Riot Shield.
    fn is_shield(&self, id: u32) -> bool {
        self.arsenal.gun(id).is_some_and(|g| g.facts.weap_type == WEAPTYPE_SHIELD)
    }

    /// Where MW2's Riot Shield is (mw2::CV_MOVE_SHIELD_*): up in front while it is the gun in hand, on the
    /// back while it is carried and something else is in hand (the knife, a grenade, another gun); 0 without
    /// one.
    pub fn shield_flags(&self) -> u32 {
        if self.hand == Hand::Gun && self.is_shield(self.shown) {
            crate::mw2::CV_MOVE_SHIELD_FRONT
        } else if self.loadout.iter().any(|&id| self.is_shield(id)) {
            crate::mw2::CV_MOVE_SHIELD_BACK
        } else {
            0
        }
    }

    /// The player's buttons as the weapon takes them: with the knife the
    /// trigger is MW2's melee, with the frag in hand it is the frag button
    /// (hold to cook, release to throw); neither aims down sights. An akimbo
    /// pair does not aim down sights either (MW2's dual wield has no sights):
    /// the aim button is MW2's throw button there, the right gun's trigger
    /// (the attack button fires the left one).
    pub fn map_buttons(&self, buttons: u32) -> u32 {
        let attack = buttons & BUTTON_ATTACK != 0;
        let rest = buttons & !(BUTTON_ATTACK | BUTTON_ADS);
        match self.hand {
            Hand::Gun if self.arsenal.gun(self.shown).is_some_and(|g| is_akimbo(&g.name)) => {
                (buttons & !BUTTON_ADS) | if buttons & BUTTON_ADS != 0 { BUTTON_THROW } else { 0 }
            }
            Hand::Gun => buttons,
            Hand::Knife => rest | if attack { BUTTON_MELEE } else { 0 },
            Hand::Grenade => rest | if attack { BUTTON_FRAG } else { 0 },
        }
    }

    /// After pmove: one tick of the weapon; kept for the next `encode`.
    pub fn after_step(
        &mut self,
        player: &mut codv_engine::Mw2Player,
        msec: u32,
        buttons: u32,
        moves: (i32, i32),
    ) -> [f32; 2] {
        self.gunner();
        let (Some(g), arsenal) = (self.gunner.as_mut(), &self.arsenal) else { return [0.0; 2] };
        g.set_moves(moves.0, moves.1);
        let frame = g.step(player, arsenal, msec, buttons);
        // The frag thrown (or gone off, or none left): the gun is back on the trigger.
        if self.hand == Hand::Grenade
            && frame.offhand_view.is_none()
            && (frame.thrown.is_some() || frame.cooked_off.is_some() || frame.frags == 0)
        {
            self.hand = Hand::Gun;
        }
        let kick = frame.kick;
        self.shown = frame.offhand_view.unwrap_or(frame.weapon);
        self.latest = frame.clone();
        self.last = Some(frame);
        kick
    }

    /// Loadout slot `slot` (0 primary, 1 secondary) becomes the menu's gun
    /// `index`; the player gets a fresh loadout (the new gun is raised).
    /// Gun `id` (any variant) with slot `slot`'s attachments: both when the player's MW2 has that pair,
    /// else the first alone, else the second alone, else the bare gun (as MW2 itself offers them).
    fn dressed(&self, slot: usize, id: u32) -> u32 {
        let Some(gun) = self.arsenal.gun(id) else { return id };
        let base = base_name(&gun.name).to_owned();
        let part = |k: usize| {
            self.attach
                .get(slot)
                .and_then(|a| a.get(k))
                .copied()
                .filter(|&v| v > 0)
                .and_then(|v| ATTACHMENTS.get(v - 1))
                .copied()
                .unwrap_or("")
        };
        let (a, b) = (part(0), part(1));
        for parts in [[a, b], [a, ""], ["", b], ["", ""]] {
            if let Some(found) = self.arsenal.id(&variant_name(&base, &parts)) {
                return found;
            }
        }
        id
    }

    /// Attachment `which` (0, 1) of slot `slot` (0 primary, 1 secondary, 2 key 3's sniper rifle) to `value` (0 none, 1..
    /// ATTACHMENTS): the slot's gun becomes its MW2 variant with them. The gun's name now, None when
    /// the arguments are out of range or the slot is empty.
    pub fn set_attachment(&mut self, slot: usize, which: usize, value: usize) -> Option<String> {
        if slot > 2 || which > 1 || value > ATTACHMENTS.len() {
            return None;
        }
        if self.found.is_some() {
            // A found-guns run: a gun comes as it was found.
            let id = *self.loadout.first()?;
            return self.arsenal.gun(id).map(|g| g.name.clone());
        }
        if slot == 0 && self.shield_picked {
            // MW2's Riot Shield takes no attachment; with weapon sets key 1's gun is not the pick.
            self.attach[slot][which] = value;
            return self
                .menu
                .iter()
                .find(|&&id| self.is_shield(id))
                .and_then(|&id| self.arsenal.gun(id))
                .map(|g| g.name.clone());
        }
        let at = self.edit_place(slot);
        if self.attach[slot][which] == value {
            // Unchanged (the options applied again): the gun keeps what it has, a random gun its random
            // attachments.
            let id = *self.loadout.get(at)?;
            return self.arsenal.gun(id).map(|g| g.name.clone());
        }
        self.attach[slot][which] = value;
        if self.sets && self.set_len[slot] == 0 {
            return None;
        }
        let at = self.edit_place(slot);
        let current = *self.loadout.get(at)?;
        let id = self.dressed(slot, current);
        if id != current {
            self.loadout[at] = id;
            self.fresh();
        }
        self.arsenal.gun(id).map(|g| g.name.clone())
    }

    /// The attachments menu gun `index` takes on its own in the player's MW2: bit `k` for ATTACHMENTS[k - 1]
    /// (`base_attachment_mp` imported); 0 for no such gun.
    /// With `with` (1.. ATTACHMENTS) already on it: the second attachments MW2 pairs with it (the variant
    /// `base_a_b_mp` exists, as MW2's attachment combos allow: no two sights, no grenade launcher with a grip).
    pub fn menu_attachments(&self, index: usize, with: usize) -> u32 {
        let Some(gun) = self.menu.get(index).and_then(|&id| self.arsenal.gun(id)) else { return 0 };
        let base = base_name(&gun.name);
        let first = with.checked_sub(1).and_then(|k| ATTACHMENTS.get(k)).copied().unwrap_or("");
        let mut mask = 0u32;
        for (k, &a) in ATTACHMENTS.iter().enumerate() {
            if a != first && self.arsenal.id(&variant_name(base, &[first, a])).is_some() {
                mask |= 1 << (k + 1);
            }
        }
        mask
    }

    /// A random gun's attachments (random guns, weapon sets): a random pick of the variants the player's MW2
    /// has of it (pick_variant; akimbo pairs too). The menu's attachments are for chosen
    /// guns: the host leaves them out with random guns.
    fn random_dress(&mut self, id: u32) -> u32 {
        let Some(gun) = self.arsenal.gun(id) else { return id };
        let base = base_name(&gun.name).to_owned();
        let variants: Vec<(u32, usize)> = self
            .arsenal
            .guns()
            .iter()
            .filter(|g| base_name(&g.name) == base)
            .filter_map(|g| {
                let parts = attachment_parts(&base, &g.name)?;
                if parts.len() > 2 {
                    return None;
                }
                Some((self.arsenal.id(&g.name)?, parts.len()))
            })
            .collect();
        pick_variant(&mut self.rng, &variants).unwrap_or(id)
    }

    pub fn set_slot(&mut self, slot: usize, index: usize) -> bool {
        if self.found.is_some() {
            return true; // a found-guns run: the guns are the ones found
        }
        let Some(&id) = self.menu.get(index) else { return false };
        let id = if slot < 3 { self.dressed(slot, id) } else { id };
        if slot == 0 {
            self.shield_picked = self.is_shield(id);
        }
        if self.sets {
            // Weapon sets: the gun leads its group (swapped in when the group already has it). MW2's Riot
            // Shield picked as the primary leads key 3, with the sniper rifles: key 1 keeps its gun to shoot.
            let group = if slot == 0 && self.shield_picked { SET_SNIPERS } else { slot };
            if self.set_len.get(group).is_none_or(|&l| l == 0) {
                return false;
            }
            // A gun picked again: a shield left leading key 3 gives its place back to a sniper rifle.
            let mut changed = slot == 0 && !self.shield_picked && self.shield_off_snipers();
            // The gun the menu edits: the key's first (the class's), or the one picked with CV_OPT_SET_EDIT.
            let at = if group == slot { self.edit_place(group) } else { self.set_start(group) };
            if self.loadout[at] != id {
                if let Some(j) = self.loadout.iter().position(|&x| x == id) {
                    self.loadout.swap(at, j);
                } else {
                    self.loadout[at] = id;
                }
                changed = true;
            }
            if changed {
                self.fresh();
            }
            return true;
        }
        while self.loadout.len() <= slot {
            self.loadout.push(id);
        }
        if self.loadout[slot] == id {
            return true;
        }
        self.loadout[slot] = id;
        self.fresh();
        true
    }

    /// One random roll in SHIELD_ODDS (none when there are no `places`): which of `places` the Riot Shield
    /// takes.
    fn shield_roll(&mut self, places: usize) -> Option<usize> {
        if places == 0 || pick(&mut self.rng, &(0..SHIELD_ODDS).collect::<Vec<_>>()) != 0 {
            return None;
        }
        Some(pick(&mut self.rng, &(0..places as u32).collect::<Vec<_>>()) as usize)
    }

    /// Weapon sets: a Riot Shield in key 3's group becomes a random sniper rifle the loadout does not carry
    /// yet. Whether one did.
    fn shield_off_snipers(&mut self) -> bool {
        let Some(&len) = self.set_len.get(SET_SNIPERS) else { return false };
        let start = self.set_start(SET_SNIPERS);
        let snipers = self.menu_pool(MENU_SNIPERS..MENU_PRIMARIES);
        let mut changed = false;
        for at in start..start + len {
            if !self.loadout.get(at).is_some_and(|&id| self.is_shield(id)) {
                continue;
            }
            let free: Vec<u32> = snipers.iter().copied().filter(|id| !self.loadout.contains(id)).collect();
            let Some(id) = (!free.is_empty()).then(|| pick(&mut self.rng, &free)) else { continue };
            self.loadout[at] = id;
            changed = true;
        }
        changed
    }

    /// A random primary (assault rifle, SMG or LMG, never a sniper), a
    /// random secondary (shotgun, machine pistol, handgun), a random sniper
    /// rifle for slot 3 and a random launcher for slot 4 from the player's MW2,
    /// not the same set as now; a fresh loadout. Returns the names.
    pub fn randomize(&mut self) -> Option<Vec<String>> {
        if self.found.is_some() {
            return None; // a found-guns run: the guns are the ones found
        }
        let pool = |range: std::ops::Range<usize>| -> Vec<u32> {
            MENU_GUNS[range].iter().filter_map(|b| self.arsenal.id(&format!("{b}_mp"))).collect()
        };
        let (primaries, secondaries, snipers) =
            (pool(0..MENU_SNIPERS), pool(MENU_PRIMARIES..MENU_RANDOM_END), pool(MENU_SNIPERS..MENU_PRIMARIES));
        let launchers: Vec<u32> = MENU_LAUNCHERS.iter().filter_map(|b| self.arsenal.id(&format!("{b}_mp"))).collect();
        if primaries.is_empty() || secondaries.is_empty() {
            return None;
        }
        let before = self.loadout.clone();
        if self.sets {
            // Weapon sets: up to SET_SIZE different guns per group, a new roll each time.
            let pools = [&primaries, &secondaries, &snipers, &launchers];
            let mut loadout = Vec::new();
            for _ in 0..5 {
                loadout.clear();
                for (s, pool) in pools.iter().enumerate() {
                    let group = pick_n(&mut self.rng, pool, SET_SIZE);
                    self.set_len[s] = group.len();
                    loadout.extend(group);
                }
                if loadout != before {
                    break;
                }
            }
            // Each gun with random attachments (MW2's variants).
            for id in loadout.iter_mut() {
                *id = self.random_dress(*id);
            }
            // Now and then the Riot Shield among the sniper rifles (key 3).
            let start = self.set_len[..SET_SNIPERS].iter().sum::<usize>();
            if let Some(at) = self.shield_roll(self.set_len[SET_SNIPERS]) {
                loadout[start + at] = at_shield(&self.menu, &self.arsenal).unwrap_or(loadout[start + at]);
            }
            self.loadout = loadout;
            self.fresh();
            return Some(self.all_names());
        }
        self.set_len = [0; SETS];
        let roll = |rng: &mut u32| {
            let mut l = vec![pick(rng, &primaries), pick(rng, &secondaries)];
            if !snipers.is_empty() {
                l.push(pick(rng, &snipers));
                if !launchers.is_empty() {
                    l.push(pick(rng, &launchers));
                }
            }
            l
        };
        let mut loadout = roll(&mut self.rng);
        for _ in 0..4 {
            if loadout != before {
                break;
            }
            loadout = roll(&mut self.rng);
        }
        // Each gun with its attachments (MW2's variants; the launcher has none).
        for id in loadout.iter_mut() {
            *id = self.random_dress(*id);
        }
        // Now and then the Riot Shield in the sniper rifle's place (key 3).
        if loadout.len() > SET_SNIPERS
            && self.shield_roll(1).is_some()
            && let Some(id) = at_shield(&self.menu, &self.arsenal)
        {
            loadout[SET_SNIPERS] = id;
        }
        self.loadout = loadout;
        self.fresh();
        Some(self.loadout_names().to_vec())
    }

    /// Every gun of the loadout by name, the weapon sets' groups split by " | ".
    pub fn all_names(&self) -> Vec<String> {
        let name = |id: &u32| self.arsenal.gun(*id).map_or_else(String::new, |g| g.name.clone());
        if !self.sets {
            return self.loadout.iter().map(name).collect();
        }
        let mut out = Vec::new();
        for s in 0..SETS {
            let start = self.set_start(s);
            let group: Vec<String> = self.loadout[start..start + self.set_len[s]].iter().map(name).collect();
            out.push(group.join(", "));
        }
        out
    }

    /// The imported row of a gun or grenade.
    pub fn row(&self, id: u32) -> Option<&codv_mw2data::table::Row> {
        let name = &self.arsenal.any(id)?.name;
        self.rows.get(name).and_then(|&i| self.table.weapons.get(i))
    }

    /// The camouflage gun `id` wears: the primary's or key 3's sniper rifle's (their loadout places), none on any
    /// other gun.
    pub fn camo_for(&self, id: u32) -> usize {
        if self.found.is_some() {
            return 0;
        }
        let place = |slot: usize| if self.sets { self.set_start(slot) } else { slot };
        if self.loadout.get(place(0)) == Some(&id) {
            self.camo
        } else if self.loadout.get(place(2)) == Some(&id) {
            self.sniper_camo
        } else {
            0
        }
    }

    /// The loadout's gun names: primary, secondary, sniper, launcher ("" none); with weapon
    /// sets, each group's first gun.
    pub fn loadout_names(&self) -> [String; 4] {
        let name = |i: usize| {
            if self.sets && self.set_len[i] == 0 {
                return String::new();
            }
            let i = if self.sets { self.set_start(i) } else { i };
            self.loadout.get(i).and_then(|&id| self.arsenal.gun(id)).map_or_else(String::new, |g| g.name.clone())
        };
        [name(0), name(1), name(2), name(3)]
    }

    /// The GTA weapons standing in for the loadout's guns (no repeats, 0s left out): the host
    /// gives them and keeps their models loaded, so a switch never waits for GTA's streaming.
    pub fn ready_gta_hashes(&self) -> Vec<u32> {
        let mut out = Vec::new();
        // The guns' underbarrel weapons too (the grenade launcher's GTA stand-in).
        let alts: Vec<u32> = self.loadout.iter().filter_map(|&id| self.arsenal.alternate(id)).collect();
        for &id in self.loadout.iter().chain(&alts) {
            let h = self.gta_hash(id);
            if h != 0 && !out.contains(&h) {
                out.push(h);
            }
        }
        out
    }

    /// The loadout's guns and the frag: what the player can hold next (their
    /// view models and sounds are read ahead of the mode).
    pub fn ready_set(&self) -> Vec<&Gun> {
        let frag = self.arsenal.offhand_id(self.lethal_name()).and_then(|id| self.arsenal.any(id));
        let tactical = self.arsenal.offhand_id(self.tactical_name()).and_then(|id| self.arsenal.any(id));
        let alts =
            self.loadout.iter().filter_map(|&id| self.arsenal.alternate(id)).filter_map(|id| self.arsenal.gun(id));
        self.loadout.iter().filter_map(|&id| self.arsenal.gun(id)).chain(alts).chain(frag).chain(tactical).collect()
    }

    /// The frag button's grenade by name: LETHALS[lethal] when the player's MW2 import has it, else the frag.
    pub fn lethal_name(&self) -> &'static str {
        let want = LETHALS[self.lethal.min(LETHALS.len() - 1)];
        if self.arsenal.offhand_id(want).is_some() { want } else { FRAG }
    }

    /// The smoke button's special grenade by name ("": none).
    pub fn tactical_name(&self) -> &'static str {
        self.tactical.checked_sub(1).and_then(|i| TACTICALS.get(i)).copied().unwrap_or("")
    }

    /// The smoke button's special grenade (0 none, 1.. TACTICALS), a full count of it from now on. False
    /// when the player's MW2 import lacks it.
    pub fn set_tactical(&mut self, index: usize) -> bool {
        let name = match index.checked_sub(1) {
            None => "",
            Some(i) => match TACTICALS.get(i) {
                Some(&n) if self.arsenal.offhand_id(n).is_some() => n,
                _ => return false,
            },
        };
        self.tactical = index;
        if let Some(g) = self.gunner.take() {
            // A found-guns run: as many as were found, no more.
            let count = if self.found.is_some() { g.tacticals().1 } else { TACTICAL_COUNT };
            self.gunner = Some(g.with_tacticals(&self.arsenal, name, count));
        }
        true
    }

    /// The frag button's grenade (LETHALS' index), carried at the frag count from now on. False when the
    /// player's MW2 import lacks it (the frag stays).
    pub fn set_lethal(&mut self, index: usize) -> bool {
        let Some(&name) = LETHALS.get(index) else { return false };
        if name.starts_with("specialty_") || self.arsenal.offhand_id(name).is_none() {
            return false;
        }
        self.lethal = index;
        if let Some(g) = self.gunner.take() {
            let count = if self.found.is_some() { g.frags() } else { self.frags };
            self.gunner = Some(g.with_frags(&self.arsenal, name, count));
        }
        true
    }

    /// New spare-round scale or frag count (from the next fresh loadout on).
    pub fn set_supplies(&mut self, ammo_scale: Option<f32>, frags: Option<i32>) {
        if let Some(a) = ammo_scale {
            self.ammo_scale = a.clamp(0.0, 20.0);
        }
        if let Some(f) = frags {
            self.frags = f.clamp(0, 20);
        }
        // Applied at once: the carried guns get the new reserve, the frags their count (not in a found-guns
        // run: nothing is given there).
        if self.found.is_some() {
            return;
        }
        if let Some(g) = self.gunner.take() {
            let held = g.loadout().to_vec();
            if held == self.loadout {
                let lethal = self.lethal_name();
                self.gunner = Some(g.with_reserve_scale(&self.arsenal, self.ammo_scale).with_frags(
                    &self.arsenal,
                    lethal,
                    self.frags,
                ));
            }
        }
    }

    /// MW2's Last Stand (_damage.gsc PlayerLastStand): the sidearm carried in hand with its max ammo (the
    /// switch takes MW2's drop and raise). False without one: the gun in hand stays.
    pub fn last_stand_sidearm(&mut self) -> bool {
        self.gunner();
        let arsenal = &self.arsenal;
        let Some(i) =
            self.loadout.iter().position(|&id| arsenal.gun(id).is_some_and(|g| g.facts.weap_class == WEAPCLASS_PISTOL))
        else {
            return false;
        };
        self.hand = Hand::Gun;
        self.selected = i;
        if let Some(g) = self.gunner.as_mut() {
            g.select(i);
            g.give_max_ammo(&self.arsenal, i);
        }
        true
    }

    /// MW2's Bandolier (Scavenger Pro) picked or dropped: the guns spawn with their max ammo; picked, the
    /// carried guns top up now.
    pub fn set_bandolier(&mut self, on: bool) {
        if self.bandolier == on {
            return;
        }
        self.bandolier = on;
        if let Some(g) = self.gunner.as_mut() {
            g.set_bandolier(&self.arsenal, on);
        }
    }

    /// A care package's ammo (_airdrop.gsc ammoCrateThink: refillAmmo): every carried gun full
    /// again and the frags back to their count. False before the first tick.
    pub fn refill(&mut self) -> bool {
        // Between ticks (a new life, before the mode drives again): the next gunner starts full.
        if self.gunner.is_none() && self.kept.take().is_some() {
            return true;
        }
        let Some(mut g) = self.gunner.take() else { return false };
        g.refill(&self.arsenal);
        if g.frags() < self.frags {
            g = g.with_frags(&self.arsenal, self.lethal_name(), self.frags);
        }
        if g.tacticals().1 < TACTICAL_COUNT {
            g = g.with_tacticals(&self.arsenal, self.tactical_name(), TACTICAL_COUNT);
        }
        self.gunner = Some(g);
        true
    }

    /// MW2's Scavenger on a hostile kill: a magazine more for every carried gun, a frag more.
    /// False before the first tick.
    pub fn scavenge(&mut self) -> bool {
        let Some(g) = self.gunner.as_mut() else { return false };
        g.scavenge(&self.arsenal, self.frags);
        true
    }

    /// The pool of MENU_GUNS `range` the player's MW2 has.
    fn menu_pool(&self, range: std::ops::Range<usize>) -> Vec<u32> {
        MENU_GUNS[range].iter().filter_map(|b| self.arsenal.id(&format!("{b}_mp"))).collect()
    }

    /// The start of a found-guns run (CV_SUPPLY_SCARCE): one handgun picked at random (with its random
    /// attachments, as a random loadout's), its magazine and one spare, no grenades; the knife as ever. What
    /// the options had set waits for scarce_end. Its name; None when the player's MW2 has no handgun (then
    /// the carried guns are only cut down to a magazine and one spare each).
    pub fn scarce_start(&mut self) -> Option<String> {
        let handguns = self.menu_pool(MENU_HANDGUNS..MENU_RANDOM_END);
        if handguns.is_empty() {
            if let Some(g) = self.gunner.as_mut() {
                g.scarce(&self.arsenal);
            }
            return None;
        }
        if self.found.is_none() {
            self.found = Some(Found {
                loadout: self.loadout.clone(),
                sets: self.sets,
                set_len: self.set_len,
                frags: 0,
                tacticals: 0,
                last: None,
            });
        }
        if let Some(f) = self.found.as_mut() {
            f.frags = 0;
            f.tacticals = 0;
            f.last = None;
        }
        // The guns found gather behind MW2's keys as weapon sets do: the primaries behind key 1 (none yet),
        // the secondaries behind key 2 (the handgun); the key again goes to the next one behind it.
        self.sets = true;
        self.set_len = [0; SETS];
        self.set_len[1] = 1;
        let gun = pick(&mut self.rng, &handguns);
        let gun = self.random_dress(gun);
        self.loadout = vec![gun];
        self.fresh();
        self.arsenal.gun(gun).map(|g| g.name.clone())
    }

    /// The end of a found-guns run: the loadout the options had set, anew.
    pub fn scarce_end(&mut self) -> bool {
        let Some(f) = self.found.take() else { return false };
        self.loadout = f.loadout;
        self.sets = f.sets;
        self.set_len = f.set_len;
        self.fresh();
        true
    }

    /// How many guns are carried.
    pub fn guns_carried(&self) -> usize {
        self.loadout.len()
    }

    /// How many primaries a found-guns run carries (the guns behind key 1); 0 outside a run.
    pub fn primaries_carried(&self) -> usize {
        if self.found.is_some() { self.set_len[0] } else { 0 }
    }

    /// A gun found in a found-guns run: a light one (machine pistol, SMG, shotgun) or a heavy one (assault
    /// rifle, LMG, sniper rifle), picked at random among the ones not carried yet, with its random
    /// attachments, its magazine and one spare. It is added to the ones behind its kind's key, as MW2 keeps
    /// them: a primary (assault rifle, SMG, LMG, sniper rifle) behind key 1, a secondary (shotgun, machine
    /// pistol, handgun) behind key 2; nothing is given up, and the rounds of the guns carried stay. It comes
    /// to hand. Its name; None when nothing was taken (no run, no such gun in the player's MW2, or every one
    /// of that kind carried already).
    pub fn find_gun(&mut self, heavy: bool) -> Option<String> {
        self.found.as_ref()?;
        let name_of = |arms: &Arms, id: u32| arms.arsenal.gun(id).map(|g| base_name(&g.name).to_owned());
        let carried: Vec<String> = self.loadout.iter().filter_map(|&id| name_of(self, id)).collect();
        let pool: Vec<u32> = if heavy {
            self.menu_pool(0..MENU_SMGS).into_iter().chain(self.menu_pool(MENU_LMGS..MENU_PRIMARIES)).collect()
        } else {
            self.menu_pool(MENU_SMGS..MENU_LMGS)
                .into_iter()
                .chain(self.menu_pool(MENU_PRIMARIES..MENU_HANDGUNS))
                .collect()
        };
        let pool: Vec<u32> =
            pool.into_iter().filter(|&id| name_of(self, id).is_some_and(|b| !carried.contains(&b))).collect();
        if pool.is_empty() {
            return None;
        }
        let gun = pick(&mut self.rng, &pool);
        let found = gun;
        // Where it goes: after the primaries carried, or after everything (the secondaries are last).
        let group = if is_primary(&name_of(self, gun)?) { 0 } else { 1 };
        let slot = if group == 0 { self.set_len[0] } else { self.loadout.len() };
        let gun = self.random_dress(gun);
        // What the player has now goes on with the guns kept.
        let (ammo, frags, tacticals) = match (self.gunner.as_ref(), self.kept.take()) {
            (Some(g), _) => {
                let (ammo, frags) = g.ammo_state();
                (ammo, frags, g.tacticals().1)
            }
            (None, Some((ammo, frags))) => (ammo, frags, self.found.as_ref().map_or(0, |f| f.tacticals)),
            (None, None) => (Vec::new(), 0, 0),
        };
        self.loadout.insert(slot.min(self.loadout.len()), gun);
        self.set_len[group] += 1;
        let mut g = Gunner::new(&self.arsenal, &self.loadout)
            .with_bandolier(self.bandolier)
            .with_reserve_scale(&self.arsenal, self.ammo_scale);
        g.scarce(&self.arsenal);
        g = g.with_frags(&self.arsenal, self.lethal_name(), frags).with_tacticals(
            &self.arsenal,
            self.tactical_name(),
            tacticals,
        );
        // The rounds of the guns carried (not the find's own: it comes with its magazine and one spare).
        let kept: Vec<(u32, i32, i32)> = ammo.into_iter().filter(|a| a.0 != gun).collect();
        g.restore_ammo(&kept, frags);
        g.select(slot);
        self.gunner = Some(g);
        self.hand = Hand::Gun;
        self.last = None;
        self.equipped = 0;
        self.selected = slot;
        self.set_last = [0; SETS];
        self.set_last[group] = slot - self.set_start(group);
        if let Some(f) = self.found.as_mut() {
            f.last = Some(found);
        }
        self.arsenal.gun(gun).map(|g| g.name.clone())
    }

    /// The menu index (cv_mw2_gun_info's) of the last gun found in this found-guns run; None before the first
    /// one, or outside a run.
    pub fn last_found(&self) -> Option<usize> {
        let id = self.found.as_ref()?.last?;
        self.menu.iter().position(|&m| m == id)
    }

    /// A frag (the lethal in play) found in a found-guns run: one more, FOUND_FRAGS at most. False when
    /// nothing was taken (no run, no gunner yet, already full).
    pub fn find_frag(&mut self) -> bool {
        if self.found.is_none() {
            return false;
        }
        let Some(g) = self.gunner.take() else { return false };
        let had = g.frags();
        let name = self.lethal_name();
        self.gunner = Some(g.with_frags(&self.arsenal, name, (had + 1).min(FOUND_FRAGS)));
        had < FOUND_FRAGS
    }

    /// A special grenade (the one in play) found in a found-guns run: one more, TACTICAL_COUNT at most. False
    /// when nothing was taken (no run, none in play, no gunner yet, already full).
    pub fn find_tactical(&mut self) -> bool {
        let name = self.tactical_name();
        if self.found.is_none() || self.arsenal.offhand_id(name).is_none() {
            return false;
        }
        let Some(g) = self.gunner.take() else { return false };
        let had = g.tacticals().1;
        self.gunner = Some(g.with_tacticals(&self.arsenal, name, (had + 1).min(TACTICAL_COUNT)));
        had < TACTICAL_COUNT
    }

    /// An imported weapon row by name (the killstreaks' guns: "ac130_105mm_mp").
    pub fn find_row(&self, name: &str) -> Option<&codv_mw2data::table::Row> {
        self.table.weapons.iter().find(|r| r.name.eq_ignore_ascii_case(name))
    }

    /// Back to a fresh loadout next time (the mode stopped, a reset).
    /// The mode stopped for a while (a pause, a menu, a cutscene, the mode off): the hand and
    /// the weapon state start afresh, the rounds carried are kept for the same guns.
    pub fn reset(&mut self) {
        if let Some(g) = self.gunner.as_ref()
            && g.loadout() == self.loadout.as_slice()
        {
            self.kept = Some(g.ammo_state());
            if let Some(f) = self.found.as_mut() {
                f.frags = g.frags();
                f.tacticals = g.tacticals().1;
            }
        }
        // A found-guns run: what was found stays found across a pause, a menu or a vehicle.
        let kept = if self.found.is_some() { self.kept.take() } else { None };
        self.fresh();
        self.kept = kept;
    }

    /// A new loadout (or a new life): full ammo.
    pub fn fresh(&mut self) {
        self.kept = None;
        self.hand = Hand::Gun;
        self.gunner = None;
        self.last = None;
        self.equipped = 0;
    }

    pub fn gta_hash(&self, id: u32) -> u32 {
        id.checked_sub(1).and_then(|i| self.gta.get(i as usize)).copied().unwrap_or(0)
    }

    /// The last tick as the gunplay output. `heal` and `damage_flash` come
    /// from the interim core, which still owns health.
    pub fn encode(&mut self, dt: f32, heal: f32, damage_flash: f32) -> CvOutput {
        let f = self.last.take().unwrap_or_default();
        self.hitmarker = (self.hitmarker - dt.max(0.0) * 3.0).max(0.0);
        let mut out = CvOutput { heal, ..CvOutput::default() };
        out.state = match f.weaponstate {
            6 | 7 => STATE_FIRING,
            8..=12 => STATE_RELOADING,
            1 | 2 => STATE_RAISING,
            3..=5 => STATE_DROPPING,
            13..=15 => STATE_MELEE,
            23..=25 => STATE_SPRINTING,
            _ => STATE_READY,
        };
        out.flags = CV_OUT_ACTIVE;
        if f.reload_started {
            out.flags |= CV_OUT_RELOAD;
            self.reload_total = f.weapon_time.max(1);
        }
        if f.melee_started {
            out.flags |= CV_OUT_MELEE;
        }
        // MW2's silenced variants are named for it ("m4_silencer_mp", "m4_acog_silencer_mp").
        if self.hand == Hand::Gun && self.arsenal.gun(f.weapon).is_some_and(|g| g.name.contains("silencer")) {
            out.flags |= CV_OUT_SILENCED;
        }
        let gta = self.gta_hash(f.weapon);
        if gta != 0 && gta != self.equipped {
            out.flags |= CV_OUT_EQUIP;
            out.equip_hash = gta;
            self.equipped = gta;
        }
        out.left_shots = 0;
        for (i, (slot, s)) in out.shots.iter_mut().zip(&f.shots).enumerate() {
            *slot = CvShot { weapon: s.weapon, yaw: s.yaw, pitch: s.pitch, gta_hash: gta };
            if s.left {
                out.left_shots |= 1 << i;
            }
        }
        out.shot_count = f.shots.len().min(CV_MAX_SHOTS) as u32;
        out.ammo_used = u32::from(f.fired);
        out.hud.mag = f.clip.max(0) as u32;
        out.hud.reserve = f.stock.max(0) as u32;
        out.hud.weapon = -1;
        out.hud.spread = f.spread;
        out.hud.ads = f.ads;
        out.hud.sprint = if out.state == STATE_SPRINTING { 1.0 } else { 0.0 };
        out.hud.reload = if out.state == STATE_RELOADING {
            1.0 - f.weapon_time as f32 / self.reload_total.max(1) as f32
        } else {
            0.0
        };
        out.hud.hitmarker = self.hitmarker;
        out.hud.flags = (if self.kill { CV_HUD_KILL } else { 0 }) | (if self.headshot { CV_HUD_HEADSHOT } else { 0 });
        out.hud.damage_flash = damage_flash;
        match self.hand {
            Hand::Knife => copy_str(&mut out.hud.label, "KNIFE"),
            Hand::Grenade => copy_str(
                &mut out.hud.label,
                &format!("{} x{}", LETHAL_LABELS[self.lethal.min(LETHAL_LABELS.len() - 1)], f.frags),
            ),
            Hand::Gun => {
                if let Some(l) = f.weapon.checked_sub(1).and_then(|i| self.labels.get(i as usize)) {
                    copy_str(&mut out.hud.label, l);
                }
            }
        }
        out.mag_size = self.arsenal.gun(f.weapon).map_or(0, |g| g.facts.clip_size.max(0) as u32);
        if self.hitmarker <= 0.0 {
            self.kill = false;
            self.headshot = false;
        }
        out
    }

    /// MW2's damage for one hit: range falloff (distance in metres), the hit
    /// location's multiplier (the host's MW2 hit location, else head or upper
    /// torso), CODV's scale.
    pub fn damage(&mut self, h: &CvHit) -> f32 {
        let Some(g) = self.arsenal.gun(h.weapon) else { return 0.0 };
        let distance = if h.distance.is_finite() { h.distance.max(0.0) / METRES_PER_UNIT } else { 1e9 };
        let ped = h.flags & CV_HIT_PED != 0;
        let head = h.flags & CV_HIT_HEAD != 0;
        let loc = match h.hitloc {
            n @ 1..=19 => n as usize,
            _ if head => HITLOC_HEAD,
            _ => HITLOC_TORSO_UPPER,
        };
        let scale = if ped { g.location_scale(loc) } else { 1.0 };
        if ped {
            self.hitmarker = 1.0;
            self.hits = self.hits.wrapping_add(1);
            // MW2's helmet and head locations.
            self.headshot |= matches!(loc, 1 | 2);
        }
        g.damage_at(distance) as f32 * scale * self.damage_scale
    }

    pub fn killed(&mut self) {
        self.kill = true;
        self.hitmarker = 1.0;
        self.kills = self.kills.wrapping_add(1);
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn joaat_matches_gta() {
        assert_eq!(joaat("weapon_unarmed"), 0xA271_9263);
        assert_eq!(joaat("WEAPON_CARBINERIFLE"), 2_210_333_304);
    }

    #[test]
    fn attachment_variants_spell_as_mw2() {
        assert_eq!(variant_name("m4", &[]), "m4_mp");
        assert_eq!(variant_name("m4", &["", ""]), "m4_mp");
        assert_eq!(variant_name("m4", &["shotgun", ""]), "m4_shotgun_mp");
        assert_eq!(variant_name("m4", &["heartbeat", "acog"]), "m4_acog_heartbeat_mp");
        assert_eq!(variant_name("masada", &["acog", "heartbeat"]), "masada_acog_heartbeat_mp");
        assert_eq!(variant_name("m4", &["acog", "acog"]), "m4_acog_mp");
        assert_eq!(base_name("m4_acog_heartbeat_mp"), "m4");
        assert_eq!(base_name("deserteaglegold_mp"), "deserteaglegold");
        assert!(ATTACHMENTS.contains(&"heartbeat") && ATTACHMENTS.contains(&"shotgun"));
    }

    #[test]
    fn akimbo_pairs_are_told_by_name() {
        assert!(is_akimbo("glock_akimbo_mp") && is_akimbo("pp2000_akimbo_fmj_mp"));
        assert!(!is_akimbo("glock_mp") && !is_akimbo("m4_reflex_mp"));
    }

    #[test]
    fn variants_name_their_attachments() {
        assert_eq!(attachment_parts("m4", "m4_mp"), Some(vec![]));
        assert_eq!(attachment_parts("m4", "m4_acog_silencer_mp"), Some(vec!["acog", "silencer"]));
        assert_eq!(attachment_parts("m4", "m4_gl_mp"), Some(vec!["gl"]));
        assert_eq!(attachment_parts("m4", "m40a3_mp"), None);
        assert_eq!(attachment_parts("m4", "m4_shotgun_attach_mp"), None);
        assert_eq!(attachment_parts("deserteagle", "deserteaglegold_mp"), None);
    }

    #[test]
    fn random_guns_come_with_attachments() {
        let variants = [(1, 0), (2, 1), (3, 1), (4, 2), (5, 2), (6, 2)];
        let mut rng = 0x1234_5678;
        let mut counts = [0; 3];
        for _ in 0..1000 {
            let id = pick_variant(&mut rng, &variants).unwrap();
            counts[variants.iter().find(|v| v.0 == id).unwrap().1] += 1;
        }
        // About 15% bare, 40% one attachment, 45% two.
        assert!((80..220).contains(&counts[0]), "{counts:?}");
        assert!((320..480).contains(&counts[1]), "{counts:?}");
        assert!((370..530).contains(&counts[2]), "{counts:?}");
        // A gun with no two-attachment variant: one, else bare; a gun with none at all: bare.
        let few = [(1, 0), (2, 1)];
        for _ in 0..50 {
            assert!(pick_variant(&mut rng, &few).is_some());
        }
        assert_eq!(pick_variant(&mut rng, &[(9, 0)]), Some(9));
        assert_eq!(pick_variant(&mut rng, &[]), None);
    }

    #[test]
    fn found_guns_go_behind_their_kinds_key() {
        assert_eq!(MENU_GUNS[MENU_SMGS], "mp5k");
        assert_eq!(MENU_GUNS[MENU_LMGS], "sa80");
        assert_eq!(MENU_GUNS[MENU_SNIPERS], "cheytac");
        assert_eq!(MENU_GUNS[MENU_PRIMARIES], "spas12");
        assert_eq!(MENU_GUNS[MENU_MACHINE_PISTOLS], "pp2000");
        assert_eq!(MENU_GUNS[MENU_HANDGUNS], "usp");
        assert_eq!(MENU_GUNS[MENU_RANDOM_END - 1], "deserteaglegold");
        assert_eq!(MENU_GUNS[MENU_RANDOM_END..], ["riotshield"]);
        assert!(is_primary("riotshield"));
        // Key 1 the primaries, key 2 the secondaries, as MW2 has them.
        assert!(is_primary("m4") && is_primary("uzi") && is_primary("m240") && is_primary("barrett"));
        assert!(!is_primary("spas12") && !is_primary("glock") && !is_primary("usp") && !is_primary("rpg"));
    }

    #[test]
    fn labels_read_well() {
        assert_eq!(label("WEAPON_M4_CARBINE", "m4_mp"), "M4 CARBINE");
        assert_eq!(label("", "usp_silencer_mp"), "USP SILENCER");
    }

    #[test]
    fn the_default_settings_parse() {
        let c = json::parse(DEFAULT_CONFIG).unwrap();
        assert!(c.get("loadout").and_then(Value::as_array).is_some_and(|l| l.len() == 2));
        let _ = CV_HIT_HEAD;
    }
}
