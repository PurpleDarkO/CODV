//! The host's Create-a-Class screen in MW2's own look (cv_mw2_class_screen): MW2's `menu_cac_assault` laid out
//! as MW2 lays it (its rectangles below), with MW2's art, names, descriptions and pictures from the import's
//! catalogue (hudfile::Cac). The left list holds the class's slots (Primary .. Perk 3), the right panel the
//! class (the weapons' pictures with their attachments' icons, the equipment, the perks with their Pro). A pick
//! opens MW2's popup band at its row: the choices on the left, the one under the cursor pictured in the middle
//! (a weapon with its bars on the right; a perk with its Pro). The host owns the class and the cursor and sends
//! the screen every frame while it is open; not sent again for a moment, it is gone (closed).
use super::*;
use codv_mw2data::hudfile::CacItem;

/// The screen not sent again within this long is dropped (ms).
const STALE_MS: i32 = 500;

/// The class's slots, the left list's rows (CvClassSlot).
pub const SLOTS: usize = 11;
/// MW2's custom classes (Custom Class 1..5).
pub const CLASSES: usize = 5;

/// MW2's weapon groups by CvClassGroup (1..), as its menus name them.
pub const GROUPS: [&str; 9] =
    ["assault", "smg", "lmg", "sniper", "riotshield", "machinepistols", "shotgun", "handgun", "rocket"];

/// MW2's references of the perks CODV has, by tier and pick (codv_engine::perks' picks, 1..).
pub const PERKS: [&[&str]; 3] = [
    &["specialty_marathon", "specialty_fastreload", "specialty_scavenger", "specialty_bling", "specialty_onemanarmy"],
    &[
        "specialty_lightweight",
        "specialty_bulletdamage",
        "specialty_hardline",
        "specialty_explosivedamage",
        "specialty_coldblooded",
    ],
    &[
        "specialty_extendedmelee",
        "specialty_bulletaccuracy",
        "specialty_pistoldeath",
        "specialty_localjammer",
        "specialty_heartbreaker",
        "specialty_detectexplosive",
    ],
];

/// MW2's deathstreaks (perkTable's perk4 rows) by CODV's pick (1..): Copycat, Painkiller, Martyrdom, Final Stand.
pub const DEATHSTREAKS: [&str; 4] =
    ["specialty_copycat", "specialty_combathigh", "specialty_grenadepulldeath", "specialty_finalstand"];

/// A popup's choice the class cannot take (the gun lacks that attachment).
pub const ITEM_DIM: u32 = 1;

/// A faction's name on the screen (codv_mw2data::skins::FACTIONS).
fn faction_name(i: usize) -> &'static str {
    codv_mw2data::skins::FACTIONS.get(i).map_or("", |f| f.0)
}

/// menu_cac_assault's rows by slot (CvClassSlot): the slot's label and the row's top. MW2's, with CODV's keys 3
/// and 5 (its sniper rifle and launcher, slots 8 and 9) under the secondary; the rename and reset rows CODV has
/// no use for are left out.
const ROWS: [(&str, f32); SLOTS] = [
    ("MENU_PRIMARY_CAPS", 28.0),
    ("MENU_SECONDARY_CAPS", 48.0),
    ("MENU_EQUIPMENT_CAPS", 108.0),
    ("MENU_SPECIAL_GRENADE_CAPS", 128.0),
    ("MENU_PERK1_CAPS", 148.0),
    ("MENU_PERK2_CAPS", 168.0),
    ("MENU_PERK3_CAPS", 188.0),
    ("MENU_DEATHSTREAK_CAPS", 208.0),
    ("KEY 3 - SNIPER", 68.0),
    ("KEY 5 - LAUNCHER", 88.0),
    ("FACTION", 228.0),
];
const SEPARATORS: [f32; 3] = [108.0, 148.0, 208.0];
/// The buttons: x, width, height; their text right aligned to x + width - 60.
const BUTTON: [f32; 3] = [-64.0, 336.0, 20.0];
const BUTTON_TEXT_X: f32 = -60.0;
/// The right panel's width (right aligned), its weapon boxes' tops and the equipment and perk rows' tops.
const PANEL_W: f32 = 272.0;
const WEAPON_BOX: [f32; 2] = [48.0, 148.0];
const EQUIPMENT_Y: f32 = 248.0;
const PERK_Y: [f32; 3] = [268.0, 304.0, 340.0];
/// The deathstreak's row under the perks.
const DEATHSTREAK_Y: f32 = 376.0;
const PANEL_END: f32 = 412.0;
/// Keys 3 and 5's lines under the left column's rows.
const KEYS_Y: f32 = 256.0;
/// The popups: x and width of the band (to 854 wide screens), the list's width, a row's height.
const BAND: [f32; 2] = [-64.0, 854.0];
const LIST_W: f32 = 280.0;
const ROW_H: f32 = 20.0;
/// MW2's menu text: font 3 at 0.375; titles font 9 at 0.375 (the screen's own at 0.5).
const FONT_TEXT: i32 = 3;
const FONT_TITLE: i32 = 9;
const SCALE: f32 = 0.375;
const WHITE: [f32; 4] = [1.0; 4];
const SOFT: [f32; 4] = [1.0, 1.0, 1.0, 0.65];
const DIM: [f32; 4] = [1.0, 1.0, 1.0, 0.35];

#[derive(Clone, Debug, PartialEq, Eq)]
pub enum PopupKind {
    /// The weapon groups of the primary (false) or the secondary (true).
    Groups {
        secondary: bool,
    },
    /// A group's weapons.
    Weapons {
        group: String,
    },
    /// Attachment 0..3 (primary 1, 2, secondary 1, 2).
    Attachments {
        which: usize,
    },
    Equipment,
    Specials,
    Perks {
        tier: usize,
    },
    /// The camouflages of the primary (or of key 3's sniper rifle).
    Camos {
        sniper: bool,
    },
    /// The deathstreaks.
    Deathstreaks,
    /// The soldier's factions (codv_mw2data::skins::FACTIONS by index).
    Factions,
}

#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Popup {
    pub kind: PopupKind,
    /// The choices' MW2 references ("" none), and ITEM_DIM per choice.
    pub items: Vec<String>,
    pub flags: Vec<u32>,
    pub cursor: usize,
}

