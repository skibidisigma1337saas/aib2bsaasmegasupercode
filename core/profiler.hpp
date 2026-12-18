#pragma once

#if defined( DEV )

#include <core/diag.hpp>

namespace profiler {

	inline constexpr unsigned max_slots = 64;

	enum slot : unsigned
	{
		none = 0,
		present,
		frame_stage_notify,
		create_move,
		render_view,
		override_view,
		light_scene_object,
		draw_scene_object_array,
		draw_scene_object,
		is_glowing,
		get_glow_color,
		generate_primitives,
		generate_primitives_pre,
		frame_stage_ours_pre,
		frame_stage_ours_post,
		present_ours,
		setup_fog,
		set_shader_param,
		set_postprocess_vec,
		prepare_scene_material,
		draw_overhead,
		draw_legs,
		get_inaccuracy,
		render_decals,
		render_smoke,
		render_smoke_map,
		render_smoke_unmap,
		rs_flush_delete_queue,
		draw_flash_effect,
		esp_player,
		esp_items,
		esp_projectile,
		esp_misc,
		esp_dlight,
		esp_player_info,
		esp_player_draw,
		present_postprocess,
		present_menu,
		present_music_widgets,
		present_flush,
		present_wm_watermark,
		present_wm_keybinds,
		present_wm_indicators,
		present_music,
		xui_closed,
		rage_sim,
		rage_lc,
		rage_scan,
	};

	inline const char* slot_name( unsigned value )
	{
		static_assert( max_slots == 64, "keep names in sync with the slot list" );
		static_assert( esp_dlight < max_slots, "keep names in sync with the slot list" );
		switch ( value )
		{
		case none: return "none";
		case present: return "present";
		case frame_stage_notify: return "frame_stage_notify";
		case create_move: return "create_move";
		case render_view: return "render_view";
		case override_view: return "override_view";
		case light_scene_object: return "light_scene_object";
		case draw_scene_object_array: return "draw_scene_object_array";
		case draw_scene_object: return "draw_scene_object";
		case is_glowing: return "is_glowing";
		case get_glow_color: return "get_glow_color";
		case generate_primitives: return "generate_primitives";
		case generate_primitives_pre: return "generate_primitives_pre";
		case frame_stage_ours_pre: return "frame_stage_ours_pre";
		case frame_stage_ours_post: return "frame_stage_ours_post";
		case present_ours: return "present_ours";
		case setup_fog: return "setup_fog";
		case set_shader_param: return "set_shader_param";
		case set_postprocess_vec: return "set_postprocess_vec";
		case prepare_scene_material: return "prepare_scene_material";
		case draw_overhead: return "draw_overhead";
		case draw_legs: return "draw_legs";
		case get_inaccuracy: return "get_inaccuracy";
		case render_decals: return "render_decals";
		case render_smoke: return "render_smoke";
		case render_smoke_map: return "render_smoke_map";
	case render_smoke_unmap: return "render_smoke_unmap";
	case rs_flush_delete_queue: return "rs_flush_delete_queue";
	case draw_flash_effect: return "draw_flash_effect";
	case esp_player: return "esp_player";
	case esp_items: return "esp_items";
	case esp_projectile: return "esp_projectile";
	case esp_misc: return "esp_misc";
	case esp_dlight: return "esp_dlight";
	case esp_player_info: return "esp_player_info";
	case esp_player_draw: return "esp_player_draw";
	case present_postprocess: return "present_postprocess";
	case present_menu: return "present_menu";
	case present_music_widgets: return "present_music_widgets";
	case present_flush: return "present_flush";
	case present_wm_watermark: return "present_wm_watermark";
	case present_wm_keybinds: return "present_wm_keybinds";
	case present_wm_indicators: return "present_wm_indicators";
	case present_music: return "present_music";
	case xui_closed: return "xui_closed";
	case rage_sim: return "rage_sim";
	case rage_lc: return "rage_lc";
	case rage_scan: return "rage_scan";
	}

		return "unknown";
	}

	struct entry
	{
		std::atomic<unsigned long long> ticks;
		std::atomic<unsigned long long> calls;
	};

	inline entry g_entries[ max_slots ]{};

	inline volatile LONG g_running{};

	class scope
	{
	public:
		explicit scope( unsigned slot_index )
			: m_entry( &g_entries[ slot_index < max_slots ? slot_index : 0 ] )
		{
			QueryPerformanceCounter( &m_start );
		}

		~scope( )
		{
			LARGE_INTEGER now{};
			QueryPerformanceCounter( &now );
			m_entry->ticks.fetch_add(
				static_cast< unsigned long long >( now.QuadPart - m_start.QuadPart ),
				std::memory_order_relaxed );
			m_entry->calls.fetch_add( 1, std::memory_order_relaxed );
		}

		scope( const scope& ) = delete;
		scope& operator=( const scope& ) = delete;

	private:
		entry* m_entry;
		LARGE_INTEGER m_start;
	};

