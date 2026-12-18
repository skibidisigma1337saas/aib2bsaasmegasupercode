#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include <Windows.h>
#include <Psapi.h>
#include <cstdint>
#include <cstring>
#include <vector>

#include "core/sig.h"
#include "core/memory.h"

namespace {
    struct SigByte {
        uint8_t value;
        bool    wildcard;
    };

    struct ParsedSig {
        SigByte bytes[160]{};
        int     count = 0;
        int     relCallOffset = -1;
        int     ripOffset = -1;
        int     postOffset = 0;
        bool    derefFinal = false;
    };

    int HexVal(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    bool ParseSig(const char* raw, ParsedSig& out) {
        if (!raw) return false;
        const char* colon = std::strchr(raw, ':');
        const char* p = colon ? colon + 1 : raw;

        while (*p && out.count < 159) {
            const char c = *p;
            if (c == ' ' || c == '\t') { ++p; continue; }

            if (c == '>') { out.relCallOffset = out.count; ++p; continue; }
            if (c == '*') { out.ripOffset = out.count; ++p; continue; }
            if (c == '~') { out.derefFinal = true; ++p; continue; }
            if (c == '+' || c == '-') {
                const bool neg = (c == '-');
                ++p;
                int v = 0;
                while (HexVal(*p) >= 0) { v = (v << 4) | HexVal(*p); ++p; }
                out.postOffset = neg ? -v : v;
                continue;
            }
            if (c == '?') {
                out.bytes[out.count++] = { 0, true };
                ++p;
                if (*p == '?') ++p;
                continue;
            }

            const int hi = HexVal(p[0]);
            const int lo = (p[1] != 0) ? HexVal(p[1]) : -1;
            if (hi < 0) return false;
            if (lo >= 0) {
                out.bytes[out.count++] = { static_cast<uint8_t>((hi << 4) | lo), false };
                p += 2;
            }
            else {
                out.bytes[out.count++] = { static_cast<uint8_t>(hi), false };
                ++p;
            }
        }
        return out.count > 0;
    }

    struct ModInfo {
        uintptr_t base = 0;
        size_t    size = 0;
    };

    ModInfo GetModule(const char* signature) {
        ModInfo mi{};
        char modName[64] = {};
        const char* colon = std::strchr(signature, ':');
        if (!colon) return mi;
        size_t len = static_cast<size_t>(colon - signature);
        if (len >= sizeof(modName)) len = sizeof(modName) - 1;
        std::memcpy(modName, signature, len);
        modName[len] = 0;

        HMODULE h = GetModuleHandleA(modName);
        if (!h) return mi;
        MODULEINFO info{};
        if (!GetModuleInformation(GetCurrentProcess(), h, &info, sizeof(info))) return mi;
        mi.base = reinterpret_cast<uintptr_t>(info.lpBaseOfDll);
        mi.size = info.SizeOfImage;
        return mi;
    }
}

uintptr_t ResolveSig(const char* signature) {
    if (!signature) return 0;

    ParsedSig sig{};
    if (!ParseSig(signature, sig)) return 0;

    const ModInfo mod = GetModule(signature);
    if (!mod.base || mod.size < static_cast<size_t>(sig.count)) return 0;

    MEMORY_BASIC_INFORMATION mbi{};
    uintptr_t cur = mod.base;
    const uintptr_t end = mod.base + mod.size;
    std::vector<uint8_t> buf;

    while (cur < end) {
        if (!VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi))) break;
        const uintptr_t regStart = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
        const uintptr_t regEnd = regStart + mbi.RegionSize;
        if (regEnd <= cur) break;

        const bool readable = (mbi.State == MEM_COMMIT) &&
            ((mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY |
                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) != 0) &&
            ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0);

        if (readable) {
            const uintptr_t limit = (regEnd < end) ? regEnd : end;
            const size_t regLen = static_cast<size_t>(limit - regStart);
            buf.resize(regLen);
            if (SafeCopyRaw(regStart, buf.data(), regLen)) {
                const size_t patLen = static_cast<size_t>(sig.count);
                if (regLen >= patLen) {
                    for (size_t i = 0; i + patLen <= regLen; ++i) {
                        bool ok = true;
                        for (int j = 0; j < sig.count; ++j) {
                            if (sig.bytes[j].wildcard) continue;
                            if (buf[i + static_cast<size_t>(j)] != sig.bytes[j].value) { ok = false; break; }
                        }
                        if (!ok) continue;

                        const uintptr_t match = regStart + i;
                        uintptr_t result = match;

                        if (sig.relCallOffset >= 0) {
                            int32_t rel = 0;
                            if (!SafeRead(match + static_cast<uintptr_t>(sig.relCallOffset) + 1, rel)) return 0;
                            result = match + static_cast<uintptr_t>(sig.relCallOffset) + 5 +
                                static_cast<intptr_t>(rel);
                        }
                        else if (sig.ripOffset >= 0) {
                            int32_t disp = 0;
                            if (!SafeRead(match + static_cast<uintptr_t>(sig.ripOffset) + 1, disp)) return 0;
                            result = match + static_cast<uintptr_t>(sig.ripOffset) + 5 +
                                static_cast<intptr_t>(disp);
                        }

                        result = static_cast<uintptr_t>(static_cast<intptr_t>(result) + sig.postOffset);

                        if (sig.derefFinal) {
                            uintptr_t deref = 0;
                            if (!SafeRead(result, deref)) return 0;
                            result = deref;
                        }
                        return result;
                    }
                }
            }
        }

        if (regEnd >= end) break;
        cur = regEnd;
    }
    return 0;
}
