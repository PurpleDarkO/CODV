// D3D11 pass for MW2's first-person view model (see viewmodel_render.h).
//
// Built on SK8V's x-ray pass (host/src/xray_renderer.cpp, Apache-2.0): the
// backbuffer is written through a UNORM view (an sRGB-only backbuffer gets
// linear colour), a private depth buffer is cleared every frame, and GTA's
// pipeline state is saved before and restored after. The mesh, its images
// and its index buffer are uploaded once per mesh id; each frame uploads the
// bone palette (at most 256 bones, three float4 rows each) and draws the
// opaque surfaces, then the blended ones without depth writes, then the
// sights' reticles, then MW2's muzzle flash sprites (tested against the
// gun's depth, added or blended as their materials say).
#include "viewmodel_render.h"

#include "depth_probe.h"

#include "d3d11_saved_state.h"
#include "host_util.h"
#include "mw2_input.h"

#include <d3dcompiler.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <cstring>
#include <map>

namespace vmrender {
namespace {
using d3dstate::SafeRelease;
using d3dstate::SavedState;

LogFn g_log = nullptr;

template <class... A>
void Logf(const char* fmt, A... a) {
    util::Logf(g_log, fmt, a...);
}

// How bright a sight's reticle shows (its texture's colour times this, added as light).
constexpr float kReticleBrightness = 1.6f;
// MW2's soldier's own shadow at full sun: how much of the ground's light it takes.
constexpr float kShadowDarkness = 0.5f;
// How much a reticle hides what is behind it at its brightest (0: purely added; 1: opaque).
constexpr float kReticleCover = 0.7f;
constexpr UINT kMaxBones = 256;

constexpr char kShaders[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 proj;
    float4 light;   // xyz: direction to the light (view space), w: intensity
    float4 params;  // x: ambient, y: sRGB target, z: alpha test, w: has normal map
    float4 keep;    // GTA's HUD box the gun shows faintly through (pixels x0, y0, x1, y1; x1 <= x0: none)
    float4 extra;   // x: an opaque surface (alpha 1), y: the box's soft edge (pixels), z: the gun's alpha inside it,
                    // w: a reticle's brightness (drawn as light, added; 0: a lit surface)
    float4 tint;    // rgb: a reticle's colour (its image times this); w: how much it hides what is behind
    float4 trk;     // the heartbeat screen: x the sweep's radius, y the dots, z the screen's width / height,
                    // w this surface is the screen (1) or not (0)
    float4 trkUv;   // the screen's UV bounds (u0, v0, u1, v1)
    float4 dots[16]; // s across, t down, brightness
    float4 detail;   // xy: the detail map's tiling, z: has a detail map
    float4 world;    // GTA's scene depth to hide behind: x near, y far (metres), z on, w multisampled
    float4 look;     // x: the specular highlight's strength (MW2's soldier's cloth takes far less than a gun)
    float4 reflex;   // x: a reflex sight's reticle (detail.xy its scale, the detail map its lens mask): 1 the red
                     // dot, 2 the holographic's ring; y: drawn sharp (else MW2's own image)
    float4 shade;    // x: the shadow map's pass (depth from the sun), y: the shadow's darkness, zw: the screen's size
    row_major float4x4 lightMat; // view space (inches) to the sun's shadow map (x, y -1..1; z 0..1)
};
cbuffer Bones : register(b1) { float4 rows[768]; };
struct VSIn {
    float3 pos : POSITION; float3 nrm : NORMAL; float4 tan : TANGENT; float2 uv : TEXCOORD0;
    uint4 bones : BLENDINDICES; float4 w : BLENDWEIGHT;
};
struct VSOut {
    float4 pos : SV_Position; float3 nrm : NORMAL; float3 tan : TANGENT; float3 bit : BINORMAL; float2 uv : TEXCOORD0;
    float depth : TEXCOORD1; // view space z (inches)
    float3 view : TEXCOORD2; // view space position (inches)
};
float3 Xp(uint b, float3 p) { return float3(dot(rows[b*3], float4(p,1)), dot(rows[b*3+1], float4(p,1)), dot(rows[b*3+2], float4(p,1))); }
float3 Xv(uint b, float3 v) { return float3(dot(rows[b*3].xyz, v), dot(rows[b*3+1].xyz, v), dot(rows[b*3+2].xyz, v)); }
VSOut VsMain(VSIn i) {
    float sum = i.w.x + i.w.y + i.w.z + i.w.w;
    float4 w = sum > 1e-4 ? i.w / sum : float4(1, 0, 0, 0);
    float3 p = 0, n = 0, t = 0;
    [unroll] for (int k = 0; k < 4; ++k) {
        if (w[k] > 0) { p += w[k] * Xp(i.bones[k], i.pos); n += w[k] * Xv(i.bones[k], i.nrm); t += w[k] * Xv(i.bones[k], i.tan.xyz); }
    }
    VSOut o;
    // The shadow map's pass: seen from the sun (an orthographic box around him).
    o.pos = shade.x > 0 ? mul(lightMat, float4(p, 1)) : mul(proj, float4(p, 1));
    o.nrm = normalize(n);
    o.tan = normalize(t - o.nrm * dot(o.nrm, t));
    o.bit = cross(o.nrm, o.tan) * (i.tan.w < 0 ? -1.0 : 1.0);
    o.uv = i.uv;
    o.depth = p.z;
    o.view = p;
    return o;
}
Texture2D colorMap : register(t0);
Texture2D normalMap : register(t1);
Texture2D detailMap : register(t2);
Texture2D<float> sceneDepth : register(t3);
Texture2DMS<float> sceneDepthMs : register(t4);
// GTA's scene in front of this pixel (reversed depth, 1 near, 0 far, against its clip planes): hidden there.
bool Behind(float4 pos, float z) {
    if (world.z <= 0) return false;
    int2 px = int2(pos.xy);
    float d = world.w > 0 ? sceneDepthMs.Load(px, 0) : sceneDepth.Load(int3(px, 0));
    if (d <= 0) return false; // the sky
    float n = world.x, f = world.y;
    float scene = n * f / (d * (f - n) + n);
    return scene < z / 39.3700787 - 0.03;
}
SamplerState samp : register(s0);
float3 Encode(float3 c) {
    c = saturate(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}
// Under GTA's radar the gun fades to a ghost, so the map stays readable over it (softly at the edges).
float KeepOut(float2 p) {
    if (keep.z <= keep.x) return 1;
    float d = min(min(p.x - keep.x, keep.z - p.x), min(p.y - keep.y, keep.w - p.y));
    return lerp(1, extra.z, saturate(d / max(extra.y, 1)));
}
// MW2's heartbeat sensor's display on its screen: the ground ahead in range units (the player at the bottom
// centre, the far edge 1 ahead), range rings, the sweep running up it and the hostiles' red dots.
float3 Tracker(float2 uv, float3 glass) {
    float2 q = saturate((uv - trkUv.xy) / max(trkUv.zw - trkUv.xy, 1e-4));
    float2 p = float2((q.x - 0.5) * trk.z, 1 - q.y);
    float r = length(p);
    float3 c = glass * 0.3;
    float rings = 0;
    float wr = max(fwidth(r) * 1.5, 1e-4);
    [unroll] for (int k = 1; k <= 3; ++k) rings = max(rings, 1 - saturate(abs(r - k / 3.0) / wr));
    float centre = (1 - saturate(abs(p.x) / max(fwidth(p.x) * 1.5, 1e-4))) * step(r, 1);
    c += float3(0.02, 0.16, 0.2) * max(rings, centre);
    float behind = trk.x - r;
    if (behind >= 0) c += float3(0.03, 0.3, 0.35) * exp(-behind * 10);
    int n = (int)trk.y;
    for (int j = 0; j < 16; ++j) {
        if (j >= n) break;
        float2 dp = float2((dots[j].x - 0.5) * trk.z, 1 - dots[j].y);
        float d = length(p - dp);
        float core = 1 - smoothstep(0.03, 0.045, d);
        float glow = exp(-d * 25) * 0.4;
        c += float3(1.0, 0.02, 0.01) * (core + glow) * dots[j].z * 1.5;
    }
    return c;
}
// His shadow on GTA's world: each screen pixel's point (from GTA's depth) looked up in his shadow map, seen
// from the sun; behind him from there, it is darkened (3x3 samples: a soft edge). Any ground: slopes, steps,
// walls and roofs alike.
Texture2D<float> shadowMap : register(t5);
float4 ShadowVs(uint id : SV_VertexID) : SV_Position {
    float2 t = float2((id << 1) & 2, id & 2);
    return float4(t * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 ShadowPs(float4 pos : SV_Position) : SV_Target {
    int2 px = int2(pos.xy);
    float d = world.w > 0 ? sceneDepthMs.Load(px, 0) : sceneDepth.Load(int3(px, 0));
    if (d <= 0) discard; // the sky
    float n = world.x, f = world.y;
    float z = n * f / (d * (f - n) + n) * 39.3700787; // inches
    float2 ndc = float2(pos.x / shade.z * 2 - 1, 1 - pos.y / shade.w * 2);
    float3 v = float3(ndc.x * z / proj._11, ndc.y * z / proj._22, z);
    float4 l = mul(lightMat, float4(v, 1));
    if (any(abs(l.xy) >= 0.99) || l.z <= 0 || l.z >= 1) discard;
    float2 uv = float2(l.x * 0.5 + 0.5, 0.5 - l.y * 0.5) * 1024;
    float lit = 0;
    [unroll] for (int y = -1; y <= 1; ++y)
        [unroll] for (int x = -1; x <= 1; ++x)
            lit += (l.z - 0.004 > shadowMap.Load(int3(int2(uv) + int2(x, y), 0))) ? 1 : 0;
    if (lit <= 0) discard;
    return float4(0, 0, 0, shade.y * lit / 9);
}
// MW2's reflexsight.hlsl (the red dots and the holographic's ring): the image stands at infinity straight ahead of
// the sight, not on its glass, so it is looked up by the angle between the view ray and the sight's axis: small,
// sharp and still while the gun sways. Its grey becomes a red that turns white hot at the core, premultiplied, in
// display space, as MW2 blends it.
// Drawn sharp (reflex.y): the same shapes at MW2's proportions, worked out for each screen pixel, since its image
// is only 32 texels wide (blurred and blocky at today's resolutions) and its lens mask is mottled with dirt.
float Cover(float d, float halfWidth, float px) { return saturate((halfWidth - d) / px + 0.5); }
float4 Sharp(float2 q) {
    float px = max(max(length(ddx(q)), length(ddy(q))), 1e-5);
    float r = length(q);
    bool ring = reflex.x > 1.5;
    float shape = 0;
    if (ring) {
        float hw = max(0.0145, 0.6 * px);
        float2 a = abs(q);
        shape = max(Cover(abs(r - 0.285), hw, px),
                    max(Cover(a.x, hw, px) * Cover(abs(a.y - 0.34), 0.055, px), Cover(a.y, hw, px) * Cover(abs(a.x - 0.34), 0.055, px)));
    }
    float rad = max(ring ? 0.045 : 0.05, 1.5 * px);
    float dot0 = Cover(r, rad, px);
    float hot = exp(-pow(r / (rad * 0.6), 2)) * dot0;
    float glow = exp(-pow(r / (rad * 1.9), 2)) * (ring ? 0.2 : 0.27);
    float a = max(shape, dot0) * 0.96;
    float3 c = float3(1, 0.06 + 0.55 * hot, 0.05 + 0.5 * hot);
    return float4(c * a + float3(glow, 0, 0) * (1 - a), a + glow * (1 - a)); // premultiplied, the shape over its glow
}
float3 Decode(float3 c) { return c <= 0.04045 ? c / 12.92 : pow((c + 0.055) / 1.055, 2.4); }
float4 Reflex(VSOut i) {
    float3 dir = normalize(i.view), n = normalize(i.nrm);
    float3 t = normalize(i.tan - n * dot(n, i.tan)), b = cross(n, t);
    float2 q = float2(dot(b, dir), dot(t, dir)) * detail.xy, uv = q + 0.5;
    if (reflex.y > 0) {
        float4 s = Sharp(q);
        if (params.y > 0) s.rgb = Decode(s.rgb);
        return s * KeepOut(i.pos.xy);
    }
    float grey = Encode(colorMap.Sample(samp, uv).rgb).r;
    float mask = detail.z > 0 ? Encode(detailMap.Sample(samp, i.uv).rgb).r : 1;
    if (any(uv != saturate(uv))) return 0; // past the image's edge (MW2 clamps it: black there)
    float p = grey * mask;
    float4 c = saturate(float4(p * 2, (p - 0.2) * 1.2, (p - 0.2) * 1.2, p * 1.2));
    if (params.y > 0) c.rgb = Decode(c.rgb);
    return c * KeepOut(i.pos.xy);
}
float4 PsMain(VSOut i, bool front : SV_IsFrontFace) : SV_Target {
    if (Behind(i.pos, i.depth)) discard;
    if (reflex.x > 0) return Reflex(i);
    float4 albedo = colorMap.Sample(samp, i.uv);
    if (trk.w > 0) {
        // The heartbeat screen glows with its own display, unlit.
        float3 t = Tracker(i.uv, albedo.rgb);
        if (params.y == 0) t = Encode(t);
        return float4(t, KeepOut(i.pos.xy));
    }
    // MW2's detail map (its camouflage pattern, a paint grain), tiled over the colour map: twice it, multiplied,
    // where the colour map's alpha lets it (the alpha is its mask, not transparency: the surface stays opaque).
    if (detail.z > 0) {
        const float3 d = detailMap.Sample(samp, i.uv * detail.xy).rgb * 2;
        albedo.rgb = lerp(albedo.rgb, albedo.rgb * d, albedo.a);
        albedo.a = 1;
    }
    if (params.z > 0 && albedo.a < 0.5) discard;
    if (extra.w > 0) {
        // A sight's reticle: its own light over what is behind (the ACOG's chevron), which it
        // dims where it shines (tint.w at its brightest; premultiplied), so it stays visible against a bright
        // sky. Its image's near-black (the grey masks' background, DXT noise) leaves the view untouched.
        float3 r = saturate((albedo.rgb * albedo.a - 0.01) / 0.99);
        float k = KeepOut(i.pos.xy);
        float3 e = r * tint.rgb * extra.w * k;
        if (params.y == 0) e = Encode(e);
        return float4(e, saturate(max(r.r, max(r.g, r.b)) * extra.w) * tint.w * k);
    }
    float3 n = normalize(front ? i.nrm : -i.nrm);
    if (params.w > 0) {
        float4 nm = normalMap.Sample(samp, i.uv);
        float2 xy = float2(nm.a, nm.g) * 2 - 1;
        float3 tn = float3(xy, sqrt(saturate(1 - dot(xy, xy))));
        n = normalize(tn.x * i.tan + tn.y * i.bit + tn.z * n);
    }
    float3 l = normalize(light.xyz);
    float diffuse = saturate(dot(n, l)) * light.w;
    // A cool sky from above, a warm bounce from below.
    float hemi = lerp(0.6, 1.0, n.y * 0.5 + 0.5);
    float3 v = float3(0, 0, -1);
    float spec = pow(saturate(dot(reflect(-l, n), -v)), 24) * 0.25 * light.w * look.x;
    float3 c = albedo.rgb * (params.x * hemi + diffuse) + spec;
    if (params.y == 0) c = Encode(c);
    return float4(c, (extra.x > 0 ? 1 : albedo.a) * KeepOut(i.pos.xy));
}
)";

// MW2's muzzle flash: sprites (their colour already linear) over the gun, depth tested against it. The
// constant buffer is the view model's (its first fields: proj, light, params).
constexpr char kFxShaders[] = R"(
cbuffer Frame : register(b0) {
    row_major float4x4 proj;
    float4 light;
    float4 params; // y: sRGB target
};
struct FxIn { float3 pos : POSITION; float2 uv : TEXCOORD0; float4 col : COLOR0; float add : TEXCOORD1; };
struct FxOut { float4 pos : SV_Position; float2 uv : TEXCOORD0; float4 col : COLOR0; float add : TEXCOORD1; };
Texture2D colorMap : register(t0);
SamplerState samp : register(s0);
float3 Encode(float3 c) {
    c = saturate(c);
    return c <= 0.0031308 ? c * 12.92 : 1.055 * pow(c, 1.0 / 2.4) - 0.055;
}
FxOut FxVs(FxIn i) {
    FxOut o;
    o.pos = mul(proj, float4(i.pos, 1));
    o.uv = i.uv;
    o.col = i.col;
    o.add = i.add;
    return o;
}
float4 FxPs(FxOut i) : SV_Target {
    float4 t = colorMap.Sample(samp, i.uv);
    float3 c = t.rgb * i.col.rgb;
    float a = saturate(t.a * i.col.a);
    // Added (ONE, ONE): its light, weighted by its alpha; else blended by it.
    if (i.add > 0.5) c *= a;
    if (params.y == 0) c = Encode(c);
    return float4(c, i.add > 0.5 ? 0 : a);
}
)";
struct FxVertex {
    float pos[3];
    float uv[2];
    float col[4];
    float add;
};
static_assert(sizeof(FxVertex) == 40);
constexpr UINT kMaxFxQuads = 512;

struct Constants {
    float proj[16];
    float light[4];
    float params[4];
    float keep[4];
    float extra[4];
    float tint[4];
    float trk[4];
    float trkUv[4];
    float dots[heartbeat::kMaxDots][4];
    float detail[4];
    float world[4];
    float look[4];
    float reflex[4];
    float shade[4];
    float lightMat[16];
};
static_assert(sizeof(Constants) == 576 && heartbeat::kMaxDots == 16);
// The gun under GTA's radar fades in over this many pixels from the box's edge (Frame::keepOutAlpha).
constexpr float kKeepOutSoftPx = 24.0f;

constexpr float kNear = 1.0f;    // inches: the view model sits a hand's width from the eye
constexpr float kFar = 1000.0f;
// MW2's soldier in the world: from a hand's width to 250 m.
constexpr float kWorldNear = 4.0f, kWorldFar = 10000.0f;

struct GpuTexture {
    ID3D11ShaderResourceView* srv = nullptr;
};

struct Gpu {
    ID3D11Device* device = nullptr;
    ID3D11DeviceContext* ctx = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11InputLayout* layout = nullptr;
    ID3D11Buffer* cb = nullptr;
    ID3D11Buffer* bones = nullptr;
    ID3D11BlendState* opaque = nullptr;
    ID3D11BlendState* blend = nullptr;
    ID3D11BlendState* glow = nullptr; // the reticles (CV_VM_DRAW_EMISSIVE): light over what is behind
    ID3D11BlendState* add = nullptr;  // the muzzle flash's added sprites (ONE, ONE)
    ID3D11VertexShader* fxVs = nullptr;
    ID3D11PixelShader* fxPs = nullptr;
    ID3D11InputLayout* fxLayout = nullptr;
    ID3D11Buffer* fxVb = nullptr; // kMaxFxQuads * 6 FxVertex, rewritten each frame
    ID3D11RasterizerState* raster = nullptr;
    ID3D11DepthStencilState* depthWrite = nullptr;
    ID3D11DepthStencilState* depthTest = nullptr;
    ID3D11DepthStencilState* depthShadow = nullptr; // the shadow map: depth from the sun (LESS, written)
    ID3D11DepthStencilState* depthOff = nullptr;    // the shadow laid over the screen (no depth)
    ID3D11VertexShader* shadowVs = nullptr;
    ID3D11PixelShader* shadowPs = nullptr;
    ID3D11Texture2D* shadowTex = nullptr; // 1024 x 1024 R32 depth, MW2's soldier seen from the sun
    ID3D11DepthStencilView* shadowDsv = nullptr;
    ID3D11ShaderResourceView* shadowSrv = nullptr;
    ID3D11SamplerState* sampler = nullptr;
    ID3D11ShaderResourceView* white = nullptr;
    ID3D11Texture2D* depthTex = nullptr;
    ID3D11DepthStencilView* dsv = nullptr;
    UINT depthWidth = 0, depthHeight = 0, depthSamples = 0;
    // The current mesh (borrowed from `meshes`).
    std::uint32_t meshId = 0;
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr;
    std::vector<ID3D11ShaderResourceView*> meshSrv; // borrowed from `textures`
    // Uploaded meshes by id (the loadout's guns, the frag): a weapon switch reuses them.
    struct GpuMesh {
        ID3D11Buffer* vb = nullptr;
        ID3D11Buffer* ib = nullptr;
        std::vector<ID3D11ShaderResourceView*> srv;
        std::uint64_t used = 0;
    };
    std::map<std::uint32_t, GpuMesh> meshes;
    std::uint64_t frame = 0;
    std::map<std::string, GpuTexture> textures;     // by name (colour and normal kept apart)
    DXGI_FORMAT loggedFormat = DXGI_FORMAT_UNKNOWN;
    bool failed = false;
    // The scene's brightness behind the gun (SceneLight): small patches of the frame GTA drew, copied
    // into a ring of CPU-readable textures and read a couple of frames later (no stall).
    static constexpr int kProbes = 3;
    ID3D11Texture2D* probe[kProbes] = {};
    bool probeFull[kProbes] = {};
    int probeNext = 0;
    DXGI_FORMAT probeFormat = DXGI_FORMAT_UNKNOWN;
    float scene = -1.0f; // smoothed, 0..1 (-1: not measured)
    bool probeLogged = false;
    ULONGLONG sceneLogAt = 0; // the log's line on the scene's light (every few seconds while it changes)
    float sceneLogged = -1.0f;
} gpu;

// Each probe holds four patches of kPatchW x kPatchH side by side, from around where the gun sits.
constexpr UINT kPatchW = 48, kPatchH = 32, kPatches = 4;
constexpr float kPatchAt[kPatches][2] = {{0.62f, 0.72f}, {0.78f, 0.62f}, {0.55f, 0.88f}, {0.42f, 0.66f}};
constexpr float kSceneSmooth = 0.06f; // per reading: over a few tenths of a second

void ReleaseProbes() {
    for (int i = 0; i < Gpu::kProbes; ++i) SafeRelease(gpu.probe[i]), gpu.probeFull[i] = false;
    gpu.probeFormat = DXGI_FORMAT_UNKNOWN;
    gpu.scene = -1.0f;
}

// The patches' mean brightness as displayed (0..1); `bgra`: the bytes are B, G, R, A.
float PatchBrightness(const D3D11_MAPPED_SUBRESOURCE& m, DXGI_FORMAT f) {
    const bool bgra = f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB;
    const bool ten = f == DXGI_FORMAT_R10G10B10A2_UNORM;
    double sum = 0.0;
    for (UINT y = 0; y < kPatchH; ++y) {
        const auto* row = static_cast<const std::uint8_t*>(m.pData) + static_cast<std::size_t>(y) * m.RowPitch;
        for (UINT x = 0; x < kPatchW * kPatches; ++x) {
            float r, g, b;
            if (ten) {
                std::uint32_t v;
                std::memcpy(&v, row + x * 4, 4);
                r = (v & 1023u) / 1023.0f, g = ((v >> 10) & 1023u) / 1023.0f, b = ((v >> 20) & 1023u) / 1023.0f;
            } else {
                const std::uint8_t* p = row + x * 4;
                r = (bgra ? p[2] : p[0]) / 255.0f, g = p[1] / 255.0f, b = (bgra ? p[0] : p[2]) / 255.0f;
            }
            sum += 0.299 * r + 0.587 * g + 0.114 * b;
        }
    }
    return static_cast<float>(sum / (kPatchW * kPatches * kPatchH));
}

// Reads the oldest probe (if the GPU is done with it) and copies this frame's patches into it.
void ProbeScene(ID3D11Texture2D* backbuffer, const D3D11_TEXTURE2D_DESC& bd) {
    const DXGI_FORMAT f = bd.Format;
    const bool readable = bd.SampleDesc.Count == 1 && bd.Width >= 4 * kPatchW && bd.Height >= 4 * kPatchH &&
                          (f == DXGI_FORMAT_B8G8R8A8_UNORM || f == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB ||
                           f == DXGI_FORMAT_R8G8B8A8_UNORM || f == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB ||
                           f == DXGI_FORMAT_R10G10B10A2_UNORM);
    if (!readable) {
        if (!gpu.probeLogged) {
            gpu.probeLogged = true;
            Logf("CODV viewmodel: the scene's light cannot be read from this backbuffer (format %d, samples %u): "
                 "the clock's light only", static_cast<int>(f), bd.SampleDesc.Count);
        }
        gpu.scene = -1.0f;
        return;
    }
    if (f != gpu.probeFormat) {
        ReleaseProbes();
        D3D11_TEXTURE2D_DESC d{};
        d.Width = kPatchW * kPatches, d.Height = kPatchH, d.MipLevels = 1, d.ArraySize = 1, d.Format = f;
        d.SampleDesc.Count = 1, d.Usage = D3D11_USAGE_STAGING, d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
        for (int i = 0; i < Gpu::kProbes; ++i)
            if (FAILED(gpu.device->CreateTexture2D(&d, nullptr, &gpu.probe[i]))) {
                ReleaseProbes();
                return;
            }
        gpu.probeFormat = f;
    }
    ID3D11DeviceContext* c = gpu.ctx;
    const int slot = gpu.probeNext;
    gpu.probeNext = (slot + 1) % Gpu::kProbes;
    if (gpu.probeFull[slot]) {
        D3D11_MAPPED_SUBRESOURCE m{};
        const HRESULT hr = c->Map(gpu.probe[slot], 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m);
        if (hr == DXGI_ERROR_WAS_STILL_DRAWING) return; // not ready: keep it, try next frame round
        if (SUCCEEDED(hr)) {
            const float v = PatchBrightness(m, f);
            c->Unmap(gpu.probe[slot], 0);
            gpu.scene = gpu.scene < 0.0f ? v : gpu.scene + (v - gpu.scene) * kSceneSmooth;
        }
    }
    for (UINT i = 0; i < kPatches; ++i) {
        const UINT x = std::min(static_cast<UINT>(kPatchAt[i][0] * bd.Width), bd.Width - kPatchW);
        const UINT y = std::min(static_cast<UINT>(kPatchAt[i][1] * bd.Height), bd.Height - kPatchH);
        const D3D11_BOX box{x, y, 0, x + kPatchW, y + kPatchH, 1};
        c->CopySubresourceRegion(gpu.probe[slot], 0, i * kPatchW, 0, 0, backbuffer, 0, &box);
    }
    gpu.probeFull[slot] = true;
}

constexpr std::size_t kMeshCache = 8;

void ReleaseMesh() {
    for (auto& [id, m] : gpu.meshes) {
        SafeRelease(m.vb);
        SafeRelease(m.ib);
    }
    gpu.meshes.clear();
    gpu.vb = gpu.ib = nullptr;
    gpu.meshSrv.clear();
    gpu.meshId = 0;
}

// Makes an uploaded mesh the current one (false: not uploaded yet).
bool UseMesh(std::uint32_t id) {
    auto it = gpu.meshes.find(id);
    if (it == gpu.meshes.end()) return false;
    it->second.used = gpu.frame;
    gpu.vb = it->second.vb;
    gpu.ib = it->second.ib;
    gpu.meshSrv = it->second.srv;
    gpu.meshId = id;
    return true;
}

void ReleaseAll() {
    ReleaseMesh();
    ReleaseProbes();
    for (auto& [name, t] : gpu.textures) SafeRelease(t.srv);
    gpu.textures.clear();
    SafeRelease(gpu.dsv);
    SafeRelease(gpu.depthTex);
    gpu.depthWidth = gpu.depthHeight = gpu.depthSamples = 0;
    SafeRelease(gpu.white);
    SafeRelease(gpu.sampler);
    SafeRelease(gpu.depthTest);
    SafeRelease(gpu.depthWrite);
    SafeRelease(gpu.raster);
    SafeRelease(gpu.blend);
    SafeRelease(gpu.depthShadow);
    SafeRelease(gpu.depthOff);
    SafeRelease(gpu.shadowVs);
    SafeRelease(gpu.shadowPs);
    SafeRelease(gpu.shadowSrv);
    SafeRelease(gpu.shadowDsv);
    SafeRelease(gpu.shadowTex);
    SafeRelease(gpu.glow);
    SafeRelease(gpu.add);
    SafeRelease(gpu.fxVb);
    SafeRelease(gpu.fxLayout);
    SafeRelease(gpu.fxPs);
    SafeRelease(gpu.fxVs);
    SafeRelease(gpu.opaque);
    SafeRelease(gpu.bones);
    SafeRelease(gpu.cb);
    SafeRelease(gpu.layout);
    SafeRelease(gpu.ps);
    SafeRelease(gpu.vs);
    SafeRelease(gpu.ctx);
    SafeRelease(gpu.device);
    gpu.loggedFormat = DXGI_FORMAT_UNKNOWN;
}

ID3DBlob* Compile(const char* entry, const char* profile) {
    return d3dstate::CompileShader(kShaders, sizeof(kShaders) - 1, "codv_viewmodel.hlsl", entry, profile, g_log,
                                   "CODV viewmodel");
}

ID3DBlob* CompileFx(const char* entry, const char* profile) {
    return d3dstate::CompileShader(kFxShaders, sizeof(kFxShaders) - 1, "codv_muzzle_flash.hlsl", entry, profile, g_log,
                                   "CODV muzzle flash");
}

// The muzzle flash's pipeline; without it the gun still draws (no flash).
void CreateFxObjects(ID3D11Device* device) {
    ID3DBlob* vs = CompileFx("FxVs", "vs_5_0");
    ID3DBlob* ps = CompileFx("FxPs", "ps_5_0");
    bool ok = vs && ps &&
              SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &gpu.fxVs)) &&
              SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &gpu.fxPs));
    if (ok) {
        const D3D11_INPUT_ELEMENT_DESC e[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(FxVertex, pos), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(FxVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(FxVertex, col), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 1, DXGI_FORMAT_R32_FLOAT, 0, offsetof(FxVertex, add), D3D11_INPUT_PER_VERTEX_DATA, 0},
        };
        ok = SUCCEEDED(device->CreateInputLayout(e, 4, vs->GetBufferPointer(), vs->GetBufferSize(), &gpu.fxLayout));
    }
    SafeRelease(vs);
    SafeRelease(ps);
    if (ok) {
        D3D11_BUFFER_DESC d{};
        d.ByteWidth = kMaxFxQuads * 6 * sizeof(FxVertex);
        d.Usage = D3D11_USAGE_DYNAMIC;
        d.BindFlags = D3D11_BIND_VERTEX_BUFFER;
        d.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
        ok = SUCCEEDED(device->CreateBuffer(&d, nullptr, &gpu.fxVb));
    }
    if (ok) {
        D3D11_BLEND_DESC b{};
        auto& rt = b.RenderTarget[0];
        rt.RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_ONE;
        rt.DestBlend = D3D11_BLEND_ONE;
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
        rt.DestBlendAlpha = D3D11_BLEND_ONE;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        ok = SUCCEEDED(device->CreateBlendState(&b, &gpu.add));
    }
    if (!ok) {
        Logf("CODV viewmodel: muzzle flash pass unavailable (D3D11 setup failed)");
        SafeRelease(gpu.add);
        SafeRelease(gpu.fxVb);
        SafeRelease(gpu.fxLayout);
        SafeRelease(gpu.fxPs);
        SafeRelease(gpu.fxVs);
    }
}

