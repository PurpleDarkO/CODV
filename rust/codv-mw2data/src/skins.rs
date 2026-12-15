//! MW2's multiplayer soldiers by faction and by the class of gun they carry (`mp_body_*` with a `head_*`), as
//! MW2 dresses a player: the faction is the team's on the map, and the body is picked from the primary's
//! class (maps/mp/gametypes/_teams.gsc's playerModelForWeapon: SMG, assault, LMG, sniper, riot; an assault
//! rifle with a shotgun as the secondary wears the shotgun body). The import writes what the zones hold to
//! `viewmodels/soldiers.txt`, one soldier a line: faction, class, body, head (`-` none).

/// MW2's factions, in CODV's order (CV_OPT_SOLDIER_FACTION), with the name tokens their bodies carry.
pub const FACTIONS: [(&str, &[&str]); 6] = [
    ("Task Force 141", &["tf141"]),
    ("U.S. Army Rangers", &["us_army"]),
    ("Navy SEALs", &["seal"]),
    ("Militia", &["militia"]),
    ("OpFor", &["opforce", "arab"]),
    ("Spetsnaz", &["airborne", "spetsnaz", "russian"]),
];

/// The body classes, in CODV's order, with their name tokens.
pub const CLASSES: [(&str, &[&str]); 6] = [
    ("assault", &["assault"]),
    ("smg", &["smg"]),
    ("lmg", &["lmg"]),
    ("shotgun", &["shotgun"]),
    ("sniper", &["sniper", "ghillie"]),
    ("riot", &["riot"]),
];
pub const ASSAULT: u8 = 0;
pub const SMG: u8 = 1;
pub const LMG: u8 = 2;
pub const SHOTGUN: u8 = 3;
pub const SNIPER: u8 = 4;
pub const RIOT: u8 = 5;

fn tokens_match(name: &str, tokens: &[&str]) -> bool {
    tokens.iter().any(|t| name.contains(t))
}

/// The faction and class of body model `name` (None: neither found in the name).
pub fn classify(name: &str) -> Option<(u8, u8)> {
    let name = name.to_ascii_lowercase();
    let faction = FACTIONS.iter().position(|(_, t)| tokens_match(&name, t))?;
    let class = CLASSES.iter().position(|(_, t)| tokens_match(&name, t)).unwrap_or(ASSAULT as usize);
    Some((faction as u8, class as u8))
}

/// The head that goes with a body of `faction` and `class` among `heads` (from the body's own zone): one of
/// the faction's and the class's, else the faction's, else none.
pub fn head_for<'a>(faction: u8, class: u8, heads: &'a [String]) -> Option<&'a str> {
    let ft = FACTIONS.get(faction as usize)?.1;
    let ct = CLASSES.get(class as usize).map_or(&[][..], |c| c.1);
    let of_faction = |h: &&String| tokens_match(&h.to_ascii_lowercase(), ft);
    if let Some(h) = heads.iter().filter(of_faction).find(|h| tokens_match(&h.to_ascii_lowercase(), ct)) {
        return Some(h.as_str());
    }
    // No head of the class: one of the faction's other heads (not a sniper's ghillie hood), a different one for
    // each class, so the faction's soldiers do not all share one face.
    let plain: Vec<&String> = heads
        .iter()
        .filter(of_faction)
        .filter(|h| !tokens_match(&h.to_ascii_lowercase(), CLASSES[SNIPER as usize].1))
        .collect();
    let pool: Vec<&String> = if plain.is_empty() { heads.iter().filter(of_faction).collect() } else { plain };
    pool.get(class as usize % pool.len().max(1)).map(|h| h.as_str())
}