/// The class as MW2's references ("" none), the slot under the cursor and the popup open on it; or MW2's
/// list of the five classes (`list`), the class under the cursor (`slot`) shown.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct ClassScreen {
    pub slot: usize,
    /// The custom class shown (0..4).
    pub class: usize,
    pub list: bool,
    /// The player poses behind the screen (the host's camera): the world, dimmed, in place of MW2's backdrop.
    pub pose: bool,
    /// MW2's soldier poses (drawn by the host between the backdrop, MW2's or the world dimmed with `pose`, and
    /// the rest: the backdrop's quads carry QUAD_UNDER).
    pub soldier: bool,
    pub primary: String,
    pub secondary: String,
    /// CODV's keys 3 and 5: the sniper rifle and the launcher ("" the runtime's own).
    pub sniper: String,
    pub launcher: String,
    pub attachments: [String; 4],
    pub lethal: String,
    pub special: String,
    pub perks: [String; 3],
    /// The primary's camouflage ("none", "woodland" ...; "" unknown).
    pub camo: String,
    /// Key 3's sniper rifle's attachments and camouflage (as `attachments`, `camo`).
    pub sniper_attachments: [String; 2],
    pub sniper_camo: String,
    /// The deathstreak (a DEATHSTREAKS reference; "" none).
    pub deathstreak: String,
    /// The soldier's faction (codv_mw2data::skins::FACTIONS' index).
    pub faction: usize,
    /// Weapon sets: the row's key's three guns, the one edited marked (empty: none).
    pub set_line: String,
    pub popup: Option<Popup>,
}

/// An item's text: its font and scale, its alignment and offset (MW2's textAlign, textAlignX / Y).
#[derive(Clone, Copy)]
struct Look {
    font: i32,
    scale: f32,
    align: i32,
    offset: [f32; 2],
}

const fn look(font: i32, scale: f32, align: i32, offset: [f32; 2]) -> Look {
    Look { font, scale, align, offset }
}

/// MW2's text alignments: top left, top right.
const TOP_LEFT: i32 = 4;
const TOP_RIGHT: i32 = 6;

impl ClassScreen {
    /// The gun an attachment pick `which` dresses: the primary's (0, 1), the secondary's (2, 3), key 3's (4, 5).
    pub fn gun_of(&self, which: usize) -> &str {
        match which / 2 {
            0 => &self.primary,
            1 => &self.secondary,
            _ => &self.sniper,
        }
    }
}

impl Mw2Hud {
    /// The screen for the frames to come (None: closed).
    pub fn set_class_screen(&mut self, screen: Option<ClassScreen>) {
        self.class_screen = screen;
        self.class_screen_at = self.time_ms;
    }

    /// The player's names for the custom classes (an empty one: MW2's).
    pub fn set_class_names(&mut self, names: [String; CLASSES]) {
        self.class_names = names;
    }

    /// Whether the screen is up (sent lately).
    pub fn class_screen_open(&self) -> bool {
        self.class_screen.is_some() && self.time_ms.wrapping_sub(self.class_screen_at) <= STALE_MS
    }

    /// The group (CvClassGroup, 1..) and the place in MW2's menu of the weapon whose MW2 reference is `weapon`.
    pub fn class_group(&self, weapon: &str) -> Option<(u32, u32)> {
        let (g, at) = self.data.cac.group_of(weapon)?;
        let id = GROUPS.iter().position(|n| n.eq_ignore_ascii_case(&g.name))?;
        Some((id as u32 + 1, at as u32))
    }

    pub(super) fn class_screen(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement) {
        if !self.class_screen_open() {
            return;
        }
        let Some(screen) = self.class_screen.clone() else { return };
        let first = out.len();
        if screen.pose {
            self.cac_pose_backdrop(out, sp);
        } else {
            self.cac_backdrop(out, sp);
        }
        // MW2's soldier stands over the backdrop (MW2's, or the world dimmed), under the menu.
        if screen.soldier {
            for q in &mut out[first..] {
                q.flags |= super::QUAD_UNDER;
            }
        }
        self.cac_buttons(out, sp, &screen);
        self.cac_panel(out, sp, &screen);
        if let Some(popup) = &screen.popup {
            self.cac_popup(out, sp, &screen, popup);
        }
    }

    // ---- menu_cac_assault ---------------------------------------------------------------------------

    /// The backdrop: MW2's menu background, its two drifting cloud layers, the left column's gradient and the
    /// light over it all.
    fn cac_backdrop(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement) {
        let full = [h::ALIGN_FULLSCREEN, h::ALIGN_FULLSCREEN];
        out.push(self.cac_fill(sp, [0.0, 0.0, 640.0, 480.0], full, [0.0, 0.0, 0.0, 1.0]));
        self.cac_pic(out, sp, "mw2_main_background", [0.0, 0.0, 640.0, 480.0], full, WHITE);
        // The clouds scroll across in 60 s and, mirrored, in 50 s (both 1708 wide, from the screen's centre).
        let t = self.time_ms.max(0) as f32;
        let view = [h::ALIGN_CENTER, h::ALIGN_VIEWABLE];
        let a = (t % 60_000.0) / 60_000.0;
        let b = (t % 50_000.0) / 50_000.0;
        for (x, w) in [(-427.0 - a * 854.0, 1708.0), (1281.0 - b * 854.0, -1708.0)] {
            self.cac_pic(out, sp, "mw2_main_cloud_overlay", [x, 0.0, w, 480.0], view, [1.0, 1.0, 1.0, 0.5]);
        }
        let left = [h::ALIGN_VIEWABLE, h::ALIGN_VIEWABLE];
        let gradient = [-64.0, 0.0, 280.0, 480.0];
        self.cac_pic(out, sp, "gradient_fadein_fadebottom", gradient, left, [1.0, 1.0, 1.0, 0.1]);
        if self.cac_pic(out, sp, "big_menu_lightfx", [0.0, 0.0, 640.0, 480.0], full, [1.0, 1.0, 1.0, 0.2]) {
            additive(out);
        }
    }

    /// Behind the posing player: the world dimmed, darker under the slots and the class (MW2's left gradient and
    /// the clouds faint over it), so the player shows in the middle.
    fn cac_pose_backdrop(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement) {
        let full = [h::ALIGN_FULLSCREEN, h::ALIGN_FULLSCREEN];
        out.push(self.cac_fill(sp, [0.0, 0.0, 640.0, 480.0], full, [0.0, 0.0, 0.0, 0.25]));
        let t = self.time_ms.max(0) as f32;
        let a = (t % 60_000.0) / 60_000.0;
        let view = [h::ALIGN_CENTER, h::ALIGN_VIEWABLE];
        self.cac_pic(
            out,
            sp,
            "mw2_main_cloud_overlay",
            [-427.0 - a * 854.0, 0.0, 1708.0, 480.0],
            view,
            [1.0, 1.0, 1.0, 0.2],
        );
        let left = [h::ALIGN_VIEWABLE, h::ALIGN_VIEWABLE];
        let right = [h::ALIGN_VIEWABLE_MAX, h::ALIGN_VIEWABLE];
        out.push(self.cac_fill(sp, [-64.0, 0.0, 280.0, 480.0], left, [0.0, 0.0, 0.0, 0.45]));
        self.cac_pic(out, sp, "gradient_fadein_fadebottom", [-64.0, 0.0, 280.0, 480.0], left, [1.0, 1.0, 1.0, 0.1]);
        out.push(self.cac_fill(sp, [-PANEL_W, 28.0, PANEL_W, PANEL_END - 28.0], right, [0.0, 0.0, 0.0, 0.5]));
    }

