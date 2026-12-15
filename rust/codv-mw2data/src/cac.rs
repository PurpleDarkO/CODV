//! MW2's Create-a-Class catalogue from its string tables and its menus: what each pick is called, what it says
//! of itself and its picture, for CODV's Create-a-Class screen in MW2's look.
//!
//! - `mp/statsTable.csv` (code_post_gfx_mp.ff), the weapons and the special grenades: 2 class, 3 name,
//!   4 reference, 6 picture, 7 description, 11..20 the attachments it takes, 22..26 the bars (accuracy,
//!   damage, range, fire rate, mobility).
//! - `mp/attachmentTable.csv`: 3 name, 4 reference, 6 picture, 7 description, 14..18 its change to the bars.
//! - `mp/perkTable.csv`: 1 reference, 2 name, 3 picture, 4 description, 5 tier (a deathstreak's "perk4", 6 then
//!   the deaths it takes), 8 its Pro's reference,
//!   9 its Pro's name (the Pro's own row: 3 its picture, 9 what it adds).
//! - `mp/camoTable.csv`: 1 reference, 2 name, 3 description, 4 picture.
//! - The menus (localized_ui_mp.ff) give MW2's order: `popup_cac_weapon_primary` / `_secondary` the weapon
//!   groups (`cac_primary_assault`, its name in the item's text), `popup_cac_<group>_primary` / `_secondary`
//!   the group's weapons (`cac_weapon_m4`), `popup_cac_equipment` (`cac_perk_frag_grenade_mp`),
//!   `popup_cac_extra` (`cac_flash_grenade`), `popup_cac_perk1..3` (`cac_perk_specialty_marathon`) and
//!   `popup_cac_primary_camo` (`cac_camo_woodland`).
use crate::hudfile::{Cac, CacGroup, CacItem};
use crate::killstreaks::Table;

/// A menu's items in order: (item name, item text).
pub type Menu = (String, Vec<(String, String)>);

fn cell(t: &Table, row: usize, col: usize) -> &str {
    let (cols, cells) = t;
    if col >= *cols {
        return "";
    }
    cells.get(row * cols + col).map_or("", |s| s.trim())
}

fn rows(t: &Table) -> usize {
    t.1.len().checked_div(t.0).unwrap_or(0)
}

fn find(t: &Table, col: usize, key: &str) -> Option<usize> {
    (0..rows(t)).find(|&r| cell(t, r, col).eq_ignore_ascii_case(key))
}

fn menu<'a>(menus: &'a [Menu], name: &str) -> &'a [(String, String)] {
    menus.iter().find(|(n, _)| n.eq_ignore_ascii_case(name)).map_or(&[], |(_, items)| items.as_slice())
}

/// The references a menu's items name after `prefix`, in the menu's order (repeats dropped).
fn refs(menus: &[Menu], name: &str, prefix: &str) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    for (item, _) in menu(menus, name) {
        if let Some(r) = item.to_ascii_lowercase().strip_prefix(prefix).filter(|r| !r.is_empty())
            && !out.iter().any(|o| o == r)
        {
            out.push(r.to_owned());
        }
    }
    out
}

fn key(s: &str) -> String {
    s.trim_start_matches('@').to_ascii_uppercase()
}

/// A statsTable row's pick (a weapon or a special grenade).
fn stats_item(stats: &Table, r: usize) -> CacItem {
    let mut bars = [0u8; 5];
    for (k, b) in bars.iter_mut().enumerate() {
        *b = cell(stats, r, 22 + k).parse::<f32>().map_or(0, |v| v.clamp(0.0, 100.0) as u8);
    }
    CacItem {
        name: cell(stats, r, 4).to_ascii_lowercase(),
        title: key(cell(stats, r, 3)),
        desc: key(cell(stats, r, 7)),
        image: cell(stats, r, 6).to_ascii_lowercase(),
        stats: bars,
        ..Default::default()
    }
}

/// A perkTable row's pick, with its Pro when it has one.
fn perk_item(perks: &Table, r: usize) -> CacItem {
    let mut item = CacItem {
        name: cell(perks, r, 1).to_ascii_lowercase(),
        title: key(cell(perks, r, 2)),
        desc: key(cell(perks, r, 4)),
        image: cell(perks, r, 3).to_ascii_lowercase(),
        ..Default::default()
    };
    let pro = cell(perks, r, 8);
    if !pro.is_empty() && !pro.eq_ignore_ascii_case("specialty_null") {
        item.pro_title = key(cell(perks, r, 9));
        // The Pro's own row (an "upgrade" tier), not a base perk of the same reference (Danger Close).
        if let Some(p) = (0..rows(perks))
            .find(|&p| cell(perks, p, 1).eq_ignore_ascii_case(pro) && cell(perks, p, 5).starts_with("upgrade"))
        {
            item.pro_image = cell(perks, p, 3).to_ascii_lowercase();
            item.pro_desc = key(cell(perks, p, 9));
        }
    }
    item
}

