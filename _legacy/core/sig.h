#pragma once
#include <cstdint>

// Резолвер сигнатур в формате estra (game/patterns.hpp):
//   "client.dll:488B0D*????????4C8BC68B10E8"   -> '*': rip-relative disp32
//   "client.dll:0000488BEA488BF9>E8????????"    -> '>': rel32 call/jmp
//   "...+28~"                                    -> +offset, '~' = разыменовать qword
uintptr_t ResolveSig(const char* signature);
