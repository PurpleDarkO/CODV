#pragma once
// MW2's Blast Shield's share of an explosion's damage (pure; blast_shield.h drives it in the game).

namespace blastshield {

// MW2's share of an explosion's damage the wearer takes (perk_blastShield 45 / 100).
inline constexpr float kTaken = 0.45f;

// The health to leave after an explosion took `before - after` (only kTaken of it counts).
inline int Shielded(int before, int after) {
    if (after >= before) return after;
    const float taken = static_cast<float>(before - after) * kTaken;
    return before - static_cast<int>(taken + 0.5f);
}

} // namespace blastshield