ID3D11ShaderResourceView* Upload(const dds::Texture& t, bool srgb);

// MW2's muzzle flash over the gun (state: the view model's render target, depth, viewport and constants are
// bound). Consecutive sprites with the same image and blend draw together.
bool DrawFx(ID3D11DeviceContext* c, const std::vector<FxQuad>& fx) {
    if (fx.empty() || !gpu.fxVs || !gpu.fxPs || !gpu.fxLayout || !gpu.fxVb || !gpu.add) return false;
    const std::size_t n = std::min<std::size_t>(fx.size(), kMaxFxQuads);
    D3D11_MAPPED_SUBRESOURCE m{};
    if (FAILED(c->Map(gpu.fxVb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) return false;
    auto* v = static_cast<FxVertex*>(m.pData);
    // Two triangles per quad: corners 0 1 2 and 0 2 3, their atlas cell's corners.
    constexpr int kOrder[6] = {0, 1, 2, 0, 2, 3};
    for (std::size_t q = 0; q < n; ++q) {
        const FxQuad& s = fx[q];
        const float uv[4][2] = {{s.uv[0], s.uv[3]}, {s.uv[2], s.uv[3]}, {s.uv[2], s.uv[1]}, {s.uv[0], s.uv[1]}};
        for (int k = 0; k < 6; ++k) {
            FxVertex& o = v[q * 6 + k];
            const int i = kOrder[k];
            std::memcpy(o.pos, s.corners[i], sizeof(o.pos));
            o.uv[0] = uv[i][0], o.uv[1] = uv[i][1];
            std::memcpy(o.col, s.rgba, sizeof(o.col));
            o.add = s.additive ? 1.0f : 0.0f;
        }
    }
    c->Unmap(gpu.fxVb, 0);
    const UINT stride = sizeof(FxVertex), offset = 0;
    c->IASetInputLayout(gpu.fxLayout);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    c->IASetVertexBuffers(0, 1, &gpu.fxVb, &stride, &offset);
    c->VSSetShader(gpu.fxVs, nullptr, 0);
    c->PSSetShader(gpu.fxPs, nullptr, 0);
    c->OMSetDepthStencilState(gpu.depthTest, 0);
    const float factor[4] = {0, 0, 0, 0};
    bool drawn = false;
    for (std::size_t q = 0; q < n;) {
        std::size_t end = q + 1;
        while (end < n && fx[end].texture == fx[q].texture && fx[end].additive == fx[q].additive) ++end;
        ID3D11ShaderResourceView* srv = fx[q].texture ? Upload(*fx[q].texture, true) : nullptr;
        if (srv) {
            c->OMSetBlendState(fx[q].additive ? gpu.add : gpu.blend, factor, 0xFFFFFFFFu);
            c->PSSetShaderResources(0, 1, &srv);
            c->Draw(static_cast<UINT>((end - q) * 6), static_cast<UINT>(q * 6));
            drawn = true;
        }
        q = end;
    }
    return drawn;
}

bool Buffer(UINT bytes, UINT bind, D3D11_USAGE usage, const void* init, ID3D11Buffer*& out) {
    D3D11_BUFFER_DESC d{};
    d.ByteWidth = bytes;
    d.Usage = usage;
    d.BindFlags = bind;
    d.CPUAccessFlags = usage == D3D11_USAGE_DYNAMIC ? D3D11_CPU_ACCESS_WRITE : 0;
    D3D11_SUBRESOURCE_DATA s{};
    s.pSysMem = init;
    return SUCCEEDED(gpu.device->CreateBuffer(&d, init ? &s : nullptr, &out));
}

// MW2's soldier's shadow map and its passes; without them he draws with no shadow of his own.
void CreateShadowObjects(ID3D11Device* device) {
    ID3DBlob* vs = Compile("ShadowVs", "vs_5_0");
    ID3DBlob* ps = Compile("ShadowPs", "ps_5_0");
    bool ok = vs && ps &&
              SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &gpu.shadowVs)) &&
              SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &gpu.shadowPs));
    if (vs) vs->Release();
    if (ps) ps->Release();
    if (ok) {
        D3D11_TEXTURE2D_DESC t{};
        t.Width = t.Height = 1024;
        t.MipLevels = t.ArraySize = 1;
        t.Format = DXGI_FORMAT_R32_TYPELESS;
        t.SampleDesc.Count = 1;
        t.Usage = D3D11_USAGE_DEFAULT;
        t.BindFlags = D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
        ok = SUCCEEDED(device->CreateTexture2D(&t, nullptr, &gpu.shadowTex));
        D3D11_DEPTH_STENCIL_VIEW_DESC dv{};
        dv.Format = DXGI_FORMAT_D32_FLOAT;
        dv.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
        ok = ok && SUCCEEDED(device->CreateDepthStencilView(gpu.shadowTex, &dv, &gpu.shadowDsv));
        D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
        sv.Format = DXGI_FORMAT_R32_FLOAT;
        sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
        sv.Texture2D.MipLevels = 1;
        ok = ok && SUCCEEDED(device->CreateShaderResourceView(gpu.shadowTex, &sv, &gpu.shadowSrv));
    }
    if (!ok) {
        SafeRelease(gpu.shadowSrv);
        SafeRelease(gpu.shadowDsv);
        SafeRelease(gpu.shadowTex);
        SafeRelease(gpu.shadowVs);
        SafeRelease(gpu.shadowPs);
        Logf("CODV viewmodel: no shadow for MW2's soldier (its shadow map could not be made)");
    }
}