    /// The title and the slots, right aligned to the column's edge, the one under the cursor on MW2's
    /// selection bar; "BACK - ESC" at the bottom.
    fn cac_buttons(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement, screen: &ClassScreen) {
        let left = [h::ALIGN_VIEWABLE, h::ALIGN_VIEWABLE];
        let title = self.cac_string("MPUI_CREATE_A_CLASS_CAP", "CREATE A CLASS");
        let title_look = look(FONT_TITLE, 0.5, TOP_RIGHT, [-60.0, 0.0]);
        self.cac_text(out, sp, &title, [0.0, 0.0, 272.0, 28.0], left, title_look, WHITE);
        for y in SEPARATORS {
            self.cac_pic(out, sp, "gradient_fadein", [0.0, y, 216.0, 1.0], left, SOFT);
        }
        let button = look(FONT_TEXT, SCALE, TOP_RIGHT, [BUTTON_TEXT_X, 0.0]);
        let back = self.cac_string("PLATFORM_BACK_CAPS", "BACK - ESC");
        let back_rect = [BUTTON[0], -20.0, BUTTON[1], BUTTON[2]];
        let bottom = [h::ALIGN_VIEWABLE, h::ALIGN_VIEWABLE_MAX];
        if screen.list {
            // MW2's list of the custom classes.
            for i in 0..CLASSES {
                let rect = [BUTTON[0], 28.0 + ROW_H * i as f32, BUTTON[1], BUTTON[2]];
                let lit = i == screen.slot;
                if lit {
                    self.cac_pic(out, sp, "menu_button_selection_bar", rect, left, WHITE);
                }
                let name = self.cac_class_name(i);
                self.cac_text(out, sp, &name, rect, left, button, if lit { WHITE } else { [1.0, 1.0, 1.0, 0.8] });
            }
            self.cac_text(out, sp, &back, back_rect, bottom, button, WHITE);
            return;
        }
        let popup_open = screen.popup.is_some();
        for (i, (key, y)) in ROWS.iter().enumerate() {
            let lit = i == screen.slot;
            let rect = [BUTTON[0], *y, BUTTON[1], BUTTON[2]];
            if lit {
                self.cac_pic(out, sp, "menu_button_selection_bar", rect, left, WHITE);
            }
            let label = self.cac_string(key, key);
            let color = if lit || popup_open { WHITE } else { [1.0, 1.0, 1.0, 0.8] };
            self.cac_text(out, sp, &label, rect, left, button, color);
        }
        // CODV's own lines over "BACK": the weapon set edited (weapon sets) and the apply-now key.
        if !popup_open {
            let line = |y: f32| [BUTTON[0], y, BUTTON[1], BUTTON[2]];
            self.cac_text(out, sp, "APPLY NOW - SPACE / Y", line(-40.0), bottom, button, WHITE);
            if !screen.set_line.is_empty() {
                self.cac_text(out, sp, &screen.set_line, line(-60.0), bottom, button, WHITE);
            }
        }
        // CODV's keys 3 and 5 under the left column's rows: the sniper rifle with its attachments and camouflage,
        // the launcher.
        let name = |hud: &Self, item: Option<&CacItem>, key: &str| {
            item.map_or_else(|| key.to_owned(), |i| hud.cac_string(&i.title, &i.name))
        };
        let mut sniper = name(self, self.data.cac.weapon(&screen.sniper), &screen.sniper);
        for a in screen.sniper_attachments.iter().filter(|a| !a.is_empty() && *a != "none") {
            sniper += &format!(" + {}", name(self, self.data.cac.attachment(a), a));
        }
        if !screen.sniper_camo.is_empty() && screen.sniper_camo != "none" {
            sniper += &format!(" ({})", name(self, self.data.cac.camo(&screen.sniper_camo), &screen.sniper_camo));
        }
        let launcher = name(self, self.data.cac.weapon(&screen.launcher), &screen.launcher);
        let faction = format!("Faction: {}", faction_name(screen.faction));
        for (k, line) in [format!("3: {sniper}"), format!("5: {launcher}"), faction].iter().enumerate() {
            let y = KEYS_Y + 18.0 * k as f32;
            self.cac_text(out, sp, line, [BUTTON[0], y, BUTTON[1], 18.0], left, button, SOFT);
        }
        self.cac_text(out, sp, &back, back_rect, bottom, button, WHITE);
    }

