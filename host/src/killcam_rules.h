#pragma once
// MW2's killcam rules (_killcam.gsc and _damage.gsc's Callback_PlayerKilled), and the pure maths of CODV's
// replay (killcam.h): no GTA here, the host tests read it.
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace kcrules {

// Callback_PlayerKilled: the player watches himself die (0.25 + 0.25 + 1.0 s) before the killcam.
inline constexpr float kDeathDelay = 1.5f;
// _killcam.gsc: with no wait for the next life (Team Deathmatch's) it shows 5 s up to the death, 2 s after it.
inline constexpr float kCamTime = 5.0f, kPostDelay = 2.0f;
// Its shortest: "trim camtime down to a minimum of 1 second".
inline constexpr float kMinCamTime = 1.0f;

struct Plan {
    float cam = 0;  // seconds shown before the death (the timer counts them down)
    float post = 0; // and after it
    bool Runs() const { return cam > 0; }
    float Length() const { return cam + post; }
};
// `recorded`: seconds recorded before the death.
inline Plan PlanFor(float recorded) {
    if (!(recorded >= kMinCamTime)) return {};
    return {std::min(kCamTime, recorded), kPostDelay};
}
// The replayed moment, seconds from the death (negative: before it), `elapsed` seconds in.
inline float Moment(const Plan& p, float elapsed) { return std::clamp(elapsed, 0.0f, p.Length()) - p.cam; }
// _killcam.gsc setTenthsTimer(camtime): what it shows.
inline float Timer(const Plan& p, float elapsed) { return std::max(0.0f, p.cam - elapsed); }

// waitSkipKillcamButton: the use button, once it has been let go.
struct Skip {
    bool released = false;
    bool Update(bool pressed) {
        if (!pressed) released = true;
        return pressed && released;
    }
    void Reset() { released = false; }
};

struct V3 {
    float x = 0, y = 0, z = 0;
};
inline float Lerp(float a, float b, float t) { return a + (b - a) * t; }
inline V3 Lerp(V3 a, V3 b, float t) { return {Lerp(a.x, b.x, t), Lerp(a.y, b.y, t), Lerp(a.z, b.z, t)}; }
inline float Turn(float from, float to) { // degrees, the short way round
    float d = std::fmod(to - from, 360.0f);
    if (d > 180.0f) d -= 360.0f;
    if (d < -180.0f) d += 360.0f;
    return d;
}
inline float LerpAngle(float a, float b, float t) { return a + Turn(a, b) * t; }

// Where `at` falls in `n` rising times (`time(i)`): between i and i + 1, `t` of the way (the ends held).
struct Spot {
    std::size_t i = 0, j = 0;
    float t = 0;
};
template <typename Time>
Spot Find(std::size_t n, Time time, float at) {
    if (n == 0) return {};
    if (!(at > time(0))) return {0, 0, 0.0f};
    if (at >= time(n - 1)) return {n - 1, n - 1, 0.0f};
    std::size_t lo = 0, hi = n - 1; // time(lo) < at < time(hi)
    while (hi - lo > 1) {
        const std::size_t mid = (lo + hi) / 2;
        (time(mid) <= at ? lo : hi) = mid;
    }
    const float span = time(hi) - time(lo);
    return {lo, hi, span > 0.0f ? (at - time(lo)) / span : 0.0f};
}

// The killer's view: at the player while the player is ahead of him (GTA's peds have no eyes to follow: how far
// off his body's heading they look here at most), else where his body faces.
inline constexpr float kLookAside = 75.0f;
// Standing still or in cover his body says little of where he looks (GTA's cover turns it along the wall): at the
// player, whatever side he is on. Above this speed (m/s) he runs where he faces.
inline constexpr float kRuns = 1.5f;
inline float LookLimit(float speed) { return speed > kRuns ? kLookAside : 180.0f; }
// Ducked behind something this close (metres) his view would be the wall's: the camera rises over it, up to kLift.
inline constexpr float kBlocked = 3.0f, kLift = 0.9f, kLiftStep = 0.3f;
// `clear(lift)`: whether the view from that much higher passes. The least that does, 0 when none does.
template <typename Clear>
float LiftOver(Clear clear) {
    for (int i = 0; i * kLiftStep < kLift + 0.01f; ++i)
        if (clear(i * kLiftStep)) return i * kLiftStep;
    return 0.0f;
}
struct Look {
    float pitch = 0, heading = 0;
};
inline Look LookFrom(V3 eye, float bodyHeading, V3 target, float limit = kLookAside) {
    const float dx = target.x - eye.x, dy = target.y - eye.y, dz = target.z - eye.z;
    const float flat = std::sqrt(dx * dx + dy * dy);
    if (flat < 0.3f) return {0.0f, bodyHeading};
    const float heading = std::atan2(-dx, dy) * 57.29578f;
    if (std::fabs(Turn(bodyHeading, heading)) > limit) return {0.0f, bodyHeading};
    return {std::atan2(dz, flat) * 57.29578f, heading};
}
// It eases there: the share of the way covered in `dt` seconds.
inline float Ease(float dt, float seconds) { return dt <= 0.0f ? 0.0f : 1.0f - std::exp(-dt / seconds); }

// Where the killing blow landed, as MW2's animation script tells it (CvSoldierDeath.location), from GTA's bone.
inline unsigned HitLocation(int bone) {
    switch (bone) {
    case 31086: return 1;                                                 // SKEL_Head
    case 39317: return 2;                                                 // SKEL_Neck_1
    case 58271: case 63931: case 14201: case 2108:                        // SKEL_L_Thigh, Calf, Foot, Toe0
    case 51826: case 36864: case 52301: case 20781: return 3;             // SKEL_R_...
    default: return 0;
    }
}

} // namespace kcrules
