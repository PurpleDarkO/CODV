//! The held MW2 weapon's first-person view model behind the ABI: the
//! imported meshes and animations under `<data>/mw2/viewmodels/` (read on
//! first use), one `codv_engine::viewmodel::Rig` for the held weapon, ticked
//! after each `cv_mw2_step`; the host fetches the rig's mesh once per
//! `mesh_id` and its bone matrices every frame (`cv_vm_*`).
use crate::flash::{self, Flashes};
use codv_engine::Mw2Player;
use codv_engine::arms::GunFrame;
use codv_engine::viewmodel::{self as v, Mesh, PlacementFacts, Rig, Timers};
use codv_mw2data::table::{Row, Table};
use codv_mw2data::vm;
use std::collections::{HashMap, HashSet};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex, MutexGuard};
use xmodel_runtime::AnimClip;

/// Meshes kept for the host (the loadout, the frag, the knife and a few past guns).
const MESHES: usize = 8;
/// Copies of each brass model on the rig: the shells in flight at once (the oldest gives its copy up).
const BRASS_COPIES: usize = 10;
/// Brass models per gun at most (a belt-fed gun throws a shell and a link).
const BRASS_MODELS: usize = 2;

/// The imported files, decoded once and shared with the prewarm thread
/// (decoding a weapon's models and animations takes a few hundred ms: done
/// on the game thread it is a visible hitch).
struct Disk {
    dir: PathBuf,
    rows: HashMap<String, Row>,
    models: Mutex<HashMap<String, Arc<vm::Model>>>,
    clips: Mutex<HashMap<String, Option<Arc<AnimClip>>>>,
}

fn locked<T>(m: &Mutex<T>) -> MutexGuard<'_, T> {
    m.lock().unwrap_or_else(|e| e.into_inner())
}

impl Disk {
    // The locks are held only to look up and insert, never while reading or decoding.
    fn model(&self, name: &str) -> Result<Arc<vm::Model>, String> {
        let key = name.to_ascii_lowercase();
        if let Some(m) = locked(&self.models).get(&key) {
            return Ok(Arc::clone(m));
        }
        let path = self.dir.join("models").join(format!("{}.cvm", vm::file_stem(&key)));
        let bytes = std::fs::read(&path).map_err(|e| format!("{}: {e}", path.display()))?;
        let m = Arc::new(vm::read_model(&bytes).map_err(|e| format!("{}: {e}", path.display()))?);
        Ok(Arc::clone(locked(&self.models).entry(key).or_insert(m)))
    }

    fn clip(&self, name: &str) -> Option<Arc<AnimClip>> {
        let key = name.to_ascii_lowercase();
        if let Some(c) = locked(&self.clips).get(&key) {
            return c.clone();
        }
        let path = self.dir.join("anims").join(format!("{}.cva", vm::file_stem(&key)));
        let c =
            std::fs::read(&path).ok().and_then(|b| vm::read_anim(&b).ok()).and_then(|a| v::clip(&a).ok()).map(Arc::new);
        locked(&self.clips).entry(key).or_insert(c).clone()
    }

    /// The brass a gun's shell eject throws (lower-case XModel names), at most `BRASS_MODELS`.
    fn brass(&self, row: &Row) -> Vec<String> {
        match row.s("view_eject_fx") {
            "" => Vec::new(),
            fx => flash::models(&self.dir.join("fx"), fx).into_iter().take(BRASS_MODELS).collect(),
        }
    }

    /// Decodes everything a weapon's rig needs (errors show when it is built).
    fn warm(&self, weapon: &str) {
        let Some(row) = self.rows.get(weapon) else { return };
        let _ = self.model(row.s("hand_model"));
        let _ = self.model(row.s("gun_model"));
        if !row.s("rocket_model").is_empty() {
            let _ = self.model(row.s("rocket_model"));
        }
        for m in self.brass(row) {
            let _ = self.model(&m);
        }
        for prefix in ["xanim", "xanim_right", "xanim_left"] {
            for s in 0..v::SLOTS {
                let n = row.s(&format!("{prefix}.{s}"));
                if !n.is_empty() {
                    self.clip(n);
                }
            }
        }
    }
}

/// The decoded files, for another thread (the host's image prewarm).
#[derive(Clone)]
pub struct Shared(Arc<Disk>);

