#include "features/entities.h"
#include "core/types.h"
#include "core/memory.h"
#include "core/logger.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <utility>

std::vector<CachedPlayer> g_CachedPlayers;
int g_LastSlotsScanned = 0;
int g_LastBonesOk = 0;

namespace {
    bool IsInClientPtr(uintptr_t ptr) {
        return g_ClientBase && g_ClientSize && ptr >= g_ClientBase && ptr < (g_ClientBase + g_ClientSize);
    }

    struct LocalBoneLink {
        int a = 0;
        int b = 0;
    };

    constexpr LocalBoneLink kLocalSkeletonLinks[] = {
        { 7, 6 },{ 6, 5 },{ 5, 4 },{ 4, 3 },{ 3, 2 },{ 2, 1 },
        { 5, 8 },{ 8, 9 },{ 9, 10 },{ 10, 11 },
        { 5, 13 },{ 13, 14 },{ 14, 15 },
        { 1, 17 },{ 17, 18 },{ 18, 19 },
        { 1, 20 },{ 20, 21 },{ 21, 22 }
    };

    struct BoneScanCooldown {
        uintptr_t scene = 0;
        ULONGLONG nextRetryMs = 0;
    };

    uintptr_t                 s_SlotEnt[32768]{};
    uint8_t                   s_SlotState[32768]{};
    uintptr_t                 s_PrevLocalPawn = 0;
    uintptr_t                 s_PrevLocalVTable = 0;
    int                       s_ScanChunk = 0;
    int                       s_ScanSlot = 0;
    int                       s_SlotsAccum = 0;
    ULONGLONG                 s_LastPassDoneMs = 0;
    uintptr_t                 s_ChunkPtrs[64]{};
    std::vector<CachedPlayer> s_StagingPlayers;

    BoneScanCooldown          s_BoneCooldown[64]{};
    int                       s_BoneCooldownCur = 0;

    uintptr_t s_ResolvedEntitySys = 0;
    uintptr_t s_ResolvedTableOff = 0x10;
    uintptr_t s_ResolvedEntryOff = 0;
    uintptr_t s_ResolvedGlobal = 0;

    bool ValidateEntitySysCandidate(uintptr_t entSys, uintptr_t* outTableOff, uintptr_t* outEntryOff) {
        if (entSys < 0x10000ULL) return false;
        static uint8_t buf[64 * 0x70];
        for (uintptr_t toff = 0x0; toff <= 0x100; toff += 8) {
            uintptr_t chunks[64]{};
            if (!SafeCopyRaw(entSys + toff, chunks, sizeof(chunks))) continue;
            int nonNull = 0;
            for (int i = 0; i < 64; ++i) if (chunks[i] >= 0x10000ULL) ++nonNull;
            if (nonNull == 0) continue;

            for (uintptr_t eoff : { static_cast<uintptr_t>(0x0), static_cast<uintptr_t>(0x10) }) {
                int okChunks = 0;
                for (int i = 0; i < 64 && i < 16 && okChunks < 2; ++i) {
                    if (chunks[i] < 0x10000ULL) continue;
                    if (!SafeCopyRaw(chunks[i], buf, sizeof(buf))) continue;
                    for (int s = 0; s < 64; ++s) {
                        uintptr_t ent = *reinterpret_cast<const uintptr_t*>(buf + static_cast<size_t>(s) * 0x70 + eoff);
                        if (ent < 0x10000ULL) continue;
                        uintptr_t vt = 0;
                        if (SafeRead(ent, vt) && IsInClientPtr(vt)) { ++okChunks; break; }
                    }
                }
                if (okChunks > 0) {
                    *outTableOff = toff;
                    *outEntryOff = eoff;
                    return true;
                }
            }
        }
        return false;
    }

    bool ScanForEntitySystem();
    bool ScanForEntitySystemByVtable(uintptr_t vt);

