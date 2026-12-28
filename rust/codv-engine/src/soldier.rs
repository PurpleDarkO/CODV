//! The Create-a-Class soldier: MW2's multiplayer soldier (a body and a head) holding a gun's world model in
//! MW2's stand pose (`pb_stand_alert*`), placed in front of the camera for the class screen. It shares the
//! view model's output: a mesh and per-bone skinning matrices in D3D view space (inches), so the host draws
//! it with the view model's renderer.

use crate::viewmodel::{Mesh, append_model, hidden_words, iw_to_d3d, pose_src};
use codv_mw2data::vm;
use glam::{Mat4, Vec3};
use std::sync::Arc;
use xmodel_runtime::{AnimClip, AnimInstance, Attach, DObj, TP_HEAD_ATTACH_TAG, tp_weapon_attach_tag};

/// Where the soldier stands in front of MW2's backdrop (his feet in view space: D3D axes, inches): a little right
/// of centre, far enough for the whole body to fit `FOV_Y`, below the eye.
pub const PLACE: [f32; 3] = [14.0, -40.0, 130.0];
/// The vertical field of view the soldier is framed for (degrees).
pub const FOV_Y: f32 = 40.0;
/// How far he is turned from facing the camera (degrees, to his left: MW2's three-quarter view).
pub const TURN: f32 = 25.0;

/// One posed soldier with one gun.
pub struct Soldier {
    dobj: DObj,
    clip: Arc<AnimClip>,
    tracks: Vec<Option<usize>>,
    mesh: Arc<Mesh>,
    /// The bones of the gun (or guns) in his hands.
    held: std::ops::Range<usize>,
    time: f32,
}

impl Soldier {
    /// The soldier `body` (with `head` on its j_spine4) holding `gun` on its weapon tag, posed by `pose`. The gun's
    /// world model carries every attachment: `hide_tags` (the variant's, as in first person) leaves out those it
    /// lacks. `akimbo`: a second gun in the left hand (tag_weapon_left). As MW2 carries a Riot Shield:
    /// `left_hand` puts `gun` (the shield) on tag_weapon_left instead of the right hand, and `shield_back` hangs a
    /// stowed shield on tag_shield_back (when the body has those tags).
    pub fn build(
        body: &vm::Model,
        head: Option<&vm::Model>,
        gun: &vm::Model,
        hide_tags: &[String],
        akimbo: bool,
        pose: Arc<AnimClip>,
        left_hand: bool,
        shield_back: Option<&vm::Model>,
    ) -> Result<Self, String> {
        let has = |t: &str| body.bone_names.iter().any(|n| n == t);
        let tag = if left_hand && has("tag_weapon_left") {
            "tag_weapon_left"
        } else {
            tp_weapon_attach_tag(&body.bone_names).ok_or_else(|| format!("{} has no weapon tag", body.name))?
        };
        let shield_back = shield_back.filter(|_| has("tag_shield_back"));
        let sp = shield_back.map(pose_src);
        let (bp, gp) = (pose_src(body), pose_src(gun));
        let hp = head.filter(|_| body.bone_names.iter().any(|n| n == TP_HEAD_ATTACH_TAG)).map(pose_src);
        let mut models = vec![(&bp, None)];
        if let Some(hp) = &hp {
            models.push((hp, Some(Attach { parent_model: 0, tag: TP_HEAD_ATTACH_TAG.into() })));
        }
        models.push((&gp, Some(Attach { parent_model: 0, tag: tag.into() })));
        let left = akimbo && body.bone_names.iter().any(|n| n == "tag_weapon_left") && tag != "tag_weapon_left";
        if left {
            models.push((&gp, Some(Attach { parent_model: 0, tag: "tag_weapon_left".into() })));
        }
        if let Some(sp) = &sp {
            models.push((sp, Some(Attach { parent_model: 0, tag: "tag_shield_back".into() })));
        }
        let dobj = DObj::build(&models).map_err(|e| format!("{} + {}: {e}", body.name, gun.name))?;
        if dobj.bone_count() > 256 {
            return Err(format!("{} + {}: more than 256 bones", body.name, gun.name));
        }
        let mut mesh = Mesh::default();
        append_model(&mut mesh, body, 0, &[0; 6])?;
        let mut base = body.bone_names.len();
        if let (Some(h), Some(_)) = (head, &hp) {
            append_model(&mut mesh, h, base, &[0; 6])?;
            base += h.bone_names.len();
        }
        let hide = hidden_words(gun, hide_tags);
        append_model(&mut mesh, gun, base, &hide)?;
        let mut next = base + gun.bone_names.len();
        if left {
            append_model(&mut mesh, gun, next, &hide)?;
            next += gun.bone_names.len();
        }
        let held = base..next;
        if let Some(sh) = shield_back {
            append_model(&mut mesh, sh, next, &[0; 6])?;
        }
        let tracks = dobj.tracks_for(&pose);
        Ok(Soldier { dobj, clip: pose, tracks, mesh: Arc::new(mesh), held, time: 0.0 })
    }