impl Shared {
    /// The image file stems (as `CvVmDraw` names them) these weapons' view
    /// models draw with, as "c:stem" (colour map) or "n:stem" (normal map);
    /// decodes the models it has not yet.
    pub fn images(&self, weapons: &[String]) -> Vec<String> {
        let mut out: Vec<String> = Vec::new();
        let mut add = |kind: &str, name: &str| {
            let stem = vm::file_stem(&name.to_ascii_lowercase());
            let entry = format!("{kind}:{stem}");
            if !stem.is_empty() && !out.contains(&entry) {
                out.push(entry);
            }
        };
        for w in weapons {
            let Some(row) = self.0.rows.get(w) else { continue };
            let brass = self.0.brass(row);
            let models = [row.s("hand_model"), row.s("gun_model"), row.s("rocket_model")]
                .into_iter()
                .chain(brass.iter().map(String::as_str));
            for model in models {
                if model.is_empty() {
                    continue;
                }
                let Ok(m) = self.0.model(model) else { continue };
                for s in &m.surfaces {
                    add("c", &s.material.color_map);
                    if !s.material.normal_map.starts_with('$') {
                        add("n", &s.material.normal_map);
                    }
                }
            }
            // Its muzzle flash's sprites (the Riot Shield: a bullet's hit on it).
            for fx in [row.s("view_flash_fx"), row.s("view_hit_fx")] {
                if !fx.is_empty() {
                    for stem in flash::images(&self.0.dir.join("fx"), fx) {
                        add("c", &stem);
                    }
                }
            }
        }
        out
    }
}

pub struct Viewmodels {
    disk: Arc<Disk>,
    rig: Option<Rig>,
    /// Weapon ids whose rig could not be built (logged once).
    failed: HashSet<u32>,
    mesh_id: u32,
    /// The meshes handed out, at most `MESHES` (the host fetches each id once).
    meshes: Vec<(u32, Arc<Mesh>)>,
    /// Each weapon keeps its mesh id: switching back to a gun reuses the mesh
    /// the host already holds instead of fetching and uploading it again.
    weapon_mesh: HashMap<u32, u32>,
    next_mesh_id: u32,
    bones: Vec<[f32; 12]>,
    /// MW2's view muzzle flashes, and where the held gun's comes out (its tag_flash, or tag_flash_silenced
    /// with a silencer) with which effect.
    flashes: Flashes,
    flash_tag: Option<usize>,
    flash_fx: String,
    /// MW2's view shell ejects: the held gun's (from its tag_brass) and the rig bones of its brass
    /// copies (per brass model: the first copy's bone).
    ejects: Flashes,
    eject_tag: Option<usize>,
    eject_fx: String,
    brass: Vec<(String, usize)>,
    /// An akimbo pair's left gun: its own muzzle flash and shell eject (the same effects, from its own tags;
    /// its brass shares the rig's copies).
    left_flashes: Flashes,
    left_flash_tag: Option<usize>,
    left_ejects: Flashes,
    left_eject_tag: Option<usize>,
    /// MW2's Riot Shield: a bullet's hit on it (impacts/riotshield_viewmodel_hit) at the shield (the hands'
    /// tag_weapon), `hits` of them waiting for the next tick.
    hit_flashes: Flashes,
    hit_fx: String,
    hit_tag: Option<usize>,
    hits: u32,
}

impl Viewmodels {
    /// None when the setup imported no viewmodels.
    pub fn load(root: Option<&Path>, table: &Table, log: &dyn Fn(&str)) -> Option<Viewmodels> {
        let dir = root?.join("mw2").join("viewmodels");
        if !dir.join("models").is_dir() {
            log("mw2: no imported viewmodels (re-run INSTALL.bat); GTA's weapon models stay");
            return None;
        }
        let rows = table
            .weapons
            .iter()
            .filter(|r| !r.s("gun_model").is_empty())
            .map(|r| (r.name.clone(), r.clone()))
            .collect::<HashMap<_, _>>();
        log(&format!("mw2: viewmodels for {} weapons in {}", rows.len(), dir.display()));
        let flashes = Flashes::new(dir.join("fx"));
        let ejects = Flashes::for_models(dir.join("fx"));
        let left_flashes = Flashes::new(dir.join("fx"));
        let hit_flashes = Flashes::new(dir.join("fx"));
        let left_ejects = Flashes::for_models(dir.join("fx"));
        Some(Viewmodels {
            disk: Arc::new(Disk { dir, rows, models: Mutex::default(), clips: Mutex::default() }),
            rig: None,
            failed: HashSet::new(),
            mesh_id: 0,
            meshes: Vec::new(),
            weapon_mesh: HashMap::new(),
            next_mesh_id: 0,
            bones: Vec::new(),
            flashes,
            flash_tag: None,
            flash_fx: String::new(),
            ejects,
            eject_tag: None,
            eject_fx: String::new(),
            brass: Vec::new(),
            left_flashes,
            left_flash_tag: None,
            left_ejects,
            left_eject_tag: None,
            hit_flashes,
            hit_fx: String::new(),
            hit_tag: None,
            hits: 0,
        })
    }

