#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/diag.hpp>
#include <core/perf.hpp>
#include <core/hooking.hpp>
#include <core/logging.hpp>
#include <core/security.hpp>
#include <core/debug_dump.hpp>
#include <ui/render_mgr.hpp>
#include <ui/legacy_menu.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <game/game_addresses.hpp>
#include <game/hooks.hpp>

namespace hooks {

	static void** s_preview_texture_handle{};

	void forget_preview_textures( )
	{
		s_preview_texture_handle = nullptr;
	}

	void release_preview_texture( )
	{
		s_preview_texture_handle = nullptr;
	}

	static void capture_panorama_render_target( void* render_target )
	{
		if ( !render_target )
			return;

		systems::g_model_preview.capture_panorama_render_target( render_target );
	}

	namespace {

		void dump_pawn( std::ofstream& out, const char* tag, std::uintptr_t pawn )
		{
			if ( !pawn || !memory::is_valid_address( pawn ) )
			{
				out << "--- " << tag << ": invalid pawn\n";
				return;
			}

			const auto node = memory::safe_read<std::uintptr_t>( pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
			const auto origin = node
				? memory::safe_read<math::vector3>( node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) ).value_or( math::vector3{} )
				: math::vector3{};
			const auto health = memory::safe_read<int>( pawn + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) ).value_or( 0 );

			out << std::format( "--- {} pawn=0x{:x} node=0x{:x} hp={} origin=({:.1f}, {:.1f}, {:.1f})\n",
				tag, pawn, node, health, origin.x, origin.y, origin.z );

			if ( !node || !memory::is_valid_address( node ) )
			{
				return;
			}

			const auto skeleton = systems::g_bones.get_skeleton( pawn );
			for ( auto i = 0u; i < 32u; ++i )
			{
				const auto& p = skeleton[ i ].position;
				if ( p.length_sqr( ) < 1.0f )
				{
					continue;
				}

				out << std::format( "  bone {:2}: ({:.1f}, {:.1f}, {:.1f})  rel=({:.1f}, {:.1f}, {:.1f})\n",
					i, p.x, p.y, p.z, p.x - origin.x, p.y - origin.y, p.z - origin.z );
			}

			const auto hitbox_set = systems::g_hitboxes.query( node, true );
			for ( const auto& hb : hitbox_set )
			{
				const auto hg = systems::g_hitboxes.hitgroup_from_hitbox( hb.index );
				out << std::format( "  hitbox {:2}: bone {:3} hitgroup {} ({}) radius={:.1f}\n",
					hb.index, hb.bone, hg, systems::g_hitboxes.hitgroup_to_name( hg ), hb.radius );
			}
		}

		void run_dump( )
		{
			char temp_path[ MAX_PATH ]{};
			GetTempPathA( MAX_PATH, temp_path );
			std::ofstream out( std::string( temp_path ) + "dll1_dump.txt", std::ios::trunc );
			if ( !out )
			{
				return;
			}

			const auto local = systems::g_local.get( );
			const auto& ctx = features::combat::g_shared.ctx( );

			out << "=== dll1 dump ===\n";
			out << std::format( "local: controller=0x{:x} pawn=0x{:x} alive={} team={}\n",
				local.controller, local.pawn, local.is_alive, local.team );
			out << std::format( "ctx: valid={} weapon_type={} item_def={}\n", ctx.valid, ctx.weapon_type, ctx.item_def_idx );

			const auto input_angles = systems::g_input.get_view_angles( );
			out << std::format( "get_view_angles(): ({:.3f}, {:.3f}, {:.3f})\n", input_angles.x, input_angles.y, input_angles.z );

			const auto view_angles = systems::g_view.angles( );
			out << std::format( "g_view.angles(): ({:.3f}, {:.3f}, {:.3f}) fov={:.1f}\n",
				view_angles.x, view_angles.y, view_angles.z, systems::g_view.fov( ) );

			out << std::format( "override_view: calls={} recoil_removal={} setup_angles=({:.3f}, {:.3f}, {:.3f}) captured_input=({:.3f}, {:.3f}, {:.3f})\n",
				debug_dump::g_override_calls, debug_dump::g_recoil_removal,
				debug_dump::g_setup_angles.x, debug_dump::g_setup_angles.y, debug_dump::g_setup_angles.z,
				debug_dump::g_input_angles.x, debug_dump::g_input_angles.y, debug_dump::g_input_angles.z );

			const auto& aa = features::combat::g_misc.antiaim( );
			const auto& aa_angles = aa.get_modified_angles( );
			out << std::format( "antiaim: enabled={} active={} pitch={} at_targets={} auto_roll={} modified=({:.2f}, {:.2f}, {:.2f})\n",
				settings::g_combat.m_antiaim.enabled.value, aa.is_active( ),
				static_cast<int>( settings::g_combat.m_antiaim.pitch.value ),
				settings::g_combat.m_antiaim.at_targets.value, settings::g_combat.m_antiaim.auto_yaw_adjust.value,
				aa_angles.x, aa_angles.y, aa_angles.z );

			if ( local.pawn && memory::is_valid_address( local.pawn ) )
			{
				const auto eye = memory::safe_read<math::vector3>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_angEyeAngles"_hash ) ).value_or( math::vector3{} );
				out << std::format( "m_angEyeAngles: ({:.3f}, {:.3f}, {:.3f})\n", eye.x, eye.y, eye.z );

				const auto punch = features::combat::g_shared.get_aim_punch( local.pawn );
				out << std::format( "get_aim_punch(): ({:.3f}, {:.3f}, {:.3f})\n", punch.x, punch.y, punch.z );

				const auto shots_fired = memory::safe_read<int>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_iShotsFired"_hash ) ).value_or( 0 );
				out << std::format( "m_iShotsFired: {}\n", shots_fired );

				const auto services = memory::safe_read<std::uintptr_t>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_pAimPunchServices"_hash ) ).value_or( 0 );
				if ( services && memory::is_valid_address( services ) )
				{
					const auto pba = memory::safe_read<math::vector3>( services + SCHEMA( "CCSPlayer_AimPunchServices", "m_predictableBaseAngle"_hash ) ).value_or( math::vector3{} );
					const auto pbav = memory::safe_read<math::vector3>( services + SCHEMA( "CCSPlayer_AimPunchServices", "m_predictableBaseAngleVel"_hash ) ).value_or( math::vector3{} );
					const auto uba = memory::safe_read<math::vector3>( services + SCHEMA( "CCSPlayer_AimPunchServices", "m_unpredictableBaseAngle"_hash ) ).value_or( math::vector3{} );
					const auto ubav = memory::safe_read<math::vector3>( services + SCHEMA( "CCSPlayer_AimPunchServices", "m_unpredictableBaseAngleVel"_hash ) ).value_or( math::vector3{} );
					out << std::format( "punch services 0x{:x}:\n  predictableBaseAngle=({:.3f}, {:.3f}, {:.3f}) vel=({:.3f}, {:.3f}, {:.3f})\n  unpredictableBaseAngle=({:.3f}, {:.3f}, {:.3f}) vel=({:.3f}, {:.3f}, {:.3f})\n",
						services,
						pba.x, pba.y, pba.z, pbav.x, pbav.y, pbav.z,
						uba.x, uba.y, uba.z, ubav.x, ubav.y, ubav.z );
				}
			}

			dump_pawn( out, "local", local.pawn );

			for ( const auto& p : systems::g_entities.get_by_type( systems::entities::type::player ) )
			{
				if ( !p.ptr || p.ptr == local.controller || !memory::is_valid_address( p.ptr ) )
				{
					continue;
				}

				if ( !memory::safe_read<bool>( p.ptr + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ).value_or( false ) )
				{
					continue;
				}

				const auto handle = memory::safe_read<std::uint32_t>( p.ptr + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) ).value_or( 0 );
				const auto enemy_pawn = systems::g_entities.lookup( handle );
				if ( !enemy_pawn || enemy_pawn == local.pawn )
				{
					continue;
				}

				dump_pawn( out, "enemy", enemy_pawn );
				break;
			}