	inline DWORD WINAPI flush_thread( void* )
	{
		LARGE_INTEGER frequency{};
		QueryPerformanceFrequency( &frequency );

		unsigned long long reported_ticks[ max_slots ]{};
		unsigned long long reported_calls[ max_slots ]{};

		while ( InterlockedCompareExchange( &g_running, 1, 1 ) == 1 )
		{
			Sleep( 5000 );

			for ( unsigned i = 1; i < max_slots; ++i )
			{
				const auto ticks = g_entries[ i ].ticks.load( std::memory_order_relaxed );
				const auto calls = g_entries[ i ].calls.load( std::memory_order_relaxed );
				const auto delta_ticks = ticks - reported_ticks[ i ];
				const auto delta_calls = calls - reported_calls[ i ];

				if ( !delta_calls )
				{
					continue;
				}

				reported_ticks[ i ] = ticks;
				reported_calls[ i ] = calls;

				const double seconds =
					static_cast<double>( delta_ticks ) / frequency.QuadPart;
				const double per_call_us =
					delta_calls ? ( seconds * 1e6 / static_cast<double>( delta_calls ) ) : 0.0;
				const double total_ms = seconds * 1e3;

				diag::writef(
					diag::level::info,
					"PROFILE %s: total=%.1f ms in %.1fs, calls=%llu, avg=%.2f us/call",
					slot_name( i ),
					total_ms,
					5.0,
					static_cast<unsigned long long>( delta_calls ),
					per_call_us );
			}
		}

		return 0;
	}

	inline HANDLE g_flush_thread{};

	inline void start( )
	{

		InterlockedExchange( &g_running, 1 );
		if ( g_flush_thread )
		{
			return;
		}

		g_flush_thread = CreateThread( nullptr, 0, flush_thread, nullptr, 0, nullptr );
		if ( !g_flush_thread )
		{
			InterlockedExchange( &g_running, 0 );
			diag::write( diag::level::warning, "profiler flush thread unavailable" );
			return;
		}

		diag::write( diag::level::info, "hook profiler enabled (5s flush)" );
	}

	inline void stop( )
	{
		if ( !g_flush_thread )
		{
			return;
		}

		InterlockedExchange( &g_running, 0 );
		WaitForSingleObject( g_flush_thread, 10000 );
		CloseHandle( g_flush_thread );
		g_flush_thread = nullptr;
	}

}

#else

namespace profiler {

	inline void start( ) {}
	inline void stop( ) {}

	class scope
	{
	public:
		explicit scope( unsigned ) {}
	};

	inline constexpr unsigned none = 0;
#define PROFILER_ALIAS(name) inline constexpr unsigned name = 0
	PROFILER_ALIAS(present);
	PROFILER_ALIAS(frame_stage_notify);
	PROFILER_ALIAS(create_move);
	PROFILER_ALIAS(cmd_interpreter);
	PROFILER_ALIAS(render_view);
	PROFILER_ALIAS(override_view);
	PROFILER_ALIAS(light_scene_object);
	PROFILER_ALIAS(draw_scene_object_array);
	PROFILER_ALIAS(draw_scene_object);
	PROFILER_ALIAS(is_glowing);
	PROFILER_ALIAS(get_glow_color);
	PROFILER_ALIAS(generate_primitives);
	PROFILER_ALIAS(generate_primitives_pre);
	PROFILER_ALIAS(frame_stage_ours_pre);
	PROFILER_ALIAS(frame_stage_ours_post);
	PROFILER_ALIAS(present_ours);
	PROFILER_ALIAS(setup_fog);
	PROFILER_ALIAS(set_shader_param);
	PROFILER_ALIAS(set_postprocess_vec);
	PROFILER_ALIAS(prepare_scene_material);
	PROFILER_ALIAS(draw_overhead);
	PROFILER_ALIAS(draw_legs);
	PROFILER_ALIAS(get_inaccuracy);
	PROFILER_ALIAS(render_decals);
	PROFILER_ALIAS(render_smoke);
	PROFILER_ALIAS(render_smoke_map);
	PROFILER_ALIAS(render_smoke_unmap);
	PROFILER_ALIAS(rs_flush_delete_queue);
	PROFILER_ALIAS(draw_flash_effect);
	PROFILER_ALIAS(esp_player);
	PROFILER_ALIAS(esp_items);
	PROFILER_ALIAS(esp_projectile);
	PROFILER_ALIAS(esp_misc);
	PROFILER_ALIAS(esp_dlight);
	PROFILER_ALIAS(esp_player_info);
	PROFILER_ALIAS(esp_player_draw);
	PROFILER_ALIAS(present_postprocess);
	PROFILER_ALIAS(present_menu);
	PROFILER_ALIAS(present_music_widgets);
	PROFILER_ALIAS(present_flush);
	PROFILER_ALIAS(present_wm_watermark);
	PROFILER_ALIAS(present_wm_keybinds);
	PROFILER_ALIAS(present_wm_indicators);
	PROFILER_ALIAS(present_music);
	PROFILER_ALIAS(xui_closed);
#undef PROFILER_ALIAS
}

#endif
