#include "core/logger.h"
#include <Psapi.h>

#pragma comment(lib, "psapi.lib")

#include <cstdarg>
#include <cstdio>
#include <cstring>

namespace {
    CRITICAL_SECTION g_LogCs{};
    bool             g_LogInited = false;
    char             g_LogPath[MAX_PATH]{};
    LARGE_INTEGER    g_QpcFreq{};

    char   g_RingBuf[65536]{};
    size_t g_RingLen = 0;

    ULONGLONG g_LastSummaryMs = 0;
    ULONGLONG g_LastFlushMs   = 0;

    int    g_WinFrames     = 0;
    double g_SumDt         = 0.0, g_MaxDt      = 0.0;
    double g_SumPresent    = 0.0, g_MaxPresent = 0.0;
    double g_SumCalib      = 0.0, g_MaxCalib   = 0.0;
    double g_SumCache      = 0.0, g_MaxCache   = 0.0;
    double g_SumBones      = 0.0, g_MaxBones   = 0.0;
    double g_SumEsp        = 0.0, g_MaxEsp     = 0.0;
    double g_SumAim        = 0.0, g_MaxAim     = 0.0;
    double g_SumMenu       = 0.0, g_MaxMenu    = 0.0;
    double g_SumImgui      = 0.0, g_MaxImgui   = 0.0;

    int g_AccChunks     = 0;
    int g_AccNonNull    = 0;
    int g_AccBlkFail    = 0;
    int g_AccVqCalls    = 0;
    int g_AccBoneScans  = 0;

    void FlushLocked() {
        if (g_RingLen == 0 || !g_LogPath[0]) return;
        HANDLE h = CreateFileA(
            g_LogPath,
            FILE_APPEND_DATA,
            FILE_SHARE_READ | FILE_SHARE_WRITE,
            nullptr,
            OPEN_ALWAYS,
            FILE_ATTRIBUTE_NORMAL,
            nullptr
        );
        if (h != INVALID_HANDLE_VALUE) {
            DWORD written = 0;
            WriteFile(h, g_RingBuf, static_cast<DWORD>(g_RingLen), &written, nullptr);
            CloseHandle(h);
        }
        g_RingLen = 0;
    }

    void AppendLocked(const char* text, size_t len) {
        if (len == 0) return;
        if (g_RingLen + len >= sizeof(g_RingBuf)) {
            FlushLocked();
        }
        if (len >= sizeof(g_RingBuf)) {
            len = sizeof(g_RingBuf) - 1;
        }
        std::memcpy(g_RingBuf + g_RingLen, text, len);
        g_RingLen += len;
    }

    void AppendFmtLocked(const char* fmt, ...) {
        char line[1024];
        va_list ap;
        va_start(ap, fmt);
        int n = std::vsnprintf(line, sizeof(line), fmt, ap);
        va_end(ap);
        if (n > 0) {
            size_t len = static_cast<size_t>(n < static_cast<int>(sizeof(line)) ? n : static_cast<int>(sizeof(line) - 1));
            AppendLocked(line, len);
        }
    }

    void ResetWindowLocked() {
        g_WinFrames = 0;
        g_SumDt = g_MaxDt = 0.0;
        g_SumPresent = g_MaxPresent = 0.0;
        g_SumCalib = g_MaxCalib = 0.0;
        g_SumCache = g_MaxCache = 0.0;
        g_SumBones = g_MaxBones = 0.0;
        g_SumEsp = g_MaxEsp = 0.0;
        g_SumAim = g_MaxAim = 0.0;
        g_SumMenu = g_MaxMenu = 0.0;
        g_SumImgui = g_MaxImgui = 0.0;
        g_AccChunks = g_AccNonNull = g_AccBlkFail = g_AccVqCalls = g_AccBoneScans = 0;
    }
}

LONGLONG LogQpcNow() {
    LARGE_INTEGER li{};
    QueryPerformanceCounter(&li);
    return li.QuadPart;
}

double LogQpcMs(LONGLONG startQpc) {
    if (g_QpcFreq.QuadPart <= 0) {
        QueryPerformanceFrequency(&g_QpcFreq);
    }
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart - startQpc) * 1000.0 / static_cast<double>(g_QpcFreq.QuadPart);
}

