// GTA's scene depth (depth_probe.h): the device context's OMSetRenderTargets and ClearDepthStencilView are
// wrapped (their vtable slots) to see the depth targets GTA draws to; of those the back buffer's size and
// readable by shaders, the one bound most in a frame is the scene's (GTA draws the world into it pass after
// pass), taken at the frame's end.

#include "depth_probe.h"

#include "d3d11_saved_state.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <dxgi.h>
#include <windows.h>

#include <cstdio>
#include <cstring>
#include <mutex>
#include <algorithm>
#include <set>
#include <vector>

namespace depthprobe {
namespace {

using d3dstate::SafeRelease;
using ClearFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, ID3D11DepthStencilView*, UINT, FLOAT, UINT8);
using TargetsFn = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, ID3D11RenderTargetView* const*, ID3D11DepthStencilView*);

constexpr int kTargetsSlot = 33; // ID3D11DeviceContext::OMSetRenderTargets
constexpr int kClearSlot = 53;   // ID3D11DeviceContext::ClearDepthStencilView

std::mutex g_lock;
void (*g_log)(const char*) = nullptr;
void** g_slot = nullptr; // the patched vtable entries
void** g_targetsSlot = nullptr;
ClearFn g_original = nullptr;
TargetsFn g_targetsOriginal = nullptr;
// This frame's binds per readable depth target the back buffer's size (references held).
std::vector<std::pair<ID3D11Texture2D*, int>> g_binds;
UINT g_width = 0, g_height = 0;  // the back buffer's
ID3D11Texture2D* g_frame = nullptr; // the last frame's most bound (a reference held)
ID3D11Texture2D* g_last = nullptr;  // the last frame's, with its view
ID3D11ShaderResourceView* g_srv = nullptr;
D3D11_TEXTURE2D_DESC g_desc{};
std::set<ID3D11Texture2D*> g_seen; // candidates logged (pointers only)

// The depth format's readable view (R32 or R24 depth; others are not GTA's scene).
DXGI_FORMAT ReadFormat(DXGI_FORMAT f) {
    switch (f) {
    case DXGI_FORMAT_R32G8X24_TYPELESS: return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
    case DXGI_FORMAT_R24G8_TYPELESS: return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    case DXGI_FORMAT_R32_TYPELESS: return DXGI_FORMAT_R32_FLOAT;
    case DXGI_FORMAT_R16_TYPELESS: return DXGI_FORMAT_R16_UNORM;
    default: return DXGI_FORMAT_UNKNOWN;
    }
}

// A depth target GTA uses (`via`: how): counted when it can be the scene's, logged the first time it is seen.
void Note(ID3D11DepthStencilView* dsv, const char* via) {
    ID3D11Resource* res = nullptr;
    dsv->GetResource(&res);
    ID3D11Texture2D* tex = nullptr;
    if (res && SUCCEEDED(res->QueryInterface(__uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&tex)))) {
        D3D11_TEXTURE2D_DESC d{};
        tex->GetDesc(&d);
        std::lock_guard<std::mutex> lock(g_lock);
        const bool candidate = d.Width == g_width && d.Height == g_height && (d.BindFlags & D3D11_BIND_SHADER_RESOURCE) &&
                               ReadFormat(d.Format) != DXGI_FORMAT_UNKNOWN;
        if (g_log && g_seen.size() < 64 && g_seen.insert(tex).second && d.Width >= g_width / 4) {
            char line[192];
            std::snprintf(line, sizeof(line), "depth probe: %s %ux%u format %d samples %u bind 0x%x%s", via, d.Width,
                          d.Height, static_cast<int>(d.Format), d.SampleDesc.Count, d.BindFlags,
                          candidate ? " (a candidate)" : "");
            g_log(line);
        }
        if (candidate) {
            auto it = std::find_if(g_binds.begin(), g_binds.end(), [tex](const auto& b) { return b.first == tex; });
            if (it != g_binds.end()) {
                ++it->second;
            } else if (g_binds.size() < 16) {
                tex->AddRef();
                g_binds.emplace_back(tex, 1);
            }
        }
        tex->Release();
    }
    SafeRelease(res);
}

void STDMETHODCALLTYPE Clear(ID3D11DeviceContext* c, ID3D11DepthStencilView* dsv, UINT flags, FLOAT depth, UINT8 stencil) {
    if (dsv && (flags & D3D11_CLEAR_DEPTH)) Note(dsv, "cleared");
    g_original(c, dsv, flags, depth, stencil);
}

void STDMETHODCALLTYPE Targets(ID3D11DeviceContext* c, UINT n, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv) {
    if (dsv) Note(dsv, "bound");
    g_targetsOriginal(c, n, rtvs, dsv);
}

