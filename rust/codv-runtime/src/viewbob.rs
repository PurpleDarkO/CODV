//! MW2's first-person view origin movement: the bob of the eye with every step (cg's view origin bob: up and
//! down twice a stride, side to side once, scaled by the speed and the stance, larger sprinting) and the dip
//! of a landing (cg's land change: down at once, back over 300 ms). pmove moves the feet alone; MW2's camera
//! adds these on top, and without them the view glides over the ground.

use playerstate_iw4::PlayerState;
use weapon_iw4 as w;

#[derive(Default)]
pub struct ViewBob {
    /// The last step's feet height, vertical speed and ground contact (units, units per second).
    prev: Option<(f32, f32, bool)>,
    /// Milliseconds since the last landing that dips the view (None: none running).
    land_ms: Option<i32>,
    land_change: f32,
}

impl ViewBob {
    /// After a step: the offset to add to the camera (units, MW2's world axes). `scoped`: a sniper scope's
    /// overlay fills the screen (no bob, as MW2).
    pub fn step(&mut self, ps: &PlayerState, on_ground: bool, msec: u32, scoped: bool) -> [f32; 3] {
        if let Some((z, vz, was_ground)) = self.prev
            && !was_ground
            && on_ground
            && let Some(fall) = w::crash_land_fall_height(ps.gravity, z, ps.origin[2], vz)
        {
            let dip = w::crash_land_view_dip(fall);
            if dip > 0 {
                self.land_change = -(dip as f32);
                self.land_ms = Some(0);
            }
        }
        self.prev = Some((ps.origin[2], ps.velocity[2], on_ground));
        let mut out = [0.0_f32; 3];
        if let Some(t) = self.land_ms.as_mut() {
            *t += msec as i32;
            if *t as f32 >= w::LAND_END_MS {
                self.land_ms = None;
            } else {
                out[2] += w::land_origin_z(*t as f32, self.land_change);
            }
        }
        let gate = w::should_apply_view_org_bob(
            true,
            ps.pm_type,
            ps.other_flags,
            ps.link_flags,
            ps.e_flags,
            ps.f_weapon_pos_frac,
            i32::from(scoped),
        );
        if gate && on_ground {
            let xyspeed = (ps.velocity[0] * ps.velocity[0] + ps.velocity[1] * ps.velocity[1]).sqrt();
            let bob = w::view_org_bob(w::ViewOrgBobInputs {
                bob_cycle: (ps.bob_cycle as u32 & 0xff) as u8,
                xyspeed,
                view_height_target: ps.view_height_target,
                pm_flags: ps.pm_flags as u32,
                weapon_pos_frac: ps.f_weapon_pos_frac,
                perks0: ps.perks[0],
            });
            // Sideways along the view's right (MW2's yaw: left positive).
            let (s, c) = ps.viewangles[1].to_radians().sin_cos();
            out[0] += s * bob.horizontal;
            out[1] -= c * bob.horizontal;
            out[2] += bob.vertical;
        }
        out
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn still_and_running() {
        let mut ps = PlayerState::ZERO;
        let mut vb = ViewBob::default();
        assert_eq!(vb.step(&ps, true, 16, false), [0.0; 3], "standing still: no bob");
        ps.velocity = [190.0, 0.0, 0.0];
        let mut moved = 0.0_f32;
        for i in 0..64 {
            ps.bob_cycle = i * 4;
            let o = vb.step(&ps, true, 16, false);
            moved = moved.max(o[2].abs()).max(o[1].abs());
            assert!(o[2].abs() <= w::VIEW_BOB_MAX && o[1].abs() <= w::VIEW_BOB_MAX);
        }
        assert!(moved > 0.3, "running bobs the view: {moved}");
    }

    #[test]
    fn landing_dips_then_returns() {
        let mut ps = PlayerState { gravity: 800, ..PlayerState::ZERO };
        let mut vb = ViewBob::default();
        ps.origin = [0.0, 0.0, 100.0];
        ps.velocity = [0.0, 0.0, -500.0];
        vb.step(&ps, false, 16, false);
        ps.origin = [0.0, 0.0, 92.0];
        let first = vb.step(&ps, true, 16, false);
        assert!(first[2] < 0.0, "the view dips on landing: {first:?}");
        let mut last = first;
        for _ in 0..40 {
            last = vb.step(&ps, true, 16, false);
        }
        assert_eq!(last, [0.0; 3], "and comes back");
    }
}