    /// The class on the right: its name, the primary and the secondary (picture, name, attachments' icons),
    /// the equipment and the special grenade, the three perks (icon, name, what it does).
    fn cac_panel(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement, screen: &ClassScreen) {
        let right = [h::ALIGN_VIEWABLE_MAX, h::ALIGN_VIEWABLE];
        let header = look(FONT_TITLE, SCALE, TOP_LEFT, [4.0, 0.0]);
        let text = look(FONT_TEXT, SCALE, TOP_LEFT, [4.0, 0.0]);
        let class = self.cac_class_name(screen.class);
        self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, 28.0, -PANEL_W, 20.0], right, [1.0, 1.0, 1.0, 0.25]);
        self.cac_text(out, sp, &class, [-PANEL_W, 28.0, PANEL_W, 20.0], right, header, WHITE);
        for (k, y) in WEAPON_BOX.iter().enumerate() {
            let weapon = if k == 0 { &screen.primary } else { &screen.secondary };
            let item = self.data.cac.weapon(weapon).cloned();
            self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, *y, -PANEL_W, 100.0], right, [1.0, 1.0, 1.0, 0.1]);
            out.push(self.cac_fill(sp, [-PANEL_W, *y, PANEL_W, 18.0], right, [0.0, 0.0, 0.0, 0.25]));
            self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, *y, -PANEL_W, 18.0], right, [0.0, 0.0, 0.0, 0.35]);
            let Some(item) = item else { continue };
            self.cac_pic(out, sp, &item.image, [-200.0, *y, 200.0, 101.333], right, WHITE);
            let name = self.cac_string(&item.title, &item.name);
            self.cac_text(out, sp, &name, [-PANEL_W, *y, PANEL_W, 18.0], right, header, WHITE);
            for (n, x) in [-268.0, -224.0].into_iter().enumerate() {
                let a = &screen.attachments[k * 2 + n];
                if a.is_empty() {
                    continue;
                }
                let Some(icon) = self.data.cac.attachment(a).map(|i| i.image.clone()) else { continue };
                self.cac_pic(out, sp, &icon, [x, y + 58.0, 40.0, 40.0], right, WHITE);
            }
            // The primary's camouflage, under its name (MW2's "Camo:" line).
            if k == 0
                && let Some(c) = self.data.cac.camo(&screen.camo).filter(|c| c.name != "none").cloned()
            {
                let line =
                    format!("{} {}", self.cac_string("MPUI_CAMO_PRE", "Camo:"), self.cac_string(&c.title, &c.name));
                let small = look(FONT_TEXT, SCALE, TOP_LEFT, [4.0, 0.0]);
                self.cac_text(out, sp, &line, [-PANEL_W, y + 18.0, PANEL_W, 16.0], right, small, SOFT);
            }
        }
        // The equipment row: the equipment and the special grenade, each a small icon and its name.
        self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, EQUIPMENT_Y, -PANEL_W, 20.0], right, [1.0, 1.0, 1.0, 0.1]);
        let lethal = self.data.cac.equipment(&screen.lethal).cloned();
        let special = self.data.cac.special(&screen.special).filter(|_| !screen.special.is_empty()).cloned();
        for (item, x) in [(lethal, -268.0), (special, -136.0)] {
            let Some(item) = item else { continue };
            self.cac_pic(out, sp, &item.image, [x, EQUIPMENT_Y, 20.0, 20.0], right, WHITE);
            let name = self.cac_string(&item.title, &item.name);
            self.cac_text(out, sp, &name, [x + 20.0, EQUIPMENT_Y, 112.0, 20.0], right, text, WHITE);
        }
        out.push(self.cac_fill(sp, [-PANEL_W, EQUIPMENT_Y + 20.0, PANEL_W, 1.0], right, [0.0, 0.0, 0.0, 0.5]));
        // The perks, each with its Pro (CODV gives every perk its Pro).
        for (tier, y) in PERK_Y.iter().enumerate() {
            self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, *y, -PANEL_W, 36.0], right, [1.0, 1.0, 1.0, 0.1]);
            let perk = &screen.perks[tier];
            let Some(item) = self.data.cac.perk(perk).filter(|_| !perk.is_empty()).cloned() else {
                let none = self.cac_string("PERKS_NONE", "None");
                self.cac_text(out, sp, &none, [-232.0, *y, 228.0, 36.0], right, text, SOFT);
                continue;
            };
            let icon = if item.pro_image.is_empty() { &item.image } else { &item.pro_image };
            self.cac_pic(out, sp, icon, [-268.0, *y, 36.0, 36.0], right, WHITE);
            let title = if item.pro_title.is_empty() { &item.title } else { &item.pro_title };
            let name = self.cac_string(title, &item.name);
            self.cac_text(out, sp, &name, [-232.0, *y, 228.0, 36.0], right, text, WHITE);
            let desc = self.cac_string(&item.desc, "");
            let small = look(FONT_TEXT, SCALE, TOP_LEFT, [0.0, 0.0]);
            self.cac_text(out, sp, &desc, [-228.0, y + 16.0, 228.0, 18.0], right, small, SOFT);
        }
        // The deathstreak, as a perk's row.
        let y = DEATHSTREAK_Y;
        self.cac_pic(out, sp, "gradient_fadein", [-PANEL_W, y, -PANEL_W, 36.0], right, [1.0, 1.0, 1.0, 0.1]);
        match self.data.cac.deathstreak(&screen.deathstreak).filter(|_| !screen.deathstreak.is_empty()).cloned() {
            Some(item) => {
                self.cac_pic(out, sp, &item.image, [-268.0, y, 36.0, 36.0], right, WHITE);
                let name = self.cac_string(&item.title, &item.name);
                self.cac_text(out, sp, &name, [-232.0, y, 228.0, 36.0], right, text, WHITE);
                let desc = self.cac_string(&item.desc, "");
                let small = look(FONT_TEXT, SCALE, TOP_LEFT, [0.0, 0.0]);
                self.cac_text(out, sp, &desc, [-228.0, y + 16.0, 228.0, 18.0], right, small, SOFT);
            }
            None => {
                let none = self.cac_string("PERKS_NONE", "None");
                self.cac_text(out, sp, &none, [-232.0, y, 228.0, 36.0], right, text, SOFT);
            }
        }
        out.push(self.cac_fill(sp, [-PANEL_W, PANEL_END, PANEL_W, 1.0], right, [0.0, 0.0, 0.0, 0.5]));
    }

    // ---- the popups ---------------------------------------------------------------------------------

    /// MW2's popup band at the slot's row: the screen dimmed, the band with its clouds and shadows, the path to
    /// it (tabs), the choices, the one under the cursor pictured in the middle and, for a weapon, its bars.
    fn cac_popup(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement, screen: &ClassScreen, popup: &Popup) {
        let left = [h::ALIGN_VIEWABLE, h::ALIGN_VIEWABLE];
        let tabs = self.cac_tabs(screen, popup);
        let list_h = 4.0 + ROW_H * (tabs.len() + popup.items.len()) as f32 + 4.0;
        let wants = match popup.kind {
            PopupKind::Groups { .. }
            | PopupKind::Weapons { .. }
            | PopupKind::Perks { .. }
            | PopupKind::Deathstreaks => 150.0,
            _ => 124.0,
        };
        let band_h = list_h.max(wants);
        let row_y = ROWS[screen.slot.min(SLOTS - 1)].1;
        let y = row_y.min(440.0 - band_h).max(24.0);
        // The factions' list stays narrow and undimmed: the soldier behind it shows each faction as it is browsed.
        let narrow = matches!(popup.kind, PopupKind::Factions);
        let [bx, bw] = if narrow { [BAND[0], LIST_W] } else { BAND };
        if !narrow {
            let full = [h::ALIGN_FULLSCREEN, h::ALIGN_FULLSCREEN];
            out.push(self.cac_fill(sp, [0.0, 0.0, 640.0, 480.0], full, [0.0, 0.0, 0.0, 0.35]));
        }
        out.push(self.cac_fill(sp, [bx, y, bw, band_h], left, [0.08, 0.08, 0.08, 0.92]));
        // The clouds through the band (the part of the cloud image under it, drifting).
        if let Some(img) = self.cac_image("mw2_main_cloud_overlay") {
            let t = self.time_ms.max(0) as f32;
            let s0 = (t % 50_000.0) / 50_000.0 * 0.5;
            let a = sp.apply_rect(bx, y, bw, band_h, left[0], left[1]);
            let st = [s0, y / 480.0, s0 + 0.5, (y + band_h) / 480.0];
            out.push(st_quad(img, a.x, a.y, a.w, a.h, st, [0.85, 0.85, 0.85, 0.75]));
        }
        for (m, r) in [
            ("drop_shadow_tl", [bx - 32.0, y - 32.0, 32.0, 32.0]),
            ("drop_shadow_t", [bx, y - 32.0, bw, 32.0]),
            ("drop_shadow_tr", [bx + bw, y - 32.0, 32.0, 32.0]),
            ("drop_shadow_r", [bx + bw, y, 32.0, band_h]),
            ("drop_shadow_br", [bx + bw, y + band_h, 32.0, 32.0]),
            ("drop_shadow_b", [bx, y + band_h, bw, 32.0]),
            ("drop_shadow_bl", [bx - 32.0, y + band_h, 32.0, 32.0]),
            ("drop_shadow_l", [bx - 32.0, y, 32.0, band_h]),
        ] {
            self.cac_pic(out, sp, m, r, left, [0.0, 0.0, 0.0, 1.0]);
        }
        // The tabs: where the popup is (PRIMARY > ASSAULT RIFLES).
        let tab_look = look(FONT_TITLE, SCALE, TOP_LEFT, [68.0, 1.0]);
        for (k, tab) in tabs.iter().enumerate() {
            let r = [bx, y + ROW_H * k as f32, LIST_W, ROW_H];
            out.push(self.cac_fill(sp, r, left, [0.25, 0.25, 0.25, 1.0]));
            self.cac_pic(out, sp, "gradient_fadein", r, left, [0.0, 0.0, 0.0, 1.0]);
            self.cac_text(out, sp, tab, r, left, tab_look, WHITE);
        }
        // The choices.
        let choice = look(FONT_TEXT, SCALE, TOP_LEFT, [68.0, 1.0]);
        let top = y + 4.0 + ROW_H * tabs.len() as f32;
        for (k, key) in popup.items.iter().enumerate() {
            let r = [bx, top + ROW_H * k as f32, if narrow { bw } else { 336.0 }, ROW_H];
            if k == popup.cursor {
                self.cac_pic(out, sp, "popup_button_selection_bar_short", r, left, WHITE);
            }
            let name = self.cac_choice_name(&popup.kind, key);
            let dim = popup.flags.get(k).is_some_and(|f| f & ITEM_DIM != 0);
            self.cac_text(out, sp, &name, r, left, choice, if dim { DIM } else { WHITE });
        }
        if let Some(key) = popup.items.get(popup.cursor).filter(|_| !narrow) {
            self.cac_preview(out, sp, screen, popup, key, [y, band_h]);
        }
    }

    /// The tabs over a popup's choices.
    fn cac_tabs(&self, screen: &ClassScreen, popup: &Popup) -> Vec<String> {
        let slot = ROWS[screen.slot.min(SLOTS - 1)].0;
        let mut tabs = vec![self.cac_string(slot, slot)];
        match &popup.kind {
            PopupKind::Weapons { group } => {
                if let Some(g) = self.data.cac.group(group) {
                    tabs.push(self.cac_string(&g.title, &g.name));
                }
            }
            PopupKind::Attachments { which } => {
                if let Some(w) = self.data.cac.weapon(screen.gun_of(*which)) {
                    tabs.push(self.cac_string(&w.title, &w.name).to_uppercase());
                }
                tabs.push(self.cac_string("MENU_ATTACHMENTS_CAPS", "ATTACHMENTS"));
            }
            PopupKind::Camos { sniper } => {
                if let Some(w) = self.data.cac.weapon(if *sniper { &screen.sniper } else { &screen.primary }) {
                    tabs.push(self.cac_string(&w.title, &w.name).to_uppercase());
                }
                tabs.push(self.cac_string("MENU_CAMO_CAPS", "CAMOUFLAGE"));
            }
            _ => {}
        }
        tabs
    }

    /// A choice's name in the popup's list.
    fn cac_choice_name(&self, kind: &PopupKind, key: &str) -> String {
        if let PopupKind::Groups { .. } = kind {
            return self.data.cac.group(key).map_or_else(|| key.to_owned(), |g| self.cac_string(&g.title, &g.name));
        }
        if let PopupKind::Factions = kind {
            return faction_name(key.parse().unwrap_or(usize::MAX)).to_owned();
        }
        match self.cac_item(kind, key) {
            Some(i) => self.cac_string(&i.title, &i.name),
            None if key.is_empty() => self.cac_string("MPUI_NONE", "None"),
            None => key.to_owned(),
        }
    }

    /// The catalogue's entry for a choice (a group has none).
    fn cac_item(&self, kind: &PopupKind, key: &str) -> Option<CacItem> {
        let c = &self.data.cac;
        match kind {
            PopupKind::Groups { .. } => None,
            PopupKind::Weapons { .. } => c.weapon(key).cloned(),
            PopupKind::Attachments { .. } => c.attachment(if key.is_empty() { "none" } else { key }).cloned(),
            PopupKind::Equipment => c.equipment(key).cloned(),
            PopupKind::Specials => c.special(key).cloned(),
            PopupKind::Perks { .. } => c.perk(key).cloned(),
            PopupKind::Deathstreaks => c.deathstreak(key).cloned(),
            PopupKind::Factions => None,
            PopupKind::Camos { .. } => c.camo(if key.is_empty() { "none" } else { key }).cloned(),
        }
    }

    /// The choice under the cursor, in the band's middle: a weapon's picture, name and kind with its bars at
    /// the right; an attachment's, equipment's or grenade's icon, name and what it does; a perk with its Pro.
    /// `band`: the band's top and height.
    fn cac_preview(
        &mut self,
        out: &mut Vec<Quad>,
        sp: &h::ScreenPlacement,
        screen: &ClassScreen,
        popup: &Popup,
        key: &str,
        [y, band_h]: [f32; 2],
    ) {
        let mid = [h::ALIGN_CENTER, h::ALIGN_VIEWABLE];
        if self.cac_pic(out, sp, "small_box_lightfx", [-56.0, y, 200.0, band_h], mid, [1.0, 1.0, 1.0, 0.5]) {
            additive(out);
        }
        // A group shows the class's weapon when it is of that group, else the group's first.
        let (kind, key) = match &popup.kind {
            PopupKind::Groups { secondary } => {
                let current = if *secondary { &screen.secondary } else { &screen.primary };
                let group = self.data.cac.group(key);
                let shown = match group {
                    Some(g) if g.weapons.iter().any(|w| w == current) => current.clone(),
                    Some(g) => g.weapons.first().cloned().unwrap_or_default(),
                    None => String::new(),
                };
                (PopupKind::Weapons { group: key.to_owned() }, shown)
            }
            k => (k.clone(), key.to_owned()),
        };
        let title = look(FONT_TITLE, SCALE, TOP_LEFT, [4.0, 0.0]);
        let Some(item) = self.cac_item(&kind, &key) else {
            // "None": just its name.
            let name = self.cac_choice_name(&kind, &key);
            self.cac_text(out, sp, &name, [-56.0, y, 200.0, band_h], mid, title, WHITE);
            return;
        };
        let name = self.cac_string(&item.title, &item.name);
        let desc = self.cac_string(&item.desc, "");
        match kind {
            PopupKind::Weapons { .. } => {
                self.cac_pic(out, sp, &item.image, [-56.0, y + 10.0, 200.0, 100.0], mid, WHITE);
                self.cac_text(out, sp, &name, [-56.0, y, 200.0, band_h], mid, title, WHITE);
                self.cac_wrapped(out, sp, &desc, [-52.0, y + 102.0, 192.0], mid, SOFT);
                self.cac_bars(out, sp, &item, [0; 5], y);
            }
            // An attachment: its picture, and the gun's bars with what it changes in yellow, as MW2's.
            PopupKind::Attachments { which } => {
                self.cac_pic(out, sp, &item.image, [12.0, y + 20.0, 64.0, 64.0], mid, WHITE);
                self.cac_text(out, sp, &name, [-56.0, y, 200.0, band_h], mid, title, WHITE);
                self.cac_wrapped(out, sp, &desc, [-52.0, y + 84.0, 192.0], mid, SOFT);
                if let Some(w) = self.data.cac.weapon(screen.gun_of(which)).cloned() {
                    self.cac_bars(out, sp, &w, item.mods, y);
                }
            }
            PopupKind::Perks { .. } => {
                self.cac_pic(out, sp, &item.image, [-56.0, y + 20.0, 64.0, 64.0], mid, WHITE);
                self.cac_text(out, sp, &name, [-56.0, y, 160.0, band_h], mid, title, WHITE);
                self.cac_wrapped(out, sp, &desc, [-52.0, y + 84.0, 148.0], mid, SOFT);
                if !item.pro_title.is_empty() {
                    for (x, a) in [(32.0, 0.15), (48.0, 0.25), (64.0, 0.35)] {
                        self.cac_pic(out, sp, "summary_arrow", [x, y + 20.0, 16.0, 64.0], mid, [1.0, 1.0, 1.0, a]);
                    }
                    self.cac_pic(out, sp, &item.pro_image, [104.0, y + 20.0, 64.0, 64.0], mid, WHITE);
                    let pro = self.cac_string(&item.pro_title, "");
                    let pro_look = look(FONT_TITLE, SCALE, TOP_LEFT, [0.0, 0.0]);
                    self.cac_text(out, sp, &pro, [104.0, y, 160.0, band_h], mid, pro_look, SOFT);
                    let adds = self.cac_string(&item.pro_desc, "");
                    self.cac_wrapped(out, sp, &adds, [104.0, y + 84.0, 156.0], mid, WHITE);
                }
            }
            _ => {
                self.cac_pic(out, sp, &item.image, [12.0, y + 20.0, 64.0, 64.0], mid, WHITE);
                self.cac_text(out, sp, &name, [-56.0, y, 200.0, band_h], mid, title, WHITE);
                self.cac_wrapped(out, sp, &desc, [-52.0, y + 84.0, 192.0], mid, SOFT);
            }
        }
    }

    /// A weapon's five bars at the band's right (MW2's statsTable columns 22..26, out of 100 over 120 units), with
    /// an attachment's change to each (`mods`) in yellow: the part it adds, or the part it takes away.
    fn cac_bars(&mut self, out: &mut Vec<Quad>, sp: &h::ScreenPlacement, item: &CacItem, mods: [i8; 5], y: f32) {
        let right = [h::ALIGN_VIEWABLE_MAX, h::ALIGN_VIEWABLE];
        let label_look = look(FONT_TEXT, SCALE, TOP_RIGHT, [0.0, -20.0]);
        let labels = ["MPUI_ACCURACY", "MPUI_DAMAGE", "MPUI_RANGE", "MPUI_FIRE_RATE", "MPUI_MOBILITY"];
        for (k, key) in labels.iter().enumerate() {
            let by = y + 22.0 + 26.0 * k as f32;
            let label = self.cac_string(key, key);
            self.cac_text(out, sp, &label, [-128.0, by, 120.0, 4.0], right, label_look, SOFT);
            out.push(self.cac_fill(sp, [-128.0, by, 120.0, 4.0], right, [0.0, 0.0, 0.0, 1.0]));
            let unit = |v: i32| v.clamp(0, 100) as f32 / 100.0 * 120.0;
            let (was, now) = (i32::from(item.stats[k]), i32::from(item.stats[k]) + i32::from(mods[k]));
            let w = unit(was.min(now));
            if w > 0.0 {
                out.push(self.cac_fill(sp, [-128.0, by, w, 2.0], right, [0.75, 1.0, 0.7, 0.85]));
                self.cac_pic(out, sp, "gradient_fadein", [-128.0, by, w, 2.0], right, [0.85, 0.85, 0.85, 1.0]);
            }
            let change = unit(was.max(now)) - w;
            if change > 0.0 {
                out.push(self.cac_fill(sp, [-128.0 + w, by, change, 2.0], right, [1.0, 0.85, 0.2, 0.95]));
            }
        }
    }

    // ---- drawing helpers ------------------------------------------------------------------------------

    /// Custom class `i`'s name: the player's, else MW2's CLASS_SLOT1..5.
    fn cac_class_name(&self, i: usize) -> String {
        if let Some(n) = self.class_names.get(i).filter(|n| !n.trim().is_empty()) {
            return n.clone();
        }
        self.cac_string(&format!("CLASS_SLOT{}", i + 1), &format!("Custom Class {}", i + 1))
    }

    /// A localized string (MW2's colour codes are dropped as it draws), or `fallback`.
    fn cac_string(&self, key: &str, fallback: &str) -> String {
        self.data.string(key).unwrap_or(fallback).to_owned()
    }

    /// A material's image, when the import has it.
    fn cac_image(&mut self, material: &str) -> Option<u32> {
        let img = self.data.image(material).map(str::to_owned)?;
        self.image(&img)
    }

    /// A material over `rect` (a negative width or height mirrors it, as MW2's menus do); false when the
    /// import lacks it.
    fn cac_pic(
        &mut self,
        out: &mut Vec<Quad>,
        sp: &h::ScreenPlacement,
        material: &str,
        rect: [f32; 4],
        align: [i32; 2],
        color: [f32; 4],
    ) -> bool {
        if material.is_empty() {
            return false;
        }
        let Some(img) = self.cac_image(material) else { return false };
        out.push(mirrored(sp, img, rect, align, color));
        true
    }

    /// A solid colour over `rect`.
    fn cac_fill(&mut self, sp: &h::ScreenPlacement, rect: [f32; 4], align: [i32; 2], color: [f32; 4]) -> Quad {
        let img = self.image("$white").unwrap_or(0);
        let mut q = mirrored(sp, img, rect, align, color);
        q.flags |= QUAD_SOLID;
        q
    }

    /// An item's text as MW2 places it (its rectangle, text alignment and offset).
    #[allow(clippy::too_many_arguments)]
    fn cac_text(
        &mut self,
        out: &mut Vec<Quad>,
        sp: &h::ScreenPlacement,
        text: &str,
        rect: [f32; 4],
        align: [i32; 2],
        look: Look,
        color: [f32; 4],
    ) {
        if text.is_empty() {
            return;
        }
        let item = Item {
            rect,
            align,
            color,
            text_scale: look.scale,
            font: look.font,
            text_align: look.align,
            text_align_xy: look.offset,
            ..Default::default()
        };
        self.item_text_glow(out, sp, &item, text, color, None);
    }

    /// A description wrapped to `at`'s width (x, top, width), a line under the other.
    fn cac_wrapped(
        &mut self,
        out: &mut Vec<Quad>,
        sp: &h::ScreenPlacement,
        text: &str,
        at: [f32; 3],
        align: [i32; 2],
        color: [f32; 4],
    ) {
        let probe = Item { font: FONT_TEXT, text_scale: SCALE, ..Default::default() };
        let Some(font) = self.font_for(sp, &probe).cloned() else { return };
        let line_h = h::ui_text_height(SCALE) * 0.8;
        let small = look(FONT_TEXT, SCALE, TOP_LEFT, [0.0, 0.0]);
        for (k, line) in wrap(&font, text, SCALE, at[2]).iter().enumerate() {
            let rect = [at[0], at[1] + line_h * k as f32, at[2], line_h];
            self.cac_text(out, sp, line, rect, align, small, color);
        }
    }
}