bool Patch(void** table, int slot, void* hook, void** original, void*** where) {
    DWORD old = 0;
    if (!VirtualProtect(&table[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) return false;
    *original = table[slot];
    table[slot] = hook;
    VirtualProtect(&table[slot], sizeof(void*), old, &old);
    *where = &table[slot];
    return true;
}

void Unpatch(void**& where, void* original) {
    DWORD old = 0;
    if (where && VirtualProtect(where, sizeof(void*), PAGE_EXECUTE_READWRITE, &old)) {
        *where = original;
        VirtualProtect(where, sizeof(void*), old, &old);
    }
    where = nullptr;
}

// The debug view: a triangle over the viewport, the depth as grey.
struct Debug {
    ID3D11Device* device = nullptr;
    ID3D11VertexShader* vs = nullptr;
    ID3D11PixelShader* ps = nullptr;
    ID3D11PixelShader* psMs = nullptr;
    bool failed = false;
} g_debug;

const char* kShader = R"(
Texture2D<float> depth : register(t0);
Texture2DMS<float> depthMs : register(t1);
float4 Vs(uint id : SV_VertexID) : SV_Position {
    float2 p = float2((id << 1) & 2, id & 2);
    return float4(p * float2(2, -2) + float2(-1, 1), 0, 1);
}
float4 Grey(float d) { float g = pow(saturate(d), 0.25); return float4(g, g, g, 1); }
float4 Ps(float4 pos : SV_Position) : SV_Target {
    uint w, h; depth.GetDimensions(w, h);
    return Grey(depth.Load(int3((pos.xy - float2(w / 2, 0)) * 2, 0)));
}
float4 PsMs(float4 pos : SV_Position) : SV_Target {
    uint w, h, n; depthMs.GetDimensions(w, h, n);
    return Grey(depthMs.Load(int2((pos.xy - float2(w / 2, 0)) * 2), 0));
}
)";

bool Shaders(ID3D11Device* device) {
    if (g_debug.device == device && g_debug.ps) return true;
    if (g_debug.failed) return false;
    g_debug.device = device;
    ID3DBlob *vs = nullptr, *ps = nullptr, *psMs = nullptr;
    const auto compile = [](const char* entry, const char* target, ID3DBlob** out) {
        return SUCCEEDED(D3DCompile(kShader, std::strlen(kShader), "depth_probe", nullptr, nullptr, entry, target, 0, 0, out, nullptr));
    };
    const bool ok = compile("Vs", "vs_5_0", &vs) && compile("Ps", "ps_5_0", &ps) && compile("PsMs", "ps_5_0", &psMs) &&
                    SUCCEEDED(device->CreateVertexShader(vs->GetBufferPointer(), vs->GetBufferSize(), nullptr, &g_debug.vs)) &&
                    SUCCEEDED(device->CreatePixelShader(ps->GetBufferPointer(), ps->GetBufferSize(), nullptr, &g_debug.ps)) &&
                    SUCCEEDED(device->CreatePixelShader(psMs->GetBufferPointer(), psMs->GetBufferSize(), nullptr, &g_debug.psMs));
    SafeRelease(vs), SafeRelease(ps), SafeRelease(psMs);
    if (!ok) {
        g_debug.failed = true;
        if (g_log) g_log("depth probe: the debug view's shaders did not compile");
    }
    return ok;
}

} // namespace

void Install(IDXGISwapChain* sc, void (*log)(const char*)) {
    std::lock_guard<std::mutex> lock(g_lock);
    g_log = log;
    DXGI_SWAP_CHAIN_DESC sd{};
    if (sc && SUCCEEDED(sc->GetDesc(&sd))) g_width = sd.BufferDesc.Width, g_height = sd.BufferDesc.Height;
    if (g_slot || !sc) return;
    ID3D11Device* device = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))) return;
    ID3D11DeviceContext* ctx = nullptr;
    device->GetImmediateContext(&ctx);
    device->Release();
    if (!ctx) return;
    void** table = *reinterpret_cast<void***>(ctx);
    ctx->Release();
    void* original = nullptr;
    if (!Patch(table, kClearSlot, reinterpret_cast<void*>(&Clear), &original, &g_slot)) return;
    g_original = reinterpret_cast<ClearFn>(original);
    if (Patch(table, kTargetsSlot, reinterpret_cast<void*>(&Targets), &original, &g_targetsSlot))
        g_targetsOriginal = reinterpret_cast<TargetsFn>(original);
    if (log) log("depth probe: watching the depth targets GTA binds and clears for its scene depth");
}

void Uninstall() {
    std::lock_guard<std::mutex> lock(g_lock);
    Unpatch(g_slot, reinterpret_cast<void*>(g_original));
    Unpatch(g_targetsSlot, reinterpret_cast<void*>(g_targetsOriginal));
    for (auto& b : g_binds) b.first->Release();
    g_binds.clear();
    SafeRelease(g_frame), SafeRelease(g_last), SafeRelease(g_srv);
    SafeRelease(g_debug.vs), SafeRelease(g_debug.ps), SafeRelease(g_debug.psMs);
    g_debug = Debug{};
    g_seen.clear();
}

