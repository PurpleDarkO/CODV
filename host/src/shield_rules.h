#pragma once
// MW2's Riot Shield against GTA's gunfire (pure rules, host_tests): held up it stops what comes from in front
// of the player, carried on the back (another weapon in hand) what comes from behind. GTA has no shield and
// cannot tell where a bullet came from once it hit, so the host decides before: while every armed hostile with
// a line of sight to the player is on the side the shield covers, the player is bulletproof (no damage, no hit
// reaction); one on another side and its shots, like everyone's, hurt.
#include <cmath>

namespace shield {

enum Where : int { kNone = 0, kFront = 1, kBack = 2 };

// The half-angle the shield covers around the way the player faces (front) or the opposite way (back),
// degrees. MW2 stops what hits the shield's model; this is its width seen from the player.
inline constexpr float kHalfArc = 55.0f;

// Whether a hit from `from` (GTA x, y) on a player at `at` facing GTA heading `heading` (degrees, 0 north,
// counter-clockwise) is stopped by the shield `where`. Nothing is stopped from right on top of the player.
inline bool Stops(int where, float heading, const float at[2], const float from[2]) {
    if (where != kFront && where != kBack) return false;
    const float dx = from[0] - at[0], dy = from[1] - at[1];
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < 0.05f) return false;
    const float h = heading * 3.14159265f / 180.0f;
    float fx = -std::sin(h), fy = std::cos(h);
    if (where == kBack) fx = -fx, fy = -fy;
    const float cosine = (dx * fx + dy * fy) / len;
    return cosine >= std::cos(kHalfArc * 3.14159265f / 180.0f);
}

// Whether the shield `where` covers every one of `n` threats at `from` (x, y pairs): the player is then
// bulletproof. False without a shield; true with no threat.
inline bool CoversAll(int where, float heading, const float at[2], const float (*from)[2], int n) {
    if (where != kFront && where != kBack) return false;
    for (int i = 0; i < n; ++i)
        if (!Stops(where, heading, at, from[i])) return false;
    return true;
}

} // namespace shield