/// The last quad drawn added to what is under it (MW2's light materials).
fn additive(out: &mut [Quad]) {
    if let Some(q) = out.last_mut() {
        q.flags |= QUAD_ADDITIVE;
    }
}

/// `text` broken into lines no wider than `width` (virtual units) at the words.
pub fn wrap(font: &Font, text: &str, scale: f32, width: f32) -> Vec<String> {
    let mut lines: Vec<String> = Vec::new();
    let mut line = String::new();
    for word in text.split_whitespace() {
        let candidate = if line.is_empty() { word.to_owned() } else { format!("{line} {word}") };
        if !line.is_empty() && text_width(font, &candidate, scale) > width {
            lines.push(std::mem::replace(&mut line, word.to_owned()));
        } else {
            line = candidate;
        }
    }
    if !line.is_empty() {
        lines.push(line);
    }
    lines
}

/// `rect` placed, its picture mirrored where its width or height is negative.
fn mirrored(sp: &h::ScreenPlacement, image: u32, rect: [f32; 4], align: [i32; 2], color: [f32; 4]) -> Quad {
    let [x, y, w, hgt] = rect;
    let (x, s0, s1) = if w < 0.0 { (x + w, 1.0, 0.0) } else { (x, 0.0, 1.0) };
    let (y, t0, t1) = if hgt < 0.0 { (y + hgt, 1.0, 0.0) } else { (y, 0.0, 1.0) };
    let a = sp.apply_rect(x, y, w.abs(), hgt.abs(), align[0], align[1]);
    st_quad(image, a.x, a.y, a.w, a.h, [s0, t0, s1, t1], color)
}