Scene Current() {
    std::lock_guard<std::mutex> lock(g_lock);
    ID3D11Texture2D* tex = g_frame;
    if (!tex) return {};
    if (tex != g_last || !g_srv) {
        SafeRelease(g_srv);
        if (tex != g_last) {
            SafeRelease(g_last);
            g_last = tex;
            g_last->AddRef();
        }
        tex->GetDesc(&g_desc);
        ID3D11Device* device = nullptr;
        tex->GetDevice(&device);
        D3D11_SHADER_RESOURCE_VIEW_DESC v{};
        v.Format = ReadFormat(g_desc.Format);
        if (g_desc.SampleDesc.Count > 1) {
            v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
        } else {
            v.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            v.Texture2D.MipLevels = 1;
        }
        if (device && FAILED(device->CreateShaderResourceView(tex, &v, &g_srv))) g_srv = nullptr;
        SafeRelease(device);
    }
    if (!g_srv) return {};
    return {g_srv, g_desc.Width, g_desc.Height, g_desc.SampleDesc.Count};
}

void DrawDebug(IDXGISwapChain* sc) {
    const Scene s = Current();
    if (!s.srv || !sc) return;
    ID3D11Device* device = nullptr;
    if (FAILED(sc->GetDevice(__uuidof(ID3D11Device), reinterpret_cast<void**>(&device)))) return;
    ID3D11DeviceContext* c = nullptr;
    device->GetImmediateContext(&c);
    ID3D11Texture2D* bb = nullptr;
    ID3D11RenderTargetView* rtv = nullptr;
    if (Shaders(device) && SUCCEEDED(sc->GetBuffer(0, __uuidof(ID3D11Texture2D), reinterpret_cast<void**>(&bb)))) {
        D3D11_TEXTURE2D_DESC bd{};
        bb->GetDesc(&bd);
        D3D11_RENDER_TARGET_VIEW_DESC rv{};
        rv.Format = bd.Format == DXGI_FORMAT_R8G8B8A8_TYPELESS   ? DXGI_FORMAT_R8G8B8A8_UNORM
                    : bd.Format == DXGI_FORMAT_B8G8R8A8_TYPELESS ? DXGI_FORMAT_B8G8R8A8_UNORM
                                                                 : bd.Format;
        rv.ViewDimension = bd.SampleDesc.Count > 1 ? D3D11_RTV_DIMENSION_TEXTURE2DMS : D3D11_RTV_DIMENSION_TEXTURE2D;
        if (SUCCEEDED(device->CreateRenderTargetView(bb, &rv, &rtv))) {
            d3dstate::SavedState saved;
            saved.Save(c);
            const D3D11_VIEWPORT vp{static_cast<float>(bd.Width) / 2, 0, static_cast<float>(bd.Width) / 2,
                                    static_cast<float>(bd.Height) / 2, 0, 1};
            c->OMSetRenderTargets(1, &rtv, nullptr);
            c->OMSetBlendState(nullptr, nullptr, 0xffffffff);
            c->OMSetDepthStencilState(nullptr, 0);
            c->RSSetState(nullptr);
            c->RSSetViewports(1, &vp);
            c->IASetInputLayout(nullptr);
            c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            c->VSSetShader(g_debug.vs, nullptr, 0);
            c->PSSetShader(s.samples > 1 ? g_debug.psMs : g_debug.ps, nullptr, 0);
            const UINT slot = s.samples > 1 ? 1 : 0;
            ID3D11ShaderResourceView* srv = s.srv;
            c->PSSetShaderResources(slot, 1, &srv);
            c->Draw(3, 0);
            ID3D11ShaderResourceView* none = nullptr;
            c->PSSetShaderResources(slot, 1, &none);
            saved.Restore(c);
        }
    }
    SafeRelease(rtv), SafeRelease(bb), SafeRelease(c), SafeRelease(device);
}

void EndFrame() {
    std::lock_guard<std::mutex> lock(g_lock);
    // The frame's most bound candidate is the scene's for the next Present.
    auto best = std::max_element(g_binds.begin(), g_binds.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    if (best != g_binds.end()) {
        if (best->first != g_frame) {
            SafeRelease(g_frame);
            g_frame = best->first;
            g_frame->AddRef();
            static int changes = 0;
            if (g_log && ++changes <= 8) {
                D3D11_TEXTURE2D_DESC d{};
                g_frame->GetDesc(&d);
                char line[160];
                std::snprintf(line, sizeof(line), "depth probe: the scene's depth: %ux%u format %d, bound %d times a frame",
                              d.Width, d.Height, static_cast<int>(d.Format), best->second);
                g_log(line);
            }
        }
    }
    for (auto& b : g_binds) b.first->Release();
    g_binds.clear();
}

} // namespace depthprobe