void LogInit() {
    if (g_LogInited) return;
    InitializeCriticalSection(&g_LogCs);
    QueryPerformanceFrequency(&g_QpcFreq);

    char userProf[MAX_PATH]{};
    DWORD n = GetEnvironmentVariableA("USERPROFILE", userProf, MAX_PATH);
    if (n > 0 && n < MAX_PATH - 32) {
        std::snprintf(g_LogPath, sizeof(g_LogPath), "%s\\Desktop\\goyware_log.txt", userProf);
    } else {
        std::snprintf(g_LogPath, sizeof(g_LogPath), "C:\\Users\\Public\\goyware_log.txt");
    }

    HANDLE h = CreateFileA(
        g_LogPath,
        GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr
    );
    if (h == INVALID_HANDLE_VALUE) {
        std::snprintf(g_LogPath, sizeof(g_LogPath), "C:\\Users\\Public\\goyware_log.txt");
        h = CreateFileA(g_LogPath, GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                        nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    }
    if (h != INVALID_HANDLE_VALUE) {
        CloseHandle(h);
    }

    g_LastSummaryMs = GetTickCount64();
    g_LastFlushMs   = g_LastSummaryMs;
    g_LogInited     = true;

    LogEvent("=== GOYWARE SESSION START (CS2 Build 14184) ===");
    LogFlush();
}

void LogShutdown() {
    if (!g_LogInited) return;
    LogEvent("=== GOYWARE SESSION END ===");
    LogFlush();
    DeleteCriticalSection(&g_LogCs);
    g_LogInited = false;
}

void LogFlush() {
    if (!g_LogInited) return;
    EnterCriticalSection(&g_LogCs);
    FlushLocked();
    g_LastFlushMs = GetTickCount64();
    LeaveCriticalSection(&g_LogCs);
}

void LogEventNow(const char* fmt, ...) {
    if (!g_LogInited) return;
    char msg[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    ULONGLONG t = GetTickCount64();
    EnterCriticalSection(&g_LogCs);
    AppendFmtLocked("[%llu ms] [EVENT] %s\r\n", static_cast<unsigned long long>(t), msg);
    FlushLocked();
    g_LastFlushMs = t;
    LeaveCriticalSection(&g_LogCs);
}

namespace {
    void FormatModuleOffset(uintptr_t addr, char* out, size_t outSz) {
        HMODULE hMod = nullptr;
        if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCSTR>(addr), &hMod) || !hMod) {
            std::snprintf(out, outSz, "0x%llX (no module)", static_cast<unsigned long long>(addr));
            return;
        }
        char path[MAX_PATH]{};
        GetModuleFileNameA(hMod, path, MAX_PATH);
        const char* baseName = path;
        for (const char* p = path; *p; ++p) {
            if (*p == '\\' || *p == '/') baseName = p + 1;
        }
        MODULEINFO mi{};
        uintptr_t modBase = reinterpret_cast<uintptr_t>(hMod);
        if (GetModuleInformation(GetCurrentProcess(), hMod, &mi, sizeof(mi))) {
            modBase = reinterpret_cast<uintptr_t>(mi.lpBaseOfDll);
        }
        std::snprintf(out, outSz, "%s+0x%llX",
            baseName, static_cast<unsigned long long>(addr - modBase));
    }

    void DumpBytesAt(uintptr_t addr, char* out, size_t outSz) {
        unsigned char b[16]{};
        SIZE_T got = 0;
        if (!ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<LPCVOID>(addr), b, sizeof(b), &got) || got == 0) {
            std::snprintf(out, outSz, "<unreadable>");
            return;
        }
        size_t pos = 0;
        for (SIZE_T i = 0; i < got && pos + 4 < outSz; ++i) {
            pos += static_cast<size_t>(std::snprintf(out + pos, outSz - pos, "%02X ", b[i]));
        }
    }

    LONG CALLBACK CrashVectoredHandler(PEXCEPTION_POINTERS ep) {
        if (!ep || !ep->ExceptionRecord || !ep->ContextRecord) return EXCEPTION_CONTINUE_SEARCH;
        DWORD code = ep->ExceptionRecord->ExceptionCode;

        // Only report fatal memory faults / illegal instructions here
        if (code != EXCEPTION_ACCESS_VIOLATION && code != EXCEPTION_IN_PAGE_ERROR &&
            code != EXCEPTION_ILLEGAL_INSTRUCTION && code != EXCEPTION_INT_DIVIDE_BY_ZERO &&
            code != EXCEPTION_STACK_OVERFLOW) {
            return EXCEPTION_CONTINUE_SEARCH;
        }

        uintptr_t faultAddr = reinterpret_cast<uintptr_t>(ep->ExceptionRecord->ExceptionAddress);
        uintptr_t targetAddr = 0;
        char where[192]{};
        FormatModuleOffset(faultAddr, where, sizeof(where));

        if (code == EXCEPTION_ACCESS_VIOLATION && ep->ExceptionRecord->NumberParameters >= 2) {
            targetAddr = static_cast<uintptr_t>(ep->ExceptionRecord->ExceptionInformation[1]);
        }

        char bytes[128]{};
        DumpBytesAt(faultAddr, bytes, sizeof(bytes));

        char targetWhere[192]{};
        if (targetAddr) FormatModuleOffset(targetAddr, targetWhere, sizeof(targetWhere));
        else std::snprintf(targetWhere, sizeof(targetWhere), "-");

        CONTEXT* ctx = ep->ContextRecord;
        char line[1400]{};
        std::snprintf(line, sizeof(line),
            "[%llu ms] [CRASH] code=0x%08lX at %s (raw=0x%llX) access=0x%llX (%s)\r\n"
            "  bytes: %s\r\n"
            "  rax=0x%llX rbx=0x%llX rcx=0x%llX rdx=0x%llX rsi=0x%llX rdi=0x%llX\r\n"
            "  r8=0x%llX r9=0x%llX r10=0x%llX r11=0x%llX\r\n"
            "  rsp=0x%llX rbp=0x%llX rip=0x%llX\r\n",
            static_cast<unsigned long long>(GetTickCount64()),
            code, where, static_cast<unsigned long long>(faultAddr),
            static_cast<unsigned long long>(targetAddr), targetWhere,
            bytes,
            static_cast<unsigned long long>(ctx->Rax), static_cast<unsigned long long>(ctx->Rbx),
            static_cast<unsigned long long>(ctx->Rcx), static_cast<unsigned long long>(ctx->Rdx),
            static_cast<unsigned long long>(ctx->Rsi), static_cast<unsigned long long>(ctx->Rdi),
            static_cast<unsigned long long>(ctx->R8), static_cast<unsigned long long>(ctx->R9),
            static_cast<unsigned long long>(ctx->R10), static_cast<unsigned long long>(ctx->R11),
            static_cast<unsigned long long>(ctx->Rsp), static_cast<unsigned long long>(ctx->Rbp),
            static_cast<unsigned long long>(ctx->Rip));

        if (g_LogInited) {
            EnterCriticalSection(&g_LogCs);
            AppendLocked(line, std::strlen(line));
            FlushLocked();
            LeaveCriticalSection(&g_LogCs);
        }

        HANDLE h = CreateFileA(g_LogPath[0] ? g_LogPath : "C:\\Users\\Public\\goyware_crash.txt",
            FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (h != INVALID_HANDLE_VALUE) {
            DWORD wr = 0;
            WriteFile(h, line, static_cast<DWORD>(std::strlen(line)), &wr, nullptr);
            CloseHandle(h);
        }
        return EXCEPTION_CONTINUE_SEARCH;
    }
}