#[cfg(test)]
mod tests {
    use super::*;
    use codv_mw2data::hudfile::{Cac, CacGroup, Glyph};

    fn data() -> Hud {
        let glyphs: Vec<Glyph> = (32u16..127)
            .map(|c| Glyph { letter: c, x0: 0, y0: -30, dx: 20, width: 20, height: 30, st: [0.0, 0.0, 0.1, 0.1] })
            .collect();
        let font = |name: &str| Font {
            name: name.into(),
            pixel_height: 48,
            image: "gamefonts_pc".into(),
            glyphs: glyphs.clone(),
        };
        let item = |name: &str, image: &str| CacItem {
            name: name.into(),
            title: format!("T_{}", name.to_uppercase()),
            image: image.into(),
            stats: [75, 40, 75, 75, 66],
            ..Default::default()
        };
        Hud {
            fonts: vec![font("fonts/smallfont"), font("fonts/hudbigfont")],
            strings: vec![("T_M4".into(), "M4A1".into()), ("MENU_PRIMARY_CAPS".into(), "PRIMARY".into())],
            images: [
                "mw2_main_background",
                "menu_button_selection_bar",
                "weapon_m4_short",
                "weapon_attachment_acog",
                "ui_camoskin_woodland",
                "specialty_painkiller",
            ]
            .iter()
            .map(|m| ((*m).to_owned(), format!("{m}_img")))
            .collect(),
            cac: Cac {
                groups: vec![CacGroup {
                    name: "assault".into(),
                    secondary: false,
                    title: "MENU_ASSAULT_RIFLES_CAPS".into(),
                    weapons: vec!["m4".into(), "famas".into()],
                }],
                weapons: vec![item("m4", "weapon_m4_short"), item("famas", "weapon_famas")],
                attachments: vec![CacItem { mods: [0, 0, 20, 0, -10], ..item("acog", "weapon_attachment_acog") }],
                camos: vec![item("none", "weapon_missing_image"), item("woodland", "ui_camoskin_woodland")],
                deathstreaks: vec![item("specialty_combathigh", "specialty_painkiller")],
                ..Default::default()
            },
            ..Default::default()
        }
    }