/// The catalogue from MW2's tables and menus.
pub fn from_tables(stats: &Table, attachments: &Table, perks: &Table, camos: &Table, menus: &[Menu]) -> Cac {
    let mut cac = Cac::default();
    for (slot, secondary) in [("primary", false), ("secondary", true)] {
        let prefix = format!("cac_{slot}_");
        for (item, text) in menu(menus, &format!("popup_cac_weapon_{slot}")) {
            let Some(group) = item.to_ascii_lowercase().strip_prefix(&prefix).map(str::to_owned) else { continue };
            let mut weapons = refs(menus, &format!("popup_cac_{group}_{slot}"), "cac_weapon_");
            // A group of one (the Riot Shield) has no popup of its own: the group is its weapon.
            if weapons.is_empty() && find(stats, 4, &group).is_some() {
                weapons.push(group.clone());
            }
            weapons.retain(|w| find(stats, 4, w).is_some());
            if !weapons.is_empty() {
                cac.groups.push(CacGroup { name: group, secondary, title: key(text), weapons });
            }
        }
    }
    for g in &cac.groups {
        for w in &g.weapons {
            if !cac.weapons.iter().any(|i| i.name == *w)
                && let Some(r) = find(stats, 4, w)
            {
                cac.weapons.push(stats_item(stats, r));
            }
        }
    }
    // The attachments some weapon here takes (and "none"), not the killstreaks' own (lockair, boom).
    let mut taken: Vec<String> = vec!["none".into()];
    for g in &cac.groups {
        for w in &g.weapons {
            if let Some(r) = find(stats, 4, w) {
                taken.extend((11..=20).map(|c| cell(stats, r, c).to_ascii_lowercase()).filter(|a| !a.is_empty()));
            }
        }
    }
    for r in 1..rows(attachments) {
        let name = cell(attachments, r, 4).to_ascii_lowercase();
        if !taken.contains(&name) || cac.attachments.iter().any(|a| a.name == name) {
            continue;
        }
        cac.attachments.push(CacItem {
            name,
            title: key(cell(attachments, r, 3)),
            desc: key(cell(attachments, r, 7)),
            image: cell(attachments, r, 6).to_ascii_lowercase(),
            mods: std::array::from_fn(|k| {
                cell(attachments, r, 14 + k).parse::<f32>().map_or(0, |v| v.clamp(-100.0, 100.0) as i8)
            }),
            ..Default::default()
        });
    }
    for e in refs(menus, "popup_cac_equipment", "cac_perk_") {
        if let Some(r) = find(perks, 1, &e) {
            cac.equipment.push(perk_item(perks, r));
        }
    }
    for s in refs(menus, "popup_cac_extra", "cac_") {
        if let Some(r) = find(stats, 4, &s) {
            cac.specials.push(stats_item(stats, r));
        }
    }
    for tier in 1..=3 {
        for p in refs(menus, &format!("popup_cac_perk{tier}"), "cac_perk_") {
            // "cac_perk_bling" is Bling's (specialty_bling).
            let r = find(perks, 1, &p).or_else(|| find(perks, 1, &format!("specialty_{p}")));
            if let Some(r) = r {
                cac.perks.push(perk_item(perks, r));
            }
        }
    }
    // The deathstreaks: perkTable's perk4 rows (6: the deaths without a kill each takes).
    for r in 0..rows(perks) {
        if cell(perks, r, 5) == "perk4" {
            let deaths = cell(perks, r, 6).parse::<u8>().unwrap_or(0);
            cac.deathstreaks.push(CacItem {
                name: cell(perks, r, 1).to_owned(),
                title: key(cell(perks, r, 2)),
                desc: key(cell(perks, r, 4)),
                image: cell(perks, r, 3).to_ascii_lowercase(),
                stats: [deaths, 0, 0, 0, 0],
                ..Default::default()
            });
        }
    }
    for c in refs(menus, "popup_cac_primary_camo", "cac_camo_") {
        if let Some(r) = find(camos, 1, &c) {
            cac.camos.push(CacItem {
                name: c,
                title: key(cell(camos, r, 2)),
                desc: key(cell(camos, r, 3)),
                image: cell(camos, r, 4).to_ascii_lowercase(),
                ..Default::default()
            });
        }
    }
    cac
}

