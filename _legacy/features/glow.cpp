#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <cstdint>

#include "core/types.h"
#include "core/memory.h"
#include "core/logger.h"
#include "core/sig.h"
#include "features/glow.h"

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
    // Сигнатуры из estra/game/patterns.hpp (проверены на текущем client.dll: по 1 совпадению).
    constexpr const char* kSigIsGlowing = "client.dll:0000488BEA488BF9>E8????????4533F684C0";
    constexpr const char* kSigGetGlowColor = "client.dll:>E8????????F30F10BE????????488BCF";

    using IsGlowingFn = bool(__fastcall*)(uintptr_t glowProperty);
    using GetGlowColorFn = void(__fastcall*)(uintptr_t glowProperty, float* color);

    IsGlowingFn    oIsGlowing = nullptr;
    GetGlowColorFn oGetGlowColor = nullptr;
    uintptr_t      g_IsGlowingAddr = 0;
    uintptr_t      g_GetGlowColorAddr = 0;

    bool LooksLikePlayerPawn(uintptr_t ent) {
        if (!ent) return false;
        int hp = 0;
        if (!SafeRead(ent + Offsets::m_iHealth, hp) || hp <= 0 || hp > 100) return false;
        uintptr_t scene = 0;
        if (!SafeRead(ent + Offsets::m_pGameSceneNode, scene) || !scene) return false;
        Vec3 org{};
        if (!SafeRead(scene + Offsets::scene_m_vecAbsOrigin, org) || !org.IsFinite()) return false;
        return true;
    }

    bool ShouldGlow(uintptr_t owner) {
        if (!g_Cfg.glowEnabled) return false;
        uintptr_t localPawn = 0;
        SafeRead(g_ClientBase + Offsets::dwLocalPlayerPawn, localPawn);
        if (localPawn && owner == localPawn) return false;

        uint8_t team = 0, localTeam = 0;
        SafeRead(owner + Offsets::m_iTeamNum, team);
        if (localPawn) SafeRead(localPawn + Offsets::m_iTeamNum, localTeam);

        if (team == localTeam) return g_Cfg.glowTeam;
        return true;
    }

    bool __fastcall hkIsGlowing(uintptr_t glowProperty) {
        if (glowProperty) {
            uintptr_t owner = 0;
            if (SafeRead(glowProperty + 0x18, owner) && LooksLikePlayerPawn(owner) && ShouldGlow(owner)) {
                SafeWrite<int>(glowProperty + 0x30, 0); // glow type: 0 = обычное свечение
                return true;
            }
        }
        return oIsGlowing ? oIsGlowing(glowProperty) : false;
    }

    void __fastcall hkGetGlowColor(uintptr_t glowProperty, float* color) {
        if (glowProperty && color) {
            uintptr_t owner = 0;
            if (SafeRead(glowProperty + 0x18, owner) && LooksLikePlayerPawn(owner) && ShouldGlow(owner)) {
                color[0] = g_Cfg.colGlow[0];
                color[1] = g_Cfg.colGlow[1];
                color[2] = g_Cfg.colGlow[2];
                color[3] = g_Cfg.colGlow[3];
                return;
            }
        }
        if (oGetGlowColor) oGetGlowColor(glowProperty, color);
    }

    bool HookOne(const char* sig, void* detour, void** orig, uintptr_t& outAddr, const char* name) {
        uintptr_t fn = ResolveSig(sig);
        if (!fn) {
            LogEventNow("[GLOW] %s pattern not resolved", name);
            return false;
        }
        MH_STATUS st = MH_CreateHook(reinterpret_cast<void*>(fn), detour, orig);
        if (st != MH_OK) {
            LogEventNow("[GLOW] %s MH_CreateHook failed (%d)", name, static_cast<int>(st));
            return false;
        }
        MH_STATUS en = MH_EnableHook(reinterpret_cast<void*>(fn));
        if (en != MH_OK) {
            LogEventNow("[GLOW] %s MH_EnableHook failed (%d)", name, static_cast<int>(en));
            return false;
        }
        outAddr = fn;
        LogEventNow("[GLOW] %s hooked at 0x%llX", name, static_cast<unsigned long long>(fn));
        return true;
    }
}

bool IsGlowHooked() {
    return g_IsGlowingAddr != 0 && g_GetGlowColorAddr != 0;
}

void InitGlow() {
    static bool s_Tried = false;
    if (s_Tried) return;
    s_Tried = true;
    if (!g_ClientBase) return;

    HookOne(kSigIsGlowing, reinterpret_cast<void*>(hkIsGlowing),
        reinterpret_cast<void**>(&oIsGlowing), g_IsGlowingAddr, "is_glowing");
    HookOne(kSigGetGlowColor, reinterpret_cast<void*>(hkGetGlowColor),
        reinterpret_cast<void**>(&oGetGlowColor), g_GetGlowColorAddr, "get_glow_color");
}

void ShutdownGlow() {
    if (g_IsGlowingAddr) MH_DisableHook(reinterpret_cast<void*>(g_IsGlowingAddr));
    if (g_GetGlowColorAddr) MH_DisableHook(reinterpret_cast<void*>(g_GetGlowColorAddr));
    g_IsGlowingAddr = 0;
    g_GetGlowColorAddr = 0;
    oIsGlowing = nullptr;
    oGetGlowColor = nullptr;
}