    fn screen() -> ClassScreen {
        ClassScreen {
            primary: "m4".into(),
            attachments: ["acog".into(), String::new(), String::new(), String::new()],
            lethal: "frag_grenade_mp".into(),
            ..Default::default()
        }
    }

    fn draw(hud: &mut Mw2Hud) -> Vec<Quad> {
        let sp = h::ScreenPlacement::setup_fullscreen(1920.0, 1080.0, 1.0);
        let mut out = Vec::new();
        hud.class_screen(&mut out, &sp);
        out
    }

    fn count(hud: &Mw2Hud, q: &[Quad], image: &str) -> usize {
        q.iter().filter(|q| hud.image_name(q.image) == Some(image)).count()
    }

    #[test]
    fn the_screen_shows_while_sent_and_goes_when_stale_or_closed() {
        let mut hud = Mw2Hud::new(data());
        assert!(!hud.class_screen_open());
        hud.set_class_screen(Some(screen()));
        assert!(hud.class_screen_open());
        hud.time_ms += STALE_MS + 1;
        assert!(!hud.class_screen_open(), "not sent again: gone");
        hud.set_class_screen(Some(screen()));
        hud.set_class_screen(None);
        assert!(!hud.class_screen_open() && draw(&mut hud).is_empty(), "closed");
    }

    #[test]
    fn the_class_shows_in_mw2s_art() {
        let mut hud = Mw2Hud::new(data());
        hud.set_class_screen(Some(screen()));
        let q = draw(&mut hud);
        for img in [
            "mw2_main_background_img",
            "menu_button_selection_bar_img",
            "weapon_m4_short_img",
            "weapon_attachment_acog_img",
        ] {
            assert_eq!(count(&hud, &q, img), 1, "{img} drawn once");
        }
    }

