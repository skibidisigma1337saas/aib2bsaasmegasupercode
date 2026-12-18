#pragma once
#include <core/pch.hpp>
#include <core/memory.hpp>

namespace world_trace {
	constexpr std::uint64_t MASK_SOLID = 0x2014003;

	struct CTraceInfo {
		float    start_frac;
		float    end_frac;
		float    damage;
		int      max_secondary_traces;
		std::uint16_t surf_start;
		std::uint16_t m_nHandle;
		std::uint8_t  flags;
		std::uint8_t  pad[3];
	};

	struct alignas(16) trace_data_t {
		char        pad0[0x8];
		void*       m_pArrayPtr;
		char        pad10[0x1C10];
		int         m_nCurrentSurface;
		char        pad1C24[0x4];
		CTraceInfo* m_pTraceInfo;
		int         m_nTotalSurfaces;
		char        pad_rest[0x12C];
	};

	struct alignas(16) trace_filter_t { char data[164]; };

	struct alignas(16) c_game_trace_t {
		void* surface;
		void* hit_entity;
		void* hitbox_data;
		char  pad1[0x38];
		std::uint32_t contents;
		char  pad2[0x24];
		math::vector3 start_pos;
		math::vector3 end_pos;
		math::vector3 normal;
		char  pad3[0x10];
		float fraction;
		char  pad4[0x0B];
		bool  m_all_solid;
		char  pad5[0x4];
	};

	using fn_init_data   = void(__fastcall*)(trace_data_t*);
	using fn_init_info   = void(__fastcall*)(c_game_trace_t*);
	using fn_init_filter = void*(__fastcall*)(trace_filter_t*, std::uintptr_t, std::uint64_t, int, int);
	using fn_create      = bool(__fastcall*)(trace_data_t*, math::vector3, math::vector3, trace_filter_t*, int, bool);
	using fn_get_info    = void(__fastcall*)(trace_data_t*, c_game_trace_t*, float, void*);

	struct fns_t {
		fn_init_data   init_data   = nullptr;
		fn_init_info   init_info   = nullptr;
		fn_init_filter init_filter = nullptr;
		fn_create      create      = nullptr;
		fn_get_info    get_info    = nullptr;
		bool           tried       = false;
	};

	inline fns_t& get() {
		static fns_t f;
		if (f.tried) return f;
		f.tried = true;
		f.init_data   = reinterpret_cast<fn_init_data>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 79 ? 33 F6 C7 47"));
		f.init_info   = reinterpret_cast<fn_init_info>(memory::resolve_pattern("client.dll:40 55 41 55 41 57 48 83 EC 30"));
		f.init_filter = reinterpret_cast<fn_init_filter>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24"));
		f.create      = reinterpret_cast<fn_create>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? F2 0F 10 02 4D 8D 71 08"));
		f.get_info    = reinterpret_cast<fn_get_info>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 81 EC ? ? ? ? 48 8B E9 0F 29 74 24"));
		return f;
	}

	struct trace_result_t {
		float  fraction = 1.0f;
		math::vector3 normal{ 0.0f, 0.0f, 0.0f };
		math::vector3 end_pos{ 0.0f, 0.0f, 0.0f };
		bool   start_solid = false;
		bool   all_solid = false;
	};

	inline trace_result_t trace(const math::vector3& from, const math::vector3& delta, std::uintptr_t skip_pawn, std::uint64_t mask = MASK_SOLID) {
		trace_result_t result;
		result.end_pos = from + delta;
		auto& f = get();
		if (!f.init_data || !f.init_info || !f.init_filter || !f.create || !f.get_info)
			return result;

		__try {
			trace_data_t   td{};
			trace_filter_t filter{};
			c_game_trace_t tr{};

			f.init_data(&td);
			f.init_filter(&filter, skip_pawn, mask, 4, 7);
			f.create(&td, from, delta, &filter, 4, true);
			f.init_info(&tr);

			if (td.m_nTotalSurfaces > 0 && td.m_pTraceInfo) {
				auto* entry = td.m_pTraceInfo;
				float start_frac = entry->start_frac;
				std::uint16_t surf_idx = entry->m_nHandle & 0x7FFF;

				const auto surface_count = td.m_nTotalSurfaces;
				if (td.m_pArrayPtr && surface_count > 0 && surface_count <= 0x10000 && surf_idx < surface_count) {
					void* surf_entry = reinterpret_cast<char*>(td.m_pArrayPtr) + (size_t)surf_idx * 0x38;
					f.get_info(&td, &tr, start_frac, surf_entry);
					result.fraction = tr.fraction;
					result.normal = tr.normal;
					result.all_solid = tr.m_all_solid;
					result.start_solid = (start_frac == 0.0f && tr.fraction == 0.0f) || tr.m_all_solid;
					if (tr.end_pos.length_sqr() > 0.001f)
						result.end_pos = tr.end_pos;
					else
						result.end_pos = from + delta * tr.fraction;
				}
			}

			return result;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return trace_result_t{};
		}
	}
}
