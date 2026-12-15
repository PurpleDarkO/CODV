#pragma once
// GTA's scene depth, found for drawing MW2's third person in the world (a soldier hidden behind walls and cars).
// GTA does not hand its depth buffer out: this watches the device context's OMSetRenderTargets and
// ClearDepthStencilView (patched vtable slots) for the depth targets the size of the back buffer that shaders
// can also read, and keeps the one bound most each frame (the scene's: GTA draws the world into it pass after
// pass; shadows and the rest come at their own sizes).
//
// DepthProbe=1 in the INI draws it over the top-right quarter of the screen (near white, far black): the check
// that what is found is the world as the camera sees it, and still whole at Present.

#include <cstdint>

struct IDXGISwapChain;
struct ID3D11ShaderResourceView;

namespace depthprobe {

// The probe runs (DepthProbe=1, or MW2's soldier in third person: ThirdPersonModel=1); it patches nothing
// until then. g_showDepth: DepthProbe=1's view over the top-right quarter.
inline bool g_enabled = false;
inline bool g_showDepth = false;

// Patches the context's slot once (the first Present). `log` names every candidate the first time it is seen.
void Install(IDXGISwapChain* swapChain, void (*log)(const char*));
void Uninstall();

// The scene depth this frame as a shader view (R32_FLOAT or R24_UNORM depth; reversed Z: 1 near, 0 far), its
// size and sample count; null when none was found. The view belongs to the probe.
struct Scene {
    ID3D11ShaderResourceView* srv = nullptr;
    std::uint32_t width = 0, height = 0, samples = 1;
};
Scene Current();

// Draws Current() over the screen's top-right quarter (DepthProbe=1).
void DrawDebug(IDXGISwapChain* swapChain);

// Called at the end of each Present: the next frame finds its depth again.
void EndFrame();

} // namespace depthprobe