    uintptr_t FindRttiVTable(const char* rttiName) {
        if (!g_ClientBase || !g_ClientSize || !rttiName) return 0;
        uintptr_t base = g_ClientBase;
        uintptr_t end = base + g_ClientSize;
        size_t nameLen = std::strlen(rttiName) + 1;
        std::vector<uint8_t> buf(65536);

        std::vector<uintptr_t> tdRvas;
        for (uintptr_t cur = base; cur < end;) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uintptr_t rStart = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            uintptr_t rEnd = (std::min)(end, rStart + mbi.RegionSize);
            if (mbi.State == MEM_COMMIT && (mbi.Protect & (PAGE_READONLY | PAGE_READWRITE | PAGE_WRITECOPY)) != 0 &&
                (mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0) {
                for (uintptr_t p = rStart; p < rEnd; p += 65536) {
                    size_t chunk = (std::min)(static_cast<size_t>(65536), static_cast<size_t>(rEnd - p));
                    if (chunk < nameLen || !SafeCopyRaw(p, buf.data(), chunk)) continue;
                    for (size_t i = 0; i + nameLen <= chunk; ++i) {
                        if (std::memcmp(buf.data() + i, rttiName, nameLen) == 0 && p + i >= base + 0x10) {
                            tdRvas.push_back((p + i - 0x10) - base);
                        }
                    }
                }
            }
            if (rEnd <= cur) break;
            cur = rEnd;
        }
        if (tdRvas.empty()) return 0;

        std::vector<uintptr_t> cols;
        for (uintptr_t cur = base; cur < end;) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uintptr_t rStart = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            uintptr_t rEnd = (std::min)(end, rStart + mbi.RegionSize);
            if (mbi.State == MEM_COMMIT && (mbi.Protect & PAGE_READONLY) != 0) {
                for (uintptr_t p = rStart; p < rEnd; p += 65536) {
                    size_t chunk = (std::min)(static_cast<size_t>(65536), static_cast<size_t>(rEnd - p));
                    if (chunk < 24 || !SafeCopyRaw(p, buf.data(), chunk)) continue;
                    for (size_t i = 0; i + 24 <= chunk; i += 4) {
                        uint32_t sig = *reinterpret_cast<const uint32_t*>(buf.data() + i);
                        uint32_t off = *reinterpret_cast<const uint32_t*>(buf.data() + i + 4);
                        uint32_t typeRva = *reinterpret_cast<const uint32_t*>(buf.data() + i + 12);
                        uint32_t selfRva = *reinterpret_cast<const uint32_t*>(buf.data() + i + 20);
                        if (sig != 1 || off != 0 || selfRva != static_cast<uint32_t>((p + i) - base)) continue;
                        for (uintptr_t tr : tdRvas) {
                            if (typeRva == static_cast<uint32_t>(tr)) cols.push_back(p + i);
                        }
                    }
                }
            }
            if (rEnd <= cur) break;
            cur = rEnd;
        }
        if (cols.empty()) return 0;

