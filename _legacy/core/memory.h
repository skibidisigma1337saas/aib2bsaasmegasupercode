#pragma once
#include "core/types.h"

void InvalidatePageCache();
bool IsReadableRange(uintptr_t addr, size_t size);
bool SafeCopyRaw(uintptr_t addr, void* dst, size_t size);
bool SafeWriteRaw(uintptr_t addr, const void* src, size_t size);

// Pattern string: space-separated hex bytes, "??" = wildcard. Returns first match address or 0.
uintptr_t FindPattern(uintptr_t base, size_t size, const char* pattern);
// target = insnAddr + insnLen + *(int32*)(insnAddr + dispOffset)
uintptr_t ResolveRipRelative(uintptr_t insnAddr, int dispOffset, int insnLen);

template <typename T>
inline bool SafeRead(uintptr_t addr, T& out) {
    return SafeCopyRaw(addr, &out, sizeof(T));
}

template <typename T>
inline bool SafeWrite(uintptr_t addr, const T& val) {
    return SafeWriteRaw(addr, &val, sizeof(T));
}