			out << "--- chams ---\n";
			{
				const auto& chams_cfg = settings::g_esp.m_player.m_chams;
				out << std::format( "cfg: enemy={} (primary={} secondary={} overlay={}) team={} local={} (overlay={})\n",
					chams_cfg.enemy.enabled.value,
					chams_cfg.enemy.primary.enabled.value, chams_cfg.enemy.secondary.enabled.value, chams_cfg.enemy.overlay.enabled.value,
					chams_cfg.team.enabled.value,
					chams_cfg.local.enabled.value, chams_cfg.local.overlay.enabled.value );
				out << std::format( "cfg: viewmodel arms={} weapon={}\n",
					settings::g_esp.m_viewmodel.arms.enabled.value, settings::g_esp.m_viewmodel.weapon.enabled.value );

				out << std::format( "hooks: generate_primitives={} sort_primitives={} prepare_scene_material={} set_shader_param={}\n",
					debug_dump::g_generate_primitives_hooked, debug_dump::g_sort_primitives_hooked,
					debug_dump::g_prepare_scene_material_hooked, debug_dump::g_set_shader_param_hooked );

				out << std::format( "calls: gp={} sort={} sort_last_count={}\n",
					debug_dump::g_chams_gp_calls.load( std::memory_order_relaxed ),
					debug_dump::g_chams_sort_calls.load( std::memory_order_relaxed ),
					debug_dump::g_chams_sort_last_count.load( std::memory_order_relaxed ) );

				out << std::format( "scene calls: draw_obj_array={} draw_obj={} light={} skybox={} prepare_mat={} set_shader={} overhead={} legs={}\n",
					debug_dump::g_draw_obj_array_calls.load( std::memory_order_relaxed ),
					debug_dump::g_draw_obj_calls.load( std::memory_order_relaxed ),
					debug_dump::g_light_obj_calls.load( std::memory_order_relaxed ),
					debug_dump::g_skybox_calls.load( std::memory_order_relaxed ),
					debug_dump::g_prepare_mat_calls.load( std::memory_order_relaxed ),
					debug_dump::g_set_shader_calls.load( std::memory_order_relaxed ),
					debug_dump::g_draw_overhead_calls.load( std::memory_order_relaxed ),
					debug_dump::g_draw_legs_calls.load( std::memory_order_relaxed ) );

				out << std::format( "targets: gp=0x{:x} sort=0x{:x} draw_obj=0x{:x} draw_obj_array=0x{:x} scene_system=0x{:x}\n",
					debug_dump::g_gp_target, debug_dump::g_sort_target, debug_dump::g_draw_obj_target, debug_dump::g_draw_obj_array_target,
					addresses::globals::scene_system );

				out << std::format( "layers: calls={} no_new_prims={} no_material={} overlays={}\n",
					debug_dump::g_chams_layer_calls.load( std::memory_order_relaxed ),
					debug_dump::g_chams_layer_no_prims.load( std::memory_order_relaxed ),
					debug_dump::g_chams_layer_no_material.load( std::memory_order_relaxed ),
					debug_dump::g_chams_overlay_calls.load( std::memory_order_relaxed ) );

				const auto flat = systems::materials::find( settings::esp::cham_ids::flat );
				const auto flat_ignorez = systems::materials::find( settings::esp::cham_ids::flat_ignorez );
				const auto outlines = systems::materials::find( settings::esp::cham_ids::outlines );
				const auto matte = systems::materials::find( settings::esp::cham_ids::matte );
				const auto glow = systems::materials::find( settings::esp::cham_ids::glow );
				out << std::format( "materials: flat=0x{:x} flat_ignorez=0x{:x} outlines=0x{:x} matte=0x{:x} glow=0x{:x}\n",
					flat, flat_ignorez, outlines, matte, glow );

				for ( auto i = 0u; i < debug_dump::chams_trace_capacity; ++i )
				{
					const auto& t = debug_dump::g_chams_traces[ i ];
					if ( !t.scene_object )
					{
						continue;
					}

					out << std::format(
						"  trace {}: scene=0x{:x} owner=0x{:x} hash=0x{:x} name=\"{}\" player={} arms={} weapon={} prims={}->{} apply={} target(enabled={} p={} s={} o={})\n",
						i, t.scene_object, t.owner_entity, t.owner_hash, t.schema_name,
						t.is_player, t.is_arms, t.is_weapon, t.prim_before, t.prim_after, t.apply_calls,
						t.target_enabled, t.target_primary, t.target_secondary, t.target_overlay );
				}
			}

