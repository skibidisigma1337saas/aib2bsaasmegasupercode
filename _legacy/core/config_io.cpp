#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "core/config_io.h"
#include "core/logger.h"

namespace {
    char g_CfgPath[MAX_PATH] = {};

    const char* CfgPath() {
        if (!g_CfgPath[0]) {
            char mod[MAX_PATH] = {};
            if (!GetModuleFileNameA(g_SelfModule, mod, MAX_PATH)) {
                std::snprintf(g_CfgPath, sizeof(g_CfgPath), "goyware.cfg");
            }
            else {
                char* slash = std::strrchr(mod, '\\');
                if (slash) *(slash + 1) = 0;
                std::snprintf(g_CfgPath, sizeof(g_CfgPath), "%sgoyware.cfg", mod);
            }
        }
        return g_CfgPath;
    }

    void WriteBool(FILE* f, const char* key, bool v) { std::fprintf(f, "%s=%d\n", key, v ? 1 : 0); }
    void WriteInt(FILE* f, const char* key, int v) { std::fprintf(f, "%s=%d\n", key, v); }
    void WriteFloat(FILE* f, const char* key, float v) { std::fprintf(f, "%s=%.6f\n", key, v); }
    void WriteColor(FILE* f, const char* key, const float c[4]) {
        std::fprintf(f, "%s=%.6f %.6f %.6f %.6f\n", key, c[0], c[1], c[2], c[3]);
    }

    bool MatchesKey(const char* line, const char* key, const char*& outValue) {
        const size_t klen = std::strlen(key);
        if (std::strncmp(line, key, klen) != 0) return false;
        if (line[klen] != '=') return false;
        outValue = line + klen + 1;
        return true;
    }

    void ReadColor(const char* v, float c[4]) {
        float a = c[0], b = c[1], d = c[2], e = c[3];
        if (sscanf_s(v, "%f %f %f %f", &a, &b, &d, &e) == 4) {
            c[0] = ClampFloat(a, 0.0f, 1.0f);
            c[1] = ClampFloat(b, 0.0f, 1.0f);
            c[2] = ClampFloat(d, 0.0f, 1.0f);
            c[3] = ClampFloat(e, 0.0f, 1.0f);
        }
    }
}

const char* GetConfigPath() { return CfgPath(); }

