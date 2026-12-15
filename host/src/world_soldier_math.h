#pragma once
// worldsoldier::ModelToView (world_soldier.h), header-only for tests/host_tests.cpp.
#include <cmath>

namespace worldsoldier {

// `tilt`: degrees his body pitches nose-up along his heading, `roll`: degrees his left side rises (prone on a
// slope, as MW2 lays a prone player along the ground); 0 upright.
inline void ModelToView(const float pos[3], float heading, float pedOffset, const float cam[3], const float rot[3],
                        float out[12], float tilt = 0.0f, float roll = 0.0f) {
    constexpr float kInch = 0.0254f, kDeg = 0.01745329252f;
    // Model (inches; x forward, y left, z up) to the ped's space (metres; y forward, x right): x -> +y, y -> -x.
    // Then the ped's heading about z and its position, its feet pedOffset under its origin.
    const float h = heading * kDeg, ch = std::cos(h), sh = std::sin(h);
    // Columns of model -> world (rotation and scale), and the origin.
    const float t = tilt * kDeg, ct = std::cos(t), st = std::sin(t);
    const float q = roll * kDeg, cq = std::cos(q), sq = std::sin(q);
    // Level axes: forward, left, up. Pitched about the left (forward rises), then rolled about the new forward
    // (the left rises).
    const float f0[3] = {-sh, ch, 0}, l0[3] = {-ch, -sh, 0};
    const float f1[3] = {f0[0] * ct, f0[1] * ct, st};
    const float u1[3] = {-f0[0] * st, -f0[1] * st, ct};
    float mx[3], my[3], mz[3];
    for (int a = 0; a < 3; ++a) {
        mx[a] = f1[a] * kInch;                          // model +x: the ped's forward
        my[a] = (l0[a] * cq + u1[a] * sq) * kInch;      // model +y: the ped's left
        mz[a] = (-l0[a] * sq + u1[a] * cq) * kInch;     // model +z: up
    }
    const float mo[3] = {pos[0], pos[1], pos[2] - pedOffset};
    // The camera's axes (GTA: forward from pitch and heading; right level; up their cross).
    const float p = rot[0] * kDeg, y = rot[2] * kDeg;
    const float f[3] = {-std::sin(y) * std::cos(p), std::cos(y) * std::cos(p), std::sin(p)};
    const float r[3] = {std::cos(y), std::sin(y), 0};
    const float u[3] = {std::sin(y) * std::sin(p), -std::cos(y) * std::sin(p), std::cos(p)};
    const float* axes[3] = {r, u, f};
    constexpr float kToInch = 39.3700787f;
    for (int row = 0; row < 3; ++row) {
        const float* a = axes[row];
        const auto dot = [a](const float v[3]) { return a[0] * v[0] + a[1] * v[1] + a[2] * v[2]; };
        const float d[3] = {mo[0] - cam[0], mo[1] - cam[1], mo[2] - cam[2]};
        out[row * 4 + 0] = dot(mx) * kToInch;
        out[row * 4 + 1] = dot(my) * kToInch;
        out[row * 4 + 2] = dot(mz) * kToInch;
        out[row * 4 + 3] = dot(d) * kToInch;
    }
}

} // namespace worldsoldier