        for (uintptr_t cur = base; cur < end;) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uintptr_t rStart = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            uintptr_t rEnd = (std::min)(end, rStart + mbi.RegionSize);
            if (mbi.State == MEM_COMMIT && (mbi.Protect & PAGE_READONLY) != 0) {
                for (uintptr_t p = rStart; p < rEnd; p += 65536) {
                    size_t chunk = (std::min)(static_cast<size_t>(65536), static_cast<size_t>(rEnd - p));
                    if (chunk < 16 || !SafeCopyRaw(p, buf.data(), chunk)) continue;
                    for (size_t i = 0; i + 16 <= chunk; i += 8) {
                        uintptr_t q = *reinterpret_cast<const uintptr_t*>(buf.data() + i);
                        for (uintptr_t c : cols) {
                            if (q == c) return p + i + 8;
                        }
                    }
                }
            }
            if (rEnd <= cur) break;
            cur = rEnd;
        }
        return 0;
    }

    void ResolveEntityListGlobal() {
        uintptr_t vtEns = FindRttiVTable(".?AVCGameEntitySystem@@");
        LogEventNow("[ENT] CGameEntitySystem vtable=%s rva=%s",
            vtEns ? "found" : "missing",
            vtEns ? (vtEns >= g_ClientBase ? "ok" : "bad") : "-");
        if (vtEns && vtEns >= g_ClientBase && vtEns < g_ClientBase + g_ClientSize) {
            LogEventNow("[ENT] vt rva=0x%llX", static_cast<unsigned long long>(vtEns - g_ClientBase));
            if (ScanForEntitySystemByVtable(vtEns)) return;
        }

        struct Cand { uintptr_t addr; const char* src; };
        Cand cands[8]{};
        int candCount = 0;

        struct PatDef { const char* pat; int dispOff; int insnLen; };
        static constexpr PatDef kPats[] = {
            { "48 8B 0D ?? ?? ?? ?? 48 89 7C 24 ?? 8B FA C1 EB", 3, 7 },
            { "48 89 35 ?? ?? ?? ?? 48 85 F6", 3, 7 },
            { "48 8B 0D ?? ?? ?? ?? 48 89 74 24 ?? 8B F2", 3, 7 }
        };
        if (g_ClientBase && g_ClientSize) {
            for (const auto& pd : kPats) {
                uintptr_t hit = FindPattern(g_ClientBase, g_ClientSize, pd.pat);
                if (!hit) continue;
                uintptr_t target = ResolveRipRelative(hit, pd.dispOff, pd.insnLen);
                if (target >= g_ClientBase && target < g_ClientBase + g_ClientSize &&
                    candCount < 8) {
                    cands[candCount++] = { target, pd.pat };
                }
            }
        }
        static constexpr uintptr_t kKnownGlobals[] = { Offsets::dwEntityList, 0x2714BB0 };
        for (uintptr_t g : kKnownGlobals) {
            if (g_ClientBase && candCount < 8) cands[candCount++] = { g_ClientBase + g, "const" };
        }

        for (int i = 0; i < candCount; ++i) {
            uintptr_t entSys = 0;
            if (!SafeRead(cands[i].addr, entSys) || entSys < 0x10000ULL) {
                LogEventNow("[ENT] cand global=0x%llX (rva 0x%llX, %s) -> bad ptr 0x%llX",
                    static_cast<unsigned long long>(cands[i].addr),
                    static_cast<unsigned long long>(cands[i].addr - g_ClientBase),
                    cands[i].src, static_cast<unsigned long long>(entSys));
                continue;
            }
            uintptr_t tableOff = 0, entryOff = 0;
            if (ValidateEntitySysCandidate(entSys, &tableOff, &entryOff)) {
                s_ResolvedGlobal = cands[i].addr;
                s_ResolvedEntitySys = entSys;
                s_ResolvedTableOff = tableOff;
                s_ResolvedEntryOff = entryOff;
                LogEventNow("[ENT] resolved entity list: global=rva 0x%llX (%s) ds=0x%llX tableOff=0x%llX entryOff=0x%llX",
                    static_cast<unsigned long long>(cands[i].addr - g_ClientBase),
                    cands[i].src, static_cast<unsigned long long>(entSys),
                    static_cast<unsigned long long>(tableOff),
                    static_cast<unsigned long long>(entryOff));
                return;
            }
            LogEventNow("[ENT] cand global=0x%llX (rva 0x%llX, %s) ds=0x%llX -> validation failed",
                static_cast<unsigned long long>(cands[i].addr),
                static_cast<unsigned long long>(cands[i].addr - g_ClientBase),
                cands[i].src, static_cast<unsigned long long>(entSys));

            // one-shot diagnostic dump of the entity system header
            static bool s_DumpedHeader = false;
            if (!s_DumpedHeader && entSys >= 0x10000ULL) {
                s_DumpedHeader = true;
                uint64_t hdr[16]{};
                if (SafeCopyRaw(entSys, hdr, sizeof(hdr))) {
                    char hex[512]{};
                    int pos = 0;
                    for (int k = 0; k < 16 && pos < 480; ++k) {
                        pos += std::snprintf(hex + pos, sizeof(hex) - pos, "%016llX ",
                            static_cast<unsigned long long>(hdr[k]));
                    }
                    LogEventNow("[ENT] ds header: %s", hex);
                }
                for (uintptr_t toff = 0; toff <= 0x60; toff += 8) {
                    uintptr_t v = 0;
                    if (!SafeRead(entSys + toff, v) || v < 0x10000ULL) continue;
                    MEMORY_BASIC_INFORMATION mbi{};
                    uint64_t first8 = 0;
                    bool gotFirst8 = SafeRead(v, first8);
                    if (VirtualQuery(reinterpret_cast<LPCVOID>(v), &mbi, sizeof(mbi)) == sizeof(mbi)) {
                        LogEventNow("[ENT] ds+0x%llX -> 0x%llX state=0x%lX prot=0x%lX regSize=0x%llX first8=0x%llX(ok=%d)",
                            static_cast<unsigned long long>(toff),
                            static_cast<unsigned long long>(v),
                            static_cast<unsigned long>(mbi.State),
                            static_cast<unsigned long>(mbi.Protect),
                            static_cast<unsigned long long>(mbi.RegionSize),
                            static_cast<unsigned long long>(first8), gotFirst8 ? 1 : 0);
                    }
                }
            }
        }
        LogEventNow("[ENT] pattern/const candidates failed (%d tried), scanning client data for entity system", candCount);
        ScanForEntitySystem();
    }

    bool ScanForEntitySystem() {
        if (!g_ClientBase || !g_ClientSize) return false;
        uintptr_t end = g_ClientBase + g_ClientSize;
        uintptr_t cur = g_ClientBase;
        while (cur < end) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uintptr_t rs = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            uintptr_t re = rs + mbi.RegionSize;
            if (re <= cur) break;

            bool writable = mbi.State == MEM_COMMIT &&
                ((mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) != 0) &&
                ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0);
            if (writable) {
                for (uintptr_t a = cur; a + 8 <= re && a + 8 <= end; a += 8) {
                    uintptr_t v = 0;
                    if (!SafeRead(a, v)) continue;
                    if (v < 0x10000ULL || v > 0x7FFFFFFFFFFFULL || (v & 0xF) != 0) continue;

                    MEMORY_BASIC_INFORMATION t{};
                    if (VirtualQuery(reinterpret_cast<LPCVOID>(v), &t, sizeof(t)) != sizeof(t)) continue;
                    if (t.State != MEM_COMMIT) continue;
                    if ((t.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) continue;
                    if ((t.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_WRITECOPY |
                        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) continue;

                    uintptr_t vt = 0;
                    if (!SafeRead(v, vt) || !IsInClientPtr(vt)) continue;

                    uintptr_t toff = 0, eoff = 0;
                    if (ValidateEntitySysCandidate(v, &toff, &eoff)) {
                        s_ResolvedGlobal = a;
                        s_ResolvedEntitySys = v;
                        s_ResolvedTableOff = toff;
                        s_ResolvedEntryOff = eoff;
                        LogEventNow("[ENT] scanned: global=rva 0x%llX ds=0x%llX vt=0x%llX tableOff=0x%llX entryOff=0x%llX",
                            static_cast<unsigned long long>(a - g_ClientBase),
                            static_cast<unsigned long long>(v),
                            static_cast<unsigned long long>(vt),
                            static_cast<unsigned long long>(toff),
                            static_cast<unsigned long long>(eoff));
                        return true;
                    }
                }
            }
            if (re >= end) break;
            cur = re;
        }
        LogEventNow("[ENT] data scan: no entity system found");
        return false;
    }

    bool ScanForEntitySystemByVtable(uintptr_t vt) {
        if (!g_ClientBase || !g_ClientSize || !vt) return false;
        uintptr_t end = g_ClientBase + g_ClientSize;
        uintptr_t cur = g_ClientBase;
        int checked = 0;
        int vtableMatches = 0;
        while (cur < end) {
            MEMORY_BASIC_INFORMATION mbi{};
            if (VirtualQuery(reinterpret_cast<LPCVOID>(cur), &mbi, sizeof(mbi)) != sizeof(mbi)) break;
            uintptr_t rs = reinterpret_cast<uintptr_t>(mbi.BaseAddress);
            uintptr_t re = rs + mbi.RegionSize;
            if (re <= cur) break;

            bool writable = mbi.State == MEM_COMMIT &&
                ((mbi.Protect & (PAGE_READWRITE | PAGE_WRITECOPY | PAGE_EXECUTE_READWRITE)) != 0) &&
                ((mbi.Protect & (PAGE_GUARD | PAGE_NOACCESS)) == 0);
            if (writable) {
                for (uintptr_t a = cur; a + 8 <= re && a + 8 <= end; a += 8) {
                    uintptr_t v = 0;
                    if (!SafeRead(a, v)) continue;
                    if (v < 0x10000ULL || v > 0x7FFFFFFFFFFFULL || (v & 0x7) != 0) continue;

                    MEMORY_BASIC_INFORMATION t{};
                    if (VirtualQuery(reinterpret_cast<LPCVOID>(v), &t, sizeof(t)) != sizeof(t)) continue;
                    if (t.State != MEM_COMMIT) continue;
                    if ((t.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) continue;
                    if ((t.Protect & (PAGE_READWRITE | PAGE_READONLY | PAGE_WRITECOPY |
                        PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY)) == 0) continue;

                    ++checked;
                    uintptr_t objVt = 0;
                    if (!SafeRead(v, objVt) || objVt != vt) continue;
                    ++vtableMatches;

                    uintptr_t toff = 0, eoff = 0;
                    if (ValidateEntitySysCandidate(v, &toff, &eoff)) {
                        s_ResolvedGlobal = a;
                        s_ResolvedEntitySys = v;
                        s_ResolvedTableOff = toff;
                        s_ResolvedEntryOff = eoff;
                        LogEventNow("[ENT] rtti-resolved: global=rva 0x%llX ds=0x%llX tableOff=0x%llX entryOff=0x%llX",
                            static_cast<unsigned long long>(a - g_ClientBase),
                            static_cast<unsigned long long>(v),
                            static_cast<unsigned long long>(toff),
                            static_cast<unsigned long long>(eoff));
                        return true;
                    }
                    LogEventNow("[ENT] rtti vtable match at global rva 0x%llX ds=0x%llX but validation failed",
                        static_cast<unsigned long long>(a - g_ClientBase),
                        static_cast<unsigned long long>(v));
                }
            }
            if (re >= end) break;
            cur = re;
        }
        LogEventNow("[ENT] rtti scan: checked=%d vtableMatches=%d -> not resolved", checked, vtableMatches);
        return false;
    }
}

