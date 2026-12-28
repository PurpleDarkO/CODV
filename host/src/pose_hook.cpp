// From SK8V's host/src/pose_hook.cpp (Apache-2.0, NOTICE): the slot-65 wrap,
// the anim-job detours, the triple buffer and the fades are SK8V's; CODV
// publishes object matrices directly (the runtime retargets in the ped's own
// space) and leaves out the gun-on-board blend and the live clip.
#include "pose_hook.h"

#include "game_probe.h"
#include "host_util.h"
#include "pose_math.h"

#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <mutex>

namespace posehook {
namespace {

constexpr int kSlot = 65;                       // vtable offset 0x208
constexpr std::uintptr_t kSlotRva = 0x7B0270;   // CPed per-frame animation/IK pass
constexpr int kCopiedSlots = 512;
constexpr int kMaxBones = 512;

using SlotFn = bool(__fastcall*)(std::uintptr_t, bool);

// GTA's per-ped animation job chain runs on a worker thread after the slot-65
// pass and rewrites the skeleton (every frame, 11-4000 us later, from these two
// task functions, both run by the job runner +0x1345B58):
//   +0x15B9948  params +0x20 = locals: copies the animated locals (memcpy from
//               params +0x18) and composes the object matrices
//   +0x15B8680  params +0x18 = locals: object -> local rewrite
// (objects follow the locals in one allocation: objects = locals + 64 * bones.)
// Each is detoured with a 5-byte jump (one aligned 8-byte store) to a relay
// near the image; after GTA's task returns, MW2's pose is written for the
// player's skeleton only, on that worker, before the chain completes.
struct JobDetour {
    std::uintptr_t rva;
    int localsOffset;               // params offset of the locals pointer
    std::uintptr_t target = 0;
    std::uint64_t original = 0;     // first 8 bytes
    std::uintptr_t trampoline = 0;  // original prologue (5 bytes) + jump back
};
using JobFn = std::uintptr_t(__fastcall*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t);
JobDetour g_jobs[2] = {{0x15B9948, 0x20}, {0x15B8680, 0x18}};
// mov rax, rsp; push rbp; push rbx; push rsi; push rdi; push r12..r15
constexpr std::uint8_t kJobPrologue[15] = {0x48, 0x8B, 0xC4, 0x55, 0x53, 0x56, 0x57, 0x41,
                                           0x54, 0x41, 0x55, 0x41, 0x56, 0x41, 0x57};

std::uintptr_t g_entity = 0;
std::uintptr_t g_originalTable = 0;
std::uintptr_t* g_copy = nullptr; // [0] RTTI, [1..] slots
SlotFn g_original = nullptr;
std::atomic<std::uintptr_t> g_skeleton{0};

// Triple-buffered pose: the script thread fills a buffer no reader can be
// using and then publishes its index; a reader always copies a complete pose.
// The pose is in the ped's object space already (the runtime retargets
// there), so it never pairs with a stale placement. (In SK8V a seqlock that
// gave up under contention skipped the write for a frame and showed GTA's
// A-pose for that frame: hence the three buffers.)
struct PoseBuffer {
    float bones[kMaxBones * 16];
    int count = 0;
};
PoseBuffer g_buffers[3];
std::atomic<int> g_latest{-1};

// Hand-off fade: direction +1 in (GTA -> MW2), -1 out (MW2 -> GTA).
std::atomic<int> g_fadeDir{0}, g_fadeMs{0};
std::atomic<ULONGLONG> g_fadeStart{0};
std::atomic<bool> g_freeze{false}; // FadeOut: capture MW2's pose relative to the ped once
bool g_frozen = false;             // writer state (one writer at a time per ped)
bool g_haveWritten = false;
std::atomic<bool> g_outDone{false};
using namespace posemath;

// MW2's share of the written pose now (1 outside a fade).
float Mw2Weight() {
    const int dir = g_fadeDir.load(std::memory_order_acquire);
    if (!dir) return 1.0f;
    const int ms = g_fadeMs.load(std::memory_order_relaxed);
    const float t =
        ms > 0 ? static_cast<float>(GetTickCount64() - g_fadeStart.load(std::memory_order_relaxed)) / ms : 1.0f;
    const float u = t < 0.0f ? 0.0f : t > 1.0f ? 1.0f : t;
    return dir > 0 ? u : 1.0f - u;
}

// Bone i relative to its parent (the root keeps its object matrix).
M LocalOf(const M* object, const std::int16_t* parents, int i, int count) {
    M local = object[i];
    const int p = parents[i];
    M inv;
    if (i > 0 && p >= 0 && p < count && Inverse(object[p], inv)) local = Compose(object[i], inv);
    return local;
}

// After GTA's pass: object matrices (and matching locals) from MW2's pose.
void Apply(std::uintptr_t s) {
    const std::uintptr_t data = *reinterpret_cast<const std::uintptr_t*>(s + 0x00);
    const std::uintptr_t parent = *reinterpret_cast<const std::uintptr_t*>(s + 0x08);
    const std::uintptr_t locals = *reinterpret_cast<const std::uintptr_t*>(s + 0x10);
    const std::uintptr_t objects = *reinterpret_cast<const std::uintptr_t*>(s + 0x18);
    const int count = *reinterpret_cast<const int*>(s + 0x20);
    if (!data || !parent || !locals || !objects || count <= 0 || count > kMaxBones) return;
    const auto* parents = *reinterpret_cast<const std::int16_t* const*>(data + 0x38);
    if (!parents) return;

    const int latest = g_latest.load(std::memory_order_acquire);
    if (latest < 0) return;
    const PoseBuffer& buffer = g_buffers[latest];
    if (buffer.count != count) return; // a pose published for this skeleton only

    // The pass and its two anim tasks write one after another for this ped,
    // so the fade state below is never written concurrently.
    static thread_local M object[kMaxBones];
    static M frozen[kMaxBones], written[kMaxBones];
    const float weight = Mw2Weight();
    const bool out = g_fadeDir.load(std::memory_order_relaxed) < 0;
    if (out) {
        if (g_freeze.exchange(false)) g_frozen = false;
        if (weight <= 0.0f) {
            g_outDone = true;
            return; // GTA's pose alone
        }
    }
    if (out && g_frozen) {
        for (int i = 0; i < count; ++i) object[i] = frozen[i];
    } else {
        std::memcpy(object, buffer.bones, sizeof(M) * count);
        if (out) {
            for (int i = 0; i < count; ++i) frozen[i] = object[i];
            g_frozen = true;
        }
    }
    if (weight < 1.0f) {
        // A later writer of the same frame finds our blend already in place:
        // blending it again would compound the weight.
        bool ours = g_haveWritten;
        for (int i = 0; ours && i < count; ++i) {
            const M cur = Load(objects + 64 * i);
            for (int r = 0; ours && r < 4; ++r)
                for (int k = 0; ours && k < 3; ++k) ours = std::fabs(cur.r[r][k] - written[i].r[r][k]) < 1e-5f;
        }
        if (ours) return;
        for (int i = 0; i < count; ++i) object[i] = Blend(Load(objects + 64 * i), object[i], weight);
    }
    for (int i = 0; i < count; ++i) written[i] = object[i];
    g_haveWritten = true;
    for (int i = 0; i < count; ++i) {
        StoreXyz(objects + 64 * i, object[i]);
        StoreXyz(locals + 64 * i, LocalOf(object, parents, i, count));
    }
}

// Headless peds: the head's bone and the bones under it, collapsed after GTA's tasks for their skeleton.
constexpr int kHeadSlots = 16, kHeadBones = 96;
struct Headless {
    std::atomic<std::uintptr_t> skeleton{0}; // 0: free; set last when the rest is filled
    std::uintptr_t locals = 0;               // the skeleton's local matrices: what GTA's tasks are given
    int count = 0;                           // bones in the skeleton
    int bones[kHeadBones] = {};              // [0] the head, then the bones under it
    int n = 0;
    std::atomic<unsigned> writes{0};
};
Headless g_heads[kHeadSlots];
std::atomic<int> g_headsActive{0};

// The head and everything under it to a point at the head (rotation rows to zero), in the object matrices;
// the head's local loses its rotation too (a later compose keeps it gone).
void CollapseHead(Headless& h) {
    auto* objects = reinterpret_cast<float*>(h.locals + 64 * static_cast<std::uintptr_t>(h.count));
    auto* locals = reinterpret_cast<float*>(h.locals);
    const int head = h.bones[0];
    const float tx = objects[16 * head + 12], ty = objects[16 * head + 13], tz = objects[16 * head + 14];
    for (int k = 0; k < h.n; ++k) {
        float* o = objects + 16 * h.bones[k];
        for (int r = 0; r < 3; ++r) o[4 * r] = o[4 * r + 1] = o[4 * r + 2] = 0.0f;
        o[12] = tx, o[13] = ty, o[14] = tz;
    }
    float* l = locals + 16 * head;
    for (int r = 0; r < 3; ++r) l[4 * r] = l[4 * r + 1] = l[4 * r + 2] = 0.0f;
    h.writes.fetch_add(1, std::memory_order_relaxed);
}

// The killcam's actors: a pose of the host's for another ped's skeleton (as the player's: three buffers, a reader
// always copies a complete pose). Slots are never freed: a worker may still be reading one.
constexpr int kActorSlots = 14, kActorBones = 256;
struct Actor {
    std::atomic<std::uintptr_t> skeleton{0}; // 0: free; set last when the rest is filled
    std::uintptr_t locals = 0;
    int count = 0;
    std::int16_t parents[kActorBones] = {};
    M bones[3][kActorBones];
    std::atomic<int> latest{-1};
    std::atomic<unsigned> writes{0};
};
Actor g_actors[kActorSlots];
std::atomic<int> g_actorsActive{0};

void ApplyActor(Actor& a) {
    const int latest = a.latest.load(std::memory_order_acquire);
    if (latest < 0) return;
    static thread_local M object[kActorBones];
    const int count = a.count;
    std::memcpy(object, a.bones[latest], sizeof(M) * count);
    const std::uintptr_t objects = a.locals + 64 * static_cast<std::uintptr_t>(count);
    for (int i = 0; i < count; ++i) {
        StoreXyz(objects + 64 * i, object[i]);
        StoreXyz(a.locals + 64 * i, LocalOf(object, a.parents, i, count));
    }
    a.writes.fetch_add(1, std::memory_order_relaxed);
}

// Time spent in Apply (VerboseLog): [0] GTA's main thread, [1] its anim workers.
std::atomic<long long> g_applyTicks[2]{};
std::atomic<unsigned> g_applyCalls{0};
void TimedApply(std::uintptr_t s, int where) {
    LARGE_INTEGER a, b;
    QueryPerformanceCounter(&a);
    Apply(s);
    QueryPerformanceCounter(&b);
    g_applyTicks[where].fetch_add(b.QuadPart - a.QuadPart, std::memory_order_relaxed);
    g_applyCalls.fetch_add(1, std::memory_order_relaxed);
}

template <int Index>
std::uintptr_t __fastcall JobWrap(std::uintptr_t params, std::uintptr_t b, std::uintptr_t c, std::uintptr_t d) {
    JobDetour& job = g_jobs[Index];
    const std::uintptr_t result = reinterpret_cast<JobFn>(job.trampoline)(params, b, c, d);
    const std::uintptr_t s = g_skeleton.load(std::memory_order_acquire);
    if (s && params) {
        const std::uintptr_t locals = *reinterpret_cast<const std::uintptr_t*>(s + 0x10);
        if (locals && *reinterpret_cast<const std::uintptr_t*>(params + job.localsOffset) == locals) TimedApply(s, 1);
    }
    if (params && g_actorsActive.load(std::memory_order_relaxed) > 0) {
        const std::uintptr_t locals = *reinterpret_cast<const std::uintptr_t*>(params + job.localsOffset);
        for (Actor& a : g_actors)
            if (a.skeleton.load(std::memory_order_acquire) && a.locals == locals) ApplyActor(a);
    }
    if (params && g_headsActive.load(std::memory_order_relaxed) > 0) {
        const std::uintptr_t locals = *reinterpret_cast<const std::uintptr_t*>(params + job.localsOffset);
        for (Headless& h : g_heads)
            if (h.skeleton.load(std::memory_order_acquire) && h.locals == locals) CollapseHead(h);
    }
    return result;
}

void PatchQword(std::uintptr_t at, std::uint64_t value) {
    DWORD old = 0;
    VirtualProtect(reinterpret_cast<void*>(at), 8, PAGE_EXECUTE_READWRITE, &old);
    InterlockedExchange64(reinterpret_cast<volatile LONG64*>(at), static_cast<LONG64>(value));
    VirtualProtect(reinterpret_cast<void*>(at), 8, old, &old);
    FlushInstructionCache(GetCurrentProcess(), reinterpret_cast<void*>(at), 8);
}

bool InstallJobs(void (*log)(const char*)) {
    if (g_jobs[0].target) return true;
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    char line[256];
    for (const JobDetour& job : g_jobs) {
        const std::uintptr_t t = base + job.rva;
        if ((t & 7) != 0 || std::memcmp(reinterpret_cast<const void*>(t), kJobPrologue, sizeof(kJobPrologue)) != 0) {
            std::snprintf(line, sizeof(line), "pose hook: anim task +0x%llx prologue differs; job hooks not installed",
                          static_cast<unsigned long long>(job.rva));
            log(line);
            return false;
        }
    }
    static std::uint8_t* mem = nullptr; // reused on reinstall; never freed
    if (!mem) mem = static_cast<std::uint8_t*>(util::AllocNear(base, 4096));
    if (!mem) {
        log("pose hook: no memory near the game image; job hooks not installed");
        return false;
    }
    for (const JobDetour& job : g_jobs) {
        const auto distance = reinterpret_cast<std::intptr_t>(mem) - static_cast<std::intptr_t>(base + job.rva + 5);
        if (distance < INT32_MIN + 4096 || distance > INT32_MAX - 4096) {
            log("pose hook: relay memory out of jump range; job hooks not installed");
            return false;
        }
    }
    void* const wraps[2] ={reinterpret_cast<void*>(&JobWrap<0>), reinterpret_cast<void*>(&JobWrap<1>)};
    for (int i = 0; i < 2; ++i) {
        JobDetour& job = g_jobs[i];
        const std::uintptr_t t = base + job.rva;
        std::uint8_t* relay = mem + 64 * i;      // jmp [rip+0]; dq wrap
        std::uint8_t* tramp = mem + 64 * i + 32; // 5 prologue bytes; jmp [rip+0]; dq t+5
        relay[0] = 0xFF;
        relay[1] = 0x25;
        std::memset(relay + 2, 0, 4);
        std::memcpy(relay + 6, &wraps[i], 8);
        std::memcpy(tramp, kJobPrologue, 5); // mov rax, rsp; push rbp; push rbx
        tramp[5] = 0xFF;
        tramp[6] = 0x25;
        std::memset(tramp + 7, 0, 4);
        const std::uintptr_t back = t + 5;
        std::memcpy(tramp + 11, &back, 8);
        job.trampoline = reinterpret_cast<std::uintptr_t>(tramp);
        job.original = *reinterpret_cast<const std::uint64_t*>(t);
    }
    FlushInstructionCache(GetCurrentProcess(), mem, 4096);
    for (int i = 0; i < 2; ++i) {
        JobDetour& job = g_jobs[i];
        const std::uintptr_t t = base + job.rva;
        std::uint8_t patch[8];
        std::memcpy(patch, &job.original, 8);
        const auto rel = static_cast<std::int32_t>(reinterpret_cast<std::intptr_t>(mem + 64 * i) -
                                                   static_cast<std::intptr_t>(t + 5));
        patch[0] = 0xE9;
        std::memcpy(patch + 1, &rel, 4);
        std::uint64_t value;
        std::memcpy(&value, patch, 8);
        job.target = t;
        PatchQword(t, value);
    }
    log("pose hook: anim job tasks +0x15B9948 and +0x15B8680 detoured; MW2's pose follows them on the worker");
    return true;
}

void UninstallJobs(void (*log)(const char*)) {
    if (!g_jobs[0].target) return;
    for (JobDetour& job : g_jobs) {
        PatchQword(job.target, job.original);
        job.target = 0;
    }
    // Relays and trampolines stay allocated: a worker may still be inside one.
    log("pose hook: anim job tasks restored");
}

bool __fastcall Slot(std::uintptr_t self, bool flag) {
    const bool result = g_original(self, flag);
    if (self == g_entity) {
        const std::uintptr_t s = g_skeleton.load(std::memory_order_relaxed);
        if (s) TimedApply(s, 0);
    }
    return result;
}

} // namespace

ApplyTime TakeApplyTime() {
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    const double perMs = static_cast<double>(f.QuadPart) / 1000.0;
    return {g_applyTicks[0].exchange(0) / perMs, g_applyTicks[1].exchange(0) / perMs, g_applyCalls.exchange(0)};
}

bool Install(std::uintptr_t entity, const probe::SkeletonInfo& skeleton, void (*log)(const char*)) {
    char line[256];
    if (!entity || !skeleton.skeleton) return false;
    g_skeleton = skeleton.skeleton;
    if (g_entity == entity) return true;
    if (g_entity) Uninstall(log);
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    const std::uintptr_t table = *reinterpret_cast<const std::uintptr_t*>(entity);
    const std::uintptr_t slot = reinterpret_cast<const std::uintptr_t*>(table)[kSlot];
    if (slot != base + kSlotRva) {
        std::snprintf(line, sizeof(line), "pose hook: ped vtable slot %d is image +0x%llx, expected +0x%llx; not installed",
                      kSlot, static_cast<unsigned long long>(slot - base), static_cast<unsigned long long>(kSlotRva));
        log(line);
        return false;
    }
    auto* copy = static_cast<std::uintptr_t*>(
        VirtualAlloc(nullptr, sizeof(std::uintptr_t) * (kCopiedSlots + 1), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
    if (!copy) return false;
    std::memcpy(copy, reinterpret_cast<const void*>(table - sizeof(std::uintptr_t)),
                sizeof(std::uintptr_t) * (kCopiedSlots + 1)); // RTTI locator + slots
    // A pose left from an earlier session belongs to another ped (or another
    // place): writing it moves the mesh away from the entity (a Director Mode
    // actor rendered nowhere). Until this session publishes, GTA's own pose stands.
    g_latest.store(-1, std::memory_order_release);
    g_original = reinterpret_cast<SlotFn>(slot);
    copy[1 + kSlot] = reinterpret_cast<std::uintptr_t>(&Slot);
    g_copy = copy;
    g_originalTable = table;
    g_entity = entity;
    reinterpret_cast<std::atomic<std::uintptr_t>*>(entity)->store(reinterpret_cast<std::uintptr_t>(copy + 1));
    log("pose hook: player ped's animation pass (vtable slot 65) wrapped; MW2's pose follows it");
    InstallJobs(log);
    return true;
}

void Uninstall(void (*log)(const char*)) {
    g_skeleton = 0;
    g_fadeDir = 0;
    g_haveWritten = false;
    if (g_headsActive.load() == 0 && g_actorsActive.load() == 0) UninstallJobs(log); // headless peds and actors still need the tasks
    if (!g_entity) return;
    auto* const slot0 = reinterpret_cast<std::atomic<std::uintptr_t>*>(g_entity);
    if (slot0->load() == reinterpret_cast<std::uintptr_t>(g_copy + 1)) slot0->store(g_originalTable);
    // The copied table stays allocated: a game thread may still be using it.
    g_entity = 0;
    log("pose hook: original ped virtual table restored");
}

// Script thread: the runtime's object matrices into the next buffer.
void PublishPose(const float* bones, int count) {
    count = std::min(count, kMaxBones);
    const std::uintptr_t s = g_skeleton.load(std::memory_order_acquire);
    if (!s || count <= 0 || *reinterpret_cast<const int*>(s + 0x20) != count) return;
    // The buffer after the published one: readers only ever hold the
    // published one (a read takes microseconds; publishes are a frame apart).
    const int latest = g_latest.load(std::memory_order_relaxed);
    const int next = (latest + 1) % 3;
    M* object = reinterpret_cast<M*>(g_buffers[next].bones);
    for (int i = 0; i < count; ++i) {
        std::memcpy(&object[i], bones + 16 * i, sizeof(M));
        object[i].r[0][3] = object[i].r[1][3] = object[i].r[2][3] = 0.0f;
        object[i].r[3][3] = 1.0f;
        if (!Finite(object[i])) return;
    }
    g_buffers[next].count = count;
    g_latest.store(next, std::memory_order_release);
}

bool Installed() { return g_entity != 0; }

bool JobsInstalled() { return g_jobs[0].target != 0; }

bool HideHead(const probe::SkeletonInfo& skeleton, std::uint16_t headTag, int& bonesHidden, void (*log)(const char*)) {
    bonesHidden = 0;
    const std::uintptr_t s = skeleton.skeleton;
    if (!s || !skeleton.objectMtx || skeleton.count <= 0 || skeleton.count > kMaxBones) return false;
    std::uintptr_t data = 0, parentsPtr = 0;
    if (!probe::ReadLive(s, &data, sizeof(data)) || !data || !probe::ReadLive(data + 0x38, &parentsPtr, sizeof(parentsPtr)) ||
        !parentsPtr)
        return false;
    static std::int16_t parents[kMaxBones];
    if (!probe::ReadLive(parentsPtr, parents, sizeof(std::int16_t) * skeleton.count)) return false;
    const int head = probe::BoneIndexByTag(skeleton, headTag);
    if (head < 0) return false;
    Headless* slot = nullptr;
    for (Headless& h : g_heads) {
        const std::uintptr_t cur = h.skeleton.load();
        if (cur == s) return true; // already headless
        if (!cur && !slot) slot = &h;
    }
    if (!slot) return false;
    // The head, then every bone whose chain of parents reaches it.
    slot->n = 0;
    slot->bones[slot->n++] = head;
    for (int i = 0; i < skeleton.count && slot->n < kHeadBones; ++i) {
        int p = parents[i];
        for (int guard = 0; p >= 0 && p < skeleton.count && guard < kMaxBones; ++guard, p = parents[p])
            if (p == head) {
                slot->bones[slot->n++] = i;
                break;
            }
    }
    slot->locals = skeleton.objectMtx; // SkeletonInfo's objectMtx is the +0x10 local array
    slot->count = skeleton.count;
    slot->writes = 0;
    if (!InstallJobs(log)) return false;
    slot->skeleton.store(s, std::memory_order_release);
    g_headsActive.fetch_add(1);
    bonesHidden = slot->n;
    return true;
}

void ShowHead(std::uintptr_t skeleton, void (*log)(const char*)) {
    for (Headless& h : g_heads)
        if (skeleton && h.skeleton.load() == skeleton) {
            h.skeleton.store(0, std::memory_order_release);
            if (g_headsActive.fetch_sub(1) == 1 && !g_entity && g_actorsActive.load() == 0) UninstallJobs(log); // the last one, and no MW2 pose
        }
}

unsigned HeadWrites(std::uintptr_t skeleton) {
    for (const Headless& h : g_heads)
        if (skeleton && h.skeleton.load() == skeleton) return h.writes.load();
    return 0;
}

int BeginActor(const probe::SkeletonInfo& skeleton, void (*log)(const char*)) {
    const std::uintptr_t s = skeleton.skeleton;
    if (!s || !skeleton.objectMtx || skeleton.count <= 0 || skeleton.count > kActorBones) return -1;
    // The object matrices follow the locals (what the tasks' parameters name): checked, not assumed.
    if (skeleton.globalMtx != skeleton.objectMtx + 64 * static_cast<std::uintptr_t>(skeleton.count)) return -1;
    std::uintptr_t data = 0, parents = 0;
    if (!probe::ReadLive(s, &data, sizeof(data)) || !data || !probe::ReadLive(data + 0x38, &parents, sizeof(parents)) || !parents)
        return -1;
    int slot = -1;
    for (int i = 0; i < kActorSlots && slot < 0; ++i)
        if (!g_actors[i].skeleton.load()) slot = i;
    if (slot < 0) return -1;
    Actor& a = g_actors[slot];
    if (!probe::ReadLive(parents, a.parents, sizeof(std::int16_t) * skeleton.count)) return -1;
    if (!InstallJobs(log)) return -1;
    a.locals = skeleton.objectMtx; // SkeletonInfo's objectMtx is the +0x10 local array
    a.count = skeleton.count;
    a.latest = -1;
    a.writes = 0;
    a.skeleton.store(s, std::memory_order_release);
    g_actorsActive.fetch_add(1);
    return slot;
}

void PoseActor(int slot, const float* bones, int count) {
    if (slot < 0 || slot >= kActorSlots) return;
    Actor& a = g_actors[slot];
    if (!a.skeleton.load() || count != a.count) return;
    const int next = (a.latest.load(std::memory_order_relaxed) + 1) % 3;
    M* object = a.bones[next];
    for (int i = 0; i < count; ++i) {
        std::memcpy(&object[i], bones + 16 * i, sizeof(M));
        if (!Finite(object[i])) return;
    }
    a.latest.store(next, std::memory_order_release);
}

void EndActor(int slot, void (*log)(const char*)) {
    if (slot < 0 || slot >= kActorSlots || !g_actors[slot].skeleton.load()) return;
    g_actors[slot].skeleton.store(0, std::memory_order_release);
    if (g_actorsActive.fetch_sub(1) == 1 && !g_entity && g_headsActive.load() == 0) UninstallJobs(log);
}

unsigned ActorWrites(int slot) {
    return slot >= 0 && slot < kActorSlots ? g_actors[slot].writes.load() : 0;
}

void FadeOut(int ms) {
    g_outDone = false;
    g_fadeMs = ms;
    g_fadeStart = GetTickCount64();
    g_freeze = true;
    g_fadeDir.store(-1, std::memory_order_release);
}

void FadeIn(int ms) {
    g_outDone = false;
    g_fadeMs = ms;
    g_fadeStart = GetTickCount64();
    g_fadeDir.store(1, std::memory_order_release);
}

bool FadeOutDone() { return g_fadeDir.load() < 0 && (g_outDone.load() || Mw2Weight() <= 0.0f); }

} // namespace posehook
