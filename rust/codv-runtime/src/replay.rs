//! The last seconds of MW2's soldier (his posed skin after each step, his death included), for the killcam:
//! the host plays the same seconds of GTA's world back and asks for him as he was.
use glam::Mat4;
use std::collections::VecDeque;
use std::sync::Arc;
use std::time::{Duration, Instant};

/// How far back it reaches: MW2's longest killcam here (5 s) with what follows the death, and room to spare.
const KEEP: Duration = Duration::from_millis(10_000);
/// One frame this often: MW2 archives its killcam at the server's 20 a second; this is finer, and blended.
pub const EVERY: Duration = Duration::from_millis(25);

struct Frame {
    at: Instant,
    /// The gun's (and body's) name, as `Viewmodels::pose_world` takes it: which mesh the skin is for.
    gun: Arc<str>,
    skin: Vec<Mat4>,
}

#[derive(Default)]
pub struct Replay {
    frames: VecDeque<Frame>,
}

impl Replay {
    pub fn clear(&mut self) {
        self.frames.clear();
    }

    /// Whether a frame is due.
    pub fn due(&self, now: Instant) -> bool {
        self.frames.back().is_none_or(|f| now.saturating_duration_since(f.at) >= EVERY)
    }

    pub fn push(&mut self, now: Instant, gun: &str, skin: &[Mat4]) {
        if skin.is_empty() || !self.due(now) {
            return;
        }
        let name = match self.frames.back() {
            Some(f) if &*f.gun == gun => Arc::clone(&f.gun),
            _ => Arc::from(gun),
        };
        // The oldest frame's buffer is used again.
        let mut buffer = Vec::new();
        while self.frames.front().is_some_and(|f| now.saturating_duration_since(f.at) > KEEP) {
            buffer = self.frames.pop_front().map(|f| f.skin).unwrap_or_default();
        }
        buffer.clear();
        buffer.extend_from_slice(skin);
        self.frames.push_back(Frame { at: now, gun: name, skin: buffer });
    }

    /// Every gun still in the recording.
    pub fn guns(&self) -> impl Iterator<Item = &str> {
        self.frames.iter().map(|f| &*f.gun)
    }

    /// Him at `at` (between two frames: blended; before the first or after the last: that one).
    pub fn at(&self, at: Instant) -> Option<(&str, Vec<Mat4>)> {
        let next = self.frames.partition_point(|f| f.at <= at);
        let (a, b) = match (next.checked_sub(1).and_then(|i| self.frames.get(i)), self.frames.get(next)) {
            (Some(a), Some(b)) => (a, b),
            (Some(f), None) | (None, Some(f)) => return Some((&f.gun, f.skin.clone())),
            (None, None) => return None,
        };
        let span = b.at.duration_since(a.at).as_secs_f32();
        if a.gun != b.gun || a.skin.len() != b.skin.len() || span <= 0.0 || span > 0.25 {
            return Some((&a.gun, a.skin.clone()));
        }
        let t = at.duration_since(a.at).as_secs_f32() / span;
        // A gun let go (its bones collapsed) goes at once: never half-way to nothing.
        let skin = a.skin.iter().zip(&b.skin).map(|(x, y)| if *y == Mat4::ZERO { *y } else { *x + (*y - *x) * t });
        Some((&a.gun, skin.collect()))
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use glam::Vec3;

    fn at(x: f32) -> Vec<Mat4> {
        vec![Mat4::from_translation(Vec3::new(x, 0.0, 0.0)); 3]
    }

    #[test]
    fn the_last_seconds_play_back_blended() {
        let mut r = Replay::default();
        let t0 = Instant::now();
        let ms = |n: u64| t0 + Duration::from_millis(n);
        assert!(r.at(t0).is_none());
        for i in 0..600u64 {
            r.push(ms(i * 10), "m4", &at(i as f32));
        }
        // Every 25 ms at most: 0, 30, 60...
        assert_eq!(r.frames.len(), 200);
        let (gun, skin) = r.at(ms(3015)).unwrap();
        assert_eq!((gun, skin.len()), ("m4", 3));
        assert!((skin[0].w_axis.x - 301.5).abs() < 0.01, "{}", skin[0].w_axis.x);
        assert_eq!(r.at(ms(99_000)).unwrap().1[0].w_axis.x, 597.0, "after the end: the last");
        // Only the last seconds stay.
        for i in 600..2000u64 {
            r.push(ms(i * 10), "ak47", &at(i as f32));
        }
        assert!(r.frames.len() <= 335 && r.guns().all(|g| g == "ak47"));
        // Another gun, or a gap: no blend across it.
        r.push(ms(20_020), "usp", &at(0.0));
        assert_eq!(r.at(ms(20_005)).unwrap().0, "ak47");
        r.push(ms(24_000), "usp", &at(500.0));
        assert_eq!(r.at(ms(23_000)).unwrap().1[0].w_axis.x, 0.0);
        // A gun let go.
        let mut dropped = at(500.0);
        dropped[2] = Mat4::ZERO;
        r.push(ms(24_030), "usp", &dropped);
        let (_, skin) = r.at(ms(24_015)).unwrap();
        assert_eq!(skin[2], Mat4::ZERO);
        r.clear();
        assert!(r.at(ms(0)).is_none());
    }
}