void SaveConfigFile() {
    FILE* f = nullptr;
    if (fopen_s(&f, CfgPath(), "w") != 0 || !f) {
        LogEventNow("[CFG] save failed: %s", CfgPath());
        return;
    }

    WriteBool(f, "espEnabled", g_Cfg.espEnabled);
    WriteBool(f, "espBox", g_Cfg.espBox);
    WriteBool(f, "espSkeleton", g_Cfg.espSkeleton);
    WriteBool(f, "espHeadDot", g_Cfg.espHeadDot);
    WriteBool(f, "espHealthBar", g_Cfg.espHealthBar);
    WriteBool(f, "espDistance", g_Cfg.espDistance);
    WriteBool(f, "espSnaplines", g_Cfg.espSnaplines);
    WriteBool(f, "debugBoneIds", g_Cfg.debugBoneIds);
    WriteFloat(f, "skelThickness", g_Cfg.skelThickness);
    WriteColor(f, "colBox", g_Cfg.colBox);
    WriteColor(f, "colSkeleton", g_Cfg.colSkeleton);
    WriteColor(f, "colHeadDot", g_Cfg.colHeadDot);
    WriteColor(f, "colSnapline", g_Cfg.colSnapline);
    WriteColor(f, "colFovCircle", g_Cfg.colFovCircle);

    WriteBool(f, "espChams", g_Cfg.espChams);
    WriteBool(f, "chamsVisible", g_Cfg.chamsVisible);
    WriteBool(f, "chamsThroughWalls", g_Cfg.chamsThroughWalls);
    WriteBool(f, "chamsTeamCheck", g_Cfg.chamsTeamCheck);
    WriteInt(f, "chamsStyle", g_Cfg.chamsStyle);
    WriteColor(f, "colChams", g_Cfg.colChams);
    WriteColor(f, "colChamsXQZ", g_Cfg.colChamsXQZ);

    WriteBool(f, "aimEnabled", g_Cfg.aimEnabled);
    WriteInt(f, "aimBone", g_Cfg.aimBone);
    WriteInt(f, "aimKey", g_Cfg.aimKey);
    WriteFloat(f, "aimFov", g_Cfg.aimFov);
    WriteBool(f, "drawFovCircle", g_Cfg.drawFovCircle);
    WriteFloat(f, "aimSmooth", g_Cfg.aimSmooth);

    WriteBool(f, "trigEnabled", g_Cfg.trigEnabled);
    WriteInt(f, "trigKey", g_Cfg.trigKey);
    WriteInt(f, "trigHitbox", g_Cfg.trigHitbox);
    WriteFloat(f, "trigDelayMs", g_Cfg.trigDelayMs);
    WriteFloat(f, "trigCooldownMs", g_Cfg.trigCooldownMs);

    WriteBool(f, "silentAim", g_Cfg.silentAim);
    WriteInt(f, "silentKey", g_Cfg.silentKey);

    WriteBool(f, "glowEnabled", g_Cfg.glowEnabled);
    WriteBool(f, "glowTeam", g_Cfg.glowTeam);
    WriteColor(f, "colGlow", g_Cfg.colGlow);

    WriteBool(f, "camEnabled", g_Cfg.camEnabled);
    WriteBool(f, "camChangeFov", g_Cfg.camChangeFov);
    WriteFloat(f, "camFov", g_Cfg.camFov);
    WriteBool(f, "camAspect", g_Cfg.camAspect);
    WriteFloat(f, "camAspectValue", g_Cfg.camAspectValue);
    WriteBool(f, "camThirdPerson", g_Cfg.camThirdPerson);
    WriteFloat(f, "camThirdPersonDist", g_Cfg.camThirdPersonDist);

    WriteFloat(f, "maxDistanceM", g_Cfg.maxDistanceM);
    WriteBool(f, "langRu", g_Cfg.langRu);

    std::fclose(f);
    LogEventNow("[CFG] saved: %s", CfgPath());
}