/// MW2's body class for a class's primary and secondary (MENU_GUNS base names: `m4`, `spas12`, ...), from
/// their weapon classes (statsTable's): SMG, LMG, sniper and riot by the primary; an assault rifle wears the
/// shotgun body when the secondary is a shotgun.
pub fn body_class(primary_class: &str, secondary_class: &str) -> u8 {
    match primary_class {
        "weapon_smg" => SMG,
        "weapon_lmg" => LMG,
        "weapon_sniper" => SNIPER,
        "weapon_riot" => RIOT,
        _ if secondary_class == "weapon_shotgun" => SHOTGUN,
        _ => ASSAULT,
    }
}

/// One soldier of the table.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Skin {
    pub faction: u8,
    pub class: u8,
    pub body: String,
    pub head: Option<String>,
}

pub fn write_table(skins: &[Skin]) -> String {
    skins
        .iter()
        .map(|s| format!("{} {} {} {}\n", s.faction, s.class, s.body, s.head.as_deref().unwrap_or("-")))
        .collect()
}

pub fn parse_table(text: &str) -> Vec<Skin> {
    text.lines()
        .filter_map(|l| {
            let mut f = l.split_whitespace();
            let faction = f.next()?.parse().ok()?;
            let class = f.next()?.parse().ok()?;
            let body = f.next()?.to_owned();
            let head = f.next().filter(|h| *h != "-").map(str::to_owned);
            Some(Skin { faction, class, body, head })
        })
        .collect()
}

/// The soldier for `faction` and `class`: that class's body, else the faction's assault body, else any of the
/// faction's.
pub fn pick(skins: &[Skin], faction: u8, class: u8) -> Option<&Skin> {
    skins
        .iter()
        .find(|s| s.faction == faction && s.class == class)
        .or_else(|| skins.iter().find(|s| s.faction == faction && s.class == ASSAULT))
        .or_else(|| skins.iter().find(|s| s.faction == faction))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn classifies_mw2_bodies() {
        assert_eq!(classify("mp_body_desert_tf141_assault_a"), Some((0, ASSAULT)));
        assert_eq!(classify("mp_body_us_army_smg"), Some((1, SMG)));
        assert_eq!(classify("mp_body_opforce_arab_shotgun_a"), Some((4, SHOTGUN)));
        assert_eq!(classify("mp_body_airborne_lmg"), Some((5, LMG)));
        assert_eq!(classify("mp_body_militia_assault_a"), Some((3, ASSAULT)));
        assert_eq!(classify("mp_body_something_else"), None);
    }

    #[test]
    fn heads_and_picks() {
        let heads = vec!["head_tf141_desert_a".to_string(), "head_militia_a".to_string()];
        assert_eq!(head_for(0, ASSAULT, &heads), Some("head_tf141_desert_a"));
        let many =
            vec!["head_airborne_a".to_string(), "head_airborne_b".to_string(), "head_airborne_sniper".to_string()];
        assert_eq!(head_for(5, ASSAULT, &many), Some("head_airborne_a"));
        assert_eq!(head_for(5, SMG, &many), Some("head_airborne_b"));
        assert_eq!(head_for(5, SNIPER, &many), Some("head_airborne_sniper"));
        assert_eq!(head_for(1, ASSAULT, &heads), None);
        let skins = vec![
            Skin { faction: 0, class: ASSAULT, body: "a".into(), head: None },
            Skin { faction: 0, class: SMG, body: "s".into(), head: Some("h".into()) },
        ];
        assert_eq!(pick(&skins, 0, SMG).map(|s| s.body.as_str()), Some("s"));
        assert_eq!(pick(&skins, 0, LMG).map(|s| s.body.as_str()), Some("a"));
        assert_eq!(pick(&skins, 2, LMG), None);
        assert_eq!(parse_table(&write_table(&skins)), skins);
    }

    #[test]
    fn mw2_body_class() {
        assert_eq!(body_class("weapon_smg", "weapon_pistol"), SMG);
        assert_eq!(body_class("weapon_assault", "weapon_shotgun"), SHOTGUN);
        assert_eq!(body_class("weapon_assault", "weapon_pistol"), ASSAULT);
        assert_eq!(body_class("weapon_riot", "weapon_shotgun"), RIOT);
    }
}