bool CreateDeviceObjects(ID3D11Device* device) {
    gpu.device = device;
    gpu.device->AddRef();
    gpu.device->GetImmediateContext(&gpu.ctx);
    ID3DBlob* vs = Compile("VsMain", "vs_5_0");
    ID3DBlob* ps = Compile("PsMain", "ps_5_0");
    bool ok = vs && ps &&
              SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &gpu.vs)) &&
              SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &gpu.ps));
    if (ok) {
        const D3D11_INPUT_ELEMENT_DESC e[] = {
            {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(CvVmVertex, position), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, offsetof(CvVmVertex, normal), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TANGENT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(CvVmVertex, tangent), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, offsetof(CvVmVertex, uv), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDINDICES", 0, DXGI_FORMAT_R8G8B8A8_UINT, 0, offsetof(CvVmVertex, bones), D3D11_INPUT_PER_VERTEX_DATA, 0},
            {"BLENDWEIGHT", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, offsetof(CvVmVertex, weights), D3D11_INPUT_PER_VERTEX_DATA, 0},
        };
        ok = SUCCEEDED(device->CreateInputLayout(e, 6, vs->GetBufferPointer(), vs->GetBufferSize(), &gpu.layout));
    }
    SafeRelease(vs);
    SafeRelease(ps);
    ok = ok && Buffer(sizeof(Constants), D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, nullptr, gpu.cb) &&
         Buffer(kMaxBones * 3 * 16, D3D11_BIND_CONSTANT_BUFFER, D3D11_USAGE_DYNAMIC, nullptr, gpu.bones);
    if (ok) {
        D3D11_BLEND_DESC b{};
        b.RenderTarget[0].RenderTargetWriteMask =
            D3D11_COLOR_WRITE_ENABLE_RED | D3D11_COLOR_WRITE_ENABLE_GREEN | D3D11_COLOR_WRITE_ENABLE_BLUE;
        ok = SUCCEEDED(device->CreateBlendState(&b, &gpu.opaque));
        auto& rt = b.RenderTarget[0];
        rt.BlendEnable = TRUE;
        rt.SrcBlend = D3D11_BLEND_SRC_ALPHA;
        rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        rt.BlendOp = D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha = D3D11_BLEND_ZERO;
        rt.DestBlendAlpha = D3D11_BLEND_ONE;
        rt.BlendOpAlpha = D3D11_BLEND_OP_ADD;
        ok = ok && SUCCEEDED(device->CreateBlendState(&b, &gpu.blend));
        // The reticles: their light added, and what is behind dimmed under it (premultiplied), so a red dot
        // stays red against a bright sky instead of washing out to white.
        rt.SrcBlend = D3D11_BLEND_ONE;
        rt.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
        ok = ok && SUCCEEDED(device->CreateBlendState(&b, &gpu.glow));
    }
    if (ok) {
        D3D11_RASTERIZER_DESC r{};
        r.FillMode = D3D11_FILL_SOLID;
        r.CullMode = D3D11_CULL_NONE; // MW2's view model surfaces are closed; no culling keeps both conventions safe
        r.DepthClipEnable = TRUE;
        ok = SUCCEEDED(device->CreateRasterizerState(&r, &gpu.raster));
    }
    if (ok) {
        D3D11_DEPTH_STENCIL_DESC d{};
        d.DepthEnable = TRUE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
        ok = SUCCEEDED(device->CreateDepthStencilState(&d, &gpu.depthWrite));
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        ok = ok && SUCCEEDED(device->CreateDepthStencilState(&d, &gpu.depthTest));
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
        d.DepthFunc = D3D11_COMPARISON_LESS;
        ok = ok && SUCCEEDED(device->CreateDepthStencilState(&d, &gpu.depthShadow));
        d.DepthEnable = FALSE;
        d.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
        ok = ok && SUCCEEDED(device->CreateDepthStencilState(&d, &gpu.depthOff));
        CreateShadowObjects(device);
    }
    if (ok) {
        D3D11_SAMPLER_DESC s{};
        s.Filter = D3D11_FILTER_ANISOTROPIC;
        s.MaxAnisotropy = 8;
        s.AddressU = s.AddressV = s.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
        s.MaxLOD = D3D11_FLOAT32_MAX;
        ok = SUCCEEDED(device->CreateSamplerState(&s, &gpu.sampler));
    }
    if (ok) {
        // A white 1x1 for surfaces without a colour map.
        const std::uint32_t white = 0xffffffffu;
        D3D11_TEXTURE2D_DESC t{};
        t.Width = t.Height = 1;
        t.MipLevels = t.ArraySize = 1;
        t.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        t.SampleDesc.Count = 1;
        t.Usage = D3D11_USAGE_IMMUTABLE;
        t.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        D3D11_SUBRESOURCE_DATA s{&white, 4, 4};
        ID3D11Texture2D* tex = nullptr;
        ok = SUCCEEDED(device->CreateTexture2D(&t, &s, &tex)) &&
             SUCCEEDED(device->CreateShaderResourceView(tex, nullptr, &gpu.white));
        SafeRelease(tex);
    }
    if (!ok) {
        Logf("CODV viewmodel: D3D11 setup failed; view model off");
        ReleaseAll();
        gpu.failed = true;
    }
    if (ok) CreateFxObjects(device);
    return ok;
}

