#pragma once

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN

#ifndef PHNT_VERSION
#define PHNT_VERSION PHNT_THRESHOLD
#endif

#ifdef __clang__
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wmicrosoft-enum-forward-reference"
#endif

#include <phnt_windows.h>
#include <phnt.h>

#ifdef __clang__
#pragma clang diagnostic pop
#endif

#include <inline-syscall/inline_syscall.hpp>

#include <cstdint>
#include <string>
#include <cmath>
#include <numbers>
#include <format>
#include <fstream>
#include <functional>
#include <chrono>
#include <variant>
#include <optional>
#include <random>
#include <bit>

#include <array>
#include <span>
#include <vector>
#include <deque>
#include <unordered_set>
#include <unordered_map>

#include <memory>

#include <numeric>
#include <ranges>
#include <algorithm>

#include <atomic>
#include <mutex>
#include <shared_mutex>

#include <xdraw/xui/xui.hpp>
#include <zydis.h>
#include <lz4/lz4.h>

#define JM_XORSTR_DISABLE_AVX_INTRINSICS
#include <xorstr.hpp>

#include <poly2d.hpp>
#include <bc7.hpp>

#include <core/animation.hpp>
#include <game/cstypes.hpp>
#include <core/fnv1a.hpp>
#include <game/addresses.hpp>

extern "C" int __stdcall _CRT_INIT( HMODULE, DWORD, LPVOID );
