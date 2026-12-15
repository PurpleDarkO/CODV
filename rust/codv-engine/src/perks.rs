//! MW2's perks the player picks: one per tier, as MW2's create-a-class has them, each with its Pro (CODV has
//! no unlocks). MW2's own code reads them as bits in the playerstate's perks (the reload, the aim-in, the
//! sprint, the mantle, the spread, the held breath, the sprint recovery, the melee reach), and Lightweight is
//! MW2's move speed scaler. Scavenger's Pro (Bandolier) is MW2's giveMaxAmmo at spawn (`bandolier_stock`);
//! Scavenger itself, Stopping Power, Hardline, Danger Close and Last Stand act on GTA's side (the host's perk
//! rules; Last Stand's crawl and sidearm are the runtime's, CV_OPT_LAST_STAND).

use movement_iw4::PERK_MARATHON;
use playerstate_iw4::{
    PERK_FASTMANTLE, PERK_HOLDBREATH, PERK_QUICKDRAW, PERK1_EXTENDEDMELEE, PERK1_FASTSPRINTRECOVERY,
};
use weapon_iw4::{PERK_BULLETACCURACY, PERK_FASTRELOAD};

/// Tier 1 (MW2's blue perks).
pub const MARATHON: u8 = 1;
pub const SLEIGHT_OF_HAND: u8 = 2;
pub const SCAVENGER: u8 = 3;
pub const BLING: u8 = 4;
pub const ONE_MAN_ARMY: u8 = 5;
/// Tier 2 (MW2's red perks).
pub const LIGHTWEIGHT: u8 = 1;
pub const STOPPING_POWER: u8 = 2;
pub const HARDLINE: u8 = 3;
pub const DANGER_CLOSE: u8 = 4;
pub const COLD_BLOODED: u8 = 5;
/// Tier 3 (MW2's green perks).
pub const COMMANDO: u8 = 1;
pub const STEADY_AIM: u8 = 2;
pub const LAST_STAND: u8 = 3;
pub const SCRAMBLER: u8 = 4;
pub const NINJA: u8 = 5;
pub const SITREP: u8 = 6;

/// The picks each tier offers, 0 none (the options' values; the INI keeps them).
/// Bling, One Man Army, Cold-Blooded, Scrambler, Ninja and SitRep act on GTA's side (the host's perk rules).
pub const TIER_PICKS: [u8; 3] = [5, 5, 6];

/// MW2's weapon class of the launchers (weapClass rocketlauncher): Bandolier leaves them as they are
/// (_class.gsc gives max ammo to the secondary only when it is no launcher).
const WEAPCLASS_ROCKETLAUNCHER: i32 = 7;

/// A gun's spare rounds at spawn: MW2's start ammo less the magazine, or with Bandolier (Scavenger Pro, MW2's
/// giveMaxAmmo) its max ammo when that is more; launchers keep theirs.
pub fn bandolier_stock(spawn_stock: i32, max_ammo: i32, weap_class: i32, bandolier: bool) -> i32 {
    if bandolier && weap_class != WEAPCLASS_ROCKETLAUNCHER { spawn_stock.max(max_ammo) } else { spawn_stock }
}

/// MW2's Lightweight: the player's move speed scaler (perk_lightWeight).
pub const LIGHTWEIGHT_MOVE_SPEED: f32 = 1.07;

/// The playerstate bits the perks own (cleared when a perk goes).
const OWN: [u32; 2] = [
    PERK_MARATHON | PERK_FASTMANTLE | PERK_FASTRELOAD | PERK_QUICKDRAW | PERK_BULLETACCURACY | PERK_HOLDBREATH,
    PERK1_FASTSPRINTRECOVERY | PERK1_EXTENDEDMELEE,
];

/// The three picks (0 none in each).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct Perks {
    pub tiers: [u8; 3],
}

impl Perks {
    /// Tier `tier` (0..3) set to `pick` (0 none). False for no such tier or pick.
    pub fn set(&mut self, tier: usize, pick: u8) -> bool {
        match TIER_PICKS.get(tier) {
            Some(&max) if pick <= max => {
                self.tiers[tier] = pick;
                true
            }
            _ => false,
        }
    }

    /// The playerstate's perk bits for these picks, each with its Pro:
    /// Marathon (unlimited sprint; Pro: faster climbing), Sleight of Hand (half the reload; Pro: faster
    /// aim-in), Lightweight (Pro: quick aim after sprinting; the speed is `move_speed`), Commando (the melee's
    /// lunge reach; Pro: no fall damage, CODV's fall damage setting), Steady Aim (a tighter hip fire; Pro: a
    /// longer held breath).
    pub fn bits(&self) -> [u32; 2] {
        let mut b = [0u32; 2];
        match self.tiers[0] {
            MARATHON => b[0] |= PERK_MARATHON | PERK_FASTMANTLE,
            SLEIGHT_OF_HAND => b[0] |= PERK_FASTRELOAD | PERK_QUICKDRAW,
            _ => {}
        }
        if self.tiers[1] == LIGHTWEIGHT {
            b[1] |= PERK1_FASTSPRINTRECOVERY;
        }
        match self.tiers[2] {
            COMMANDO => b[1] |= PERK1_EXTENDEDMELEE,
            STEADY_AIM => b[0] |= PERK_BULLETACCURACY | PERK_HOLDBREATH,
            _ => {}
        }
        b
    }

