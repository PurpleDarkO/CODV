//! The legs' yaw under the torso, as MW2 turns a player's body (cg's player angles): the whole model turns by
//! the legs' yaw through tag_origin, and back_low, back_mid and back_up give it back to the torso (0.4, 0.4,
//! 0.2, the shares MW2's controllers use), so the torso and the gun keep facing the view.
//!
//! - Running diagonally, the legs turn into the run (forwards or backwards, 45 degrees) over the forward or
//!   backward run animation; a strafe has its own animation and keeps them square.
//! - Standing, the feet stay planted while the view turns, until it has turned past the swing tolerance, and
//!   then they swing round under it; they never fall more than 90 degrees behind.
//! - The swing's pace is MW2's: faster the further off they are.

use anim_iw4::Local;
use xmodel_runtime::{DObj, PLAYER_CONTROLLER_TAGS, PlayerControllerInput, PlayerControllerResult};

use crate::player::Mw2Player;

const SWING_TOLERANCE: f32 = 40.0; // standing: degrees off before the feet move
const CLAMP_TOLERANCE: f32 = 90.0; // never further off than this
const SWING_SPEED: f32 = 0.3; // degrees per millisecond at the base pace
const DIAGONAL: f32 = 45.0;
const TORSO_SHARES: [f32; 3] = [0.4, 0.4, 0.2];

#[derive(Clone, Copy, Debug, Default)]
pub struct Legs {
    /// Degrees off the view, left positive.
    offset: f32,
    swinging: bool,
    last_view_yaw: Option<f32>,
}

fn normalize(a: f32) -> f32 {
    let mut a = a % 360.0;
    if a > 180.0 {
        a -= 360.0;
    } else if a < -180.0 {
        a += 360.0;
    }
    a
}

/// Where the legs point off the view for this step's move (degrees, left positive), and whether the player
/// moves.
pub fn target(player: &Mw2Player) -> (f32, bool) {
    let ps = &player.ps;
    let (forward, right) = (player.anim.forward, player.anim.right);
    let moving = ps.velocity[0] * ps.velocity[0] + ps.velocity[1] * ps.velocity[1] > 100.0;
    if !moving || (forward == 0 && right == 0) || crate::body::strafing(ps, forward, right) != 0 || right == 0 {
        return (0.0, moving);
    }
    // Forward-right: the legs turn right (negative); backward-right: they turn left, running backwards.
    let side = if right > 0 { -DIAGONAL } else { DIAGONAL };
    (if forward >= 0 { side } else { -side }, moving)
}

impl Legs {
    pub fn offset(&self) -> f32 {
        self.offset
    }

    pub fn tick(&mut self, player: &Mw2Player, dt: f32) {
        let yaw = player.ps.viewangles[1];
        // The view turning leaves the legs where they were (their world yaw holds).
        if let Some(last) = self.last_view_yaw {
            self.offset = normalize(self.offset - normalize(yaw - last));
        }
        self.last_view_yaw = Some(yaw);
        let (want, moving) = target(player);
        let swing = normalize(want - self.offset);
        // Moving, they always follow; standing, only once past the tolerance, and then all the way.
        if moving || swing.abs() > SWING_TOLERANCE {
            self.swinging = true;
        }
        if self.swinging {
            let scale = if swing.abs() < SWING_TOLERANCE * 0.5 {
                0.5
            } else if swing.abs() < SWING_TOLERANCE {
                1.0
            } else {
                2.0
            };
            let step = dt.max(0.0) * 1000.0 * scale * SWING_SPEED;
            if swing.abs() <= step {
                self.offset = want;
                self.swinging = moving;
            } else {
                self.offset += step * swing.signum();
            }
        }
        // Never further behind than the clamp.
        let off = normalize(want - self.offset);
        if off.abs() > CLAMP_TOLERANCE {
            self.offset = normalize(want - CLAMP_TOLERANCE * off.signum());
        }
    }
}

/// After MW2's controllers: the model turned by the legs' yaw at tag_origin and the torso turned back over the
/// three back tags. Prone and leaning keep MW2's controllers as they are (the legs follow the view there).
pub fn apply(dobj: &DObj, locals: &mut [Local], input: PlayerControllerInput, done: PlayerControllerResult, legs: f32) {
    if legs == 0.0 || input.prone || input.lean_frac != 0.0 || !done.tag_origin {
        return;
    }
    let pitch = 2.0 * normalize(input.view_pitch_deg);
    let pitch_shares = [0.2, 0.3, 0.5];
    for i in 0..3 {
        if let Some(bone) = dobj.find(PLAYER_CONTROLLER_TAGS[i]) {
            xmodel_runtime::set_control_tag_angles(
                locals,
                bone,
                [pitch * pitch_shares[i], -legs * TORSO_SHARES[i], 0.0],
            );
        }
    }
    let mut angles = done.tag_origin_angles;
    angles[1] += legs;
    xmodel_runtime::set_local_tag(locals, 0, done.tag_origin_offset, angles);
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn normalizes() {
        assert_eq!(normalize(190.0), -170.0);
        assert_eq!(normalize(-190.0), 170.0);
        assert_eq!(normalize(45.0), 45.0);
    }
}
