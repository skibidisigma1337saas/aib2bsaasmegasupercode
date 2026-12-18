#pragma once

#include <core/math.hpp>

namespace debug_dump {

	// last frame's view-setup values captured in removals::on_override_view, read by the F9 dump
	inline math::vector3 g_setup_angles{};
	inline math::vector3 g_input_angles{};
	inline bool g_recoil_removal{};
	inline int g_override_calls{};

	inline void capture( const math::vector3& setup_angles, const math::vector3& input_angles, bool recoil_removal )
	{
		g_setup_angles = setup_angles;
		g_input_angles = input_angles;
		g_recoil_removal = recoil_removal;
		++g_override_calls;
	}

	// chams diagnostics
	struct chams_trace
	{
		std::uintptr_t scene_object{};
		std::uintptr_t owner_entity{};
		std::uint32_t owner_hash{};
		char schema_name[ 64 ]{};
		int prim_before{ -1 };
		int prim_after{ -1 };
		int apply_calls{};
		int is_player{};
		int is_arms{};
		int is_weapon{};
		int target_enabled{ -1 };
		int target_primary{ -1 };
		int target_secondary{ -1 };
		int target_overlay{ -1 };
	};

	inline constexpr auto chams_trace_capacity{ 8 };
	inline chams_trace g_chams_traces[ chams_trace_capacity ]{};
	inline std::atomic<unsigned> g_chams_trace_seq{ 0 };

	inline std::atomic<int> g_chams_gp_calls{ 0 };
	inline bool g_generate_primitives_hooked{};
	inline bool g_sort_primitives_hooked{};
	inline bool g_prepare_scene_material_hooked{};
	inline bool g_set_shader_param_hooked{};
	inline std::atomic<int> g_chams_sort_calls{ 0 };
	inline std::atomic<int> g_chams_sort_last_count{ 0 };
	inline std::atomic<int> g_chams_layer_calls{ 0 };
	inline std::atomic<int> g_chams_layer_no_material{ 0 };
	inline std::atomic<int> g_chams_layer_no_prims{ 0 };
	inline std::atomic<int> g_chams_overlay_calls{ 0 };
	inline std::atomic<int> g_draw_obj_calls{ 0 };
	inline std::atomic<int> g_draw_obj_array_calls{ 0 };
	inline std::atomic<int> g_light_obj_calls{ 0 };
	inline std::atomic<int> g_skybox_calls{ 0 };
	inline std::atomic<int> g_prepare_mat_calls{ 0 };
	inline std::atomic<int> g_set_shader_calls{ 0 };
	inline std::atomic<int> g_draw_overhead_calls{ 0 };
	inline std::atomic<int> g_draw_legs_calls{ 0 };
	inline std::uintptr_t g_gp_target{};
	inline std::uintptr_t g_sort_target{};
	inline std::uintptr_t g_draw_obj_target{};
	inline std::uintptr_t g_draw_obj_array_target{};

	inline chams_trace* begin_chams_trace( std::uintptr_t scene_object, std::uintptr_t owner_entity, std::uint32_t owner_hash, const char* schema_name, int prim_before )
	{
		const auto slot = g_chams_trace_seq.fetch_add( 1, std::memory_order_relaxed ) % chams_trace_capacity;
		auto& e = g_chams_traces[ slot ];
		e = {};
		e.scene_object = scene_object;
		e.owner_entity = owner_entity;
		e.owner_hash = owner_hash;
		e.prim_before = prim_before;
		if ( schema_name )
		{
			std::size_t i = 0;
			for ( ; i + 1 < sizeof( e.schema_name ) && schema_name[ i ]; ++i )
			{
				e.schema_name[ i ] = schema_name[ i ];
			}
			e.schema_name[ i ] = '\0';
		}
		return &e;
	}

}