// A shader view for a parsed DDS (colour maps as sRGB, everything else linear).
ID3D11ShaderResourceView* Upload(const dds::Texture& t, bool srgb) {
    const std::string key = t.name + (srgb ? "#c" : "#n");
    if (auto it = gpu.textures.find(key); it != gpu.textures.end()) return it->second.srv;
    DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
    switch (t.kind) {
    case dds::Kind::Bc1: format = srgb ? DXGI_FORMAT_BC1_UNORM_SRGB : DXGI_FORMAT_BC1_UNORM; break;
    case dds::Kind::Bc2: format = srgb ? DXGI_FORMAT_BC2_UNORM_SRGB : DXGI_FORMAT_BC2_UNORM; break;
    case dds::Kind::Bc3: format = srgb ? DXGI_FORMAT_BC3_UNORM_SRGB : DXGI_FORMAT_BC3_UNORM; break;
    case dds::Kind::Rgba8: format = srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : DXGI_FORMAT_R8G8B8A8_UNORM; break;
    default: break;
    }
    ID3D11ShaderResourceView* srv = nullptr;
    if (format != DXGI_FORMAT_UNKNOWN) {
        // BC textures need block-aligned levels; drop levels the device would refuse.
        UINT levels = t.levels;
        const bool bc = t.kind != dds::Kind::Rgba8;
        if (bc && ((t.width & 3) || (t.height & 3))) levels = 1;
        std::vector<D3D11_SUBRESOURCE_DATA> init(levels);
        for (UINT l = 0; l < levels; ++l) {
            init[l].pSysMem = t.data.data() + t.offset[l];
            init[l].SysMemPitch = t.pitch[l];
        }
        D3D11_TEXTURE2D_DESC d{};
        d.Width = t.width;
        d.Height = t.height;
        d.MipLevels = levels;
        d.ArraySize = 1;
        d.Format = format;
        d.SampleDesc.Count = 1;
        d.Usage = D3D11_USAGE_IMMUTABLE;
        d.BindFlags = D3D11_BIND_SHADER_RESOURCE;
        ID3D11Texture2D* tex = nullptr;
        if (SUCCEEDED(gpu.device->CreateTexture2D(&d, init.data(), &tex))) gpu.device->CreateShaderResourceView(tex, nullptr, &srv);
        SafeRelease(tex);
    }
    if (!srv) Logf("CODV viewmodel: image %s could not be created", t.name.c_str());
    gpu.textures[key].srv = srv;
    return srv;
}