    pub fn shared(&self) -> Shared {
        Shared(Arc::clone(&self.disk))
    }

    /// Decodes these weapons' models and animations on a background thread,
    /// so the rig is built from memory when one is first held.
    pub fn prewarm(&self, weapons: Vec<String>) {
        let disk = Arc::clone(&self.disk);
        let _ = std::thread::Builder::new().name("codv-vm-prewarm".into()).spawn(move || {
            for w in weapons {
                disk.warm(&w);
            }
        });
    }

    /// The rig, and its brass copies (per brass model: the first copy's bone).
    fn build(&self, id: u32, name: &str, dressed_as: &str) -> Result<(Rig, Vec<(String, usize)>), String> {
        let disk = &self.disk;
        let row = disk.rows.get(name).ok_or_else(|| format!("{name}: no viewmodel was imported"))?;
        // An underbarrel weapon shows its gun's parts (the gun's hidden tags: its sights, its silencer).
        let parts = disk.rows.get(dressed_as).unwrap_or(row);
        let hands = disk.model(row.s("hand_model"))?;
        let gun = disk.model(row.s("gun_model"))?;
        let clips_of = |prefix: &str| -> Vec<_> {
            (0..v::SLOTS)
                .map(|s| {
                    let n = row.s(&format!("{prefix}.{s}")).to_owned();
                    if n.is_empty() { None } else { disk.clip(&n) }
                })
                .collect()
        };
        let clips = clips_of("xanim");
        let hide: Vec<String> = parts.s("hide_tags").split(',').filter(|t| !t.is_empty()).map(str::to_owned).collect();
        // The rocket on a loaded launcher (the RPG-7's), when the setup imported it.
        let rocket = match row.s("rocket_model") {
            "" => None,
            n => disk.model(n).ok(),
        };
        // An akimbo pair (the setup imported both hands' animations): MW2's two view models, one gun in each
        // hand. Idle (slot 1) and fire (slot 3) in both hands, or the one gun as before.
        let akimbo = [1, 3]
            .iter()
            .all(|s| !row.s(&format!("xanim_right.{s}")).is_empty() && !row.s(&format!("xanim_left.{s}")).is_empty());
        let mut rig = if akimbo {
            Rig::build_akimbo(
                id,
                &hands,
                &gun,
                &hide,
                clips_of("xanim_right"),
                clips_of("xanim_left"),
                Timers::from_row(row),
                PlacementFacts::from_row(row),
            )?
        } else {
            Rig::build_with_rocket(
                id,
                &hands,
                &gun,
                rocket.as_deref(),
                &hide,
                clips,
                Timers::from_row(row),
                PlacementFacts::from_row(row),
            )?
        };
        // The brass its shell eject throws, when the gun has a tag_brass to throw it from.
        let mut brass = Vec::new();
        if rig.bone("tag_brass").is_some() {
            for m in disk.brass(row) {
                let Ok(model) = disk.model(&m) else { continue };
                if let Some(first) = rig.add_copies(&model, BRASS_COPIES) {
                    brass.push((m, first));
                }
            }
        }
        Ok((rig, brass))
    }