bool ValidatePawnBase(uintptr_t pawn, uintptr_t localVTable, uintptr_t* outScene, Vec3* outOrigin) {
    if (!pawn || pawn < 0x10000ULL) return false;

    uintptr_t vt = 0;
    if (!SafeRead(pawn, vt) || !IsInClientPtr(vt)) return false;
    if (localVTable && vt != localVTable) return false;

    uintptr_t scene = 0;
    if (!SafeRead(pawn + Offsets::m_pGameSceneNode, scene) || scene < 0x10000ULL) return false;

    uintptr_t owner = 0;
    if (!SafeRead(scene + Offsets::scene_m_pOwner, owner) || owner != pawn) return false;

    Vec3 origin{};
    if (!SafeRead(scene + Offsets::scene_m_vecAbsOrigin, origin) || !origin.IsFinite()) return false;

    if (outScene)  *outScene = scene;
    if (outOrigin) *outOrigin = origin;
    return true;
}

bool ValidateBoneArray(uintptr_t boneArr, const Vec3& origin, Vec3 outBones[64]) {
    if (boneArr < 0x10000ULL) return false;
    BoneData raw[64]{};
    if (!SafeCopyRaw(boneArr, raw, sizeof(raw))) return false;

    int good = 0;
    for (int i = 1; i <= 22; ++i) {
        if (!raw[i].pos.IsFinite()) return false;
        if (raw[i].pos.DistTo(origin) < 130.0f) ++good;
    }
    if (good < 18) return false;

    float height = raw[7].pos.z - raw[1].pos.z;
    if (height < 5.0f || height > 90.0f) return false;

    for (int i = 0; i < 64; ++i) outBones[i] = raw[i].pos;
    return true;
}