bool UploadMesh(const Mesh& m) {
    if (UseMesh(m.id)) return true;
    if (m.vertices.empty() || m.indices.empty()) return false;
    // The least recently drawn mesh makes room.
    if (gpu.meshes.size() >= kMeshCache) {
        auto old = gpu.meshes.begin();
        for (auto it = gpu.meshes.begin(); it != gpu.meshes.end(); ++it)
            if (it->second.used < old->second.used) old = it;
        SafeRelease(old->second.vb);
        SafeRelease(old->second.ib);
        gpu.meshes.erase(old);
    }
    ID3D11Buffer* vb = nullptr;
    ID3D11Buffer* ib = nullptr;
    if (!Buffer(static_cast<UINT>(m.vertices.size() * sizeof(CvVmVertex)), D3D11_BIND_VERTEX_BUFFER, D3D11_USAGE_IMMUTABLE,
                m.vertices.data(), vb) ||
        !Buffer(static_cast<UINT>(m.indices.size() * 4), D3D11_BIND_INDEX_BUFFER, D3D11_USAGE_IMMUTABLE, m.indices.data(),
                ib)) {
        SafeRelease(vb);
        SafeRelease(ib);
        return false;
    }
    gpu.vb = vb;
    gpu.ib = ib;
    // Two views per texture slot: [2i] as a colour map (sRGB), [2i + 1] as a
    // normal map (linear); only the uses a draw makes are created.
    gpu.meshSrv.assign(m.textures.size() * 2, nullptr);
    const auto use = [&](int i, bool colour) {
        if (i < 0 || static_cast<std::size_t>(i) >= m.textures.size() || !m.textures[i]) return;
        ID3D11ShaderResourceView*& slot = gpu.meshSrv[static_cast<std::size_t>(i) * 2 + (colour ? 0 : 1)];
        if (!slot) slot = Upload(*m.textures[i], colour);
    };
    for (const Draw& d : m.draws) {
        use(d.color, true);
        use(d.normal, false);
        use(d.detail, true);
    }
    gpu.meshId = m.id;
    gpu.meshes[m.id] = Gpu::GpuMesh{vb, ib, gpu.meshSrv, gpu.frame};
    Logf("CODV viewmodel: mesh %u uploaded (%zu vertices, %zu triangles, %zu images)", m.id, m.vertices.size(),
         m.indices.size() / 3, m.textures.size());
    return true;
}