void LoadConfigFile() {
    FILE* f = nullptr;
    if (fopen_s(&f, CfgPath(), "r") != 0 || !f) {
        LogEventNow("[CFG] no config yet: %s", CfgPath());
        return;
    }

    char line[512] = {};
    int applied = 0;
    while (std::fgets(line, sizeof(line), f)) {
        size_t len = std::strlen(line);
        while (len > 0 && (line[len - 1] == '\n' || line[len - 1] == '\r')) line[--len] = 0;
        const char* v = nullptr;

        if (MatchesKey(line, "espEnabled", v)) g_Cfg.espEnabled = std::atoi(v) != 0;
        else if (MatchesKey(line, "espBox", v)) g_Cfg.espBox = std::atoi(v) != 0;
        else if (MatchesKey(line, "espSkeleton", v)) g_Cfg.espSkeleton = std::atoi(v) != 0;
        else if (MatchesKey(line, "espHeadDot", v)) g_Cfg.espHeadDot = std::atoi(v) != 0;
        else if (MatchesKey(line, "espHealthBar", v)) g_Cfg.espHealthBar = std::atoi(v) != 0;
        else if (MatchesKey(line, "espDistance", v)) g_Cfg.espDistance = std::atoi(v) != 0;
        else if (MatchesKey(line, "espSnaplines", v)) g_Cfg.espSnaplines = std::atoi(v) != 0;
        else if (MatchesKey(line, "debugBoneIds", v)) g_Cfg.debugBoneIds = std::atoi(v) != 0;
        else if (MatchesKey(line, "skelThickness", v)) g_Cfg.skelThickness = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "colBox", v)) ReadColor(v, g_Cfg.colBox);
        else if (MatchesKey(line, "colSkeleton", v)) ReadColor(v, g_Cfg.colSkeleton);
        else if (MatchesKey(line, "colHeadDot", v)) ReadColor(v, g_Cfg.colHeadDot);
        else if (MatchesKey(line, "colSnapline", v)) ReadColor(v, g_Cfg.colSnapline);
        else if (MatchesKey(line, "colFovCircle", v)) ReadColor(v, g_Cfg.colFovCircle);

        else if (MatchesKey(line, "espChams", v)) g_Cfg.espChams = std::atoi(v) != 0;
        else if (MatchesKey(line, "chamsVisible", v)) g_Cfg.chamsVisible = std::atoi(v) != 0;
        else if (MatchesKey(line, "chamsThroughWalls", v)) g_Cfg.chamsThroughWalls = std::atoi(v) != 0;
        else if (MatchesKey(line, "chamsTeamCheck", v)) g_Cfg.chamsTeamCheck = std::atoi(v) != 0;
        else if (MatchesKey(line, "chamsStyle", v)) g_Cfg.chamsStyle = std::atoi(v);
        else if (MatchesKey(line, "colChams", v)) ReadColor(v, g_Cfg.colChams);
        else if (MatchesKey(line, "colChamsXQZ", v)) ReadColor(v, g_Cfg.colChamsXQZ);

        else if (MatchesKey(line, "aimEnabled", v)) g_Cfg.aimEnabled = std::atoi(v) != 0;
        else if (MatchesKey(line, "aimBone", v)) g_Cfg.aimBone = std::atoi(v);
        else if (MatchesKey(line, "aimKey", v)) g_Cfg.aimKey = std::atoi(v);
        else if (MatchesKey(line, "aimFov", v)) g_Cfg.aimFov = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "drawFovCircle", v)) g_Cfg.drawFovCircle = std::atoi(v) != 0;
        else if (MatchesKey(line, "aimSmooth", v)) g_Cfg.aimSmooth = static_cast<float>(std::atof(v));

        else if (MatchesKey(line, "trigEnabled", v)) g_Cfg.trigEnabled = std::atoi(v) != 0;
        else if (MatchesKey(line, "trigKey", v)) g_Cfg.trigKey = std::atoi(v);
        else if (MatchesKey(line, "trigHitbox", v)) g_Cfg.trigHitbox = std::atoi(v);
        else if (MatchesKey(line, "trigDelayMs", v)) g_Cfg.trigDelayMs = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "trigCooldownMs", v)) g_Cfg.trigCooldownMs = static_cast<float>(std::atof(v));

        else if (MatchesKey(line, "silentAim", v)) g_Cfg.silentAim = std::atoi(v) != 0;
        else if (MatchesKey(line, "silentKey", v)) g_Cfg.silentKey = std::atoi(v);

        else if (MatchesKey(line, "glowEnabled", v)) g_Cfg.glowEnabled = std::atoi(v) != 0;
        else if (MatchesKey(line, "glowTeam", v)) g_Cfg.glowTeam = std::atoi(v) != 0;
        else if (MatchesKey(line, "colGlow", v)) ReadColor(v, g_Cfg.colGlow);

        else if (MatchesKey(line, "camEnabled", v)) g_Cfg.camEnabled = std::atoi(v) != 0;
        else if (MatchesKey(line, "camChangeFov", v)) g_Cfg.camChangeFov = std::atoi(v) != 0;
        else if (MatchesKey(line, "camFov", v)) g_Cfg.camFov = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "camAspect", v)) g_Cfg.camAspect = std::atoi(v) != 0;
        else if (MatchesKey(line, "camAspectValue", v)) g_Cfg.camAspectValue = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "camThirdPerson", v)) g_Cfg.camThirdPerson = std::atoi(v) != 0;
        else if (MatchesKey(line, "camThirdPersonDist", v)) g_Cfg.camThirdPersonDist = static_cast<float>(std::atof(v));

        else if (MatchesKey(line, "maxDistanceM", v)) g_Cfg.maxDistanceM = static_cast<float>(std::atof(v));
        else if (MatchesKey(line, "langRu", v)) g_Cfg.langRu = std::atoi(v) != 0;
        else continue;
        ++applied;
    }

    std::fclose(f);
    LogEventNow("[CFG] loaded %d keys from %s", applied, CfgPath());
}