    /// After the weapon's tick: (re)build the rig for the held weapon, then
    /// animate and place it. `dressed_as`: the gun whose parts the view model shows ("": `name`'s own; an
    /// underbarrel weapon's: its gun's), `id` then a key of its own for that pair.
    #[allow(clippy::too_many_arguments)]
    pub fn tick(
        &mut self,
        id: u32,
        name: &str,
        dressed_as: &str,
        player: &Mw2Player,
        frame: &GunFrame,
        dt: f32,
        log: &dyn Fn(&str),
    ) {
        if id == 0 {
            self.rig = None;
            self.clear_effects();
            return;
        }
        if self.rig.as_ref().is_none_or(|r| r.weapon != id) {
            self.rig = None;
            if self.failed.contains(&id) {
                return;
            }
            match self.build(id, name, dressed_as) {
                Ok((rig, brass)) => {
                    let row = self.disk.rows.get(name);
                    let silenced = name.contains("silencer");
                    self.flash_tag =
                        silenced.then(|| rig.bone("tag_flash_silenced")).flatten().or_else(|| rig.bone("tag_flash"));
                    self.flash_fx = row.map_or(String::new(), |r| r.s("view_flash_fx").to_owned());
                    self.hit_fx = row.map_or(String::new(), |r| r.s("view_hit_fx").to_owned());
                    self.hit_tag = if self.hit_fx.is_empty() { None } else { rig.bone("tag_weapon") };
                    self.eject_tag = rig.bone("tag_brass").filter(|_| !brass.is_empty());
                    let left = rig.left();
                    self.left_flash_tag = left.and_then(|l| {
                        silenced.then(|| l.bone("tag_flash_silenced")).flatten().or_else(|| l.bone("tag_flash"))
                    });
                    self.left_eject_tag = left.and_then(|l| l.bone("tag_brass")).filter(|_| !brass.is_empty());
                    self.eject_fx = if self.eject_tag.is_some() {
                        row.map_or(String::new(), |r| r.s("view_eject_fx").to_owned())
                    } else {
                        String::new()
                    };
                    self.brass = brass;
                    let known = self.weapon_mesh.get(&id).copied().filter(|m| self.meshes.iter().any(|(k, _)| k == m));
                    if let Some(m) = known {
                        self.mesh_id = m;
                        self.rig = Some(rig);
                    } else {
                        self.next_mesh_id = self.next_mesh_id.wrapping_add(1).max(1);
                        self.mesh_id = self.next_mesh_id;
                        // The host may still be drawing an older mesh: keep a few, never the current one.
                        if self.meshes.len() >= MESHES {
                            self.meshes.remove(0);
                        }
                        self.meshes.push((self.mesh_id, Arc::clone(rig.mesh())));
                        self.weapon_mesh.insert(id, self.mesh_id);
                        log(&format!(
                            "mw2: viewmodel {name}{}: {} bones, {} triangles, {} draws{}",
                            if rig.is_akimbo() { " (akimbo: a gun in each hand)" } else { "" },
                            rig.bone_count(),
                            rig.mesh().indices.len() / 3,
                            rig.mesh().draws.len(),
                            if self.brass.is_empty() {
                                String::new()
                            } else {
                                let names: Vec<&str> = self.brass.iter().map(|(m, _)| m.as_str()).collect();
                                format!(", shell eject {} ({})", self.eject_fx, names.join(", "))
                            }
                        ));
                        self.rig = Some(rig);
                    }
                }
                Err(e) => {
                    log(&format!("mw2: no viewmodel for {name}: {e}"));
                    self.failed.insert(id);
                    return;
                }
            }
        }
        if let Some(rig) = self.rig.as_mut() {
            rig.tick(player, frame, dt);
            let tags: Vec<usize> =
                [self.flash_tag.unwrap_or(0), self.eject_tag.unwrap_or(0), self.hit_tag.unwrap_or(0)].into();
            let (bones, placed) = rig.skin_with_tags(&tags);
            self.bones = bones;
            // A shot of the gun in hand (not a grenade's throw view) flashes at its muzzle and throws its
            // brass from the ejection port; an akimbo pair's right gun here, its left one below.
            let shot = frame.hand(false).fired && frame.offhand_view.is_none();
            let fire = (shot && !self.flash_fx.is_empty()).then_some(self.flash_fx.as_str());
            let eject = (shot && !self.eject_fx.is_empty()).then_some(self.eject_fx.as_str());
            let ps = &player.ps;
            let eye = [ps.origin[0], ps.origin[1], ps.origin[2] + ps.view_height_current];
            let view = flash::view_to_world(eye, ps.viewangles);
            let flash_at = self.flash_tag.and(placed.first().copied());
            let eject_at = self.eject_tag.and(placed.get(1).copied());
            self.flashes.tick(dt * 1000.0, flash_at, view, fire, log);
            self.ejects.set_floor(Some(ps.origin[2]));
            self.ejects.tick(dt * 1000.0, eject_at, view, eject, log);
            // The left gun of a pair: the same effects from its own muzzle and ejection port.
            let (mut left_flash_at, mut left_eject_at) = (None, None);
            if let Some(l) = rig.left() {
                let tags = [self.left_flash_tag.unwrap_or(0), self.left_eject_tag.unwrap_or(0)];
                let (_, placed) = l.skin_with_tags(&tags);
                left_flash_at = self.left_flash_tag.and(placed.first().copied());
                left_eject_at = self.left_eject_tag.and(placed.get(1).copied());
            }
            let left_shot = frame.left.is_some_and(|p| p.left_fired) && frame.offhand_view.is_none();
            let fire = (left_shot && !self.flash_fx.is_empty()).then_some(self.flash_fx.as_str());
            let eject = (left_shot && !self.eject_fx.is_empty()).then_some(self.eject_fx.as_str());
            self.left_flashes.tick(dt * 1000.0, left_flash_at, view, fire, log);
            self.left_ejects.set_floor(Some(ps.origin[2]));
            self.left_ejects.tick(dt * 1000.0, left_eject_at, view, eject, log);
            // Bullets the Riot Shield stopped (shield_hit): MW2's hit on it, one a tick.
            let hit_at = self.hit_tag.and(placed.get(2).copied());
            let hit = (self.hits > 0 && hit_at.is_some() && !self.hit_fx.is_empty()).then_some(self.hit_fx.as_str());
            self.hits = self.hits.saturating_sub(1);
            self.hit_flashes.tick(dt * 1000.0, hit_at, view, hit, log);
            self.place_brass();
        }
    }