    /// The pose plays on (MW2's idle breathing), looping.
    pub fn tick(&mut self, dt: f32) {
        let length = self.clip.duration().max(0.001);
        if dt.is_finite() && dt > 0.0 {
            self.time = (self.time + dt) % length;
        }
    }

    pub fn mesh(&self) -> &Arc<Mesh> {
        &self.mesh
    }

    pub fn bone_count(&self) -> usize {
        self.dobj.bone_count()
    }

    /// Skinning matrices (bind model space to D3D view space, inches), 3x4 row-major, as `Rig::skin`, with his
    /// feet at `at` (view space, inches), facing the camera, in his stand pose.
    pub fn skin(&self, at: [f32; 3]) -> Vec<[f32; 12]> {
        let instances =
            [AnimInstance { clip: &self.clip, tracks: &self.tracks, time: self.time, weight: 1.0, parts: None }];
        let world = self.dobj.pose(&instances, &self.dobj.all_parts(), Mat4::IDENTITY);
        // MW2's axes (x forward, y left, z up) turned to face the camera (his forward toward -z), then moved
        // to `at`: iw_to_d3d takes x forward to +z, so half a turn (and TURN) about MW2's up first.
        let place = Mat4::from_translation(Vec3::from_array(at))
            * iw_to_d3d()
            * Mat4::from_rotation_z((180.0 + TURN).to_radians());
        rows(&self.dobj.skin_matrices(&world), place)
    }

    /// His DObj (body, head, gun), for a pose of its own (MW2's third-person animation: `Body::pose_on`).
    pub fn dobj(&self) -> &DObj {
        &self.dobj
    }

    /// Skinning matrices in his model space (MW2's axes and units, feet at the origin) for `world`, a pose of
    /// `dobj()`; `rows` places them.
    pub fn skin_posed(&self, world: &[Mat4]) -> Vec<Mat4> {
        self.dobj.skin_matrices(world)
    }

    /// `skin_posed` without the gun: the dead drop theirs.
    pub fn skin_unarmed(&self, world: &[Mat4]) -> Vec<Mat4> {
        let mut skin = self.skin_posed(world);
        if let Some(gun) = skin.get_mut(self.held.clone()) {
            gun.fill(Mat4::ZERO);
        }
        skin
    }
}

/// `skin` (model space) placed by `place` (model space to D3D view space, inches), 3x4 row-major as `Rig::skin`.
pub fn rows(skin: &[Mat4], place: Mat4) -> Vec<[f32; 12]> {
    skin.iter()
        .map(|m| {
            let c = (place * *m).to_cols_array_2d();
            [c[0][0], c[1][0], c[2][0], c[3][0], c[0][1], c[1][1], c[2][1], c[3][1], c[0][2], c[1][2], c[2][2], c[3][2]]
        })
        .collect()
}