/// The localize keys the catalogue names.
pub fn string_keys(cac: &Cac) -> Vec<String> {
    let mut out: Vec<String> = cac.groups.iter().map(|g| g.title.clone()).collect();
    for i in cac
        .weapons
        .iter()
        .chain(&cac.attachments)
        .chain(&cac.equipment)
        .chain(&cac.specials)
        .chain(&cac.perks)
        .chain(&cac.camos)
        .chain(&cac.deathstreaks)
    {
        out.extend([&i.title, &i.desc, &i.pro_title, &i.pro_desc].into_iter().filter(|k| !k.is_empty()).cloned());
    }
    out
}

/// The materials the catalogue shows.
pub fn materials(cac: &Cac) -> Vec<String> {
    let mut out: Vec<String> = Vec::new();
    for i in cac
        .weapons
        .iter()
        .chain(&cac.attachments)
        .chain(&cac.equipment)
        .chain(&cac.specials)
        .chain(&cac.perks)
        .chain(&cac.camos)
        .chain(&cac.deathstreaks)
    {
        for m in [&i.image, &i.pro_image] {
            if !m.is_empty() && !out.contains(m) {
                out.push(m.clone());
            }
        }
    }
    out
}

#[cfg(test)]
mod tests {
    use super::*;

    fn table(text: &str) -> Table {
        let lines: Vec<Vec<String>> = text
            .lines()
            .map(|l| l.trim().split(',').map(str::to_owned).collect())
            .filter(|r: &Vec<String>| r.len() > 1)
            .collect();
        let cols = lines.iter().map(Vec::len).max().unwrap_or(0);
        let mut cells = Vec::new();
        for mut r in lines {
            r.resize(cols, String::new());
            cells.extend(r);
        }
        (cols, cells)
    }

    fn menu(name: &str, items: &[(&str, &str)]) -> Menu {
        (name.into(), items.iter().map(|(n, t)| ((*n).into(), (*t).into())).collect())
    }