void InstallCrashLogger() {
    AddVectoredExceptionHandler(1, CrashVectoredHandler);
}

void LogEvent(const char* fmt, ...) {
    if (!g_LogInited) return;
    char msg[768];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);

    ULONGLONG t = GetTickCount64();
    EnterCriticalSection(&g_LogCs);
    AppendFmtLocked("[%llu ms] [EVENT] %s\r\n", static_cast<unsigned long long>(t), msg);
    LeaveCriticalSection(&g_LogCs);
}

void LogAddCacheStats(int chunksScanned, int nonNullChunks, int blockFails, int vqCalls, int boneFullScans) {
    if (!g_LogInited) return;
    EnterCriticalSection(&g_LogCs);
    g_AccChunks    += chunksScanned;
    g_AccNonNull   += nonNullChunks;
    g_AccBlkFail   += blockFails;
    g_AccVqCalls   += vqCalls;
    g_AccBoneScans += boneFullScans;
    LeaveCriticalSection(&g_LogCs);
}

void LogRecordFrame(const FramePerfData& d) {
    if (!g_LogInited) return;
    ULONGLONG nowMs = GetTickCount64();

    EnterCriticalSection(&g_LogCs);

    ++g_WinFrames;
    g_SumDt      += d.frameDtMs;   if (d.frameDtMs   > g_MaxDt)      g_MaxDt      = d.frameDtMs;
    g_SumPresent += d.presentMs;   if (d.presentMs   > g_MaxPresent) g_MaxPresent = d.presentMs;
    g_SumCalib   += d.calibMs;     if (d.calibMs     > g_MaxCalib)   g_MaxCalib   = d.calibMs;
    g_SumCache   += d.cacheMs;     if (d.cacheMs     > g_MaxCache)   g_MaxCache   = d.cacheMs;
    g_SumBones   += d.bonesMs;     if (d.bonesMs     > g_MaxBones)   g_MaxBones   = d.bonesMs;
    g_SumEsp     += d.espMs;       if (d.espMs       > g_MaxEsp)     g_MaxEsp     = d.espMs;
    g_SumAim     += d.aimMs;       if (d.aimMs       > g_MaxAim)     g_MaxAim     = d.aimMs;
    g_SumMenu    += d.menuMs;      if (d.menuMs      > g_MaxMenu)    g_MaxMenu    = d.menuMs;
    g_SumImgui   += d.imguiMs;     if (d.imguiMs     > g_MaxImgui)   g_MaxImgui   = d.imguiMs;

    if (d.presentMs > 8.0) {
        AppendFmtLocked(
            "[%llu ms] [SPIKE] present=%.2fms (calib=%.2f cache=%.2f bones=%.2f esp=%.2f aim=%.2f menu=%.2f imgui=%.2f) | pl=%d bones=%d slots=%d\r\n",
            static_cast<unsigned long long>(nowMs),
            d.presentMs, d.calibMs, d.cacheMs, d.bonesMs, d.espMs, d.aimMs, d.menuMs, d.imguiMs,
            d.playersCached, d.bonesOk, d.slotsScanned
        );
    }

    if ((nowMs - g_LastSummaryMs) >= 1000 && g_WinFrames > 0) {
        double invN  = 1.0 / static_cast<double>(g_WinFrames);
        double avgDt = g_SumDt * invN;
        double fps   = (avgDt > 0.01) ? (1000.0 / avgDt) : 0.0;

        AppendFmtLocked(
            "[%llu ms] [1S] fps=%.1f dt=%.2f/%.2f | our=%.2f/%.2f [cal=%.2f/%.2f cache=%.2f/%.2f bones=%.2f/%.2f esp=%.2f/%.2f aim=%.2f/%.2f menu=%.2f/%.2f ig=%.2f/%.2f] | pl=%d bok=%d slots=%d | chk=%d nn=%d blkFail=%d vq=%d bscan=%d | calSt=%d va=0x%llX hp=%d menu=%d trig=%d\r\n",
            static_cast<unsigned long long>(nowMs),
            fps, avgDt, g_MaxDt,
            g_SumPresent * invN, g_MaxPresent,
            g_SumCalib * invN,   g_MaxCalib,
            g_SumCache * invN,   g_MaxCache,
            g_SumBones * invN,   g_MaxBones,
            g_SumEsp * invN,     g_MaxEsp,
            g_SumAim * invN,     g_MaxAim,
            g_SumMenu * invN,    g_MaxMenu,
            g_SumImgui * invN,   g_MaxImgui,
            d.playersCached, d.bonesOk, d.slotsScanned,
            g_AccChunks, g_AccNonNull, g_AccBlkFail, g_AccVqCalls, g_AccBoneScans,
            d.calibState, static_cast<unsigned long long>(d.viewAngles),
            d.localHp, d.menuOpen ? 1 : 0, d.trigEnabled ? 1 : 0
        );

        ResetWindowLocked();
        g_LastSummaryMs = nowMs;
        FlushLocked();
        g_LastFlushMs = nowMs;
    } else if ((nowMs - g_LastFlushMs) >= 1000) {
        FlushLocked();
        g_LastFlushMs = nowMs;
    }

    LeaveCriticalSection(&g_LogCs);
}