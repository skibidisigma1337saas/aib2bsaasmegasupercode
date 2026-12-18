#pragma once
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <atomic>

namespace Offsets {
    constexpr uintptr_t dwEntityList = 0x27145B0;
    constexpr uintptr_t dwLocalPlayerPawn = 0x255EAB8;
    constexpr uintptr_t dwViewMatrix = 0x25643D0;
    constexpr uintptr_t dwViewAngles_Guess = 0x21FB380;

    constexpr uintptr_t entityIdentityStride = 0x70;
    constexpr uintptr_t m_pGameSceneNode = 0x330;
    constexpr uintptr_t m_iHealth = 0x34C;
    constexpr uintptr_t scene_m_vecAbsOrigin = 0xC8;
    constexpr uintptr_t scene_BoneArray = 0x1C0;
}

struct Vec2 { float x = 0.0f, y = 0.0f; };
struct Vec3 { float x = 0.0f, y = 0.0f, z = 0.0f; };
struct ViewMatrix { float m[16] = {}; };

struct BoneData {
    Vec3 pos = {};
    float scale = 0.0f;
    float rot[4] = {};
};

struct Config {
    bool espEnabled = true;
    bool espBox = true;
    int espBoxStyle = 1; // 0=Full, 1=Corner
    bool espHealth = true;
    bool espSkeleton = true;
    bool espDistance = true;
    bool espSnaplines = false;
    float espMaxDist = 120.0f;

    bool aimEnabled = true;
    int aimMode = 0; // 0=Mouse (SendInput), 1=Memory (Calibrated ViewAngles)
    int aimKey = VK_XBUTTON2;
    int aimBone = 0; // 0=Head, 1=Neck, 2=Chest
    float aimFov = 8.0f;
    float aimSmooth = 6.0f;
    float mouseSensScale = 12.0f;
    bool drawFov = true;

    bool trigEnabled = false;
    bool trigNeedKey = true;
    int trigKey = VK_MENU;
    float trigDelayMs = 140.0f;

    int menuKey = VK_INSERT;
    bool crosshair = false;
    bool watermark = true;
};

inline bool IsFiniteF(float v) {
    uint32_t bits = 0;
    std::memcpy(&bits, &v, 4);
    return (bits & 0x7F800000u) != 0x7F800000u;
}
inline float ClampF(float v, float mn, float mx) { return v < mn ? mn : (v > mx ? mx : v); }
inline float AbsF(float v) { return v < 0.0f ? -v : v; }
inline float NormalizeYaw(float y) {
    while (y > 180.0f) y -= 360.0f;
    while (y < -180.0f) y += 360.0f;
    return y;
}
inline float AngleDiff(float a, float b) { return NormalizeYaw(a - b); }

extern Config g_Cfg;
extern uintptr_t g_ClientBase;
extern uintptr_t g_EngineBase;
extern bool g_MenuOpen;
extern std::atomic<bool> g_UnloadRequested;