    #[test]
    fn a_weapon_popup_pictures_the_choice_under_the_cursor() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.popup = Some(Popup {
            kind: PopupKind::Weapons { group: "assault".into() },
            items: vec!["m4".into(), "famas".into()],
            flags: vec![0, 0],
            cursor: 0,
        });
        hud.set_class_screen(Some(s.clone()));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "weapon_m4_short_img"), 2, "the panel's and the preview's");
        s.popup.as_mut().unwrap().cursor = 1;
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "weapon_m4_short_img"), 1, "the panel's only");
    }

    #[test]
    fn the_list_shows_the_five_classes_and_the_one_under_the_cursor() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.list = true;
        s.slot = 2;
        s.class = 2;
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "menu_button_selection_bar_img"), 1, "one class lit");
        assert_eq!(count(&hud, &q, "weapon_m4_short_img"), 1, "its class pictured");
        assert_eq!(hud.cac_class_name(2), "Custom Class 3");
        let mut names: [String; CLASSES] = Default::default();
        names[2] = "Run and Gun".into();
        hud.set_class_names(names);
        assert_eq!(hud.cac_class_name(2), "Run and Gun");
        assert_eq!(hud.cac_class_name(1), "Custom Class 2");
    }

    #[test]
    fn posing_leaves_the_world_behind_the_screen() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.pose = true;
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "mw2_main_background_img"), 0, "no MW2 backdrop over the player");
        assert!(q.iter().all(|q| q.color[3] < 1.0 || q.flags & QUAD_SOLID == 0), "no opaque fill");
        assert_eq!(count(&hud, &q, "weapon_m4_short_img"), 1, "the class still shown");
    }

    #[test]
    fn an_attachment_shows_what_it_changes_on_the_guns_bars() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.popup = Some(Popup {
            kind: PopupKind::Attachments { which: 0 },
            items: vec!["acog".into()],
            flags: vec![0],
            cursor: 0,
        });
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        let yellow: Vec<&Quad> = q.iter().filter(|q| q.color == [1.0, 0.85, 0.2, 0.95]).collect();
        // The range's 20 more and the mobility's 10 less (of the M4's 75 and 66).
        assert_eq!(yellow.len(), 2);
        let width = |q: &Quad| q.xy[1][0] - q.xy[0][0];
        assert!((width(yellow[0]) / width(yellow[1]) - 2.0).abs() < 0.01);
    }

    #[test]
    fn the_deathstreak_has_its_row_and_its_popup() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.deathstreak = "specialty_combathigh".into();
        hud.set_class_screen(Some(s.clone()));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "specialty_painkiller_img"), 1, "under the perks");
        s.slot = 7;
        s.popup = Some(Popup {
            kind: PopupKind::Deathstreaks,
            items: vec![String::new(), "specialty_combathigh".into()],
            flags: vec![0, 0],
            cursor: 1,
        });
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "specialty_painkiller_img"), 2, "the panel's and the preview's");
    }

    #[test]
    fn keys_3_and_5_sit_between_the_secondary_and_the_equipment() {
        let mut hud = Mw2Hud::new(data());
        let bar_y = |hud: &mut Mw2Hud, slot: usize| {
            let mut s = screen();
            s.slot = slot;
            s.sniper = "m4".into();
            hud.set_class_screen(Some(s));
            let q = draw(hud);
            let bar = q.iter().find(|q| hud.image_name(q.image) == Some("menu_button_selection_bar_img")).unwrap();
            bar.xy[0][1]
        };
        let (secondary, key3, key5, equipment) =
            (bar_y(&mut hud, 1), bar_y(&mut hud, 8), bar_y(&mut hud, 9), bar_y(&mut hud, 2));
        assert!(secondary < key3 && key3 < key5 && key5 < equipment);
        assert!(((key3 - secondary) - (equipment - key5)).abs() < 0.5, "a row apart each");
    }

    #[test]
    fn key_3s_sniper_rifle_takes_attachments_with_its_own_bars() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.primary = String::new();
        s.sniper = "m4".into();
        s.slot = 8;
        s.popup = Some(Popup {
            kind: PopupKind::Attachments { which: 4 },
            items: vec!["acog".into()],
            flags: vec![0],
            cursor: 0,
        });
        assert_eq!(s.gun_of(4), "m4");
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(q.iter().filter(|q| q.color == [1.0, 0.85, 0.2, 0.95]).count(), 2, "the sniper rifle's bars");
    }

    #[test]
    fn the_camouflage_popup_shows_the_skin_under_the_cursor() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.popup = Some(Popup {
            kind: PopupKind::Camos { sniper: false },
            items: vec!["none".into(), "woodland".into()],
            flags: vec![0, 0],
            cursor: 1,
        });
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        assert_eq!(count(&hud, &q, "ui_camoskin_woodland_img"), 1, "its swatch in the preview");
    }

    #[test]
    fn the_soldier_stands_between_the_backdrop_and_the_menu() {
        let mut hud = Mw2Hud::new(data());
        let mut s = screen();
        s.soldier = true;
        hud.set_class_screen(Some(s));
        let q = draw(&mut hud);
        let under = q.iter().take_while(|q| q.flags & super::super::QUAD_UNDER != 0).count();
        assert!(under > 0, "the backdrop goes under him");
        assert!(q[under..].iter().all(|q| q.flags & super::super::QUAD_UNDER == 0), "the menu over him");
        assert_eq!(count(&hud, &q[..under], "mw2_main_background_img"), 1);
        assert_eq!(count(&hud, &q[under..], "weapon_m4_short_img"), 1);
    }

    #[test]
    fn groups_and_weapons_map_to_mw2s_menus() {
        let hud = Mw2Hud::new(data());
        assert_eq!(hud.class_group("famas"), Some((1, 1)), "assault rifles, second");
        assert_eq!(hud.class_group("nonesuch"), None);
        assert_eq!(PERKS.iter().map(|t| t.len() as u8).collect::<Vec<_>>(), codv_engine::perks::TIER_PICKS);
    }

    #[test]
    fn descriptions_wrap_at_the_words() {
        let data = data();
        let font = data.font("fonts/smallfont").unwrap();
        let lines = wrap(font, "Fully automatic, all purpose weapon.", 0.375, 120.0);
        assert!(lines.len() > 1 && lines.iter().all(|l| text_width(font, l, 0.375) <= 120.0));
        assert_eq!(lines.join(" "), "Fully automatic, all purpose weapon.");
        assert!(wrap(font, "", 0.375, 100.0).is_empty());
    }

    #[test]
    fn mirrored_rects_flip_the_picture_not_the_quad() {
        let sp = h::ScreenPlacement::setup_fullscreen(640.0, 480.0, 1.0);
        let q = mirrored(&sp, 0, [100.0, 10.0, -50.0, 20.0], [h::ALIGN_FULLSCREEN, h::ALIGN_FULLSCREEN], WHITE);
        assert!(q.xy[1][0] > q.xy[0][0], "left to right");
        assert_eq!(q.st[0][0], 1.0, "the picture mirrored");
    }
}