bool EnsureDepth(UINT w, UINT h, UINT samples) {
    if (gpu.dsv && gpu.depthWidth == w && gpu.depthHeight == h && gpu.depthSamples == samples) return true;
    SafeRelease(gpu.dsv);
    SafeRelease(gpu.depthTex);
    D3D11_TEXTURE2D_DESC d{};
    d.Width = w;
    d.Height = h;
    d.MipLevels = 1;
    d.ArraySize = 1;
    d.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    d.SampleDesc.Count = samples;
    d.Usage = D3D11_USAGE_DEFAULT;
    d.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    if (FAILED(gpu.device->CreateTexture2D(&d, nullptr, &gpu.depthTex))) return false;
    D3D11_DEPTH_STENCIL_VIEW_DESC v{};
    v.Format = d.Format;
    v.ViewDimension = samples > 1 ? D3D11_DSV_DIMENSION_TEXTURE2DMS : D3D11_DSV_DIMENSION_TEXTURE2D;
    if (FAILED(gpu.device->CreateDepthStencilView(gpu.depthTex, &v, &gpu.dsv))) return false;
    gpu.depthWidth = w;
    gpu.depthHeight = h;
    gpu.depthSamples = samples;
    return true;
}

void ViewFormat(DXGI_FORMAT f, DXGI_FORMAT& view, bool& srgb) {
    srgb = false;
    switch (f) {
    case DXGI_FORMAT_R8G8B8A8_TYPELESS: view = DXGI_FORMAT_R8G8B8A8_UNORM; break;
    case DXGI_FORMAT_B8G8R8A8_TYPELESS: view = DXGI_FORMAT_B8G8R8A8_UNORM; break;
    case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
    case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
        view = f;
        srgb = true;
        break;
    default: view = f; break;
    }
}

// Row-major perspective for column vectors (clip = proj * view position), D3D depth 0..1.
void Projection(float fovYDeg, float aspect, float m[16], float nearIn = kNear, float farIn = kFar) {
    const float ky = 1.0f / std::tan(fovYDeg * 3.14159265f / 360.0f);
    const float kx = ky / (aspect > 0.0f ? aspect : 1.0f);
    const float a = farIn / (farIn - nearIn), b = -nearIn * farIn / (farIn - nearIn);
    std::memset(m, 0, 16 * sizeof(float));
    m[0] = kx;
    m[5] = ky;
    m[10] = a;
    m[11] = b;
    m[14] = 1.0f;
}
} // namespace

void SetLog(LogFn log) { g_log = log; }

void Release() {
    ReleaseAll();
    gpu.failed = false;
}

void Warm(IDXGISwapChain* sc, const dds::Texture& t, bool srgb) {
    if (gpu.failed || !sc) return;
    ID3D11Device* device = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))) return;
    if (device != gpu.device) {
        ReleaseAll();
        if (!CreateDeviceObjects(device)) {
            device->Release();
            return;
        }
    }
    device->Release();
    if (gpu.device->GetDeviceRemovedReason() != S_OK) return;
    Upload(t, srgb);
}

namespace {
// The sun's box around MW2's soldier, in the camera's view space (inches): centred on his middle, his size
// across, deep enough for him whole. Rows: x and y across (-1..1), z along the sun's rays (0..1).
bool LightMatrix(const float sun[3], const float plane[4], const float feet[3], float out[16]) {
    float f[3] = {-sun[0], -sun[1], -sun[2]}; // the rays' way
    const float fl = std::sqrt(f[0] * f[0] + f[1] * f[1] + f[2] * f[2]);
    if (fl < 1e-4f) return false;
    for (float& a : f) a /= fl;
    const float* n = plane; // his up
    float r[3] = {f[1] * n[2] - f[2] * n[1], f[2] * n[0] - f[0] * n[2], f[0] * n[1] - f[1] * n[0]};
    float rl = std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]);
    if (rl < 1e-3f) { // the sun straight overhead
        r[0] = 1, r[1] = 0, r[2] = 0;
        rl = 1;
    }
    for (float& a : r) a /= rl;
    // Up = forward x right: (right, up, forward) as the camera's own view space is laid out (right x up = forward).
    const float u[3] = {f[1] * r[2] - f[2] * r[1], f[2] * r[0] - f[0] * r[2], f[0] * r[1] - f[1] * r[0]};
    // His middle: 36 inches up from his feet.
    const float c[3] = {feet[0] + n[0] * 36.0f, feet[1] + n[1] * 36.0f, feet[2] + n[2] * 36.0f};
    constexpr float kHalf = 64.0f, kDepth = 400.0f;
    const float* rows[2] = {r, u};
    for (int row = 0; row < 2; ++row) {
        const float* a = rows[row];
        out[row * 4 + 0] = a[0] / kHalf, out[row * 4 + 1] = a[1] / kHalf, out[row * 4 + 2] = a[2] / kHalf;
        out[row * 4 + 3] = -(a[0] * c[0] + a[1] * c[1] + a[2] * c[2]) / kHalf;
    }
    out[8] = f[0] / (2 * kDepth), out[9] = f[1] / (2 * kDepth), out[10] = f[2] / (2 * kDepth);
    out[11] = 0.5f - (f[0] * c[0] + f[1] * c[1] + f[2] * c[2]) / (2 * kDepth);
    out[12] = out[13] = out[14] = 0.0f, out[15] = 1.0f;
    return true;
}