bool FindAndReadBones(uintptr_t scene, const Vec3& origin, CachedPlayer& p) {
    int offToTry = p.boneOff ? p.boneOff : static_cast<int>(Offsets::scene_BoneArray);
    uintptr_t arr = 0;
    if (SafeRead(scene + offToTry, arr) && ValidateBoneArray(arr, origin, p.bones)) {
        p.boneArr = arr;
        p.boneOff = offToTry;
        p.bonesValid = true;
        return true;
    }

    if (p.boneOff == 0) {
        ULONGLONG nowMs = GetTickCount64();
        bool onCooldown = false;
        for (int i = 0; i < 64; ++i) {
            if (s_BoneCooldown[i].scene == scene && nowMs < s_BoneCooldown[i].nextRetryMs) {
                onCooldown = true;
                break;
            }
        }

        if (!onCooldown) {
            LogAddCacheStats(0, 0, 0, 0, 1);
            for (int off = 0x100; off <= 0x380; off += 8) {
                if (off == offToTry) continue;
                if (SafeRead(scene + off, arr) && ValidateBoneArray(arr, origin, p.bones)) {
                    p.boneArr = arr;
                    p.boneOff = off;
                    p.bonesValid = true;
                    return true;
                }
            }
            s_BoneCooldown[s_BoneCooldownCur] = { scene, nowMs + 1000 };
            s_BoneCooldownCur = (s_BoneCooldownCur + 1) & 63;
        }
    }

    p.bonesValid = false;
    return false;
}

