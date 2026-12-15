#pragma once
// The sun over Los Santos (sun_light.h), header-only for tests/host_tests.cpp.
#include <algorithm>
#include <cmath>

namespace sunlight {

// GTA's world (x east, y north, z up): the direction to the sun at this hour (rising in the east at 6:00, high
// in the south at 13:00, setting in the west at 20:00), or to the moon by night (lower, from the south-east).
inline void Direction(int hours, int minutes, float out[3]) {
    constexpr float kPi = 3.14159265f;
    const float h = static_cast<float>(hours % 24) + static_cast<float>(minutes) / 60.0f;
    float t = (h - 6.0f) / 14.0f; // 0 sunrise .. 1 sunset
    float maxElev = 65.0f;
    if (t < 0.0f || t > 1.0f) {
        t = 0.35f, maxElev = 40.0f; // the moon
    }
    const float elev = std::max(std::sin(t * kPi) * maxElev, 6.0f) * kPi / 180.0f;
    const float az = t * kPi; // east (0) through south to west (pi)
    const float x = std::cos(az), y = -std::sin(az) * 0.8f;
    const float len = std::sqrt(x * x + y * y);
    out[0] = x / len * std::cos(elev);
    out[1] = y / len * std::cos(elev);
    out[2] = std::sin(elev);
}

// A world direction in the camera's D3D view space (x right, y up, z forward), GTA's rotation in degrees.
inline void ToView(const float w[3], const float rot[3], float out[3]) {
    constexpr float kDeg = 0.01745329252f;
    const float p = rot[0] * kDeg, y = rot[2] * kDeg;
    const float f[3] = {-std::sin(y) * std::cos(p), std::cos(y) * std::cos(p), std::sin(p)};
    const float r[3] = {std::cos(y), std::sin(y), 0};
    const float u[3] = {std::sin(y) * std::sin(p), -std::cos(y) * std::sin(p), std::cos(p)};
    out[0] = r[0] * w[0] + r[1] * w[1] + r[2] * w[2];
    out[1] = u[0] * w[0] + u[1] * w[1] + u[2] * w[2];
    out[2] = f[0] * w[0] + f[1] * w[1] + f[2] * w[2];
}

} // namespace sunlight