// The shadow's state in the log when it changes (drawn, or why not).
void ShadowStatus(const char* why) {
    static std::string last;
    const std::string now = why ? why : "drawn";
    if (now == last) return;
    last = now;
    Logf("CODV viewmodel: MW2's soldier's shadow: %s", now.c_str());
}

// Returns why the shadow was not drawn (null: drawn).
const char* ShadowPass(ID3D11DeviceContext* c, Constants& k, const Frame& frame, const Mesh& mesh, float key,
                       const D3D11_TEXTURE2D_DESC& bd, const float factor[4], ID3D11RenderTargetView* rtv) {
    if (!LightMatrix(k.light, frame.plane, frame.feet, k.lightMat)) return "no light direction";
    // Below the horizon of his ground: no shadow.
    if (frame.plane[0] * k.light[0] + frame.plane[1] * k.light[1] + frame.plane[2] * k.light[2] < 0.1f)
        return "the sun below his horizon";
    D3D11_MAPPED_SUBRESOURCE m;
    // 1. His depth from the sun.
    ID3D11ShaderResourceView* none[1] = {nullptr};
    c->PSSetShaderResources(5, 1, none);
    c->OMSetRenderTargets(0, nullptr, gpu.shadowDsv);
    c->ClearDepthStencilView(gpu.shadowDsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
    D3D11_VIEWPORT sv{0.0f, 0.0f, 1024.0f, 1024.0f, 0.0f, 1.0f};
    c->RSSetViewports(1, &sv);
    c->OMSetDepthStencilState(gpu.depthWrite, 0);
    c->PSSetShader(nullptr, nullptr, 0);
    k.shade[0] = 1.0f;
    if (SUCCEEDED(c->Map(gpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &k, sizeof(k));
        c->Unmap(gpu.cb, 0);
        for (const Draw& d : mesh.draws) {
            if (d.count == 0 || (d.flags & (CV_VM_DRAW_EMISSIVE | CV_VM_DRAW_BLEND)) != 0) continue;
            c->DrawIndexed(d.count, d.first, 0);
        }
    }
    k.shade[0] = 0.0f;
    // 2. Laid over GTA's world on the screen.
    c->OMSetRenderTargets(1, &rtv, gpu.dsv);
    D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(bd.Width), static_cast<float>(bd.Height), 0.0f, 1.0f};
    c->RSSetViewports(1, &vp);
    k.shade[1] = kShadowDarkness * std::clamp(key, 0.0f, 1.0f);
    k.shade[2] = static_cast<float>(bd.Width), k.shade[3] = static_cast<float>(bd.Height);
    if (SUCCEEDED(c->Map(gpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, &k, sizeof(k));
        c->Unmap(gpu.cb, 0);
        c->OMSetBlendState(gpu.blend, factor, 0xFFFFFFFFu);
        c->OMSetDepthStencilState(gpu.depthOff, 0);
        c->IASetInputLayout(nullptr);
        c->VSSetShader(gpu.shadowVs, nullptr, 0);
        c->PSSetShader(gpu.shadowPs, nullptr, 0);
        c->PSSetShaderResources(5, 1, &gpu.shadowSrv);
        c->Draw(3, 0);
        c->PSSetShaderResources(5, 1, none);
    }
    // Back to his own passes.
    c->IASetInputLayout(gpu.layout);
    c->VSSetShader(gpu.vs, nullptr, 0);
    c->PSSetShader(gpu.ps, nullptr, 0);
    return nullptr;
}

} // namespace

bool Present(IDXGISwapChain* sc, const Frame& frame) {
    if (gpu.failed || !sc || !frame.visible || !frame.mesh || frame.bones.size() < 12) return false;
    ID3D11Device* device = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))) return false;
    if (device != gpu.device) {
        ReleaseAll();
        if (!CreateDeviceObjects(device)) {
            device->Release();
            return false;
        }
    }
    device->Release(); // gpu.device holds its own reference
    if (gpu.device->GetDeviceRemovedReason() != S_OK) {
        ReleaseAll();
        return false;
    }
    const Mesh& mesh = *frame.mesh;
    ++gpu.frame;
    if (gpu.meshId != mesh.id && !UploadMesh(mesh)) return false;
    const UINT boneCount = static_cast<UINT>(std::min<std::size_t>(frame.bones.size() / 12, kMaxBones));

    ID3D11Texture2D* backbuffer = nullptr;
    if (FAILED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&backbuffer)))) return false;
    D3D11_TEXTURE2D_DESC bd{};
    backbuffer->GetDesc(&bd);
    DXGI_FORMAT viewFormat{};
    bool srgb = false;
    ViewFormat(bd.Format, viewFormat, srgb);
    D3D11_RENDER_TARGET_VIEW_DESC rv{};
    rv.Format = viewFormat;
    rv.ViewDimension = bd.SampleDesc.Count > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
    ID3D11RenderTargetView* rtv = nullptr;
    if (FAILED(gpu.device->CreateRenderTargetView(backbuffer, &rv, &rtv)) ||
        !EnsureDepth(bd.Width, bd.Height, bd.SampleDesc.Count)) {
        SafeRelease(rtv);
        backbuffer->Release();
        return false;
    }
    if (bd.Format != gpu.loggedFormat) {
        Logf("CODV viewmodel: backbuffer %ux%u format %d samples %u (%s view)", bd.Width, bd.Height,
             static_cast<int>(bd.Format), bd.SampleDesc.Count, srgb ? "sRGB" : "UNORM");
        gpu.loggedFormat = bd.Format;
    }
    ID3D11DeviceContext* c = gpu.ctx;
    // What GTA drew behind the gun, before the gun goes over it: its brightness lights the gun.
    if (frame.scene) ProbeScene(backbuffer, bd);
    const mw2input::Light lit =
        mw2input::SceneLight(mw2input::Light{frame.light, frame.ambient}, frame.scene ? gpu.scene : -1.0f);
    if (frame.scene && gpu.scene >= 0.0f && std::fabs(gpu.scene - gpu.sceneLogged) > 0.05f && GetTickCount64() - gpu.sceneLogAt > 5000) {
        gpu.sceneLogAt = GetTickCount64();
        gpu.sceneLogged = gpu.scene;
        Logf("CODV viewmodel: scene brightness %.2f: light %.2f, ambient %.2f (clock %.2f / %.2f)", gpu.scene, lit.key,
             lit.ambient, frame.light, frame.ambient);
    }
    SavedState saved;
    saved.Save(c);
    bool drawn = false;
    D3D11_MAPPED_SUBRESOURCE m{};
    if (SUCCEEDED(c->Map(gpu.bones, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
        std::memcpy(m.pData, frame.bones.data(), boneCount * 12 * sizeof(float));
        c->Unmap(gpu.bones, 0);
        Constants k{};
        // MW2's soldier (cloth and skin, no specular maps read): a faint sheen, not a gun's gloss.
        k.look[0] = frame.soldier ? 0.15f : 1.0f;
        const float aspect = static_cast<float>(bd.Width) / static_cast<float>(bd.Height);
        if (frame.world) {
            const float fovY = frame.fovY;
            Projection(fovY, aspect, k.proj, kWorldNear, kWorldFar);
        } else {
            Projection(frame.fovY, aspect, k.proj);
        }
        // MW2's soldier in the world: GTA's scene depth (the back buffer's size) hides him where it is nearer.
        ID3D11ShaderResourceView* scene[2] = {nullptr, nullptr};
        if (frame.world) {
            const depthprobe::Scene d = depthprobe::Current();
            if (d.srv && d.width == bd.Width && d.height == bd.Height) {
                scene[d.samples > 1 ? 1 : 0] = d.srv;
                k.world[0] = frame.worldNear, k.world[1] = frame.worldFar, k.world[2] = 1.0f;
                k.world[3] = d.samples > 1 ? 1.0f : 0.0f;
            }
        }
        c->PSSetShaderResources(3, 2, scene);
        // GTA's sun (sun_light.h), else light from above, a little to the right and behind the eye (view space:
        // x right, y up, z forward).
        const float l[3] = {frame.sun ? frame.sunView[0] : 0.35f, frame.sun ? frame.sunView[1] : 0.8f,
                            frame.sun ? frame.sunView[2] : -0.45f};
        const float len = std::sqrt(l[0] * l[0] + l[1] * l[1] + l[2] * l[2]);
        k.light[0] = l[0] / len;
        k.light[1] = l[1] / len;
        k.light[2] = l[2] / len;
        k.light[3] = lit.key;
        k.params[0] = lit.ambient;
        k.params[1] = srgb ? 1.0f : 0.0f;
        c->ClearDepthStencilView(gpu.dsv, D3D11_CLEAR_DEPTH, 1.0f, 0);
        c->OMSetRenderTargets(1, &rtv, gpu.dsv);
        D3D11_VIEWPORT vp{0.0f, 0.0f, static_cast<float>(bd.Width), static_cast<float>(bd.Height), 0.0f, 1.0f};
        c->RSSetViewports(1, &vp);
        c->RSSetState(gpu.raster);
        const UINT stride = sizeof(CvVmVertex), offset = 0;
        c->IASetInputLayout(gpu.layout);
        c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
        c->IASetVertexBuffers(0, 1, &gpu.vb, &stride, &offset);
        c->IASetIndexBuffer(gpu.ib, DXGI_FORMAT_R32_UINT, 0);
        ID3D11Buffer* vsCb[2] = {gpu.cb, gpu.bones};
        c->VSSetShader(gpu.vs, nullptr, 0);
        c->VSSetConstantBuffers(0, 2, vsCb);
        c->PSSetShader(gpu.ps, nullptr, 0);
        c->PSSetConstantBuffers(0, 1, &gpu.cb);
        c->PSSetSamplers(0, 1, &gpu.sampler);
        c->GSSetShader(nullptr, nullptr, 0);
        c->HSSetShader(nullptr, nullptr, 0);
        c->DSSetShader(nullptr, nullptr, 0);
        const float factor[4] = {0, 0, 0, 0};
        // GTA's radar box (Frame::keepOut), in pixels: the gun shows only faintly there. With it, the opaque
        // surfaces blend too (alpha 1 outside the box: as before).
        const float* ko = frame.keepOut;
        const bool keepOut = ko[2] > ko[0] && ko[3] > ko[1];
        if (keepOut) {
            const float W = static_cast<float>(bd.Width), H = static_cast<float>(bd.Height);
            k.keep[0] = ko[0] * W, k.keep[1] = ko[1] * H, k.keep[2] = ko[2] * W, k.keep[3] = ko[3] * H;
            // The box's edges at the screen's edges never fade (it runs off the screen there).
            if (ko[0] <= 0.0f) k.keep[0] = -1e6f;
            if (ko[3] >= 1.0f) k.keep[3] = 1e6f;
        }
        k.extra[1] = kKeepOutSoftPx, k.extra[2] = std::clamp(frame.keepOutAlpha, 0.0f, 1.0f);
        // MW2's soldier's own shadow: his depth seen from the sun into the shadow map, then every screen pixel of
        // GTA's world behind him from there darkened (darker the more the sun shines on him). Then he draws.
        if (frame.world && frame.shadow) {
            const char* why = nullptr;
            if (!(gpu.shadowSrv && gpu.shadowVs && gpu.shadowPs)) {
                why = "no shadow map (see above)";
            } else if (k.world[2] <= 0.0f) {
                why = "GTA's scene depth not found this frame";
            } else {
                why = ShadowPass(c, k, frame, mesh, lit.key, bd, factor, rtv);
            }
            ShadowStatus(why);
        }
        const float reticleSize = std::clamp(g_reticleSize.load(), 0.5f, 4.0f);
        // Opaque surfaces, then the blended ones without depth writes, then the sights' reticles as light.
        for (int pass = 0; pass < 3; ++pass) {
            const bool blendPass = pass == 1, lightPass = pass == 2;
            k.extra[0] = pass == 0 ? 1.0f : 0.0f;
            k.extra[3] = lightPass ? kReticleBrightness : 0.0f;
            c->OMSetBlendState(lightPass ? gpu.glow : blendPass || keepOut ? gpu.blend : gpu.opaque, factor, 0xFFFFFFFFu);
            c->OMSetDepthStencilState(pass == 0 ? gpu.depthWrite : gpu.depthTest, 0);
            for (const Draw& d : mesh.draws) {
                const bool light = (d.flags & CV_VM_DRAW_EMISSIVE) != 0;
                if (light != lightPass || d.count == 0) continue;
                if (!lightPass && ((d.flags & CV_VM_DRAW_BLEND) != 0) != blendPass) continue;
                ID3D11ShaderResourceView* srv[3] = {gpu.white, nullptr, nullptr};
                if (d.color >= 0 && static_cast<std::size_t>(d.color) * 2 < gpu.meshSrv.size() && gpu.meshSrv[d.color * 2])
                    srv[0] = gpu.meshSrv[d.color * 2];
                if (d.normal >= 0 && static_cast<std::size_t>(d.normal) * 2 + 1 < gpu.meshSrv.size())
                    srv[1] = gpu.meshSrv[d.normal * 2 + 1];
                k.params[2] = (d.flags & CV_VM_DRAW_ALPHA_TEST) ? 1.0f : 0.0f;
                k.params[3] = srv[1] ? 1.0f : 0.0f;
                if (d.detail >= 0 && static_cast<std::size_t>(d.detail) * 2 < gpu.meshSrv.size()) srv[2] = gpu.meshSrv[d.detail * 2];
                k.detail[0] = d.detailScale[0], k.detail[1] = d.detailScale[1], k.detail[2] = srv[2] ? 1.0f : 0.0f;
                const bool red = (d.flags & CV_VM_DRAW_TINT_RED) != 0;
                // The holographic's ring by its image (weapon_red_dot_eotech_2); the rest are dots.
                const bool ring = red && d.color >= 0 && static_cast<std::size_t>(d.color) < mesh.textures.size() &&
                                  mesh.textures[d.color] && mesh.textures[d.color]->name.find("eotech") != std::string::npos;
                k.reflex[0] = lightPass && red ? (ring ? 2.0f : 1.0f) : 0.0f;
                k.reflex[1] = g_sharpReticle ? 1.0f : 0.0f;
                if (red) k.detail[0] /= reticleSize, k.detail[1] /= reticleSize;
                for (int ch = 0; ch < 3; ++ch) k.tint[ch] = 1.0f;
                k.tint[3] = kReticleCover;
                // The heartbeat sensor's screen: its display (or its dark glass while the sensor is off).
                const bool screen = (d.flags & CV_VM_DRAW_TRACKER) != 0;
                k.trk[3] = screen ? 1.0f : 0.0f;
                if (screen) {
                    const heartbeat::Screen& t = frame.tracker;
                    k.trk[0] = t.on ? t.sweep : 1e3f;
                    k.trk[1] = t.on ? static_cast<float>(t.count) : 0.0f;
                    k.trk[2] = heartbeat::kAspect;
                    for (int q = 0; q < 4; ++q) k.trkUv[q] = d.uv[q];
                    for (int j = 0; j < t.count && j < heartbeat::kMaxDots; ++j)
                        for (int q = 0; q < 3; ++q) k.dots[j][q] = t.dots[j][q];
                }
                if (FAILED(c->Map(gpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) continue;
                std::memcpy(m.pData, &k, sizeof(k));
                c->Unmap(gpu.cb, 0);
                c->PSSetShaderResources(0, 3, srv);
                c->DrawIndexed(d.count, d.first, 0);
                drawn = true;
            }
        }
        // The muzzle flash: the frame's projection and the target's encoding.
        if (!frame.fx.empty() && SUCCEEDED(c->Map(gpu.cb, 0, D3D11_MAP_WRITE_DISCARD, 0, &m))) {
            std::memcpy(m.pData, &k, sizeof(k));
            c->Unmap(gpu.cb, 0);
            c->PSSetConstantBuffers(0, 1, &gpu.cb);
            drawn = DrawFx(c, frame.fx) || drawn;
        }
    }
    saved.Restore(c);
    rtv->Release();
    backbuffer->Release();
    return drawn;
}
} // namespace vmrender
