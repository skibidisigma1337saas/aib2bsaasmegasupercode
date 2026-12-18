#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace Offsets {
    constexpr uintptr_t dwEntityList = 0x27145B0;
    constexpr uintptr_t dwLocalPlayerPawn = 0x255EAB8;
    constexpr uintptr_t dwViewMatrix = 0x25643D0;
    constexpr uintptr_t dwCCSGOInput = 0x2574560;
    constexpr uintptr_t dwViewAngles = 0x21FB380;

    constexpr uintptr_t m_pEntity = 0x10;
    constexpr uintptr_t entity_m_hHandle = 0x10;

    constexpr uintptr_t m_pGameSceneNode = 0x330;
    constexpr uintptr_t scene_m_pOwner = 0x30;
    constexpr uintptr_t scene_m_vecAbsOrigin = 0xC8;
    constexpr uintptr_t m_iHealth = 0x34C;
    constexpr uintptr_t m_iTeamNum = 0x3E7;
    constexpr uintptr_t scene_BoneArray = 0x1C0;
}

constexpr float PI = 3.14159265358979323846f;
constexpr float RAD2DEG = 180.0f / PI;
constexpr float DEG2RAD = PI / 180.0f;

inline bool IsFiniteF(float v) {
    return std::isfinite(v);
}

inline float ClampFloat(float v, float lo, float hi) {
    return v < lo ? lo : (v > hi ? hi : v);
}

inline float NormalizeAngleDeg(float a) {
    float r = fmodf(a + 180.0f, 360.0f);
    if (r < 0.0f) r += 360.0f;
    return r - 180.0f;
}

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

struct Vec3 {
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;

    Vec3 operator+(const Vec3& o) const { return { x + o.x, y + o.y, z + o.z }; }
    Vec3 operator-(const Vec3& o) const { return { x - o.x, y - o.y, z - o.z }; }
    float DistTo(const Vec3& o) const {
        float dx = x - o.x, dy = y - o.y, dz = z - o.z;
        return sqrtf(dx * dx + dy * dy + dz * dz);
    }
    bool IsFinite() const {
        return IsFiniteF(x) && IsFiniteF(y) && IsFiniteF(z);
    }
};

struct ViewMatrix {
    float m[16]{};
};

struct BoneData {
    Vec3  pos{};
    float scale = 0.0f;
    float rot[4]{};
};
static_assert(sizeof(BoneData) == 32, "BoneData must be 32 bytes");

struct CachedPlayer {
    uintptr_t pawn = 0;
    uintptr_t scene = 0;
    uintptr_t boneArr = 0;
    int       boneOff = 0;
    Vec3      origin{};
    int       health = 0;
    bool      bonesValid = false;
    Vec3      bones[64]{};
};

enum AimBoneTarget : int {
    AIM_BONE_HEAD = 0,
    AIM_BONE_NECK = 1,
    AIM_BONE_CHEST = 2
};

enum AimKeyMode : int {
    AIM_KEY_RMB = 0,
    AIM_KEY_LMB = 1,
    AIM_KEY_SHIFT = 2,
    AIM_KEY_ALT = 3,
    AIM_KEY_X1 = 4,
    AIM_KEY_X2 = 5,
    AIM_KEY_ALWAYS = 6
};

struct AppConfig {
    bool   espEnabled = true;
    bool   espBox = true;
    bool   espSkeleton = true;
    bool   espHeadDot = true;
    bool   espHealthBar = true;
    bool   espDistance = true;
    bool   espSnaplines = false;
    bool   debugBoneIds = false;
    float  skelThickness = 1.6f;
    float  colBox[4] = { 0.25f, 0.68f, 1.00f, 0.95f };
    float  colSkeleton[4] = { 1.00f, 1.00f, 1.00f, 0.92f };
    float  colHeadDot[4] = { 1.00f, 0.20f, 0.20f, 1.00f };
    float  colSnapline[4] = { 1.00f, 0.85f, 0.20f, 0.65f };
    float  colFovCircle[4] = { 1.00f, 1.00f, 1.00f, 0.40f };

    bool   espChams = false;
    bool   chamsVisible = true;
    bool   chamsThroughWalls = true;
    bool   chamsTeamCheck = true;
    int    chamsStyle = 0; // 0 = Flat, 1 = Textured, 2 = Wireframe
    float  colChams[4] = { 0.20f, 0.72f, 1.00f, 1.00f };
    float  colChamsXQZ[4] = { 1.00f, 0.20f, 0.35f, 1.00f };