    #[test]
    fn the_catalogue_keeps_mw2s_order_names_pictures_and_bars() {
        let stats = table(
            "a0,b1,c2,d3,e4,f5,g6,h7,i8,j9,k10,l11,m12,n13,o14,p15,q16,r17,s18,t19,u20,v21,w22,x23,y24,z25,aa26
             0,3000,weapon_riot,WEAPON_RIOTSHIELD,riotshield,,weapon_riotshield,PERKS_RIOT_SHIELD,,,,,,,,,,,,,,,50,40,50,50,50
             18,3018,weapon_assault,WEAPON_AK47,ak47,,weapon_ak47,PERKS_AR_FULLAUTO,,,,gl,reflex,,,,,,,,,,50,75,75,50,66
             20,3020,weapon_assault,WEAPON_M4,m4,,weapon_m4_short,PERKS_AR_FULLAUTO,,,,acog,reflex,,,,,,,,,,75,40,75,75,66
             61,3061,weapon_grenade,WEAPON_FLASH_GRENADE,flash_grenade,2,weapon_flashbang,PERKS_DEVICE_THAT_BLINDS_AND",
        );
        let attachments = table(
            "a0,b1,c2,d3,e4,f5,g6,h7
             1,,none,MPUI_NO_ATTACHMENT,none,,weapon_missing_image,PERKS_NO_ATTACHMENT
             2,,rail,MPUI_ACOG_SCOPE,acog,,weapon_attachment_acog,PERKS_ENHANCED_ZOOM_ACOG_SCOPE
             3,,rail,MPUI_RED_DOT_SIGHT,reflex,,weapon_attachment_reflex,PERKS_REPLACE_THE_IRON_SIGHTS
             14,,unique,MPUI_LOCKAIR,lockair,,weapon_attachment_lockair,PERKS_DESC_LOCKAIR
             18,,none,MPUI_DONE_SELECTING,done,,weapon_missing_image,MPUI_DESC_DONE_SELECTING",
        );
        let perks = table(
            "a0,b1,c2,d3,e4,f5,g6,h7,i8,j9
             1,specialty_marathon,PERKS_MARATHON,specialty_marathon,PERKS_DESC_MARATHON,perk1,,,specialty_fastmantle,PERKS_MARATHON_PRO
             5,specialty_bling,PERKS_BLING,specialty_bling,PERKS_DESC_BLING,perk1,,,specialty_secondarybling,PERKS_BLING_PRO
             10,specialty_explosivedamage,PERKS_DANGERCLOSE,specialty_dangerclose,PERKS_HIGHER,perk2,,,specialty_dangerclose,PERKS_DANGERCLOSE_PRO
             23,specialty_fastmantle,PERKS_FASTMANTLE,specialty_marathon_upgrade,PERKS_DESC_FASTMANTLE,upgrade1,,,specialty_null,PERKS_UPGRADE_FASTMANTLE
             32,specialty_dangerclose,PERKS_DANGERCLOSE,specialty_dangerclose_upgrade,PERKS_DESC_DANGERCLOSE,upgrade2,,,specialty_null,PERKS_UPGRADE_DANGERCLOSE
             40,frag_grenade_mp,PERKS_FRAG_X_1,equipment_frag,PERKS_DESC_FRAG_X1,equipment,2,,specialty_null,",
        );
        let menus = [
            menu(
                "popup_cac_weapon_primary",
                &[
                    ("", ""),
                    ("cac_primary_assault", "@MENU_ASSAULT_RIFLES_CAPS"),
                    ("cac_primary_riotshield", "@MENU_RIOT_SHIELD_CAPS"),
                ],
            ),
            menu(
                "popup_cac_assault_primary",
                &[("cac_weapon_m4", ""), ("", ""), ("cac_weapon_ak47", ""), ("cac_weapon_m4", "")],
            ),
            menu("popup_cac_equipment", &[("cac_perk_frag_grenade_mp", "")]),
            menu("popup_cac_extra", &[("cac_flash_grenade", "")]),
            menu("popup_cac_perk1", &[("cac_perk_specialty_marathon", ""), ("cac_perk_bling", "")]),
            menu("popup_cac_perk2", &[("cac_perk_specialty_explosivedamage", "")]),
        ];
        let cac = from_tables(&stats, &attachments, &perks, &(0, Vec::new()), &menus);
        let groups: Vec<_> = cac.groups.iter().map(|g| (g.name.as_str(), g.secondary, g.title.as_str())).collect();
        assert_eq!(
            groups,
            [("assault", false, "MENU_ASSAULT_RIFLES_CAPS"), ("riotshield", false, "MENU_RIOT_SHIELD_CAPS")]
        );
        assert_eq!(cac.groups[0].weapons, ["m4", "ak47"], "the menu's order, once each");
        assert_eq!(cac.groups[1].weapons, ["riotshield"], "a group of one is its weapon");
        let m4 = cac.weapons.iter().find(|w| w.name == "m4").unwrap();
        assert_eq!(
            (m4.title.as_str(), m4.image.as_str(), m4.desc.as_str()),
            ("WEAPON_M4", "weapon_m4_short", "PERKS_AR_FULLAUTO")
        );
        assert_eq!(m4.stats, [75, 40, 75, 75, 66]);
        assert_eq!(
            cac.attachments.iter().map(|a| a.name.as_str()).collect::<Vec<_>>(),
            ["none", "acog", "reflex"],
            "the table's order, only what a weapon here takes"
        );
        assert_eq!(cac.equipment[0].image, "equipment_frag");
        assert_eq!(
            (cac.specials[0].name.as_str(), cac.specials[0].image.as_str()),
            ("flash_grenade", "weapon_flashbang")
        );
        let names: Vec<_> = cac.perks.iter().map(|p| p.name.as_str()).collect();
        assert_eq!(names, ["specialty_marathon", "specialty_bling", "specialty_explosivedamage"]);
        let marathon = &cac.perks[0];
        assert_eq!(
            (marathon.pro_title.as_str(), marathon.pro_image.as_str(), marathon.pro_desc.as_str()),
            ("PERKS_MARATHON_PRO", "specialty_marathon_upgrade", "PERKS_UPGRADE_FASTMANTLE")
        );
        assert_eq!(cac.perks[2].pro_image, "specialty_dangerclose_upgrade", "the Pro's own row, not the base perk's");
        assert!(string_keys(&cac).contains(&"PERKS_UPGRADE_FASTMANTLE".to_owned()));
        let m = materials(&cac);
        assert!(m.contains(&"weapon_m4_short".to_owned()) && m.contains(&"specialty_marathon_upgrade".to_owned()));
    }
}