    /// A bullet the Riot Shield stopped: MW2's hit on it at the next tick (none without the shield in hand).
    pub fn shield_hit(&mut self) {
        if !self.hit_fx.is_empty() {
            self.hits = (self.hits + 1).min(3);
        }
    }

    fn clear_effects(&mut self) {
        self.hits = 0;
        self.hit_flashes.clear();
        self.flashes.clear();
        self.ejects.clear();
        self.left_flashes.clear();
        self.left_ejects.clear();
    }

    /// The brass in flight onto its copies' bones (newest first; copies left over stay collapsed).
    fn place_brass(&mut self) {
        let mut thrown = self.ejects.thrown();
        thrown.extend(self.left_ejects.thrown());
        for (model, first) in &self.brass {
            let mut slot = 0;
            for t in thrown.iter().rev().filter(|t| &*t.model == model.as_str()) {
                if slot >= BRASS_COPIES {
                    break;
                }
                if let Some(b) = self.bones.get_mut(first + slot) {
                    let c = t.at.to_cols_array_2d();
                    *b = [
                        c[0][0], c[1][0], c[2][0], c[3][0], c[0][1], c[1][1], c[2][1], c[3][1], c[0][2], c[1][2],
                        c[2][2], c[3][2],
                    ];
                }
                slot += 1;
            }
        }
    }

    /// The first bone of the brass copies (the host collapses them when shell ejects are off); 0: none.
    pub fn brass_bone(&self) -> u32 {
        self.brass.iter().map(|(_, b)| *b as u32).min().unwrap_or(0)
    }

    /// The muzzle flash this frame: sprites in the view model's space and lights in MW2's world.
    pub fn flash(&self) -> (Vec<flash::Quad>, Vec<flash::Light>) {
        if self.rig.is_none() {
            return (Vec::new(), Vec::new());
        }
        let (mut quads, mut lights) = self.flashes.draw();
        for f in [&self.left_flashes, &self.hit_flashes] {
            let (q, l) = f.draw();
            quads.extend(q);
            lights.extend(l);
        }
        (quads, lights)
    }

    /// The notetracks the view model crossed since the last call (F5a sounds).
    pub fn take_notes(&mut self) -> Vec<String> {
        self.rig.as_mut().map(Rig::take_notes).unwrap_or_default()
    }

    /// Hide until the next tick (the mode stopped).
    pub fn reset(&mut self) {
        self.rig = None;
        self.bones.clear();
        self.clear_effects();
    }

    /// (mesh id, bones, ADS fraction, ADS zoom FOV) of the last tick.
    pub fn frame(&self) -> Option<(u32, &[[f32; 12]], f32, f32)> {
        let rig = self.rig.as_ref()?;
        let (fov, ads) = rig.zoom();
        (!self.bones.is_empty()).then_some((self.mesh_id, self.bones.as_slice(), ads, fov))
    }

    pub fn mesh(&self, id: u32) -> Option<&Arc<Mesh>> {
        self.meshes.iter().find(|(m, _)| *m == id).map(|(_, mesh)| mesh)
    }
}