    bool   aimEnabled = true;
    int    aimBone = AIM_BONE_HEAD;
    int    aimKey = AIM_KEY_RMB;
    float  aimFov = 10.0f;
    bool   drawFovCircle = true;
    float  aimSmooth = 3.0f;

    bool   trigEnabled = false;
    int    trigKey = AIM_KEY_ALT;
    int    trigHitbox = 0;
    float  trigDelayMs = 20.0f;
    float  trigCooldownMs = 150.0f;

    // Silent aim (view-angle pulse on shot, see features/aimbot.cpp)
    bool   silentAim = false;
    int    silentKey = AIM_KEY_LMB;

    // Glow (перехват is_glowing / get_glow_color из estra)
    bool   glowEnabled = false;
    bool   glowTeam = false;
    float  colGlow[4] = { 0.68f, 0.75f, 1.00f, 0.60f };

    // Camera (override_view hook, see features/camera.cpp)
    bool   camEnabled = false;
    bool   camChangeFov = false;
    float  camFov = 90.0f;
    bool   camAspect = false;
    float  camAspectValue = 1.777778f;
    bool   camThirdPerson = false;
    float  camThirdPersonDist = 120.0f;

    float  maxDistanceM = 100.0f;
    bool   langRu = true;
};

using GetAsyncKeyStateFn = SHORT(WINAPI*)(int);

extern AppConfig          g_Cfg;
extern HMODULE            g_SelfModule;
extern uintptr_t          g_ClientBase;
extern uintptr_t          g_ClientSize;
extern bool               g_MenuOpen;
extern float              g_DeltaTime;
extern volatile bool      g_UnloadRequested;
extern GetAsyncKeyStateFn oGetAsyncKeyState;

inline void ExtractCameraAnglesFromVM(const ViewMatrix& vm, float& outPitchDeg, float& outYawDeg) {
    float fx = vm.m[12], fy = vm.m[13], fz = vm.m[14];
    float len = sqrtf(fx * fx + fy * fy + fz * fz);
    if (len > 0.001f) { fx /= len; fy /= len; fz /= len; }
    outPitchDeg = -asinf(ClampFloat(fz, -1.0f, 1.0f)) * RAD2DEG;
    outYawDeg = atan2f(fy, fx) * RAD2DEG;
}

inline void ExtractProjectionScalesFromVM(const ViewMatrix& vm, float screenW, float screenH,
    float& outScaleX, float& outScaleY) {
    float sx = sqrtf(vm.m[0] * vm.m[0] + vm.m[1] * vm.m[1] + vm.m[2] * vm.m[2]);
    float sy = sqrtf(vm.m[4] * vm.m[4] + vm.m[5] * vm.m[5] + vm.m[6] * vm.m[6]);

    if (!IsFiniteF(sy) || sy < 0.2f || sy > 35.0f) sy = 1.333333f;
    if (!IsFiniteF(sx) || sx < 0.2f || sx > 35.0f) {
        float aspect = (screenH > 1.0f) ? (screenW / screenH) : (16.0f / 9.0f);
        sx = sy / aspect;
    }
    outScaleX = sx;
    outScaleY = sy;
}

inline bool WorldToScreen(const Vec3& pos, const ViewMatrix& vm, float screenW, float screenH,
    Vec2& out, float* outClipW = nullptr) {
    float clipW = vm.m[12] * pos.x + vm.m[13] * pos.y + vm.m[14] * pos.z + vm.m[15];
    if (outClipW) *outClipW = clipW;
    if (clipW < 0.001f) return false;

    float clipX = vm.m[0] * pos.x + vm.m[1] * pos.y + vm.m[2] * pos.z + vm.m[3];
    float clipY = vm.m[4] * pos.x + vm.m[5] * pos.y + vm.m[6] * pos.z + vm.m[7];

    out.x = (screenW * 0.5f) * (1.0f + clipX / clipW);
    out.y = (screenH * 0.5f) * (1.0f - clipY / clipW);
    return IsFiniteF(out.x) && IsFiniteF(out.y);
}

inline void CalcAngle3D(const Vec3& src, const Vec3& dst, float& outPitch, float& outYaw) {
    Vec3 d = dst - src;
    float hyp = sqrtf(d.x * d.x + d.y * d.y);
    outPitch = ClampFloat(-atan2f(d.z, hyp) * RAD2DEG, -89.0f, 89.0f);
    outYaw = atan2f(d.y, d.x) * RAD2DEG;
}