			out << "=== end ===\n";
		}

		void dump_hotkey( )
		{
			static bool was_down{ false };
			const auto down = ( GetAsyncKeyState( VK_F9 ) & 0x8000 ) != 0;
			if ( down && !was_down )
			{
				__try
				{
					run_dump( );
				}
				__except ( EXCEPTION_EXECUTE_HANDLER )
				{
				}
			}
			was_down = down;
		}

	}

	bool cheat::initialize () {
		if (!hooking::manager::create ({
			{ &m_present, &present, xs ("present"), addresses::functions::present },
			{ &m_resize_buffers, &resize_buffers, xs ("resize_buffers"), addresses::functions::resize_buffers }
			})) {
			return false;
		}

		const hooking::manager::entry feature_hooks[] {
			{ &m_cmd_interpreter, &cmd_interpreter, xs ("cmd_interpreter"), PATTERN (patterns::cmd_interpreter) },
			{ &m_frame_stage_notify, &frame_stage_notify, xs ("frame_stage_notify"), PATTERN (patterns::frame_stage_notify) },
			{ &m_create_move, &create_move, xs ("create_move"), PATTERN (patterns::create_move) },
			{ &m_handle_view_angles, &handle_view_angles, xs ("handle_view_angles"), PATTERN (patterns::handle_view_angles) },
			{ &m_add_entity, &add_entity, xs ("add_entity"), PATTERN (patterns::add_entity) },
			{ &m_remove_entity, &remove_entity, xs ("remove_entity"), PATTERN (patterns::remove_entity) },
			{ &m_render_view, &render_view, xs ("render_view"), PATTERN (patterns::render_view) },
			{ &m_draw_skybox_array, &draw_skybox_array, xs ("draw_skybox_array"), PATTERN (patterns::draw_skybox_array) },
			{ &m_light_scene_object, &light_scene_object, xs ("light_scene_object"), PATTERN (patterns::light_scene_object) },
			{ &m_draw_scene_object_array, &draw_scene_object_array, xs ("draw_scene_object_array"), PATTERN (patterns::draw_scene_object_array) },
			{ &m_draw_scene_object, &draw_scene_object, xs ("draw_scene_object"), PATTERN (patterns::draw_scene_object) },
			{ &m_is_glowing, &is_glowing, xs ("is_glowing"), PATTERN (patterns::is_glowing) },
			{ &m_get_glow_color, &get_glow_color, xs ("get_glow_color"), PATTERN (patterns::get_glow_color) },
			{ &m_get_resource_view, &get_resource_view, xs ("get_resource_view"), PATTERN (patterns::get_resource_view) },
			{ &m_generate_primitives, &generate_primitives, xs ("generate_primitives"), PATTERN (patterns::generate_primitives) },
			{ &m_generate_primitives_anim, &generate_primitives_anim, xs ("generate_primitives_anim"), PATTERN (patterns::generate_primitives_anim) },
			{ &m_parse_report_hit, &parse_report_hit, xs ("parse_report_hit"), PATTERN (patterns::parse_report_hit) },
			{ &m_set_shader_param, &set_shader_param, xs ("set_shader_param"), PATTERN (patterns::set_shader_param) },
			{ &m_set_postprocess_vec, &set_postprocess_vec, xs ("set_postprocess_vec"), PATTERN (patterns::set_postprocess_vec) },
			{ &m_override_view, &override_view, xs ("override_view"), PATTERN (patterns::override_view) },
			{ &m_update_fov_sensitivity, &update_fov_sensitivity, xs ("update_fov_sensitivity"), PATTERN (patterns::update_fov_sensitivity) },
			{ &m_render_scope, &render_scope, xs ("render_scope"), PATTERN (patterns::render_scope) },
			{ &m_render_crosshair, &render_crosshair, xs ("render_crosshair"), PATTERN (patterns::render_crosshair) },
			{ &m_prepare_scene_material, &prepare_scene_material, xs ("prepare_scene_material"), PATTERN (patterns::prepare_scene_material) },
			{ &m_post_network_data_received, &post_network_data_received, xs ("post_network_data_received"), PATTERN (patterns::post_network_data_received) },
			{ &m_draw_overhead, &draw_overhead, xs ("draw_overhead"), PATTERN (patterns::draw_overhead) },
			{ &m_draw_legs, &draw_legs, xs ("draw_legs"), PATTERN (patterns::draw_legs) },
			{ &cheat::m_get_transforms_for_hitbox_list, &get_transforms_for_hitbox_list, xs ("get_transforms_for_hitbox_list"), PATTERN (patterns::get_transforms_for_hitbox_list) },
			{ &m_sort_primitives, &sort_primitives, xs ("sort_primitives"), PATTERN (patterns::sort_primitives) },
			{ &m_get_interpolated_shoot_position, &get_interpolated_shoot_position, xs ("get_interpolated_shoot_position"), PATTERN (patterns::get_interpolated_shoot_position) },
			{ &m_level_initialization, &level_initialization, xs ("level_initialization"), PATTERN (patterns::level_initialization) },
			{ &m_level_shutdown, &level_shutdown, xs ("level_shutdown"), PATTERN (patterns::level_shutdown) },
			{ &m_read_frame_input, &read_frame_input, xs ("read_frame_input"), PATTERN (patterns::read_frame_input) },
			{ &m_process_input_event, &process_input_event, xs ("process_input_event"), PATTERN (patterns::process_input_event) },
			{ &m_render_decals, &render_decals, xs ("render_decals"), PATTERN (patterns::render_decals) },
			{ &m_render_smoke, &render_smoke, xs ("render_smoke"), PATTERN (patterns::render_smoke) },
			{ &m_draw_flash_effect, &draw_flash_effect, xs ("draw_flash_effect"), PATTERN (patterns::draw_flash_effect) },
			{ &m_set_info, &set_info, xs ("set_info"), PATTERN (patterns::set_info) },
			{ &m_can_viewmodel_rain, &can_viewmodel_rain, xs ("can_viewmodel_rain"), PATTERN (patterns::can_viewmodel_rain) },
			{ &m_calc_viewmodel_view, &calc_viewmodel_view, xs ("calc_viewmodel_view"), PATTERN (patterns::calc_viewmodel_view) },
			{ &m_so_cache_subscribed, &so_cache_subscribed, xs ("so_cache_subscribed"), PATTERN (patterns::so_cache_subscribed) },
			{ &m_equip_item_in_loadout, &equip_item_in_loadout, xs ("equip_item_in_loadout"), PATTERN (patterns::equip_item_in_loadout) },
			{ &m_is_loadout_allowed, &is_loadout_allowed, xs ("is_loadout_allowed"), PATTERN (patterns::is_loadout_allowed) },
			{ &m_is_demo_or_hltv, &is_demo_or_hltv, xs ("is_demo_or_hltv"), PATTERN (patterns::is_demo_or_hltv) },
			{ &m_create_panorama_render_targets, &create_panorama_render_targets, xs ("panorama_create_render_targets"), PATTERN (patterns::panorama_create_render_targets) },
			{ &m_acquire_panorama_layer_rt, &acquire_panorama_layer_rt, xs ("panorama_acquire_layer_rt"), PATTERN (patterns::panorama_acquire_layer_rt) }
		};

		auto unavailable_hooks = 0u;
		for (const auto& entry : feature_hooks) {
			if (!hooking::manager::create ({ entry })) {
				++unavailable_hooks;
				logging::console::print (xs ("skipping unavailable hook: {}"), entry.name);
			}
		}

		if (unavailable_hooks) {
			logging::console::print (
				xs ("feature hooks initialized with {} unavailable"),
				unavailable_hooks);
		}

		debug_dump::g_generate_primitives_hooked = m_generate_primitives.is_valid( ) || m_generate_primitives_anim.is_valid( );
		debug_dump::g_sort_primitives_hooked = m_sort_primitives.is_valid( );
		debug_dump::g_prepare_scene_material_hooked = m_prepare_scene_material.is_valid( );
		debug_dump::g_set_shader_param_hooked = m_set_shader_param.is_valid( );
		debug_dump::g_gp_target = reinterpret_cast< std::uintptr_t >( m_generate_primitives_anim.is_valid( ) ? m_generate_primitives_anim.get_target( ) : m_generate_primitives.get_target( ) );
		debug_dump::g_sort_target = reinterpret_cast< std::uintptr_t >( m_sort_primitives.get_target( ) );
		debug_dump::g_draw_obj_target = reinterpret_cast< std::uintptr_t >( m_draw_scene_object.get_target( ) );
		debug_dump::g_draw_obj_array_target = reinterpret_cast< std::uintptr_t >( m_draw_scene_object_array.get_target( ) );

		return true;
	}

	void cheat::shutdown( )
	{
		m_wnd_proc.reset( );
		m_om_set_render_targets.reset( );
		m_present.reset( );
		m_resize_buffers.reset( );
		m_cmd_interpreter.reset( );
		m_frame_stage_notify.reset( );
		m_create_move.reset( );
		m_handle_view_angles.reset( );
		m_add_entity.reset( );
		m_remove_entity.reset( );
		m_render_view.reset( );
		m_draw_skybox_array.reset( );
		m_light_scene_object.reset( );
		m_draw_scene_object_array.reset( );
		m_draw_scene_object.reset( );
		m_is_glowing.reset( );
		m_get_glow_color.reset( );
		m_get_resource_view.reset( );
		m_generate_primitives.reset( );
		m_generate_primitives_anim.reset( );
		m_parse_report_hit.reset( );
		m_setup_fog.reset( );
		m_set_shader_param.reset( );
		m_set_postprocess_vec.reset( );
		m_override_view.reset( );
		m_update_fov_sensitivity.reset( );
		m_render_scope.reset( );
		m_render_crosshair.reset( );
		m_prepare_scene_material.reset( );
		m_post_network_data_received.reset( );
		m_draw_overhead.reset( );
		m_draw_legs.reset( );
		cheat::m_get_transforms_for_hitbox_list.reset( );
		m_sort_primitives.reset( );
		m_get_inaccuracy.reset( );
		m_get_interpolated_shoot_position.reset( );
		m_level_initialization.reset( );
		m_read_frame_input.reset( );
		m_process_input_event.reset( );
		m_render_decals.reset( );
		m_render_smoke.reset( );
		m_render_smoke_map.reset( );
		m_render_smoke_unmap.reset( );
		m_draw_flash_effect.reset( );
		m_set_info.reset( );
		m_can_viewmodel_rain.reset( );
		m_calc_viewmodel_view.reset( );
		m_so_cache_subscribed.reset( );
		m_equip_item_in_loadout.reset( );
		m_is_loadout_allowed.reset( );
		m_is_demo_or_hltv.reset( );
		m_create_panorama_render_targets.reset( );
		m_acquire_panorama_layer_rt.reset( );
	}

	HRESULT __fastcall cheat::present( IDXGISwapChain* thisptr, UINT sync_interval, UINT flags )
	{
		rendering::g_context.on_present( thisptr );

		if ( !m_wnd_proc.is_enabled( ) && rendering::g_context.get_window( ) )
		{
			if ( m_wnd_proc.create( reinterpret_cast< void* >( GetWindowLongPtrW( rendering::g_context.get_window( ), GWLP_WNDPROC ) ), &wnd_proc ) )
			{
				m_wnd_proc.enable( );
			}
		}

		if ( !m_om_set_render_targets.is_enabled( ) && rendering::g_context.is_initialized( ) )
		{
			const auto om_addr = memory::get_vfunc( reinterpret_cast< std::uintptr_t >( rendering::g_context.get_context( ) ), 33 );
			if ( m_om_set_render_targets.create( reinterpret_cast< void* >( om_addr ), &om_set_render_targets ) )
			{
				m_om_set_render_targets.enable( );
			}
		}

		return m_present.call<HRESULT>( thisptr, sync_interval, flags );
	}

	HRESULT __fastcall cheat::resize_buffers( IDXGISwapChain* thisptr, UINT buffer_count, UINT width, UINT height, DXGI_FORMAT new_format, UINT swap_chain_flags )
	{
		rendering::g_context.on_resize_buffers( );
		systems::g_model_preview.clear_texture( );
		s_preview_texture_handle = nullptr;

		const auto result = m_resize_buffers.call<long>( thisptr, buffer_count, width, height, new_format, swap_chain_flags );
		if ( SUCCEEDED( result ) )
		{
			rendering::g_context.on_resize_buffers_post( thisptr );
		}

		return result;
	}

	LRESULT __stdcall cheat::wnd_proc( HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam )
	{
		if ( msg == WM_ACTIVATE && LOWORD( wparam ) != WA_INACTIVE && rendering::g_menu.is_open( ) && rendering::g_context.get_window( ) == hwnd )
		{
			if ( addresses::globals::input_system )
			{
				memory::call_vfunc<void>( addresses::globals::input_system, 76, false );
			}

			SetCursor( LoadCursor( nullptr, IDC_ARROW ) );
			rendering::g_menu.apply_saved_cursor( );
		}

		if ( msg == WM_KEYDOWN && !( lparam & ( 1 << 30 ) ) && static_cast< int >( wparam ) == settings::g_misc.menu_key )
		{
			rendering::g_menu.toggle( );
			return 0;
		}

		legacy_ui::wndproc( reinterpret_cast< void* >( hwnd ), msg, static_cast< std::uintptr_t >( wparam ), static_cast< std::intptr_t >( lparam ) );
		xui::wndproc( msg, wparam, lparam );

		if ( rendering::g_menu.is_open( ) && msg == WM_SETCURSOR )
		{
			SetCursor( nullptr );
			return TRUE;
		}

		if ( rendering::g_menu.is_open( ) )
		{
			switch ( msg )
			{
			case WM_LBUTTONDOWN: case WM_LBUTTONUP: case WM_LBUTTONDBLCLK:
			case WM_RBUTTONDOWN: case WM_RBUTTONUP: case WM_RBUTTONDBLCLK:
			case WM_MBUTTONDOWN: case WM_MBUTTONUP: case WM_MBUTTONDBLCLK:
			case WM_MOUSEWHEEL: case WM_MOUSEHWHEEL:
			case WM_MOUSEMOVE:
				return 0;
			default:
				break;
			}
		}

		return m_wnd_proc.call<LRESULT>( hwnd, msg, wparam, lparam );
	}

	void __stdcall cheat::om_set_render_targets( ID3D11DeviceContext* ctx, UINT num_views, ID3D11RenderTargetView* const* rtvs, ID3D11DepthStencilView* dsv )
	{
		m_om_set_render_targets.call<void>( ctx, num_views, rtvs, dsv );
	}

	void __fastcall cheat::cmd_interpreter( std::uintptr_t render_thread, std::uintptr_t item, std::uint8_t flag )
	{
		m_cmd_interpreter.call<void>( render_thread, item, flag );
	}

	// the inventory apply needs __try, and a function with __try can not hold the perf
	// scope above, so the guarded part lives on its own.
	static void apply_inventory_on_level_load( )
	{
		__try
		{
			auto* inv = features::changer::c_cs_player_inventory::get( );
			if ( inv && inv->get_owner( ).id != 0 )
			{
				if ( !features::changer::g_inventory_changer.has_added_items( ) && !settings::g_changer.skins.data.empty( ) )
				{
					features::changer::g_inventory_changer.apply_all_items( );
				}
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void __fastcall cheat::frame_stage_notify( std::uintptr_t thisptr, int stage )
	{
		const perf::scope stage_timer( perf::frame_stage );

		static std::chrono::steady_clock::time_point last_force_update{};
		if ( stage == 6 && systems::g_entities.is_empty( ) )
		{
			const auto now = std::chrono::steady_clock::now( );
			if ( std::chrono::duration_cast<std::chrono::milliseconds>( now - last_force_update ).count( ) >= 1000 )
			{
				last_force_update = now;
				systems::g_entities.force_update( );
			}
		}

		systems::g_local.update( );

		dump_hotkey( );

		if ( stage == 6 )
		{
			apply_inventory_on_level_load( );
		}

		if ( systems::g_local.get( ).is_valid( ) && systems::g_view.has_camera( ) )
		{
			if ( stage == 6 )
			{
				features::changer::g_inventory_changer.on_frame_stage_notify( );
			}

			if ( stage == 7 )
			{
				features::changer::g_agents.on_frame_stage_notify( );

				features::world::g_scene.on_frame_stage_notify( );
				features::world::g_weather.on_frame_stage_notify( );
				features::misc::g_other.on_frame_stage_notify( );
				features::misc::g_impacts.on_frame_stage_notify( );

			}
		}

		{
			static auto was_active{ false };
			const auto is_active = settings::g_misc.m_removals.skybox_3d.value;

			if ( is_active != was_active )
			{
				if ( const auto skybox_cvar = CONVAR ( "r_draw3dskybox" ) )
				{
					skybox_cvar->m_value.i1 = is_active;
				}
				was_active = is_active;
			}
		}

		if ( stage == 6 )
		{
			features::misc::g_dlight.on_frame_stage_notify( );
			features::misc::g_removals.on_frame( );
			systems::g_model_preview.update( );
		}

		m_frame_stage_notify.call<void>( thisptr, stage );

		if ( stage == 12 )
		{
			systems::g_view.update_matrix( );
			systems::g_frame_data.update( );
		}

		if (systems::g_local.get ().is_valid () && systems::g_view.has_camera ()) {
			if (stage == 6) {

				static ULONGLONG last_state_written{};
				const auto now_tick = GetTickCount64( );
				if ( now_tick - last_state_written >= 5000 )
				{
					last_state_written = now_tick;

					const auto state = systems::g_local.get( );
					const auto& combat_ctx = features::combat::g_shared.ctx( );

					diag::writef(
						diag::level::info,
						"[state] players=%zu alive=%d weapon_type=%u item_def=%u rage=%d legit=%d our_aim=%d crosshair=%d",
						systems::g_entities.get_by_type( systems::entities::type::player ).size( ),
						state.is_alive ? 1 : 0,
						combat_ctx.weapon_type,
						static_cast<unsigned>( combat_ctx.item_def_idx ),
						settings::g_combat.m_ragebot.enabled.value ? 1 : 0,
						settings::g_combat.m_legitbot.enabled.value ? 1 : 0,
						features::combat::g_our_aim.cfg( ).enabled.value ? 1 : 0,
						settings::g_combat.m_penetration_crosshair.enabled.value ? 1 : 0 );
				}

				features::combat::g_shared.lc( ).run( );
				features::esp::player::g_chams.bt( ).update( );
				features::esp::player::g_chams.os ().update ();

				features::misc::g_scoreboard_weapons.on_frame_stage_notify ();
				features::misc::g_other.do_kill_feed_preservation( );
			}
		}
	}

	void __fastcall cheat::create_move( std::uintptr_t thisptr, int slot, bool active )
	{
		const perf::scope create_move_timer( perf::create_move );

		auto local = systems::g_local.get( );

		if ( !local.pawn || !local.controller )
		{
			return m_create_move.call<void>( thisptr, slot, active );
		}

		const auto cmd = systems::g_input.get_current_cmd( local.controller );
		if ( cmd && systems::g_input.is_subtick_overwrite( cmd ) )
		{
			systems::g_input.set_weapon_select( cmd, thisptr );
			return;
		}

		m_create_move.call<void>( thisptr, slot, active );

		local = systems::g_local.get( );

		{
			features::combat::g_shared.invalidate_if_needed( );
			features::combat::g_misc.quickpeek( ).reset_if_needed( );
		}

		if ( !local.is_alive || !local.pawn || !local.controller || !systems::g_view.has_camera( ) )
		{
			return;
		}

		const auto movement_services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
		if ( !movement_services )
		{
			return;
		}

		const auto last_cmd_processed = memory::read<std::uint32_t>( movement_services + SCHEMA( "CPlayer_MovementServices", "m_nLastCommandNumberProcessed"_hash ) );
		if ( !last_cmd_processed )
		{
			return;
		}

		systems::g_input.update( );
		{
			const auto current_cmd = systems::g_input.get( );
			if ( !current_cmd || !current_cmd->csgo_user_cmd.has_base( ) )
			{
				return;
			}

			static std::atomic_bool first_create_move_traced{};
			const auto trace = !first_create_move_traced.exchange( true, std::memory_order_relaxed );
			diag::exception_scope exception_scope{ "create_move: desubtick" };
			if ( trace )
			{
				diag::step( "create_move: feature pipeline begin" );
			}

			systems::g_input.desubtick( current_cmd );
			systems::g_prediction.capture_prestate( local.pawn, movement_services );

			{
				diag::set_exception_phase( "create_move: shared update" );
				features::movement::g_airstrafe.store_angles( );
				features::combat::g_shared.update( );

				diag::set_exception_phase( "create_move: antiaim" );
				features::combat::g_misc.antiaim( ).on_create_move( current_cmd );
				diag::set_exception_phase( "create_move: autostop" );
				features::combat::g_misc.autostop( ).on_create_move( current_cmd );
			}
			if ( trace )
			{
				diag::step( "create_move: shared and combat misc ready" );
			}

			{
				diag::set_exception_phase( "create_move: pre-combat movement" );
				features::movement::g_slowwalk.on_create_move( current_cmd );
				features::movement::g_edgebug.on_create_move( current_cmd );
				features::movement::g_pixelsurf.on_create_move( current_cmd );
				features::movement::g_texturebug.on_create_move( current_cmd );
				features::movement::g_edgejump.on_create_move( current_cmd );
				features::movement::g_ladder_edgejump.on_create_move( current_cmd );
				features::movement::g_edgestop.on_create_move( current_cmd );
				features::movement::g_jumpbug.on_create_move( current_cmd );
				features::movement::g_bhop.on_create_move( current_cmd );
				features::movement::g_fastladder.on_create_move( current_cmd );
				if ( trace )
				{
					diag::step( "create_move: pre-combat movement end" );
					diag::step( "create_move: rage begin" );
				}

				{
					diag::set_exception_phase( "create_move: aim" );
					features::combat::g_rage.on_create_move( current_cmd );
					features::combat::g_our_aim.on_create_move( current_cmd );
					if ( trace )
					{
						diag::step( "create_move: aim end" );
					}
				}

				diag::set_exception_phase( "create_move: post-combat movement" );
				features::combat::g_misc.duckpeek( ).on_create_move( current_cmd );
				features::movement::g_test_strafer.on_create_move( current_cmd );
				features::movement::g_airstrafe.on_create_move( current_cmd );
				features::misc::g_projectile_trajectory.on_create_move( current_cmd );
			}
			if ( trace )
			{
				diag::step( "create_move: post-combat movement end" );
			}

			diag::set_exception_phase( "create_move: quickpeek" );
			features::combat::g_misc.quickpeek( ).on_create_move( current_cmd );
			if ( trace )
			{
				diag::step( "create_move: quickpeek end" );
				diag::step( "create_move: final subtick begin" );
			}

			diag::set_exception_phase( "create_move: final subtick" );

			features::combat::g_misc.antiaim( ).apply_slidewalk( current_cmd );
			if ( trace )
			{
				diag::step( "create_move: final subtick end" );
			}

		}
		static std::atomic_bool first_input_apply_traced{};
		const auto trace_apply =
			!first_input_apply_traced.exchange( true, std::memory_order_relaxed );
		if ( trace_apply )
		{
			diag::step( "create_move: input apply begin" );
		}
		diag::exception_scope exception_scope{ "create_move: input apply" };
		systems::g_input.apply( );
		if ( trace_apply )
		{
			diag::step( "create_move: input apply end" );
		}
	}

	void __fastcall cheat::handle_view_angles( std::uintptr_t thisptr, int a2 )
	{
		__try
		{
			const auto view_angles = systems::g_input.get_view_angles( );
			m_handle_view_angles.call<void>( thisptr, a2 );
			systems::g_input.set_view_angles( view_angles );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			m_handle_view_angles.call<void>( thisptr, a2 );
		}
	}

	void __fastcall cheat::add_entity( std::uintptr_t thisptr, std::uintptr_t entity, std::uint32_t handle )
	{
		systems::g_entities.on_add_entity( entity, handle );

		m_add_entity.call<void>( thisptr, entity, handle );
	}

	void __fastcall cheat::remove_entity( std::uintptr_t thisptr, std::uintptr_t entity, std::uint32_t handle )
	{
		systems::g_entities.on_remove_entity( entity, handle );

		m_remove_entity.call<void>( thisptr, entity, handle );
	}

	void __fastcall cheat::render_view( std::uintptr_t thisptr )
	{
		m_render_view.call<void>( thisptr );

		systems::g_view.update( thisptr + 0x10 );
		systems::g_frame_data.update( );
	}

	void __fastcall cheat::draw_skybox_array( std::uintptr_t thisptr, std::uintptr_t a2, std::uintptr_t mesh_array, int mesh_count, int a5, std::uintptr_t a6, std::uintptr_t a7, std::uintptr_t a8 )
	{
		debug_dump::g_skybox_calls.fetch_add( 1, std::memory_order_relaxed );
		features::world::g_scene.on_draw_skybox_array_pre( mesh_array, mesh_count );

		m_draw_skybox_array.call<void>( thisptr, a2, mesh_array, mesh_count, a5, a6, a7, a8 );

		features::world::g_scene.on_draw_skybox_array_post( );
	}

	std::uintptr_t __fastcall cheat::light_scene_object( std::uintptr_t thisptr, std::uintptr_t object, std::uintptr_t a3 )
	{
		debug_dump::g_light_obj_calls.fetch_add( 1, std::memory_order_relaxed );
		const auto lighting_enabled = settings::g_world.m_scene.lighting.value;
		if ( lighting_enabled )
		{
			features::world::g_scene.on_light_scene_object_pre( object );
		}

		features::misc::g_dlight.apply_scene_color( object );

		const auto result = m_light_scene_object.call<std::uintptr_t>( thisptr, object, a3 );

		if ( lighting_enabled )
		{
			features::world::g_scene.on_light_scene_object_post( object );
		}

		return result;
	}

	void __fastcall cheat::draw_scene_object_array( std::uintptr_t thisptr, std::uintptr_t a2, std::uintptr_t object_array )
	{
		debug_dump::g_draw_obj_array_calls.fetch_add( 1, std::memory_order_relaxed );
		m_draw_scene_object_array.call<void>( thisptr, a2, object_array );

		if ( settings::g_world.m_scene.world_setting.value )
		{
			diag::exception_scope exception_scope{ "world: aggregate records" };
			features::world::g_scene.on_draw_scene_object_array( object_array );
		}
	}

	std::uintptr_t __fastcall cheat::draw_scene_object( std::uintptr_t a1, std::uintptr_t a2, std::uintptr_t batch, int batch_count, int a5, std::uintptr_t a6, std::uintptr_t a7, std::uintptr_t a8 )
	{
		debug_dump::g_draw_obj_calls.fetch_add( 1, std::memory_order_relaxed );
		return m_draw_scene_object.call<std::uintptr_t>( a1, a2, batch, batch_count, a5, a6, a7, a8 );
	}

	bool __fastcall cheat::is_glowing( std::uintptr_t glow_property )
	{
		if ( glow_property )
		{
			const auto owner_entity = memory::read<std::uintptr_t>( glow_property + 0x18 );
			if ( owner_entity )
			{
				const auto owner_hash = fnv1a::runtime_hash( systems::g_entities.get_schema_name( owner_entity ) );
				if ( owner_hash )
				{
					if ( features::esp::player::g_glow.on_is_glowing( owner_entity, owner_hash ) )
					{
						return true;
					}

					if ( features::esp::item::g_glow.on_is_glowing( owner_entity, owner_hash ) )
					{
						return true;
					}
				}
			}
		}

		return m_is_glowing.call<bool>( glow_property );
	}

	void __fastcall cheat::get_glow_color( std::uintptr_t glow_property, float* color )
	{
		if ( glow_property )
		{
			const auto owner_entity = memory::read<std::uintptr_t>( glow_property + 0x18 );
			if ( owner_entity )
			{
				const auto owner_hash = fnv1a::runtime_hash( systems::g_entities.get_schema_name( owner_entity ) );
				if ( owner_hash )
				{
					if ( features::esp::player::g_glow.on_get_glow_color( owner_entity, owner_hash, color ) )
					{
						return;
					}

					if ( features::esp::item::g_glow.on_get_glow_color( owner_entity, owner_hash, color ) )
					{
						return;
					}
				}
			}
		}

		m_get_glow_color.call<void>( glow_property, color );
	}

	ID3D11ShaderResourceView* __fastcall cheat::get_resource_view( void* texture_manager, void** texture, char a3, char a4, const char* a5 )
	{
		auto* srv = m_get_resource_view.call< ID3D11ShaderResourceView* >( texture_manager, texture, a3, a4, a5 );
		if ( !srv || !texture || a4 != 0 )
		{
			return srv;
		}

		if ( !rendering::g_menu.is_open( ) )
		{
			return srv;
		}

		__try
		{
			static void* s_agent_preview_handle = nullptr;
			static void* s_weapon_preview_handle = nullptr;

			const auto current = static_cast< ID3D11ShaderResourceView* >( systems::g_model_preview.texture( ) );
			if ( texture == s_preview_texture_handle )
			{
				if ( current != srv )
				{
					srv->AddRef( );
					systems::g_model_preview.set_preview_texture( srv );
				}
				return srv;
			}

			if ( texture == s_agent_preview_handle )
			{
				srv->AddRef( );
				systems::g_agent_preview.set_preview_texture( srv );
				return srv;
			}

			if ( texture == s_weapon_preview_handle )
			{
				srv->AddRef( );
				systems::g_weapon_preview.set_preview_texture( srv );
				return srv;
			}

			const auto name_field = *( reinterpret_cast< const char*** >( texture ) + 1 );
			if ( !name_field || !memory::is_valid_address( reinterpret_cast<std::uintptr_t>( name_field ) ) )
			{
				return srv;
			}

			const auto texture_name = *name_field;
			if ( !texture_name || !memory::is_valid_address( reinterpret_cast<std::uintptr_t>( texture_name ) ) )
			{
				return srv;
			}

			static constexpr const char k_preview_texture_name[ ] = "example_model_preview";
			if ( std::strstr( texture_name, k_preview_texture_name ) != nullptr )
			{
				s_preview_texture_handle = texture;
				srv->AddRef( );
				systems::g_model_preview.set_preview_texture( srv );
			}

			static constexpr const char k_agent_preview_name[ ] = "skin_agent_preview";
			if ( std::strstr( texture_name, k_agent_preview_name ) != nullptr )
			{
				s_agent_preview_handle = texture;
				srv->AddRef( );
				systems::g_agent_preview.set_preview_texture( srv );
			}

			static constexpr const char k_weapon_preview_name[ ] = "skin_weapon_preview";
			if ( std::strstr( texture_name, k_weapon_preview_name ) != nullptr )
			{
				s_weapon_preview_handle = texture;
				srv->AddRef( );
				systems::g_weapon_preview.set_preview_texture( srv );
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}

		return srv;
	}

	static void run_generate_primitives( std::uintptr_t thisptr, std::uintptr_t scene_object, std::uintptr_t scene_view, std::uintptr_t primitive_buffer, void( __fastcall* original_fn )( std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t ) )
	{
		debug_dump::g_chams_gp_calls.fetch_add( 1, std::memory_order_relaxed );
		__try
		{
			if ( scene_object && memory::is_valid_address( scene_object ) )
			{
				if ( features::esp::player::g_chams.bt( ).is_active( scene_object ) )
				{
					return;
				}

				if ( features::esp::player::g_chams.os( ).is_active( scene_object ) )
				{
					return;
				}

				const auto owner_handle = memory::safe_read<std::uint32_t>( scene_object + 0xc0 ).value_or( 0 );
				if ( owner_handle && owner_handle != 0xFFFFFFFF )
				{
					const auto owner_entity = systems::g_entities.lookup( owner_handle );
					if ( owner_entity && memory::is_valid_address( owner_entity ) )
					{
						const auto schema_name = systems::g_entities.get_schema_name( owner_entity );
						if ( schema_name && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( schema_name ) ) )
						{
							__try
							{
								const auto owner_hash = fnv1a::runtime_hash( schema_name );
								if ( owner_hash )
								{
									if ( features::esp::player::g_chams.on_generate_primitives( owner_entity, owner_hash, scene_object, primitive_buffer, original_fn, thisptr, scene_view ) )
									{
										return;
									}

									if ( features::esp::item::g_chams.on_generate_primitives( owner_entity, owner_hash, scene_object, primitive_buffer, original_fn, thisptr, scene_view ) )
									{
										return;
									}

									if ( systems::g_model_preview.on_generate_primitives(
										owner_entity,
										owner_hash,
										scene_object,
										primitive_buffer,
										original_fn,
										thisptr,
										scene_view ) )
									{
										return;
									}
								}
							}
							__except ( EXCEPTION_EXECUTE_HANDLER )
							{
							}
						}
					}
				}
			}

			if ( original_fn )
			{
				original_fn( thisptr, scene_object, scene_view, primitive_buffer );
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void __fastcall cheat::generate_primitives( std::uintptr_t thisptr, std::uintptr_t scene_object, std::uintptr_t scene_view, std::uintptr_t primitive_buffer )
	{
		run_generate_primitives( thisptr, scene_object, scene_view, primitive_buffer, m_generate_primitives.original<void( __fastcall* )( std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t )>( ) );
	}

	void __fastcall cheat::generate_primitives_anim( std::uintptr_t thisptr, std::uintptr_t scene_object, std::uintptr_t scene_view, std::uintptr_t primitive_buffer )
	{
		run_generate_primitives( thisptr, scene_object, scene_view, primitive_buffer, m_generate_primitives_anim.original<void( __fastcall* )( std::uintptr_t, std::uintptr_t, std::uintptr_t, std::uintptr_t )>( ) );
	}

	std::uintptr_t __fastcall cheat::parse_report_hit( std::uintptr_t thisptr, std::uint8_t deleting )
	{

		features::misc::g_impacts.on_report_hit( thisptr );

		return m_parse_report_hit.call<std::uintptr_t>( thisptr, deleting );
	}

	std::uintptr_t __fastcall cheat::setup_fog( __m128i* output, int* mode )
	{
		if ( features::world::g_scene.on_setup_fog( output, mode ) )
		{
			return 0;
		}

		return m_setup_fog.call<std::uintptr_t>( output, mode );
	}

	std::uintptr_t __fastcall cheat::set_shader_param( __m128i* map, std::uint32_t hash, __m128i* value )
	{
		features::world::g_scene.on_set_shader_param( value, hash );

		return m_set_shader_param.call<std::uintptr_t>( map, hash, value );
	}

	std::uintptr_t __fastcall cheat::set_postprocess_vec( __m128i* map, std::uint32_t hash, __m128i* value )
	{
		constexpr std::uint32_t dof_ranges{ 0x2ACAB07C };

		if ( settings::g_world.m_scene.dof.value && hash != dof_ranges )
		{
			__m128i* dof_value{};
			features::world::g_scene.on_set_shader_param( dof_value, dof_ranges );
			if ( dof_value )
			{
				m_set_postprocess_vec.call<std::uintptr_t>( map, dof_ranges, dof_value );
			}
		}

		features::world::g_scene.on_set_shader_param( value, hash );
		features::misc::g_removals.on_set_postprocess_vec( value, hash );
		return m_set_postprocess_vec.call<std::uintptr_t>( map, hash, value );
	}

	void __fastcall cheat::override_view( std::uintptr_t thisptr, std::uintptr_t view_setup )
	{
		m_override_view.call<void>( thisptr, view_setup );

		features::misc::g_camera.on_override_view( view_setup );
		features::misc::g_removals.on_override_view( view_setup );
		features::combat::g_misc.duckpeek( ).on_override_view( view_setup );
	}

	void __fastcall cheat::update_fov_sensitivity( std::uintptr_t thisptr )
	{
		m_update_fov_sensitivity.call<void>( thisptr );

		features::misc::g_camera.update_fov_sensitivity( thisptr );
	}

	void __fastcall cheat::render_scope( std::uintptr_t a1, std::uintptr_t a2 )
	{
		m_render_scope.call<void>( a1, a2 );

		if ( settings::g_misc.m_removals.scope.value )
		{
			memory::write<std::uint8_t>( a2 + 4, 0 );
		}
	}

	static bool is_unscoped_sniper( std::uintptr_t weapon )
	{
		if ( !weapon || !memory::is_valid_address( weapon ) )
			return false;

		const auto local = systems::g_local.get( );
		if ( !local.is_alive || !local.pawn || !memory::is_valid_address( local.pawn ) )
			return false;

		const auto is_scoped = memory::safe_read<bool>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_bIsScoped"_hash ) ).value_or( false );
		if ( is_scoped )
			return false;

		const auto vdata_ptr = memory::safe_read<std::uintptr_t>( weapon + SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash ) + 0x8 ).value_or( 0 );
		if ( !vdata_ptr || !memory::is_valid_address( vdata_ptr ) )
			return false;

		const auto weapon_type = memory::safe_read<std::int32_t>( vdata_ptr + SCHEMA( "CCSWeaponBaseVData", "m_WeaponType"_hash ) ).value_or( -1 );
		return weapon_type == 5;
	}

	bool __fastcall cheat::render_crosshair( std::uintptr_t a1 )
	{
		if ( settings::g_misc.m_removals.crosshair.value )
		{
			return false;
		}

		const bool draw = m_render_crosshair.call<bool>( a1 );
		if ( draw )
		{
			return true;
		}

		if ( settings::g_misc.m_hud.m_sniper_crosshair.enabled.value )
		{
			__try
			{
				if ( is_unscoped_sniper( a1 ) )
				{
					return true;
				}
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
			}
		}

		return false;
	}

	float __fastcall cheat::prepare_scene_material( std::uintptr_t material, void* a2, float a3 )
	{
		debug_dump::g_prepare_mat_calls.fetch_add( 1, std::memory_order_relaxed );
		features::misc::g_removals.on_prepare_scene_material( material );

		return m_prepare_scene_material.call<float>( material, a2, a3 );
	}

	void __fastcall cheat::post_network_data_received( std::uintptr_t thisptr )
	{
		m_post_network_data_received.call<void>( thisptr );
	}

	bool __fastcall cheat::draw_overhead( std::uintptr_t pawn, std::uint32_t player_slot )
	{
		debug_dump::g_draw_overhead_calls.fetch_add( 1, std::memory_order_relaxed );
		if ( settings::g_misc.m_removals.overhead.value && pawn == systems::g_local.get( ).pawn )
		{
			return false;
		}

		return m_draw_overhead.call<bool>( pawn, player_slot );
	}

	std::uintptr_t __fastcall cheat::draw_legs( std::uintptr_t a1, std::uintptr_t a2, std::uintptr_t a3, std::uintptr_t a4, std::uintptr_t a5 )
	{
		debug_dump::g_draw_legs_calls.fetch_add( 1, std::memory_order_relaxed );
		if ( settings::g_misc.m_removals.legs.value )
		{
			return 0;
		}

		return m_draw_legs.call<std::uintptr_t>( a1, a2, a3, a4, a5 );
	}

	namespace
	{
		// every bail-out of the autowall branch has to fall through to the game's own
		// transform build. returning false here left the caller's transform list
		// unwritten, and the client died inside its own bullet code on the first
		// ragebot shot.
		int safe_get_bone_index( std::uintptr_t fn, std::uintptr_t model, std::uintptr_t shape ) noexcept
		{
			__try
			{
				return memory::call<int>( fn, model, shape );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				return -1;
			}
		}

		// a fault inside the game's transform build must not unwind into the client's
		// hitbox pass with the transform list unwritten.
		bool run_transforms_seh( std::uintptr_t a1, std::uintptr_t a2, int* a3 ) noexcept
		{
			__try
			{
				return cheat::get_transforms_for_hitbox_list_impl( a1, a2, a3 );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				return false;
			}
		}
	}

	bool __fastcall cheat::get_transforms_for_hitbox_list_impl( std::uintptr_t a1, std::uintptr_t a2, int* a3 )
	{
			if ( !a1 || !memory::is_valid_address( a1 ) || !a2 || !memory::is_valid_address( a2 ) ||
			     !a3 || !memory::is_valid_address( reinterpret_cast< std::uintptr_t >( a3 ) ) )
			{
				return false;
			}

			if ( !features::combat::g_shared.autowalling( ) )
			{
				return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
			}

			const auto record = features::combat::g_shared.current_autowall_record( );
			if ( !record || !record->valid || !record->pawn || !memory::is_valid_address( record->pawn ) )
			{
				return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
			}

			const auto count = memory::safe_read<int>( reinterpret_cast< std::uintptr_t >( a3 ) ).value_or( 0 );
			const auto shape_array = memory::safe_read<std::uintptr_t>( reinterpret_cast< std::uintptr_t >( a3 ) + 8 ).value_or( 0 );
			const auto entity_bone_cache = memory::safe_read<std::uintptr_t>( a1 + 0x1c0 ).value_or( 0 );
			const auto model_handle = memory::safe_read<std::uintptr_t>( a1 + 0x1e0 ).value_or( 0 );
			const auto model = ( model_handle && memory::is_valid_address( model_handle ) )
				? memory::safe_read<std::uintptr_t>( model_handle ).value_or( 0 )
				: 0;

			if ( count <= 0 || count > 256 || !shape_array || !entity_bone_cache || !model ||
			     !memory::is_valid_address( shape_array ) || !memory::is_valid_address( entity_bone_cache ) || !memory::is_valid_address( model ) )
			{
				return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
			}

			static const auto get_bone_index = PATTERN( patterns::get_bone_index );
			if ( !get_bone_index )
			{
				return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
			}

			for ( auto b = 0; b < count; ++b )
			{
				const auto shape_ptr = shape_array + 16ull * b;
				if ( !memory::is_valid_address( shape_ptr ) )
				{
					return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
				}
				const auto bone_index = safe_get_bone_index( get_bone_index, model, shape_ptr );
				if ( bone_index >= 0 &&
					( bone_index >= 256 ||
						!memory::safe_read<systems::bones::data>( entity_bone_cache + sizeof( systems::bones::data ) * bone_index ) ) )
				{
					return cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );
				}
			}

			const auto target_scene = record->game_scene_node ? record->game_scene_node : memory::safe_read<std::uintptr_t>( record->pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
			const auto target_bone_cache = ( target_scene && memory::is_valid_address( target_scene ) )
				? memory::safe_read<std::uintptr_t>( target_scene + SCHEMA( "CSkeletonInstance", "m_modelState"_hash ) + 0x80 ).value_or( 0 )
				: 0;
			const auto result = cheat::m_get_transforms_for_hitbox_list.call<bool>( a1, a2, a3 );

			if ( !result )
			{
				return false;
			}

			const auto is_plausible = [ ]( std::uintptr_t ptr ) noexcept -> bool
				{
					return ptr >= 0x10000ull && ptr < 0x00007FFFFFFFFFFFull;
				};

			if ( !is_plausible( entity_bone_cache ) || !is_plausible( target_bone_cache ) || entity_bone_cache != target_bone_cache )
			{
				return result;
			}

			const auto output_array = memory::safe_read<std::uintptr_t>( a2 + 16 ).value_or( 0 );
			if ( !output_array || count <= 0 || !memory::is_valid_address( output_array ) )
			{
				return result;
			}

			for ( auto b = 0; b < count; ++b )
			{
				const auto shape_ptr = shape_array + 16ull * b;
				if ( !memory::is_valid_address( shape_ptr ) )
				{
					return result;
				}
				const auto bone_index = safe_get_bone_index( get_bone_index, model, shape_ptr );
				if ( bone_index < 0 || bone_index >= record->bone_count )
				{
					continue;
				}
				const auto dst = output_array + static_cast< std::uintptr_t >( sizeof( systems::bones::data ) ) * b;
				if ( memory::is_valid_address( dst ) )
				{
					std::memcpy( reinterpret_cast< void* >( dst ), &record->bones[ bone_index ], sizeof( systems::bones::data ) );
				}
			}

			return true;
	}

	bool __fastcall cheat::get_transforms_for_hitbox_list( std::uintptr_t a1, std::uintptr_t a2, int* a3 )
	{
		diag::probe_scope probe;
		return run_transforms_seh( a1, a2, a3 );
	}

	void __fastcall cheat::sort_primitives( std::uintptr_t thisptr, std::uintptr_t a2, std::uintptr_t a3, std::uint32_t a4 )
	{
		m_sort_primitives.call<void>( thisptr, a2, a3, a4 );

		diag::exception_scope exception_scope{ "chams: sort primitives" };
		features::esp::player::g_chams.on_sort_primitives( a3, a4 );
	}

	float __fastcall cheat::get_inaccuracy( std::uintptr_t thisptr, float* a2, float* a3 )
	{
		const auto result = m_get_inaccuracy.call<float>( thisptr, a2, a3 );

#if defined(__clang__) || defined(__GNUC__)
		const auto result_address = reinterpret_cast< std::uintptr_t >( __builtin_return_address( 0 ) );
#else
		const auto result_address = reinterpret_cast< std::uintptr_t >( _ReturnAddress( ) );
#endif

		static const auto base_fire_guns_get_inaccuracy = PATTERN( patterns::base_fire_guns_get_inaccuracy );
		if ( base_fire_guns_get_inaccuracy &&
			result_address > base_fire_guns_get_inaccuracy &&
			result_address < base_fire_guns_get_inaccuracy + 0x600 )
		{
			features::misc::g_impacts.on_base_fire_guns_get_inaccuracy( thisptr, result );
		}

		return result;
	}

	float* __fastcall cheat::get_interpolated_shoot_position( std::uintptr_t thisptr, float* out, int* tick_frac )
	{
		const auto result = m_get_interpolated_shoot_position.call<float*>( thisptr, out, tick_frac );

		if ( features::combat::g_rage.is_firing_this_tick( ) )
		{
			features::misc::g_impacts.on_get_interpolated_shoot_position( thisptr, out );
		}

		return result;
	}

	std::uintptr_t __fastcall cheat::level_initialization( std::uintptr_t a1, const char* new_map )
	{
		diag::step( "level initialization: begin" );
		if ( new_map && new_map[ 0 ] )
		{
			const char* leaf = std::strrchr( new_map, '/' );
			rendering::g_widgets.s_map_name = leaf ? leaf + 1 : new_map;
		}
		else
		{
			rendering::g_widgets.s_map_name.clear( );
		}

		features::world::g_scene.reset_skybox_state( );
		features::misc::g_impacts.on_level_change( );
		features::misc::g_scoreboard_weapons.on_level_change( );

		forget_preview_textures( );
		systems::g_model_preview.on_level_change( );

		const auto result = m_level_initialization.call<std::uintptr_t>( a1, new_map );
		diag::step( "level initialization: original end" );
		return result;
	}

	std::uintptr_t __fastcall cheat::level_shutdown( std::uintptr_t a1 )
	{
		rendering::g_widgets.s_map_name.clear();

		diag::step( "level shutdown: scene cleanup begin" );

		features::esp::player::g_chams.bt( ).shutdown( );
		features::esp::player::g_chams.os( ).shutdown( );

		systems::materials::clear_clones( );

		features::misc::g_dlight.on_level_shutdown( );

		features::changer::inventory_changer::get( ).on_level_shutdown( );

		forget_preview_textures( );
		systems::g_model_preview.on_level_change( );

		systems::g_local.reset();

		diag::step( "level shutdown: original begin" );
		const auto result = m_level_shutdown.call<std::uintptr_t>( a1 );
		diag::step( "level shutdown: original end" );
		return result;
	}

	void __fastcall cheat::read_frame_input( std::uintptr_t a1, std::uint32_t a2 )
	{
		__try
		{
			systems::g_model_preview.update( );
			systems::g_agent_preview.update( );
			systems::g_weapon_preview.update( );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
		m_read_frame_input.call<void>( a1, a2 );
	}

	void __fastcall cheat::process_input_event( std::uintptr_t csgo_input, int slot, float frametime )
	{
		systems::g_legit_input.on_process_input_event( csgo_input, slot );
		m_process_input_event.call<void>( csgo_input, slot, frametime );
	}

	std::uintptr_t __fastcall cheat::render_decals( std::uintptr_t render_context, std::uintptr_t** render_view, bool pass_flag_a, bool pass_flag_b )
	{
		if ( settings::g_misc.m_removals.decals.value )
		{
			return 0;
		}

		return m_render_decals.call<std::uintptr_t>( render_context, render_view, pass_flag_a, pass_flag_b );
	}

	void __fastcall cheat::render_smoke( std::uintptr_t a1, std::uintptr_t a2, int a3, int a4, std::uintptr_t a5, std::uintptr_t a6 )
	{
		__try
		{
			static std::once_flag alright;
			std::call_once( alright, [ & ]
				{
					if ( !a2 )
					{
						return;
					}

					const auto v32 = memory::get_vfunc( a2, 32 );
					if ( v32 && m_render_smoke_map.create( reinterpret_cast< void* >( v32 ), &render_smoke_map ) )
					{
						m_render_smoke_map.enable( );
					}

					const auto v33 = memory::get_vfunc( a2, 33 );
					if ( v33 && m_render_smoke_unmap.create( reinterpret_cast< void* >( v33 ), &render_smoke_unmap ) )
					{
						m_render_smoke_unmap.enable( );
					}
				} );

			if ( settings::g_misc.m_removals.smoke.value )
			{
				return;
			}

			m_render_smoke.call<void>( a1, a2, a3, a4, a5, a6 );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	std::uintptr_t __fastcall cheat::render_smoke_map( std::uintptr_t thisptr, std::size_t size, std::uintptr_t* out_ptr )
	{
		__try
		{
			const auto result = m_render_smoke_map.call<std::uintptr_t>( thisptr, size, out_ptr );

			features::world::g_smoke.on_map( result, size, out_ptr && *out_ptr ? *out_ptr : 0 );

			return result;
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return 0;
		}
	}

	void __fastcall cheat::render_smoke_unmap( std::uintptr_t thisptr, std::uintptr_t ctx, std::size_t size )
	{
		__try
		{
			features::world::g_smoke.on_unmap( ctx );
			m_render_smoke_unmap.call<void>( thisptr, ctx, size );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	char __fastcall cheat::set_info( std::uintptr_t rcx, std::uintptr_t a2 )
	{
		const auto& cfg = settings::g_misc.m_name_changer;
		const auto should_override = cfg.clantag.value || cfg.override_name.value || features::misc::other::s_name_change_pending;
		if ( should_override && a2 )
		{
			const auto arg_list = memory::safe_read<std::uintptr_t>( a2 + 0x440 ).value_or( 0 );
			const auto key = arg_list
				? memory::safe_read<const char*>( arg_list + 0x8 ).value_or( nullptr )
				: nullptr;

			if ( key && _stricmp( key, "name" ) == 0 )
			{
				constexpr std::uint64_t fcvar_protected = 1ull << 5;
				constexpr std::uint64_t fcvar_userinfo = 1ull << 9;
				constexpr std::uint64_t fcvar_registry_restricted = 1ull << 10;

				if ( addresses::globals::cvar )
				{
					if ( const auto name_cvar = addresses::globals::cvar->find( "name"_hash ) )
					{
						const auto flags_address = reinterpret_cast<std::uintptr_t>( name_cvar ) + offsetof( c_convar, m_flags );
						if ( const auto flags = memory::safe_read<std::uint64_t>( flags_address ) )
						{
							static_cast<void>( memory::safe_write<std::uint64_t>( flags_address,
								( *flags | fcvar_userinfo ) & ~( fcvar_protected | fcvar_registry_restricted ) ) );
						}
					}
				}

				const auto& display = features::misc::other::s_display_name;
				if ( !display.empty( ) )
				{
					static_cast<void>( memory::safe_write<const char*>( arg_list + 0x10, display.c_str( ) ) );
				}
			}
		}

		return m_set_info.call<char>( rcx, a2 );
	}

	void __fastcall cheat::draw_flash_effect( std::uintptr_t a1, int a2, std::uintptr_t* a3, std::uintptr_t a4, __m128* a5 )
	{
		if ( settings::g_misc.m_removals.flash_alpha.value < 100.0f && settings::g_misc.m_removals.flash_alpha.value != 0.0f )
		{
			const auto view_pawn = systems::g_local.get( ).view_pawn( );
			if ( view_pawn )
			{
				const auto max = settings::g_misc.m_removals.flash_alpha.value / 100.0f * 255.0f;
				memory::write<float>( view_pawn + SCHEMA( "C_CSPlayerPawnBase", "m_flFlashMaxAlpha"_hash ), max );
			}
		}

		if ( settings::g_misc.m_removals.flash_alpha.value != 0.0f )
		{
			m_draw_flash_effect.call<void>( a1, a2, a3, a4, a5 );
		}
	}

	char __fastcall cheat::can_viewmodel_rain( std::uintptr_t a1 )
	{
		if ( a1 )
		{
			memory::write<float>( a1 + 5684, 0.0f );
			memory::write<bool>( a1 + 5676, false );
		}

		const auto res = m_can_viewmodel_rain.call<char>( a1 );

		if ( a1 )
		{
			memory::write<float>( a1 + 5684, 0.0f );
			memory::write<bool>( a1 + 5676, false );
		}

		return res;
	}

	void __fastcall cheat::calc_viewmodel_view( std::uintptr_t thisptr, math::vector3* eye_pos, float* fov )
	{
		m_calc_viewmodel_view.call<void>( thisptr, eye_pos, fov );

		if ( !eye_pos )
			return;

		__try
		{
			const auto& cfg = settings::g_misc.m_viewmodel_adjust;
			if ( !cfg.enabled.value )
				return;

			static math::vector3 cur_offset{ 0.0f, 0.0f, 0.0f };
			static float cur_fov{ 68.0f };

			const auto global_vars = memory::read<std::uintptr_t>( addresses::globals::global_vars );
			const auto dt = global_vars ? memory::read<float>( global_vars + 0x34 ) : 0.015625f;

			const auto target_offset = math::vector3{ cfg.offset_x.value, cfg.offset_y.value, cfg.offset_z.value };
			const auto target_fov = cfg.fov.value;

			const auto factor = std::clamp( dt * 16.0f, 0.0f, 1.0f );
			cur_offset += ( target_offset - cur_offset ) * factor;
			cur_fov += ( target_fov - cur_fov ) * factor;

			eye_pos->x += cur_offset.x;
			eye_pos->y += cur_offset.y;
			eye_pos->z += cur_offset.z;

			if ( fov )
				*fov = cur_fov;
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void* __fastcall cheat::so_cache_subscribed( void* player_inventory, const void* owner, std::int64_t unk )
	{
		auto* result = m_so_cache_subscribed.call<void*>( player_inventory, owner, unk );

		features::changer::inventory_changer::get( ).on_so_cache_subscribed(
			player_inventory,
			reinterpret_cast<const features::changer::gcsdk::soid_t*>( owner ) );

		return result;
	}

	void __fastcall cheat::equip_item_in_loadout( void* manager, int team, int slot, std::uint64_t item_id )
	{
		__try
		{
			features::changer::inventory_changer::get( ).on_equip_item_in_loadout( team, slot, item_id );

			m_equip_item_in_loadout.call<void>( manager, team, slot, item_id );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	bool __fastcall cheat::is_loadout_allowed( void )
	{
		if ( settings::g_misc.unlock_loadout.value )
		{
			return true;
		}

		return m_is_loadout_allowed.call<bool>( );
	}

	char __fastcall cheat::is_demo_or_hltv( void )
	{
		if ( settings::g_misc.reveal_money.value )
		{
			return 1;
		}

		return m_is_demo_or_hltv.call<char>( );
	}

	void __fastcall cheat::create_panorama_render_targets( void* render_target )
	{
		__try
		{
			m_create_panorama_render_targets.call<void>( render_target );
			capture_panorama_render_target( render_target );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void* __fastcall cheat::acquire_panorama_layer_rt( void* cache, void* layer_desc )
	{
		__try
		{
			void* rt = m_acquire_panorama_layer_rt.call<void*>( cache, layer_desc );
			capture_panorama_render_target( rt );
			return rt;
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return nullptr;
		}
	}

}
