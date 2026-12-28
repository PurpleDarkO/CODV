#pragma once
// D3D11 pass for Modern Warfare 2's first-person view model (render thread):
// the arms and gun the runtime animates (CvVmVertex mesh, one 3x4 matrix per
// bone in view space) skinned on the GPU and drawn over GTA's frame with
// their own depth buffer and MW2's field of view, as MW2 draws its view model
// (never clipping into walls). Colour maps are sRGB, normal maps DXT5 with
// X in alpha (MW2's layout). Independent of ScriptHookV.
#include "codv_runtime.h"
#include "dds.h"
#include "heartbeat_rules.h"

#include <atomic>
#include <windows.h>
#include <d3d11.h>
#include <dxgi.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace vmrender {
using LogFn = void (*)(const char*);

struct Draw {
    UINT first = 0, count = 0, flags = 0; // CvVmDrawFlags
    int color = -1, normal = -1;          // into Mesh::textures
    int detail = -1;                      // MW2's detail map (camouflage, paint grain): colour times twice it
    float detailScale[2] = {1, 1};        // its tiling over the UVs
    float uv[4] = {};                     // its UVs' bounds (u0, v0, u1, v1): the heartbeat screen's display
};

struct Mesh {
    std::uint32_t id = 0;
    std::vector<CvVmVertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<Draw> draws;
    std::vector<std::shared_ptr<const dds::Texture>> textures;
    bool tracker = false; // a heartbeat sensor's screen is on the gun (CV_VM_DRAW_TRACKER)
};

// One sprite of MW2's view muzzle flash (CvVmFxQuad): corners in view space (inches), atlas cell, colour
// (linear 0..1), added or alpha-blended, its colour map.
struct FxQuad {
    float corners[4][3] = {};
    float uv[4] = {0, 0, 1, 1};
    float rgba[4] = {1, 1, 1, 1};
    bool additive = false;
    std::shared_ptr<const dds::Texture> texture;
};

struct Frame {
    bool visible = false;
    std::shared_ptr<const Mesh> mesh;
    std::vector<float> bones; // 12 per bone
    float fovY = 51.0f;       // vertical degrees
    float light = 1.0f;       // key light intensity (time of day, interiors)
    float ambient = 0.35f;
    bool scene = true;        // light it by the frame behind it too (else `light` and `ambient` alone)
    bool sun = false;         // the key light from sunView (GTA's sun), else above and behind the eye
    float sunView[3] = {};
    // GTA's HUD the gun must stay under (the radar in the bottom left corner): screen fractions x0, y0, x1,
    // y1 of a box left out of the gun (x1 <= x0: none).
    float keepOut[4] = {};
    float keepOutAlpha = 0.18f; // how much of the gun shows in that box (0: none)
    heartbeat::Screen tracker;  // the heartbeat sensor's display (on the CV_VM_DRAW_TRACKER surface)
    std::vector<FxQuad> fx;     // MW2's muzzle flash, drawn after the gun, in its order
    // MW2's soldier in the world (third person): drawn far out, hidden where GTA's scene depth
    // (depth_probe.h) is nearer, read against GTA's camera clip planes (metres).
    bool world = false;
    bool soldier = false; // MW2's soldier (the class screen's or the world's), not a gun in hand
    // MW2's soldier's own shadow (world only): the ground under him in view space (xyz normal, w distance).
    bool shadow = false;
    float plane[4] = {0, 1, 0, 0};
    float feet[3] = {0, 0, 0}; // his feet in view space (inches): the sun's box is centred on him
    float worldNear = 0.15f, worldFar = 10000.0f;
};

void SetLog(LogFn log);
// The red dots' and the holographic's reticle size (1: MW2's own), read as each frame draws.
inline std::atomic<float> g_reticleSize{1.0f};
// Those reticles drawn sharp at the screen's resolution (else MW2's own 32 x 32 image).
inline std::atomic<bool> g_sharpReticle{true};
// Draws `frame` over the swapchain's current backbuffer, restoring all
// pipeline state it touched. Returns true when something was drawn.
bool Present(IDXGISwapChain* swapChain, const Frame& frame);
// Render thread: creates the GPU texture for `t` ahead of its first draw (colour maps sRGB), so a
// gun's first frame does not wait on the upload. Cheap when it exists already.
void Warm(IDXGISwapChain* swapChain, const dds::Texture& t, bool srgb);
// Releases every GPU object (device change, shutdown).
void Release();
} // namespace vmrender
