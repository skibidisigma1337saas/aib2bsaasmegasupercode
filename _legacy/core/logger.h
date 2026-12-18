#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <cstdint>

struct FramePerfData {
    double frameDtMs    = 0.0;
    double presentMs    = 0.0;
    double calibMs      = 0.0;
    double cacheMs      = 0.0;
    double bonesMs      = 0.0;
    double espMs        = 0.0;
    double aimMs        = 0.0;
    double menuMs       = 0.0;
    double imguiMs      = 0.0;

    int       playersCached = 0;
    int       bonesOk       = 0;
    int       slotsScanned  = 0;
    int       calibState    = 0;
    uintptr_t viewAngles    = 0;
    int       localHp       = 0;
    bool      menuOpen      = false;
    bool      trigEnabled   = false;
};

void      LogInit();
void      LogShutdown();
void      LogFlush();
void      LogEvent(const char* fmt, ...);
void      LogEventNow(const char* fmt, ...);
void      InstallCrashLogger();
void      LogRecordFrame(const FramePerfData& d);
void      LogAddCacheStats(int chunksScanned, int nonNullChunks, int blockFails, int vqCalls, int boneFullScans);

LONGLONG  LogQpcNow();
double    LogQpcMs(LONGLONG startQpc);