bool IsStandardBoneHierarchy(const Vec3 bones[64], const Vec3& origin) {
    for (const auto& link : kLocalSkeletonLinks) {
        if (!bones[link.a].IsFinite() || !bones[link.b].IsFinite()) return false;
        if (bones[link.a].DistTo(origin) > 130.0f || bones[link.b].DistTo(origin) > 130.0f) return false;
        if (bones[link.a].DistTo(bones[link.b]) > 55.0f) return false;
    }
    return true;
}

void UpdateEntityCache(uintptr_t localPawn, uintptr_t localVTable) {
    ULONGLONG nowMs = GetTickCount64();

    if (localPawn != s_PrevLocalPawn || (localVTable && localVTable != s_PrevLocalVTable)) {
        s_PrevLocalPawn = localPawn;
        if (localVTable) s_PrevLocalVTable = localVTable;
        s_ScanChunk = 0;
        s_ScanSlot = 0;
        s_LastPassDoneMs = 0;
        std::memset(s_SlotState, 0, sizeof(s_SlotState));
    }

    int nonNullChunks = 0;
    int chunksScanned = 0;
    int blockFails = 0;

    if (s_ScanChunk == 0 && s_ScanSlot == 0) {
        if (s_LastPassDoneMs != 0 && (nowMs - s_LastPassDoneMs) < 350) {
            return;
        }

        if (!s_ResolvedEntitySys) {
            static ULONGLONG s_LastResolveMs = 0;
            if (s_LastResolveMs == 0 || (nowMs - s_LastResolveMs) >= 2000) {
                s_LastResolveMs = nowMs;
                ResolveEntityListGlobal();
            }
            if (!s_ResolvedEntitySys) {
                g_CachedPlayers.clear();
                s_StagingPlayers.clear();
                return;
            }
        }

        // re-read current entity system pointer each pass (it is recreated on map changes)
        uintptr_t entitySys = 0;
        if (s_ResolvedGlobal) SafeRead(s_ResolvedGlobal, entitySys);
        if (entitySys < 0x10000ULL) {
            s_ResolvedEntitySys = 0;
            g_CachedPlayers.clear();
            s_StagingPlayers.clear();
            return;
        }
        if (!SafeCopyRaw(entitySys + s_ResolvedTableOff, s_ChunkPtrs, sizeof(s_ChunkPtrs))) {
            return;
        }

        for (int i = 0; i < 64; ++i) {
            if (s_ChunkPtrs[i] >= 0x10000ULL) ++nonNullChunks;
        }

        s_StagingPlayers.clear();
        if (s_StagingPlayers.capacity() < 32) s_StagingPlayers.reserve(32);
        s_SlotsAccum = 0;
    }

    while (s_ScanChunk < 64 && s_ChunkPtrs[s_ScanChunk] < 0x10000ULL) {
        ++s_ScanChunk;
        s_ScanSlot = 0;
    }

    if (s_ScanChunk < 64) {
        static constexpr int    kBlockSlots = 64;
        static constexpr size_t kEntityStride = 0x70;
        uint8_t blockBuf[kBlockSlots * kEntityStride]{};

        uintptr_t chunkPtr = s_ChunkPtrs[s_ScanChunk];
        uintptr_t blockAddr = chunkPtr + static_cast<uintptr_t>(s_ScanSlot) * kEntityStride;
        bool blockOk = SafeCopyRaw(blockAddr, blockBuf, sizeof(blockBuf));
        if (!blockOk) ++blockFails;

        for (int s = 0; s < kBlockSlots; ++s) {
            int globalIdx = (s_ScanChunk * 512) + s_ScanSlot + s;

            uintptr_t ent = 0;
            if (blockOk) {
                ent = *reinterpret_cast<const uintptr_t*>(blockBuf + static_cast<size_t>(s) * kEntityStride + s_ResolvedEntryOff);
            }
            else {
                if (!SafeRead(blockAddr + static_cast<uintptr_t>(s) * kEntityStride + s_ResolvedEntryOff, ent)) {
                    continue;
                }
            }

            if (ent < 0x10000ULL) {
                s_SlotEnt[globalIdx] = 0;
                s_SlotState[globalIdx] = 0;
                continue;
            }

            ++s_SlotsAccum;
            if (ent == localPawn) continue;

            if (s_SlotEnt[globalIdx] == ent && s_SlotState[globalIdx] == 1) {
                continue;
            }

            uintptr_t vt = 0;
            if (!SafeRead(ent, vt) || !IsInClientPtr(vt) || (localVTable && vt != localVTable)) {
                if (localVTable != 0) {
                    s_SlotEnt[globalIdx] = ent;
                    s_SlotState[globalIdx] = 1;
                }
                continue;
            }

            s_SlotEnt[globalIdx] = ent;
            s_SlotState[globalIdx] = 2;

            uintptr_t scene = 0;
            Vec3 origin{};
            if (!ValidatePawnBase(ent, localVTable, &scene, &origin)) continue;

            int hp = 0;
            if (!SafeRead(ent + Offsets::m_iHealth, hp) || hp < 1 || hp > 100) continue;

            bool alreadyStaged = false;
            for (const auto& sp : s_StagingPlayers) {
                if (sp.pawn == ent) { alreadyStaged = true; break; }
            }
            if (alreadyStaged) continue;

            CachedPlayer cp{};
            cp.pawn = ent;
            cp.scene = scene;
            cp.origin = origin;
            cp.health = hp;

            for (const auto& old : g_CachedPlayers) {
                if (old.pawn == ent) {
                    cp.boneOff = old.boneOff;
                    cp.boneArr = old.boneArr;
                    cp.bonesValid = old.bonesValid;
                    if (old.bonesValid) {
                        std::memcpy(cp.bones, old.bones, sizeof(cp.bones));
                    }
                    break;
                }
            }
            s_StagingPlayers.push_back(cp);
        }

        ++chunksScanned;
        s_ScanSlot += kBlockSlots;
        if (s_ScanSlot >= 512) {
            s_ScanSlot = 0;
            ++s_ScanChunk;
        }
    }

    while (s_ScanChunk < 64 && s_ChunkPtrs[s_ScanChunk] < 0x10000ULL) {
        ++s_ScanChunk;
        s_ScanSlot = 0;
    }

    if (s_ScanChunk >= 64) {
        g_LastSlotsScanned = s_SlotsAccum;
        g_CachedPlayers = s_StagingPlayers;
        LogEventNow("[ENT] pass done: slots=%d players=%d", g_LastSlotsScanned,
            static_cast<int>(g_CachedPlayers.size()));
        for (const auto& p : g_CachedPlayers) {
            LogEventNow("[ENT]   pawn=0x%llX hp=%d scene=0x%llX org=(%.0f,%.0f,%.0f) bones=%d boneOff=0x%X",
                static_cast<unsigned long long>(p.pawn), p.health,
                static_cast<unsigned long long>(p.scene),
                p.origin.x, p.origin.y, p.origin.z,
                p.bonesValid ? 1 : 0, p.boneOff);
        }
        s_ScanChunk = 0;
        s_ScanSlot = 0;
        s_LastPassDoneMs = nowMs;
    }

    LogAddCacheStats(chunksScanned, nonNullChunks, blockFails, 0, 0);
}