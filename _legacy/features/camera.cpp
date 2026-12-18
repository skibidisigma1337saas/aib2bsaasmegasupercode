#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <cmath>
#include <cstdint>

#include "core/types.h"
#include "core/memory.h"
#include "core/logger.h"
#include "features/camera.h"
#include "features/aimbot.h"

#if __has_include("MinHook.h")
#include "MinHook.h"
#elif __has_include("../MinHook.h")
#include "../MinHook.h"
#elif __has_include(<MinHook.h>)
#include <MinHook.h>
#else
extern "C" {
    typedef enum MH_STATUS { MH_UNKNOWN = -1, MH_OK = 0 } MH_STATUS;
    MH_STATUS __stdcall MH_CreateHook(void* pTarget, void* pDetour, void** ppOriginal);
    MH_STATUS __stdcall MH_EnableHook(void* pTarget);
    MH_STATUS __stdcall MH_DisableHook(void* pTarget);
}
#endif

namespace {
    // override_view из estra/game/patterns.hpp (совпадает с текущим client.dll)
    constexpr const char* kOverrideViewPattern =
        "40 53 57 48 83 EC 58 48 8B FA E8 ?? ?? ?? ?? 48 8B 05 ?? ?? ?? ??";

    constexpr uintptr_t kViewFovOffset = 0x498;
    constexpr uintptr_t kViewAspectOffset = 0x4D4;
    constexpr uintptr_t kViewFlagsOffset = 0x551;
    constexpr uintptr_t kViewOriginOffset = 0x4A0;
    constexpr uint8_t   kExplicitAspectFlag = 1u << 1;

    using OverrideViewFn = void(__fastcall*)(void*, void*);
    OverrideViewFn oOverrideView = nullptr;
    uintptr_t      g_OverrideViewAddr = 0;

    Vec3 ForwardFromAngles(float pitchDeg, float yawDeg) {
        const float p = pitchDeg * DEG2RAD;
        const float y = yawDeg * DEG2RAD;
        const float cp = cosf(p);
        return Vec3{ cp * cosf(y), cp * sinf(y), -sinf(p) };
    }

    void ApplyThirdPerson(uintptr_t setup) {
        // shortcut: без трейса стены — камера может заходить в геометрию, доработать при необходимости
        uintptr_t localPawn = 0;
        if (!SafeRead(g_ClientBase + Offsets::dwLocalPlayerPawn, localPawn) || !localPawn) return;

        uintptr_t scene = 0;
        Vec3 origin{};
        if (!SafeRead(localPawn + Offsets::m_pGameSceneNode, scene) || !scene) return;
        if (!SafeRead(scene + Offsets::scene_m_vecAbsOrigin, origin)) return;
        if (!origin.IsFinite()) return;

        Vec3 eye{ origin.x, origin.y, origin.z + 64.0f };

        float pitch = 0.0f, yaw = 0.0f;
        bool haveAngles = false;
        if (g_ViewAnglesAddr) {
            Vec2 a{};
            if (SafeRead(g_ViewAnglesAddr, a) && IsFiniteF(a.x) && IsFiniteF(a.y)) {
                pitch = a.x;
                yaw = a.y;
                haveAngles = true;
            }
        }
        if (!haveAngles) {
            ViewMatrix vm{};
            if (!SafeRead(g_ClientBase + Offsets::dwViewMatrix, vm)) return;
            ExtractCameraAnglesFromVM(vm, pitch, yaw);
        }

        Vec3 fwd = ForwardFromAngles(pitch, yaw);
        Vec3 cam{ eye.x - fwd.x * g_Cfg.camThirdPersonDist,
                  eye.y - fwd.y * g_Cfg.camThirdPersonDist,
                  eye.z - fwd.z * g_Cfg.camThirdPersonDist };
        SafeWrite<Vec3>(setup + kViewOriginOffset, cam);
    }

    void ApplyCamera(void* setupPtr) {
        if (!setupPtr) return;
        const uintptr_t setup = reinterpret_cast<uintptr_t>(setupPtr);

        if (g_Cfg.camChangeFov) {
            SafeWrite<float>(setup + kViewFovOffset, ClampFloat(g_Cfg.camFov, 1.0f, 179.0f));
        }
        if (g_Cfg.camAspect) {
            uint8_t flags = 0;
            if (SafeRead<uint8_t>(setup + kViewFlagsOffset, flags)) {
                SafeWrite<uint8_t>(setup + kViewFlagsOffset, static_cast<uint8_t>(flags | kExplicitAspectFlag));
            }
            SafeWrite<float>(setup + kViewAspectOffset, ClampFloat(g_Cfg.camAspectValue, 0.5f, 4.0f));
        }
        if (g_Cfg.camThirdPerson && g_Cfg.camThirdPersonDist > 1.0f) {
            ApplyThirdPerson(setup);
        }
    }

    void __fastcall hkOverrideView(void* thisptr, void* setup) {
        if (oOverrideView) oOverrideView(thisptr, setup);
        if (!g_Cfg.camEnabled || g_MenuOpen) return;
        ApplyCamera(setup);
    }
}

bool IsCameraHooked() {
    return g_OverrideViewAddr != 0 && oOverrideView != nullptr;
}

void InitCamera() {
    static bool s_Tried = false;
    if (s_Tried) return;
    s_Tried = true;

    if (!g_ClientBase || !g_ClientSize) return;

    uintptr_t addr = FindPattern(g_ClientBase, g_ClientSize, kOverrideViewPattern);
    if (!addr) {
        LogEventNow("[CAMERA] override_view pattern not found");
        return;
    }

    MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(addr),
        reinterpret_cast<void*>(hkOverrideView),
        reinterpret_cast<void**>(&oOverrideView));
    if (st != MH_OK) {
        LogEventNow("[CAMERA] MH_CreateHook failed (%d)", static_cast<int>(st));
        return;
    }

    MH_STATUS en = MH_EnableHook(reinterpret_cast<void*>(addr));
    if (en != MH_OK) {
        LogEventNow("[CAMERA] MH_EnableHook failed (%d)", static_cast<int>(en));
        return;
    }

    g_OverrideViewAddr = addr;
    LogEventNow("[CAMERA] override_view hooked at 0x%llX", static_cast<unsigned long long>(addr));
}

void ShutdownCamera() {
    if (g_OverrideViewAddr) {
        MH_DisableHook(reinterpret_cast<void*>(g_OverrideViewAddr));
    }
    g_OverrideViewAddr = 0;
    oOverrideView = nullptr;
}