    /// The player's move speed scale (Lightweight's, else MW2's 1).
    pub fn move_speed(&self) -> f32 {
        if self.tiers[1] == LIGHTWEIGHT { LIGHTWEIGHT_MOVE_SPEED } else { 1.0 }
    }

    /// Commando: the melee reaches as far as MW2's lunge.
    pub fn extended_melee(&self) -> bool {
        self.tiers[2] == COMMANDO
    }

    /// Scavenger, and with it its Pro, Bandolier (spawning with max ammo).
    pub fn scavenger(&self) -> bool {
        self.tiers[0] == SCAVENGER
    }

    /// Hardline: every killstreak reward one kill sooner.
    pub fn hardline(&self) -> bool {
        self.tiers[1] == HARDLINE
    }

    /// The playerstate perks with these picks in place of the perks' own bits (other bits kept: CODV's
    /// automantle).
    pub fn apply(&self, perks: &mut [u32; 2]) {
        let b = self.bits();
        for i in 0..2 {
            perks[i] = (perks[i] & !OWN[i]) | b[i];
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn each_pick_sets_its_perk_and_its_pro() {
        let mut p = Perks::default();
        assert_eq!(p.bits(), [0, 0]);
        assert!(p.set(0, SLEIGHT_OF_HAND) && p.set(1, LIGHTWEIGHT) && p.set(2, STEADY_AIM));
        let b = p.bits();
        assert_eq!(b[0] & (PERK_FASTRELOAD | PERK_QUICKDRAW), PERK_FASTRELOAD | PERK_QUICKDRAW);
        assert_eq!(b[0] & (PERK_BULLETACCURACY | PERK_HOLDBREATH), PERK_BULLETACCURACY | PERK_HOLDBREATH);
        assert_eq!(b[1], PERK1_FASTSPRINTRECOVERY);
        assert_eq!(p.move_speed(), LIGHTWEIGHT_MOVE_SPEED);
        assert!(!p.extended_melee());

        assert!(p.set(0, MARATHON) && p.set(2, COMMANDO) && p.set(1, 0));
        let b = p.bits();
        assert_eq!(b[0], PERK_MARATHON | PERK_FASTMANTLE);
        assert_eq!(b[1], PERK1_EXTENDEDMELEE);
        assert_eq!(p.move_speed(), 1.0);
        assert!(p.extended_melee());
    }

    #[test]
    fn no_such_tier_or_pick_is_refused() {
        let mut p = Perks::default();
        assert!(!p.set(0, 6) && !p.set(1, 6) && !p.set(2, 7) && !p.set(3, 1));
        assert_eq!(p, Perks::default());
    }

    #[test]
    fn the_gtas_side_perks_set_no_bits_and_scavenger_brings_bandolier() {
        let mut p = Perks::default();
        assert!(p.set(0, SCAVENGER) && p.set(1, DANGER_CLOSE));
        assert_eq!(p.bits(), [0, 0], "Scavenger and Danger Close are the host's");
        assert!(p.scavenger() && p.move_speed() == 1.0);
        assert!(!p.hardline() && p.set(1, STOPPING_POWER) && p.set(1, HARDLINE));
        assert_eq!(p.bits(), [0, 0]);
        assert!(p.hardline());
        assert!(p.set(2, LAST_STAND) && p.bits() == [0, 0] && !p.extended_melee());
        // Bandolier: max ammo when it is more, launchers as they are.
        assert_eq!(bandolier_stock(90, 210, 0, true), 210);
        assert_eq!(bandolier_stock(90, 60, 0, true), 90);
        assert_eq!(bandolier_stock(90, 210, 0, false), 90);
        assert_eq!(bandolier_stock(1, 3, WEAPCLASS_ROCKETLAUNCHER, true), 1);
    }

    #[test]
    fn applying_keeps_the_other_bits_and_clears_a_dropped_perk() {
        const AUTOMANTLE: u32 = 0x2;
        let mut ps = [0u32, AUTOMANTLE];
        let mut p = Perks::default();
        p.set(0, MARATHON);
        p.set(2, COMMANDO);
        p.apply(&mut ps);
        assert_eq!(ps, [PERK_MARATHON | PERK_FASTMANTLE, AUTOMANTLE | PERK1_EXTENDEDMELEE]);
        p.set(0, 0);
        p.set(2, 0);
        p.apply(&mut ps);
        assert_eq!(ps, [0, AUTOMANTLE]);
    }
}
