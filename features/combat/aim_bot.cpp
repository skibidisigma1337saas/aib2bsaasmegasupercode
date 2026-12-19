#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/perf.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <game/game_addresses.hpp>

namespace features::combat {

	namespace {

		// ---------------------------------------------------------------------
		// fault diagnostics / guarded execution
		// ---------------------------------------------------------------------

		// the currently executing stage; every stage writes a literal so the
		// pointer stays valid for the whole process lifetime.
		const char* g_rage_stage = "idle";
		std::atomic<std::uint32_t> g_rage_fault_count{ 0 };
		std::atomic_bool g_rage_tripped{ false };

		void write_fault_report( EXCEPTION_POINTERS* info ) noexcept
		{
			if ( !info || !info->ExceptionRecord )
			{
				return;
			}

			const auto* exception = info->ExceptionRecord;
			const auto instruction = reinterpret_cast< std::uintptr_t >( exception->ExceptionAddress );
			const auto accessed = exception->NumberParameters > 1 ? exception->ExceptionInformation[ 1 ] : 0ull;

			char module_name[ 128 ]{ "unknown" };
			std::uintptr_t module_base{};

			HMODULE owner{};
			if ( instruction &&
				GetModuleHandleExA(
					GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
					reinterpret_cast< LPCSTR >( instruction ),
					&owner ) )
			{
				char path[ MAX_PATH ]{};
				GetModuleFileNameA( owner, path, MAX_PATH );
				const auto* slash = std::strrchr( path, '\\' );
				_snprintf_s( module_name, sizeof( module_name ), _TRUNCATE, "%s", slash ? slash + 1 : path );
				module_base = reinterpret_cast< std::uintptr_t >( owner );
			}

			char message[ 512 ]{};
			_snprintf_s(
				message,
				sizeof( message ),
				_TRUNCATE,
				"[rage] fault: code=0x%08lX at %s+0x%llX (0x%p) accessed=0x%p stage=%s",
				exception->ExceptionCode,
				module_name,
				module_base ? static_cast< unsigned long long >( instruction - module_base ) : 0ull,
				reinterpret_cast< void* >( instruction ),
				reinterpret_cast< void* >( accessed ),
				g_rage_stage ? g_rage_stage : "?" );

			const char* text = message;
			logging::console::print( xs( "{}" ), text );
		}

		LONG rage_fault_filter( EXCEPTION_POINTERS* info ) noexcept
		{
			__try
			{
				write_fault_report( info );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
			}

			return EXCEPTION_EXECUTE_HANDLER;
		}

		struct rage_tick_ctx
		{
			rage* self{};
			systems::input::usercmd* cmd{};
		};

		// leaf function on purpose: no destructible locals, so MSVC keeps __try/__except legal
		bool seh_guard( void ( *fn )( void* ), void* context ) noexcept
		{
			__try
			{
				fn( context );
				return true;
			}
			__except ( rage_fault_filter( GetExceptionInformation( ) ) )
			{
				return false;
			}
		}

		// ---------------------------------------------------------------------

		// ragebot writes its aim angles into the usercmd; antiaim already wrote fake
		// angles into the input history and remapped the movement, so undo both.
		void write_rage_angles( systems::input::usercmd* cmd, const math::vector3& angles )
		{
			if ( !cmd )
			{
				return;
			}

			g_misc.antiaim( ).restore_movement( cmd );

			const auto base = cmd->csgo_user_cmd.mutable_base( );
			if ( !base )
			{
				return;
			}

			if ( const auto va = base->mutable_viewangles( ) )
			{
				va->set_x( angles.x );
				va->set_y( angles.y );
				va->set_z( angles.z );
			}

			for ( int i = 0; i < cmd->csgo_user_cmd.input_history_size( ); ++i )
			{
				const auto entry = cmd->csgo_user_cmd.mutable_input_history( i );
				if ( !entry )
				{
					continue;
				}

				if ( const auto va = entry->mutable_view_angles( ) )
				{
					va->set_x( angles.x );
					va->set_y( angles.y );
					va->set_z( angles.z );
				}
			}
		}

	}

	// -------------------------------------------------------------------------
	// lifecycle
	// -------------------------------------------------------------------------

	void rage::guarded_tick( void* context ) noexcept
	{
		const auto* tick_ctx = static_cast< rage_tick_ctx* >( context );
		if ( tick_ctx && tick_ctx->self )
		{
			try
			{
				tick_ctx->self->tick( tick_ctx->cmd );
			}
			catch ( const std::exception& )
			{
				logging::console::print( xs( "[rage] C++ fault in tick" ) );
			}
		}
	}

	void rage::on_create_move( systems::input::usercmd* cmd )
	{
		const perf::scope rage_timer( perf::rage_tick );

		this->m_should_stop = false;
		this->m_firing_this_tick = false;

		if ( !cmd )
		{
			return;
		}

		const auto enabled = settings::g_combat.m_ragebot.enabled.value;
		const auto crosshair = settings::g_combat.m_penetration_crosshair.enabled.value;

		// a fault in a previous tick must never leave the game hooks parked in autowall
		// mode; the record they point at is owned by that tick's candidate list.
		g_shared.end_autowall( );

		// toggling the ragebot rearms the circuit breaker
		static bool was_enabled{};
		if ( enabled && !was_enabled )
		{
			g_rage_tripped.store( false, std::memory_order_relaxed );
			g_rage_fault_count.store( 0, std::memory_order_relaxed );
		}
		was_enabled = enabled;

		if ( !enabled && !crosshair )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		if ( enabled && g_rage_tripped.load( std::memory_order_relaxed ) )
		{
			return;
		}

		rage_tick_ctx tick_ctx{ this, cmd };
		g_rage_stage = "tick";

		if ( !seh_guard( &rage::guarded_tick, &tick_ctx ) )
		{
			this->m_should_stop = false;
			this->m_firing_this_tick = false;
			this->m_revolver_cock_ticks = 0;
			this->m_release_duck_for_shot = false;

			const auto faults = g_rage_fault_count.fetch_add( 1, std::memory_order_relaxed ) + 1;
			if ( faults >= 3 )
			{
				g_rage_tripped.store( true, std::memory_order_relaxed );
				logging::console::print( xs( "[rage] disabled after repeated faults - toggle the ragebot to retry" ) );
			}
		}

		g_rage_stage = "idle";
	}

	void rage::tick( systems::input::usercmd* cmd )
	{
		auto& ctx = g_shared.ctx( );
		const auto local = systems::g_local.get( );

		if ( !local.pawn || !local.is_alive || !local.controller || !local.is_valid( ) )
		{
			this->m_should_stop = false;
			this->m_firing_this_tick = false;
			this->m_revolver_cock_ticks = 0;
			return;
		}

		g_rage_stage = "penetration crosshair";
		this->update_penetration_crosshair( local );

		if ( !ctx.valid || !ctx.weapon )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		if ( !settings::g_combat.m_ragebot.enabled.value )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		const auto& config = settings::g_combat.m_ragebot.get_group( ctx.weapon_type );

		g_rage_stage = "peek visualization";
		if ( config.peek_viz.value && local.is_valid( ) )
		{
			this->update_peek_viz( local );
		}

		g_rage_stage = "tick state";
		this->m_should_stop = false;
		this->m_firing_this_tick = false;

		if ( !settings::g_combat.m_duckpeek.enabled.value )
		{
			this->m_release_duck_for_shot = false;
			this->m_duckpeek_reduck = false;
		}

		if ( this->m_zeus_fired )
		{
			this->m_zeus_fired = false;

			if ( settings::g_combat.m_zeusbot.drop_after && !systems::g_local.is_in_deathmatch( ) )
			{
				memory::call<void>(PATTERN (patterns::engine_client_cmd), addresses::globals::source2engine_to_client, 0, "drop", 0x7ffef001 );
			}

			return;
		}

		const auto is_knife = ctx.weapon_type == cstypes::weapon_type::knife;
		const auto is_taser = ctx.weapon_type == cstypes::weapon_type::taser;

		if ( !is_knife && !is_taser && ( ctx.weapon_type < cstypes::weapon_type::pistol || ctx.weapon_type > cstypes::weapon_type::lmg ) )
		{
			return;
		}

		g_rage_stage = "build context";
		auto aim_ctx = this->build_context( cmd, local );

		if ( is_knife )
		{
			if ( !g_shared.can_shoot( cmd, local.controller ) )
			{
				return;
			}

			g_rage_stage = "run knife";
			this->run_knife( cmd, aim_ctx, local );
		}
		else if ( is_taser )
		{
			if ( !g_shared.can_shoot( cmd, local.controller ) )
			{
				return;
			}

			g_rage_stage = "run taser";
			this->run_taser( cmd, aim_ctx, local );
		}
		else if ( ctx.item_def_idx == cstypes::item_definition_index::weapon_r8_revolver )
		{
			g_rage_stage = "auto revolver";
			this->auto_revolver( cmd, aim_ctx, local );
		}
		else
		{
			this->m_revolver_cock_ticks = 0;

			if ( !g_shared.can_shoot( cmd, local.controller, false ) )
			{
				this->m_release_duck_for_shot = false;
				return;
			}

			const auto allow_fire = g_shared.can_shoot( cmd, local.controller, true );
			g_rage_stage = "run gun";
			this->run_gun( cmd, aim_ctx, local, allow_fire );
		}
	}

	// -------------------------------------------------------------------------
	// render
	// -------------------------------------------------------------------------

	void rage::on_render( xdraw::draw_list& draw_list )
	{
		this->draw_penetration_crosshair( draw_list );

		const auto local = systems::g_local.get( );
		const auto& config = settings::g_combat.m_ragebot.get_group( g_shared.ctx( ).weapon_type );
		if ( config.peek_viz.value && local.is_valid( ) )
		{
			std::lock_guard lock( m_peek_mtx );
			for ( const auto& sh : m_peek_shapes )
			{
				const auto& col = sh.lethal ? config.peek_kill_color.value : config.peek_damage_color.value;
				const xdraw::color c{ col.r, col.g, col.b, col.a };
				const xdraw::color fill{ col.r, col.g, col.b, col.a };
				const auto width = sh.lethal ? 2.5f : 1.5f;

				auto bone = sh.bone;
				if ( sh.pawn )
				{
					const auto live_bone = systems::g_bones.get( sh.pawn, sh.hb.bone );
					if ( live_bone.position.length_sqr( ) > 1.0f )
					{
						bone = live_bone;
					}
				}

				const auto a = bone.rotation.rotate_vector( sh.hb.mins ) + bone.position;
				const auto b = bone.rotation.rotate_vector( sh.hb.maxs ) + bone.position;

				if ( sh.hb.radius > 0.001f )
				{
					const auto sa = systems::g_view.project( a );
					const auto sb = systems::g_view.project( b );
					if ( !systems::g_view.projection_valid( sa ) || !systems::g_view.projection_valid( sb ) )
					{
						continue;
					}
					const auto mid = ( a + b ) * 0.5f;
					const auto m = systems::g_view.matrix( );
					const auto w = m[ 3 ][ 0 ] * mid.x + m[ 3 ][ 1 ] * mid.y + m[ 3 ][ 2 ] * mid.z + m[ 3 ][ 3 ];
					auto r = 6.0f;
					if ( w > 0.001f )
					{
						const auto display = xdraw::viewport_size( );

						const auto focal = std::fabsf( m[ 1 ][ 1 ] );
						r = std::clamp( ( sh.hb.radius * focal * ( display.second * 0.5f ) ) / w, 2.0f, 200.0f );
					}

					const auto dx = sb.x - sa.x;
					const auto dy = sb.y - sa.y;
					const auto len = std::sqrt( dx * dx + dy * dy );
					if ( len < 1.0f )
					{
						draw_list.circle_filled( sa.x, sa.y, r, fill );
						draw_list.circle( sa.x, sa.y, r, c );
						continue;
					}
					const auto nx = -dy / len * r;
					const auto ny = dx / len * r;

					draw_list.triangle_filled( sa.x + nx, sa.y + ny, sa.x - nx, sa.y - ny, sb.x + nx, sb.y + ny, fill );
					draw_list.triangle_filled( sa.x - nx, sa.y - ny, sb.x + nx, sb.y + ny, sb.x - nx, sb.y - ny, fill );

					draw_list.circle_filled( sa.x, sa.y, r, fill );
					draw_list.circle_filled( sb.x, sb.y, r, fill );

					draw_list.line( sa.x + nx, sa.y + ny, sb.x + nx, sb.y + ny, c, width );
					draw_list.line( sa.x - nx, sa.y - ny, sb.x - nx, sb.y - ny, c, width );
					draw_list.circle( sa.x, sa.y, r, c );
					draw_list.circle( sb.x, sb.y, r, c );
				}
				else
				{
					math::vector3 corners[ 8 ];
					for ( auto i = 0; i < 8; ++i )
					{
						const math::vector3 local_pt{
							( i & 1 ) ? sh.hb.maxs.x : sh.hb.mins.x,
							( i & 2 ) ? sh.hb.maxs.y : sh.hb.mins.y,
							( i & 4 ) ? sh.hb.maxs.z : sh.hb.mins.z };
						corners[ i ] = bone.rotation.rotate_vector( local_pt ) + bone.position;
					}
					math::vector2 sp[ 8 ];
					auto ok = true;
					for ( auto i = 0; i < 8; ++i )
					{
						sp[ i ] = systems::g_view.project( corners[ i ] );
						if ( !systems::g_view.projection_valid( sp[ i ] ) )
						{
							ok = false;
							break;
						}
					}
					if ( !ok )
					{
						continue;
					}

					constexpr int faces[ ][ 4 ]{
						{ 0, 1, 3, 2 }, { 4, 5, 7, 6 }, { 0, 1, 5, 4 },
						{ 2, 3, 7, 6 }, { 0, 2, 6, 4 }, { 1, 3, 7, 5 } };
					for ( const auto& f : faces )
					{
						draw_list.triangle_filled( sp[ f[ 0 ] ].x, sp[ f[ 0 ] ].y, sp[ f[ 1 ] ].x, sp[ f[ 1 ] ].y, sp[ f[ 2 ] ].x, sp[ f[ 2 ] ].y, fill );
						draw_list.triangle_filled( sp[ f[ 0 ] ].x, sp[ f[ 0 ] ].y, sp[ f[ 2 ] ].x, sp[ f[ 2 ] ].y, sp[ f[ 3 ] ].x, sp[ f[ 3 ] ].y, fill );
					}
					constexpr int edges[ ][ 2 ]{
						{ 0, 1 }, { 0, 2 }, { 0, 4 }, { 1, 3 }, { 1, 5 }, { 2, 3 },
						{ 2, 6 }, { 3, 7 }, { 4, 5 }, { 4, 6 }, { 5, 7 }, { 6, 7 } };
					for ( const auto& e : edges )
					{
						draw_list.line( sp[ e[ 0 ] ].x, sp[ e[ 0 ] ].y, sp[ e[ 1 ] ].x, sp[ e[ 1 ] ].y, c, width );
					}
				}
			}
		}

		if ( !config.debug_multipoints.value )
		{
			return;
		}

		std::lock_guard lock( m_debug_mtx );

		for ( const auto& pt : m_debug_points )
		{
			const auto screen = systems::g_view.project( pt.position );
			if ( !systems::g_view.projection_valid( screen ) )
			{
				continue;
			}

			xdraw::color col{};
			switch ( pt.hitbox_index )
			{
			case 0:
				col = { 255, 80, 80 }; break;
			case 2: case 3:
				col = { 220, 220, 60 }; break;
			case 4: case 5: case 6:
				col = { 255, 160, 60 }; break;
			case 7: case 8: case 9: case 10: case 11: case 12:
				col = { 80, 160, 255 }; break;
			case 13: case 14: case 15: case 16: case 17: case 18:
				col = { 180, 80, 255 }; break;
			default:
				col = { 200, 200, 200 }; break;
			}

			const auto alpha = pt.is_center ? std::uint8_t{ 255 } : std::uint8_t{ 160 };
			const auto radius = pt.is_center ? 3.5f : 2.0f;

			draw_list.circle_filled( screen.x, screen.y, radius, col.alpha( alpha ) );
		}
	}

	// -------------------------------------------------------------------------
	// context / candidates
	// -------------------------------------------------------------------------

	rage::aim_context rage::build_context( systems::input::usercmd* cmd, const systems::local::snapshot& local ) const
	{
		auto& ctx = g_shared.ctx( );
		const auto& prestate = systems::g_prediction.pre( );

		aim_context out{};
		out.velocity = prestate.velocity;
		out.spread = g_shared.get_spread( );
		out.predicted_inaccuracy = g_shared.get_inaccuracy( true );

		g_rage_stage = "prediction simulate";
		systems::g_prediction.simulate( cmd, local, [ & ]
			{
				g_shared.sh( ).snapshot( local.pawn, ctx.weapon_services );

				out.velocity = memory::safe_read<math::vector3>( local.pawn + SCHEMA( "C_BaseEntity", "m_vecAbsVelocity"_hash ) ).value_or( math::vector3{} );
				out.spread = g_shared.get_spread( );
				out.predicted_inaccuracy = g_shared.get_inaccuracy( true );
			} );

		ctx.spread = out.spread;
		ctx.inaccuracy = out.predicted_inaccuracy;

		out.view_angles = systems::g_input.get_view_angles( );
		out.on_ground = ( prestate.flags & cstypes::entity_flags::on_ground ) != 0;
		out.is_scoped = ctx.is_scoped;
		out.weapon_max_speed = ctx.weapon_max_speed;
		out.accurate_threshold = ctx.weapon_max_speed * 0.34f;

		return out;
	}

	bool rage::process_doubletap( systems::input::usercmd* cmd, const systems::local::snapshot& local, bool charge_dt )
	{
		const auto& shared_ctx = g_shared.ctx( );
		const auto& config = settings::g_combat.m_ragebot.get_group( shared_ctx.weapon_type );
		if ( !config.doubletap.value )
		{
			return false;
		}

		const auto base_cmd = cmd->csgo_user_cmd.mutable_base( );
		if ( !base_cmd )
		{
			return false;
		}

		const auto client_tick = base_cmd->client_tick( );
		const auto next_primary = memory::safe_read<int>( shared_ctx.weapon + SCHEMA( "C_BasePlayerWeapon", "m_nNextPrimaryAttackTick"_hash ) ).value_or( 0 );
		const auto tick_base = memory::safe_read<int>( local.controller + SCHEMA( "CBasePlayerController", "m_nTickBase"_hash ) ).value_or( 0 );

		const auto in_reload = memory::safe_read<bool>( shared_ctx.weapon + SCHEMA( "C_CSWeaponBase", "m_bInReload"_hash ) ).value_or( true );
		const auto clip = memory::safe_read<int>( shared_ctx.weapon + SCHEMA( "C_BasePlayerWeapon", "m_iClip1"_hash ) ).value_or( 0 );
		const auto can_attack = client_tick >= next_primary && tick_base >= g_shared.last_shoot_tick( ) + 2 && !in_reload && clip >= 2;

		const auto should_attack = can_attack && charge_dt;

		if ( should_attack )
		{
			if ( const auto subtick_moves = base_cmd->mutable_subtick_moves( ) )
			{
				const auto press1 = systems::g_input.acquire_subtick_step( subtick_moves );
				const auto release1 = systems::g_input.acquire_subtick_step( subtick_moves );

				const auto press2 = systems::g_input.acquire_subtick_step( subtick_moves );
				const auto release2 = systems::g_input.acquire_subtick_step( subtick_moves );

				if ( press1 && release1 && press2 && release2 )
				{
					press1->set_button( cstypes::command_buttons::in_attack );
					press1->set_pressed( true );
					press1->set_when( 0.0f );
					press1->set_analog_forward_delta( 0.0f );
					press1->set_analog_left_delta( 0.0f );

					release1->set_button( cstypes::command_buttons::in_attack );
					release1->set_pressed( false );
					release1->set_when( 0.25f );
					release1->set_analog_forward_delta( 0.0f );
					release1->set_analog_left_delta( 0.0f );

					press2->set_button( cstypes::command_buttons::in_attack );
					press2->set_pressed( true );
					press2->set_when( 0.5f );
					press2->set_analog_forward_delta( 0.0f );
					press2->set_analog_left_delta( 0.0f );

					release2->set_button( cstypes::command_buttons::in_attack );
					release2->set_pressed( false );
					release2->set_when( std::nextafter( 1.0f, 0.0f ) );
					release2->set_analog_forward_delta( 0.0f );
					release2->set_analog_left_delta( 0.0f );

					cmd->buttons.value &= ~cstypes::command_buttons::in_attack;
					cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;
					cmd->buttons.value_scroll &= ~cstypes::command_buttons::in_attack;

					cmd->csgo_user_cmd.set_attack1_start_history_index( 0 );

					return true;
				}
			}
		}

		return false;
	}

	std::optional<rage::stop_prediction> rage::predict_stop( const aim_context& ctx, const math::vector3& current_eye, const systems::local::snapshot& local ) const
	{
		const auto& shared_ctx = g_shared.ctx( );
		const auto& prestate = systems::g_prediction.pre( );
		const auto speed = prestate.networked_velocity.length_2d( );
		const auto will_stop = ctx.on_ground && ( speed > ctx.accurate_threshold || ( ctx.is_scoped && speed > 1.0f ) );

		if ( !will_stop )
		{
			return std::nullopt;
		}

		auto sim_vel = prestate.networked_velocity;
		sim_vel.z = 0.0f;

		const auto sv_friction = CONVAR_VALUE( "sv_friction", 4.0f );
		const auto sv_stopspeed = CONVAR_VALUE( "sv_stopspeed", 80.0f );
		const auto sv_accelerate = CONVAR_VALUE( "sv_accelerate", 5.5f );
		const auto surface_friction = prestate.surface_friction;

		const auto movement_services = memory::safe_read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) ).value_or( 0 );
		const auto max_move_speed = movement_services ? memory::safe_read<float>( movement_services + SCHEMA( "CPlayer_MovementServices", "m_flMaxspeed"_hash ) ).value_or( 250.0f ) : 250.0f;

		for ( auto i = 0; i < 15; ++i )
		{
			const auto sim_speed = sim_vel.length_2d( );
			if ( sim_speed < 1.0f )
			{
				break;
			}

			const auto control = std::fmaxf( sim_speed, sv_stopspeed );
			const auto drop = sv_friction * surface_friction * control * cstypes::tick_interval;
			auto new_speed = std::fmaxf( sim_speed - drop, 0.0f );
			auto accel = sv_accelerate;

			if ( shared_ctx.is_scoped )
			{
				const auto weapon_ratio = std::fminf( 1.0f, shared_ctx.weapon_max_speed / 250.0f );
				const auto scoped_max = std::fmaxf( 250.0f, max_move_speed ) * weapon_ratio * 0.52f;

				if ( new_speed > scoped_max - 5.0f )
				{
					const auto t = 1.0f - std::fmaxf( 0.0f, new_speed - ( scoped_max - 5.0f ) ) / std::fmaxf( 0.01f, 5.0f );
					accel *= std::clamp( t, 0.0f, 1.0f );
				}
			}

			const auto accel_speed = std::fminf( accel * shared_ctx.weapon_max_speed * surface_friction * cstypes::tick_interval, new_speed );
			new_speed = std::fmaxf( new_speed - accel_speed, 0.0f );

			if ( new_speed > 0.0f )
			{
				sim_vel *= ( new_speed / sim_speed );
			}
			else
			{
				sim_vel = {};
				break;
			}
		}

		const auto avg_vel = ( prestate.networked_velocity + sim_vel ) * 0.5f;
		const auto stop_ticks = g_shared.calculate_stop_ticks( prestate.networked_velocity, shared_ctx.weapon_max_speed, local.pawn );
		const auto stop_time = static_cast< float >( stop_ticks ) * cstypes::tick_interval;

		return stop_prediction
		{
			.eye =
			{
				current_eye.x + avg_vel.x * stop_time,
				current_eye.y + avg_vel.y * stop_time,
				current_eye.z
			},
			.inaccuracy = g_shared.get_inaccuracy_at_velocity( local.pawn, sim_vel )
		};
	}

	std::vector<rage::candidate> rage::gather_candidates( const systems::local::snapshot& local, float max_distance_sq ) const
	{
		const auto& shared_ctx = g_shared.ctx( );
		const auto players = systems::g_entities.get_by_type( systems::entities::type::player );
		constexpr auto k_max_candidates = 6u;

		std::vector<candidate> out;
		out.reserve( players.size( ) );

		const auto max_ticks = std::clamp(
			settings::g_combat.m_lagcomp.max_backtrack_ticks.value, 1,
			static_cast< int >( k_max_lagcomp_records ) );

		for ( const auto& p : players )
		{
			if ( !p.ptr || p.ptr == local.controller || !memory::is_valid_address( p.ptr ) )
			{
				continue;
			}

			if ( !memory::safe_read<bool>( p.ptr + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ).value_or( false ) )
			{
				continue;
			}

			const auto pawn_handle = memory::safe_read<std::uint32_t>( p.ptr + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) ).value_or( 0 );
			const auto pawn = systems::g_entities.lookup( pawn_handle );

			if ( !pawn || !memory::is_valid_address( pawn ) || pawn == local.pawn )
			{
				continue;
			}

			const auto team = memory::safe_read<int>( pawn + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) ).value_or( 0 );
			if ( !local.is_this_other_team( team ) )
			{
				continue;
			}

			const auto health = memory::safe_read<int>( pawn + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) ).value_or( 0 );
			if ( health <= 0 )
			{
				continue;
			}

			if ( memory::safe_read<bool>( pawn + SCHEMA( "C_CSPlayerPawn", "m_bGunGameImmunity"_hash ) ).value_or( false ) )
			{
				continue;
			}

			g_rage_stage = "lagcomp snapshot";
			auto copies = g_shared.lc( ).copy_records( pawn, max_ticks );
			if ( copies.empty( ) )
			{
				continue;
			}

			candidate c{};
			c.pawn = pawn;
			c.health = health;
			c.armor = memory::safe_read<int>( pawn + SCHEMA( "C_CSPlayerPawn", "m_ArmorValue"_hash ) ).value_or( 0 );

			c.owned[ 0 ] = std::make_unique<shared::lagcomp::record>( std::move( copies.front( ) ) );
			c.records[ 0 ] = c.owned[ 0 ].get( );
			c.record_count = 1;

			if ( copies.size( ) > 1 )
			{
				c.owned[ 1 ] = std::make_unique<shared::lagcomp::record>( std::move( copies.back( ) ) );
				c.records[ 1 ] = c.owned[ 1 ].get( );
				c.record_count = 2;
			}

			if ( max_distance_sq > 0.0f )
			{
				const auto& origin = systems::g_prediction.pre( ).origin;
				auto closest_sq = FLT_MAX;

				for ( auto i = 0; i < c.record_count; ++i )
				{
					const auto delta = c.records[ i ]->origin - origin;
					closest_sq = std::min( closest_sq, delta.x * delta.x + delta.y * delta.y + delta.z * delta.z );
				}

				if ( closest_sq > max_distance_sq )
				{
					continue;
				}
			}

			if ( shared_ctx.weapon_type >= cstypes::weapon_type::pistol && shared_ctx.weapon_type <= cstypes::weapon_type::lmg )
			{
				const auto& config = settings::g_combat.m_ragebot.get_group( shared_ctx.weapon_type );
				c.min_damage = this->get_min_damage( config, health, config.min_damage_override.value );
			}

			out.push_back( std::move( c ) );
		}

		const auto& origin = systems::g_prediction.pre( ).origin;
		std::sort( out.begin(), out.end(), [ & ]( const candidate& lhs, const candidate& rhs )
			{
				auto closest_sq = [ &origin ]( const candidate& candidate )
				{
					auto distance_sq = FLT_MAX;
					for ( auto i = 0; i < candidate.record_count; ++i )
					{
						if ( !candidate.records[ i ] )
						{
							continue;
						}

						const auto delta = candidate.records[ i ]->origin - origin;
						distance_sq = std::min( distance_sq, delta.length_sqr( ) );
					}
					return distance_sq;
				};

				return closest_sq( lhs ) < closest_sq( rhs );
			} );

		if ( out.size( ) > k_max_candidates )
		{
			out.resize( k_max_candidates );
		}

		return out;
	}

	// -------------------------------------------------------------------------
	// weapon drivers
	// -------------------------------------------------------------------------

	void rage::run_gun( systems::input::usercmd* cmd, const aim_context& ctx, const systems::local::snapshot& local, bool allow_fire )
	{
		if ( !settings::g_combat.m_ragebot.enabled.value )
		{
			return;
		}

		auto& shared_ctx = g_shared.ctx( );
		const auto& config = settings::g_combat.m_ragebot.get_group( shared_ctx.weapon_type );
		const auto autostop_enabled = config.autostop.value;

		g_rage_stage = "gather candidates";
		auto candidates = this->gather_candidates( local );

		{
			std::lock_guard lock( m_debug_mtx );
			m_debug_points.clear( );
		}

		if ( candidates.empty( ) )
		{
			return;
		}

		auto eye_candidates = g_shared.sh( ).get_candidates( );
		if ( eye_candidates.count == 0 )
		{
			eye_candidates.entries[ 0 ].position = g_shared.get_shoot_position( );
			eye_candidates.entries[ 0 ].is_uninterpolated = true;
			eye_candidates.count = 1;
		}

		const auto scan_from_eye_candidates = [ & ]( const math::vector3& eye_offset, float inaccuracy )
		{
			std::vector<scan_hit> hits_out;

			for ( auto i = 0; i < eye_candidates.count; ++i )
			{
				const auto eye = eye_candidates.entries[ i ].position + eye_offset;
				auto hits = this->scan_players( eye, inaccuracy, ctx, candidates, local );
				auto found_direct{ false };

				for ( auto& hit : hits )
				{
					auto source_eye = eye_candidates.entries[ i ];
					source_eye.position = eye;
					hit.source_eye = source_eye;
					found_direct = found_direct || !hit.penetrated;
					hits_out.push_back( std::move( hit ) );
				}

				if ( found_direct )
				{
					break;
				}
			}

			return hits_out;
		};

		const auto finish_doubletap = [ & ]( bool charge_dt )
			{
				if ( config.doubletap.value && shared_ctx.item_def_idx != cstypes::item_definition_index::weapon_r8_revolver )
				{
					return this->process_doubletap( cmd, local, charge_dt );
				}
				return false;
			};

		const auto current_inaccuracy = config.no_spread.value ? g_shared.get_inaccuracy( false ) : ctx.predicted_inaccuracy;
		const auto primary_eye = eye_candidates.entries[ 0 ].position;
		const auto& prestate = systems::g_prediction.pre( );

		const auto duckpeek_active = settings::g_combat.m_duckpeek.enabled.value && ctx.on_ground;
		const auto standing_inaccuracy = config.no_spread.value ? 0.0f : ( duckpeek_active ? this->get_standing_inaccuracy( local, ctx ) : current_inaccuracy );

		const auto origin = prestate.origin;
		const auto current_eye = primary_eye;
		const auto standing_z = origin.z + 64.0625f;
		const auto standing_delta_z = std::clamp( standing_z - current_eye.z, 0.0f, 25.0f );
		const auto offset_z = ( standing_delta_z > 0.01f ) ? standing_delta_z : 18.0f;
		const auto standing_offset = math::vector3{ 0.0f, 0.0f, offset_z };

		g_rage_stage = "scan current";
		auto current_hits = scan_from_eye_candidates( {}, current_inaccuracy );
		g_rage_stage = "scan standing";
		auto standing_hits = duckpeek_active
			? scan_from_eye_candidates( standing_offset, standing_inaccuracy )
			: std::vector<scan_hit>{};

		g_rage_stage = "select target";
		const auto best_current = this->select_best( ctx, current_hits, current_inaccuracy );
		const auto best_standing = duckpeek_active ? this->select_best( ctx, standing_hits, standing_inaccuracy ) : target{};
		const auto best = best_current.valid ? best_current : best_standing;

		if ( settings::g_combat.m_autos.scope.value && shared_ctx.weapon_type == cstypes::weapon_type::sniper && !shared_ctx.is_scoped && best.valid && !( cmd->buttons.value & cstypes::command_buttons::in_second_attack ) )
		{
			cmd->buttons.value |= cstypes::command_buttons::in_second_attack;
			cmd->buttons.value_changed |= cstypes::command_buttons::in_second_attack;
			cmd->buttons.value_scroll |= cstypes::command_buttons::in_second_attack;
		}

		const auto needed_hc = config.hitchance_override.value ? static_cast< float >( config.hitchance_override_value ) / 100.0f : static_cast< float >( config.hitchance ) / 100.0f;

		const auto current_hc = best_current.valid ? best_current.hitchance : 0.0f;
		const auto current_accurate = best_current.valid && current_hc >= needed_hc;
		const auto current_max_acc = g_shared.is_max_accuracy( current_inaccuracy );
		const auto current_force = best_current.valid && ( ctx.on_ground ? ( config.force_shot.value && current_max_acc ) : ( config.force_shot_air.value && current_max_acc ) );
		const auto current_shot_viable = current_accurate || current_force;

		const auto standing_hc = best_standing.valid ? this->evaluate_hitchance( best_standing.hit, ctx, standing_inaccuracy ) : 0.0f;
		const auto standing_accurate = best_standing.valid && standing_hc >= needed_hc;
		const auto standing_max_acc = g_shared.is_max_accuracy( standing_inaccuracy );
		const auto standing_force = best_standing.valid && ( ctx.on_ground ? ( config.force_shot.value && standing_max_acc ) : ( config.force_shot_air.value && standing_max_acc ) );
		const auto standing_shot_viable = standing_accurate || standing_force;

		const auto shot_viable = current_shot_viable || standing_shot_viable;

		if ( autostop_enabled && !shot_viable && this->should_stop_movement( ctx ) )
		{
			const auto stop = this->predict_stop( ctx, primary_eye, local );
			if ( stop )
			{
				const auto future_offset = stop->eye - primary_eye;
				g_rage_stage = "scan planned stop";
				auto planned_hits = scan_from_eye_candidates( future_offset, stop->inaccuracy );
				const auto planned = this->select_best( ctx, planned_hits, stop->inaccuracy );
				this->m_should_stop = planned.valid;
			}
			else
			{
				this->m_should_stop = best.valid;
			}
		}

		if ( duckpeek_active )
		{
			const auto can_kill_or_hit = current_shot_viable || standing_shot_viable;
			if ( can_kill_or_hit && allow_fire )
			{
				this->m_release_duck_for_shot = true;
			}
			else if ( !this->m_duckpeek_reduck )
			{
				this->m_release_duck_for_shot = false;
			}
		}

		if ( !best_current.valid && !best_standing.valid )
		{
			finish_doubletap( false );
			return;
		}

		const auto ready_to_fire = current_shot_viable;

		if ( ready_to_fire && allow_fire )
		{
			g_rage_stage = "doubletap charge";
			const auto subtick_attack = finish_doubletap( true );
			g_rage_stage = "fire gun";
			this->fire_gun( cmd, best_current, !current_accurate && current_force, best_current.hit.source_eye.position, local, subtick_attack );

			if ( duckpeek_active )
			{
				this->m_duckpeek_reduck = true;
				this->m_release_duck_for_shot = false;
			}
		}
		else
		{
			finish_doubletap( false );
		}
	}

	void rage::run_taser( systems::input::usercmd* cmd, const aim_context& ctx, const systems::local::snapshot& local )
	{
		if ( !settings::g_combat.m_zeusbot.enabled )
		{
			return;
		}

		g_rage_stage = "gather candidates";
		auto candidates = this->gather_candidates( local );
		if ( candidates.empty( ) )
		{
			return;
		}

		auto eye_candidates = g_shared.sh( ).get_candidates( );
		if ( eye_candidates.count == 0 )
		{
			eye_candidates.entries[ 0 ].position = g_shared.get_shoot_position( );
			eye_candidates.entries[ 0 ].is_uninterpolated = true;
			eye_candidates.count = 1;
		}

		std::vector<scan_hit> all_hits;

		for ( auto i = 0; i < eye_candidates.count; ++i )
		{
			auto hits = this->scan_taser( eye_candidates.entries[ i ].position, ctx, candidates, local );

			for ( auto& h : hits )
			{
				h.source_eye = eye_candidates.entries[ i ];
				all_hits.push_back( std::move( h ) );
			}
		}

		if ( all_hits.empty( ) )
		{
			return;
		}

		target best{};

		for ( const auto& h : all_hits )
		{
			if ( !best.valid || h.score > best.score )
			{
				best.hit = h;
				best.hitchance = 1.0f;
				best.score = h.score;
				best.valid = true;
			}
		}

		if ( best.valid )
		{
			this->m_zeus_fired = true;
			this->fire_melee( cmd, best, local );
		}
	}

	void rage::run_knife( systems::input::usercmd* cmd, const aim_context& ctx, const systems::local::snapshot& local )
	{
		if ( !settings::g_combat.m_knifebot.enabled )
		{
			return;
		}

		const auto info = this->get_knife_info( local );
		if ( !info.can_slash && !info.can_stab )
		{
			return;
		}

		constexpr auto max_knife_dist_sq = 150.0f * 150.0f;
		g_rage_stage = "gather candidates";
		auto candidates = this->gather_candidates( local, max_knife_dist_sq );
		if ( candidates.empty( ) )
		{
			return;
		}

		auto eye_candidates = g_shared.sh( ).get_candidates( );
		if ( eye_candidates.count == 0 )
		{
			eye_candidates.entries[ 0 ].position = g_shared.get_shoot_position( );
			eye_candidates.entries[ 0 ].is_uninterpolated = true;
			eye_candidates.count = 1;
		}

		std::vector<scan_hit> all_hits;

		for ( auto i = 0; i < eye_candidates.count; ++i )
		{
			auto hits = this->scan_knife( eye_candidates.entries[ i ].position, ctx, info, candidates, local );

			for ( auto& h : hits )
			{
				h.source_eye = eye_candidates.entries[ i ];
				all_hits.push_back( std::move( h ) );
			}
		}

		if ( all_hits.empty( ) )
		{
			return;
		}

		target best{};
		target best_backstab{};

		for ( const auto& h : all_hits )
		{
			auto& dest = h.is_backstab ? best_backstab : best;

			if ( !dest.valid || h.score > dest.score )
			{
				dest.hit = h;
				dest.hitchance = 1.0f;
				dest.score = h.score;
				dest.valid = true;
			}
		}

		auto& chosen = best_backstab.valid ? best_backstab : best;
		if ( !chosen.valid )
		{
			return;
		}

		this->m_knife_attack = static_cast< std::uint8_t >( chosen.hit.attack_type );
		this->fire_melee( cmd, chosen, local );
	}

	void rage::auto_revolver( systems::input::usercmd* cmd, const aim_context& ctx, const systems::local::snapshot& local )
	{
		if ( !settings::g_combat.m_ragebot.enabled.value )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		if ( !g_shared.can_shoot( cmd, local.controller ) )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		if ( settings::g_combat.m_autos.revolver_secondary.value )
		{
			this->m_revolver_cock_ticks = 0;
			if ( cmd->buttons.value & cstypes::command_buttons::in_attack )
			{
				cmd->buttons.value &= ~cstypes::command_buttons::in_attack;
				cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;
				cmd->buttons.value_scroll &= ~cstypes::command_buttons::in_attack;
				cmd->csgo_user_cmd.set_attack1_start_history_index( -1 );
			}
			this->run_gun( cmd, ctx, local, true );
			return;
		}

		if ( !settings::g_combat.m_autos.revolver.value )
		{
			this->m_revolver_cock_ticks = 0;
			return;
		}

		constexpr auto cock_ticks{ 13 };
		if ( this->m_revolver_cock_ticks >= cock_ticks )
		{
			cmd->buttons.value &= ~cstypes::command_buttons::in_attack;
			cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;
			cmd->buttons.value_scroll &= ~cstypes::command_buttons::in_attack;
			cmd->csgo_user_cmd.set_attack1_start_history_index( -1 );
			this->m_revolver_cock_ticks = 0;

			this->run_gun( cmd, ctx, local );
			return;
		}

		this->run_gun( cmd, ctx, local, false );

		cmd->buttons.value |= cstypes::command_buttons::in_attack;
		cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;
		cmd->buttons.value_scroll |= cstypes::command_buttons::in_attack;

		const auto history_index = cmd->csgo_user_cmd.input_history_size( ) - 1;
		if ( history_index >= 0 )
		{
			cmd->csgo_user_cmd.set_attack1_start_history_index( history_index );
		}

		++this->m_revolver_cock_ticks;
	}

	// -------------------------------------------------------------------------
	// scanning
	// -------------------------------------------------------------------------

	std::vector<rage::scan_hit> rage::scan_players( const math::vector3& eye, float inaccuracy, const aim_context& ctx, std::vector<candidate>& candidates, const systems::local::snapshot& local ) const
	{
		// the game trace / entity helpers are not thread safe: everything runs on
		// the game thread, in order, with no worker pool involved.
		std::vector<scan_hit> flat;
		flat.reserve( candidates.size( ) * 8 );

		for ( auto& cand : candidates )
		{
			if ( !cand.pawn || cand.record_count <= 0 )
			{
				continue;
			}

			for ( auto ri = 0; ri < cand.record_count; ++ri )
			{
				auto* record = cand.records[ ri ];
				if ( !record || !record->valid || !record->game_scene_node ||
					!memory::is_valid_address( record->game_scene_node ) )
				{
					continue;
				}

				auto hits = this->scan_player( eye, inaccuracy, ctx, cand, record, local );
				const auto has_direct_hit = std::any_of( hits.begin( ), hits.end( ), [ ]( const scan_hit& hit )
					{
						return !hit.penetrated;
					} );

				for ( auto& h : hits )
				{
					flat.push_back( std::move( h ) );
				}

				if ( has_direct_hit )
				{
					break;
				}
			}
		}

		return flat;
	}

	namespace {

		struct pen_call_ctx
		{
			const shared::penetration* pen{};
			const math::vector3* start{};
			const math::vector3* end{};
			const shared::penetration::run_context* run_ctx{};
			std::uintptr_t local_pawn{};
			int local_team{};
			shared::penetration::result* out{};
		};

		bool pen_call_impl( void* context ) noexcept
		{
			auto* call = static_cast< pen_call_ctx* >( context );
			__try
			{
				return call->pen->run( *call->start, *call->end, *call->run_ctx, call->local_pawn, call->local_team, *call->out );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				// SEH unwinds without running destructors: without this the game-thread
				// transform hook stays in autowall mode pointing at a record that is
				// about to be freed -> use-after-free inside the game's own bullet code.
				g_shared.end_autowall( );
				return false;
			}
		}

		bool guarded_pen_run(
			const shared::penetration& pen,
			const math::vector3& start,
			const math::vector3& end,
			const shared::penetration::run_context& run_ctx,
			std::uintptr_t local_pawn,
			int local_team,
			shared::penetration::result& out ) noexcept
		{
			pen_call_ctx call{ &pen, &start, &end, &run_ctx, local_pawn, local_team, &out };
			return pen_call_impl( &call );
		}

	}

	std::vector<rage::scan_hit> rage::scan_player( const math::vector3& eye, float inaccuracy, const aim_context& ctx, candidate& cand, shared::lagcomp::record* record, const systems::local::snapshot& local ) const
	{
		if ( !cand.pawn || !memory::is_valid_address( cand.pawn ) || !record || !record->valid || cand.health <= 0 )
		{
			return {};
		}

		const auto& shared_ctx = g_shared.ctx( );
		const auto& config = settings::g_combat.m_ragebot.get_group( shared_ctx.weapon_type );

		const auto game_scene_node = memory::safe_read<std::uintptr_t>( cand.pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
		if ( !game_scene_node || !memory::is_valid_address( game_scene_node ) )
		{
			return {};
		}

		g_rage_stage = "scan: hitboxes";
		const auto hitbox_set = systems::g_hitboxes.query( game_scene_node, true );
		if ( hitbox_set.count <= 0 )
		{
			return {};
		}

		const auto skeleton = g_shared.lc( ).get_skeleton( *record );
		const auto pen_ctx = g_shared.pen( ).prepare_target( cand.pawn, record, &hitbox_set );

		const auto force_body = config.body_aim.value;
		const auto baim_lethal = config.baim_if_lethal.value;

		std::array<int, 19> scan_order{};
		auto scan_count{ 0 };

		if ( baim_lethal )
		{
			if ( config.hitboxes.values[ 2 ] )
			{
				scan_order[ scan_count++ ] = 3;
				scan_order[ scan_count++ ] = 2;
			}
			if ( config.hitboxes.values[ 1 ] )
			{
				scan_order[ scan_count++ ] = 4;
				scan_order[ scan_count++ ] = 5;
				scan_order[ scan_count++ ] = 6;
			}
			if ( !force_body && config.hitboxes.values[ 0 ] )
			{
				scan_order[ scan_count++ ] = 0;
			}
		}
		else
		{
			if ( !force_body && config.hitboxes.values[ 0 ] )
			{
				scan_order[ scan_count++ ] = 0;
			}

			if ( config.hitboxes.values[ 1 ] )
			{
				scan_order[ scan_count++ ] = 4;
				scan_order[ scan_count++ ] = 5;
				scan_order[ scan_count++ ] = 6;
			}

			if ( config.hitboxes.values[ 2 ] )
			{
				scan_order[ scan_count++ ] = 3;
				scan_order[ scan_count++ ] = 2;
			}
		}

		if ( config.hitboxes.values[ 3 ] )
		{
			for ( auto idx : { 13, 14, 15, 16, 17, 18 } )
			{
				scan_order[ scan_count++ ] = idx;
			}
		}

		if ( config.hitboxes.values[ 4 ] )
		{
			for ( auto idx : { 7, 8, 9, 10 } )
			{
				scan_order[ scan_count++ ] = idx;
			}
		}

		if ( config.hitboxes.values[ 5 ] )
		{
			for ( auto idx : { 11, 12 } )
			{
				scan_order[ scan_count++ ] = idx;
			}
		}

		if ( scan_count == 0 )
		{
			if ( !force_body )
			{
				scan_order[ scan_count++ ] = 0;
			}

			for ( auto idx : { 4, 5, 6, 3, 2 } )
			{
				scan_order[ scan_count++ ] = idx;
			}
		}

		std::array<const systems::hitboxes::entry*, 19> hb_map{};
		for ( const auto& entry : hitbox_set )
		{
			if ( entry.index >= 0 && entry.index < 19 )
			{
				hb_map[ entry.index ] = &entry;
			}
		}

		struct trace_point
		{
			math::vector3 position;
			int hitbox_index;
			int bone_index;
			systems::hitboxes::entry hitbox;
			bool is_center;
		};

		std::vector<trace_point> points;
		points.reserve( static_cast< std::size_t >( scan_count ) * 5 );

		// collected locally and appended under one lock: the old code took the debug
		// mutex once per multipoint, i.e. ~100 times per record per tick.
		std::vector<debug_point> debug_points;
		if ( config.debug_multipoints.value )
		{
			debug_points.reserve( static_cast< std::size_t >( scan_count ) * 5 );
		}

		g_rage_stage = "scan: points";
		for ( auto idx = 0; idx < scan_count; ++idx )
		{
			const auto hitbox_index = scan_order[ idx ];
			const auto* hb = ( hitbox_index >= 0 && hitbox_index < 19 ) ? hb_map[ hitbox_index ] : nullptr;

			if ( !hb || hb->bone < 0 || hb->bone >= 28 )
			{
				continue;
			}

			const auto& bone = skeleton[ hb->bone ];
			if ( bone.position.length_sqr( ) < 1.0f )
			{
				continue;
			}

			const auto hitbox_center = ( hb->mins + hb->maxs ) * 0.5f;
			const auto center = bone.rotation.rotate_vector( hitbox_center ) + bone.position;

			trace_point cp{};
			cp.position = center;
			cp.hitbox_index = hitbox_index;
			cp.bone_index = hb->bone;
			cp.hitbox = *hb;
			cp.is_center = true;
			points.push_back( cp );

			if ( config.debug_multipoints.value )
			{
				debug_points.push_back( { center, hitbox_index, true } );
			}

			if ( config.pointscale > 0.0f )
			{
				const auto mps = this->generate_multipoints( *hb, center, bone.rotation, config.pointscale, eye, inaccuracy );

				for ( const auto& mp : mps )
				{
					if ( ( center - mp ).length_sqr( ) < 0.01f )
					{
						continue;
					}

					trace_point tp{};
					tp.position = mp;
					tp.hitbox_index = hitbox_index;
					tp.bone_index = hb->bone;
					tp.hitbox = *hb;
					tp.is_center = false;
					points.push_back( tp );

					if ( config.debug_multipoints.value )
					{
						debug_points.push_back( { mp, hitbox_index, false } );
					}
				}
			}
		}

		if ( !debug_points.empty( ) )
		{
			std::lock_guard lock( m_debug_mtx );
			m_debug_points.insert( m_debug_points.end( ), debug_points.begin( ), debug_points.end( ) );
		}

		if ( points.empty( ) )
		{
			return {};
		}

		constexpr auto k_max_points_per_player = 24u;
		if ( points.size( ) > k_max_points_per_player )
		{
			points.resize( k_max_points_per_player );
		}

		std::vector<scan_hit> results;
		results.reserve( static_cast< std::size_t >( scan_count ) * 2 );
		std::array<bool, 19> center_sufficient{};

		for ( const auto& tp : points )
		{
			if ( !tp.is_center && tp.hitbox_index >= 0 && tp.hitbox_index < static_cast< int >( center_sufficient.size( ) ) && center_sufficient[ tp.hitbox_index ] )
			{
				continue;
			}

			const auto aim = math::helpers::calculate_angle( eye, tp.position );
			const auto fov = math::helpers::angle_distance( ctx.view_angles, aim );

			if ( fov > config.max_fov )
			{
				continue;
			}

			g_rage_stage = "scan: penetration";
			shared::penetration::result pen{};
			if ( !guarded_pen_run( g_shared.pen( ), eye, tp.position, pen_ctx, local.pawn, local.team, pen ) )
			{
				continue;
			}

			if ( pen.damage < cand.min_damage )
			{
				if ( tp.is_center && settings::g_misc.m_impacts.console_log.value )
				{
					const auto dist = ( tp.position - eye ).length( );
					logging::console::print(
						xs( "[rage] reject hb {} dmg {:.0f} < min {:.0f} (hp {}, armor {}, helm {}, dist {:.0f}, hg {}, pen {})" ),
						tp.hitbox_index, pen.damage, cand.min_damage, cand.health,
						pen_ctx.target_armor, pen_ctx.has_helmet ? 1 : 0, dist, pen.hitgroup, pen.penetrated ? 1 : 0 );
				}
				continue;
			}

			if ( !tp.is_center && tp.hitbox_index == 0 )
			{
				if ( pen.hitgroup != systems::g_hitboxes.hitgroup_from_hitbox( tp.hitbox_index ) )
				{
					continue;
				}
			}

			if ( tp.is_center && tp.hitbox_index >= 0 && tp.hitbox_index < static_cast< int >( center_sufficient.size( ) ) )
			{
				center_sufficient[ tp.hitbox_index ] = !pen.penetrated || pen.damage >= static_cast< float >( cand.health );
			}

			scan_hit h{};
			h.position = tp.position;
			h.aim_angle = aim;
			h.damage = pen.damage;
			h.fov = fov;
			h.hitbox_index = tp.hitbox_index;
			h.hitgroup = pen.hitgroup;
			h.bone_index = tp.bone_index;
			h.hitbox = tp.hitbox;
			h.is_center = tp.is_center;
			h.penetrated = pen.penetrated;
			h.pawn = cand.pawn;
			h.health = cand.health;
			h.record = record;

			results.push_back( h );
		}

		g_rage_stage = "scan: done";
		return results;
	}

	// -------------------------------------------------------------------------
	// target selection
	// -------------------------------------------------------------------------

	rage::target rage::select_best( const aim_context& aim_ctx, const std::vector<scan_hit>& hits, float eval_inaccuracy ) const
	{
		const auto& config = settings::g_combat.m_ragebot.get_group( g_shared.ctx( ).weapon_type );

		auto hitgroup_priority = [ ]( int hitbox_index ) -> int
			{
				if ( hitbox_index == 0 ) { return 4; }
				if ( hitbox_index >= 1 && hitbox_index <= 6 ) { return 3; }
				if ( hitbox_index >= 13 && hitbox_index <= 18 ) { return 2; }
				if ( hitbox_index >= 7 && hitbox_index <= 12 ) { return 1; }
				return 0;
			};

		struct record_group
		{
			shared::lagcomp::record* record;
			std::vector<int> hit_indices;
		};

		std::vector<record_group> groups;
		groups.reserve( 16 );

		for ( auto i = 0; i < static_cast< int >( hits.size( ) ); ++i )
		{
			auto rec = hits[ i ].record;
			auto found{ false };

			for ( auto& g : groups )
			{
				if ( g.record == rec )
				{
					g.hit_indices.push_back( i );
					found = true;
					break;
				}
			}

			if ( !found )
			{
				record_group g{};
				g.record = rec;
				g.hit_indices.reserve( 16 );
				g.hit_indices.push_back( i );
				groups.push_back( std::move( g ) );
			}
		}

		constexpr auto top_k_per_record{ 8 };

		auto cheap_score = [ & ]( const scan_hit& h ) -> float
			{
				const auto is_body = ( h.hitbox_index >= 1 && h.hitbox_index <= 6 );
				const auto is_lethal = h.damage >= static_cast< float >( h.health );
				auto lethal_bonus = is_lethal ? 100000.0f : 0.0f;
				if ( config.baim_if_lethal.value && is_lethal && is_body )
				{
					lethal_bonus += 50000.0f;
				}
				const auto direct_bonus = h.penetrated ? 0.0f : 5000.0f;
				const auto center_bonus = h.is_center ? 2000.0f : 0.0f;

				return lethal_bonus + direct_bonus + center_bonus + h.damage * 20.0f +
					static_cast< float >( hitgroup_priority( h.hitbox_index ) ) * 10.0f - h.fov;
			};

		for ( auto& group : groups )
		{
			if ( static_cast< int >( group.hit_indices.size( ) ) <= top_k_per_record )
			{
				continue;
			}

			std::partial_sort
			(
				group.hit_indices.begin( ),
				group.hit_indices.begin( ) + top_k_per_record,
				group.hit_indices.end( ),
				[ & ]( int a, int b ) { return cheap_score( hits[ a ] ) > cheap_score( hits[ b ] ); }
			);

			group.hit_indices.resize( top_k_per_record );
		}

		struct evaluated_hit
		{
			int hit_index;
			float hitchance;
			float score;
			math::vector3 adjusted_point;
			math::vector3 adjusted_angle;
		};

		std::vector<evaluated_hit> evaluated;
		evaluated.reserve( hits.size( ) );

		const auto needed_hc = config.hitchance_override.value
			? static_cast< float >( config.hitchance_override_value ) / 100.0f
			: static_cast< float >( config.hitchance ) / 100.0f;

		const auto is_force_shot = aim_ctx.on_ground ? config.force_shot.value : config.force_shot_air.value;
		const auto iterations = is_force_shot ? 3 : 1;
		const auto min_scale = is_force_shot ? 0.6f : 1.0f;

		for ( auto& group : groups )
		{
			if ( !group.record || !group.record->valid )
			{
				continue;
			}

			for ( const auto idx : group.hit_indices )
			{
				const auto& h = hits[ idx ];

				if ( !h.record || !h.record->valid )
				{
					continue;
				}

				if ( h.bone_index < 0 || h.bone_index >= 28 )
				{
					continue;
				}

				const auto& bone = group.record->bones[ h.bone_index ];
				auto adjusted_point = h.position;
				auto adjusted_angle = h.aim_angle;
				float hc = 0.0f;
				const auto hp = static_cast< float >( h.health );

				const auto passes_force = config.no_spread.value || g_shared.force_shot(
					h.source_eye.position,
					adjusted_point,
					adjusted_angle,
					h.hitbox,
					bone,
					eval_inaccuracy,
					aim_ctx.spread,
					iterations,
					min_scale,
					h.damage,
					hp,
					needed_hc,
					&hc
				);

				if ( config.no_spread.value )
				{
					hc = 1.0f;
				}

				const auto can_kill = h.damage >= hp;
				const auto passes_hitchance = config.no_spread.value || passes_force || hc >= needed_hc;
				if ( !passes_hitchance && h.damage >= static_cast< float >( config.min_damage ) && settings::g_misc.m_impacts.console_log.value )
				{
					logging::console::print(
						xs( "[rage] hc-reject hb {} dmg {:.0f} hc {:.0f}% < need {:.0f}%" ),
						h.hitbox_index, h.damage, hc * 100.0f, needed_hc * 100.0f );
				}
				auto score = passes_hitchance ? 1000000.0f : 0.0f;

				const auto is_body = ( h.hitbox_index >= 1 && h.hitbox_index <= 6 );

				if ( can_kill )
				{
					score += 100000.0f + hc * 10000.0f;
					if ( config.baim_if_lethal.value && is_body )
					{
						score += 500000.0f;
					}
				}
				else
				{
					score += h.damage * hc * 100.0f + h.damage * 5.0f;
				}

				score += h.penetrated ? 0.0f : 250.0f;
				score += h.is_center ? 50.0f : 0.0f;
				score += static_cast< float >( hitgroup_priority( h.hitbox_index ) ) * 2.0f;
				score -= h.fov * 0.1f;

				evaluated.push_back( evaluated_hit{ idx, hc, score, adjusted_point, adjusted_angle } );
			}
		}

		target best{};

		for ( const auto& e : evaluated )
		{
			if ( e.hit_index < 0 || e.hit_index >= static_cast< int >( hits.size( ) ) )
			{
				continue;
			}

			const auto& h = hits[ e.hit_index ];

			if ( !h.record || !h.record->valid )
			{
				continue;
			}

			auto is_better = !best.valid || e.score > best.score;
			if ( best.valid && std::fabsf( e.score - best.score ) < 0.01f )
			{
				if ( h.record->tick != best.hit.record->tick )
				{
					is_better = h.record->tick > best.hit.record->tick;
				}
				else if ( h.is_center != best.hit.is_center )
				{
					is_better = h.is_center;
				}
				else
				{
					is_better = h.fov < best.hit.fov;
				}
			}

			if ( is_better )
			{
				best.hit = h;
				best.hit.position = e.adjusted_point;
				best.hit.aim_angle = e.adjusted_angle;
				best.hitchance = e.hitchance;
				best.score = e.score;
				best.valid = true;
			}
		}

		return best;
	}

	float rage::evaluate_hitchance( const scan_hit& hit, const aim_context& ctx, float inaccuracy ) const
	{
		if ( !hit.record || !hit.record->valid || hit.bone_index < 0 || hit.bone_index >= 28 )
		{
			return 0.0f;
		}

		auto point = hit.position;
		auto angle = hit.aim_angle;
		float hc = 0.0f;
		const auto hp = static_cast< float >( hit.health );

		g_shared.hit_chance( hit.source_eye.position, point, angle, hit.hitbox, hit.record->bones[ hit.bone_index ], inaccuracy, ctx.spread, 1.0f, hit.damage, hp, 0.0f, &hc );
		return hc;
	}

	float rage::get_standing_inaccuracy( const systems::local::snapshot& local, const aim_context& ctx ) const
	{
		const auto& prestate = systems::g_prediction.pre( );
		auto velocity = prestate.networked_velocity;
		velocity.z = 0.0f;

		const auto speed = velocity.length_2d( );
		if ( speed > ctx.accurate_threshold )
		{
			return g_shared.get_inaccuracy_at_velocity( local.pawn, velocity );
		}

		const auto& shared_ctx = g_shared.ctx( );
		if ( !shared_ctx.weapon_vdata )
		{
			return ctx.predicted_inaccuracy;
		}

		const auto inaccuracy_stand = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyStand"_hash ) ).value_or( 0.0f );
		return std::max( inaccuracy_stand, g_shared.get_inaccuracy_at_velocity( local.pawn, velocity ) );
	}

	rage::knife_info rage::get_knife_info( const systems::local::snapshot& local ) const
	{
		const auto& shared_ctx = g_shared.ctx( );
		if ( !shared_ctx.weapon || !local.controller )
		{
			return {};
		}

		const auto tick_base = memory::safe_read<int>( local.controller + SCHEMA( "CBasePlayerController", "m_nTickBase"_hash ) ).value_or( 0 );
		const auto next_primary = memory::safe_read<int>( shared_ctx.weapon + SCHEMA( "C_BasePlayerWeapon", "m_nNextPrimaryAttackTick"_hash ) ).value_or( 0 );
		const auto next_secondary = memory::safe_read<int>( shared_ctx.weapon + SCHEMA( "C_BasePlayerWeapon", "m_nNextSecondaryAttackTick"_hash ) ).value_or( 0 );
		const auto last_shot_time = memory::safe_read<float>( shared_ctx.weapon + SCHEMA( "C_CSWeaponBase", "m_fLastShotTime"_hash ) ).value_or( 0.0f );
		const auto cur_time = static_cast< float >( tick_base ) * cstypes::tick_interval;

		return knife_info
		{
			.can_slash = tick_base >= next_primary,
			.can_stab = tick_base >= next_secondary,
			.charged = ( cur_time - last_shot_time ) > 0.4f,
			.armor_ratio = shared_ctx.weapon_vdata
				? memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flArmorRatio"_hash ) ).value_or( 0.5f )
				: 0.5f
		};
	}

	std::vector<rage::scan_hit> rage::scan_taser( const math::vector3& eye, const aim_context& ctx, std::vector<candidate>& candidates, const systems::local::snapshot& local ) const
	{
		const auto& shared_ctx = g_shared.ctx( );
		std::vector<scan_hit> results;

		for ( auto& cand : candidates )
		{
			for ( auto ri = 0; ri < cand.record_count; ++ri )
			{
				auto* record = cand.records[ ri ];
				if ( !record || !record->valid )
				{
					continue;
				}

				const auto game_scene_node = memory::safe_read<std::uintptr_t>( cand.pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
				if ( !game_scene_node )
				{
					continue;
				}

				const auto hitbox_set = systems::g_hitboxes.query( game_scene_node );
				if ( hitbox_set.count <= 0 )
				{
					continue;
				}

				record->apply( );
				const auto skeleton = g_shared.lc( ).get_skeleton( *record );

				for ( auto i = 0; i < hitbox_set.count; ++i )
				{
					const auto& hb = hitbox_set.entries[ i ];

					if ( hb.bone < 0 || hb.bone >= 28 )
					{
						continue;
					}

					const auto& bone = skeleton[ hb.bone ];
					if ( bone.position.length_sqr( ) < 1.0f )
					{
						continue;
					}

					const auto center = bone.rotation.rotate_vector( ( hb.mins + hb.maxs ) * 0.5f ) + bone.position;
					const auto aim = math::helpers::calculate_angle( eye, center );
					const auto fov = math::helpers::angle_distance( ctx.view_angles, aim );

					if ( fov > settings::g_combat.m_zeusbot.max_fov )
					{
						continue;
					}

					math::vector3 forward{};
					math::helpers::angle_vectors_left( aim, &forward );

					const auto trace = this->trace_taser_hit( eye, forward, shared_ctx.range * 0.85f, cand.pawn, local.pawn );
					if ( trace.hit_entity != cand.pawn )
					{
						continue;
					}

					const auto dist = ( center - eye ).length( );
					const auto range_fraction = shared_ctx.range > 0.0f ? dist / shared_ctx.range : 1.0f;

					scan_hit h{};
					h.position = center;
					h.aim_angle = aim;
					h.damage = 500.0f;
					h.score = ( 10000.0f - dist ) * ( range_fraction > 0.92f ? 0.8f : 1.0f );
					h.fov = fov;
					h.hitbox_index = hb.index;
					h.hitgroup = systems::g_hitboxes.hitgroup_from_hitbox( hb.index );
					h.bone_index = hb.bone;
					h.hitbox = hb;
					h.is_center = true;
					h.pawn = cand.pawn;
					h.health = cand.health;
					h.record = record;

					results.push_back( h );
				}

				record->restore( );
			}
		}

		return results;
	}

	std::vector<rage::scan_hit> rage::scan_knife( const math::vector3& eye, const aim_context& ctx, const knife_info& info, std::vector<candidate>& candidates, const systems::local::snapshot& local ) const
	{
		constexpr auto stab_range{ 50.0f };
		constexpr auto slash_range{ 66.0f };

		std::vector<scan_hit> results;

		for ( auto& cand : candidates )
		{
			const auto eye_angles = memory::safe_read<math::vector3>( cand.pawn + SCHEMA( "C_CSPlayerPawn", "m_angEyeAngles"_hash ) ).value_or( math::vector3{} );
			const auto hp = static_cast< float >( cand.health );

			const auto frontal_slash_dmg = this->get_knife_damage( info.charged ? 40.0f : 25.0f, cand.armor, info.armor_ratio );
			const auto frontal_stab_dmg = this->get_knife_damage( 65.0f, cand.armor, info.armor_ratio );
			const auto frontal_can_kill = ( info.can_slash && frontal_slash_dmg >= hp ) || ( info.can_stab && frontal_stab_dmg >= hp );

			for ( auto ri = 0; ri < cand.record_count; ++ri )
			{
				auto* record = cand.records[ ri ];
				if ( !record || !record->valid )
				{
					continue;
				}

				const auto game_scene_node = memory::safe_read<std::uintptr_t>( cand.pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
				if ( !game_scene_node )
				{
					continue;
				}

				const auto hitbox_set = systems::g_hitboxes.query( game_scene_node );
				if ( hitbox_set.count <= 0 )
				{
					continue;
				}

				record->apply( );
				const auto skeleton = g_shared.lc( ).get_skeleton( *record );

				auto backstab{ false };
				{
					const auto delta = record->origin - systems::g_prediction.pre( ).origin;
					const auto dist_2d = std::sqrtf( delta.x * delta.x + delta.y * delta.y );

					if ( dist_2d > 0.001f )
					{
						const auto dir_x = delta.x / dist_2d;
						const auto dir_y = delta.y / dist_2d;

						math::vector3 body_forward{};
						math::helpers::angle_vectors_left( record->rotation, &body_forward );

						math::vector3 eye_forward{};
						math::helpers::angle_vectors_left( eye_angles, &eye_forward );

						backstab = ( dir_x * body_forward.x + dir_y * body_forward.y ) > 0.475f ||
							( dir_x * eye_forward.x + dir_y * eye_forward.y ) > 0.475f;
					}
				}

				const auto wait_for_backstab = backstab && !frontal_can_kill;

				for ( auto i = 0; i < hitbox_set.count; ++i )
				{
					const auto& hb = hitbox_set.entries[ i ];

					if ( hb.bone < 0 || hb.bone >= 28 )
					{
						continue;
					}

					const auto& bone = skeleton[ hb.bone ];
					if ( bone.position.length_sqr( ) < 1.0f )
					{
						continue;
					}

					const auto center = bone.rotation.rotate_vector( ( hb.mins + hb.maxs ) * 0.5f ) + bone.position;
					const auto dist = ( center - eye ).length( );
					const auto max_reach = info.can_slash ? slash_range : stab_range;

					if ( dist > max_reach )
					{
						continue;
					}

					const auto aim = math::helpers::calculate_angle( eye, center );
					const auto fov = math::helpers::angle_distance( ctx.view_angles, aim );

					if ( fov > settings::g_combat.m_knifebot.max_fov )
					{
						continue;
					}

					math::vector3 forward{};
					math::helpers::angle_vectors_left( aim, &forward );

					for ( const auto try_stab : { true, false } )
					{
						if ( try_stab && !info.can_stab )
						{
							continue;
						}

						if ( !try_stab && !info.can_slash )
						{
							continue;
						}

						const auto reach = try_stab ? stab_range : slash_range;
						if ( dist > reach )
						{
							continue;
						}

						const auto raw_dmg = try_stab ? ( backstab ? 180.0f : 65.0f ) : ( backstab ? 90.0f : ( info.charged ? 40.0f : 25.0f ) );
						const auto damage = this->get_knife_damage( raw_dmg, cand.armor, info.armor_ratio );
						const auto can_kill = damage >= hp;

						if ( wait_for_backstab && !can_kill )
						{
							continue;
						}

						const auto trace = this->trace_knife_hit( eye, forward, reach, cand.pawn, local.pawn );
						if ( trace.hit_entity != cand.pawn )
						{
							continue;
						}

						const auto reach_margin = 1.0f - ( dist / reach );

						scan_hit h{};
						h.position = center;
						h.aim_angle = aim;
						h.damage = damage;
						h.score = can_kill ? ( 10000.0f + damage * reach_margin ) : ( damage * 100.0f * reach_margin );
						h.fov = fov;
						h.hitbox_index = hb.index;
						h.hitgroup = systems::g_hitboxes.hitgroup_from_hitbox( hb.index );
						h.bone_index = hb.bone;
						h.hitbox = hb;
						h.is_center = true;
						h.is_backstab = backstab;
						h.attack_type = try_stab ? 1 : 0;
						h.pawn = cand.pawn;
						h.health = cand.health;
						h.record = record;

						results.push_back( h );
						break;
					}
				}

				record->restore( );
			}
		}

		return results;
	}

	// -------------------------------------------------------------------------
	// shooting
	// -------------------------------------------------------------------------

	void rage::fire_gun( systems::input::usercmd* cmd, const target& tgt, bool was_forced, const math::vector3& shoot_eye, const systems::local::snapshot& local, bool subtick_attack )
	{
		if ( !tgt.hit.record || !tgt.hit.record->valid || !cmd )
		{
			return;
		}

		const auto base = cmd->csgo_user_cmd.mutable_base( );
		if ( !base )
		{
			return;
		}

		this->m_firing_this_tick = true;

		const auto tick_base = memory::safe_read<int>( local.controller + SCHEMA( "CBasePlayerController", "m_nTickBase"_hash ) ).value_or( 0 );
		const auto& shared_ctx = g_shared.ctx( );
		const auto& config = settings::g_combat.m_ragebot.get_group( shared_ctx.weapon_type );
		const auto aim_punch = g_shared.get_aim_punch( local.pawn );
		auto aim_angle = config.no_spread.value ? math::helpers::calculate_angle( shoot_eye, tgt.hit.position ) : tgt.hit.aim_angle;

		if ( config.no_spread.value )
		{
			auto stamp_tick = tick_base;
			auto stamp_frac{ 0.0f };

			if ( !tgt.hit.source_eye.is_uninterpolated )
			{
				auto tick_add = [ ]( int t, float f, int tick_delta, float frac_delta )
					{
						f += frac_delta;
						auto carry = static_cast< int >( std::floor( f ) );
						f -= static_cast< float >( carry );
						return std::pair{ t + tick_delta + carry, f };
					};

				std::tie( stamp_tick, stamp_frac ) = tick_add( tgt.hit.source_eye.player_tick, tgt.hit.source_eye.player_frac, tgt.hit.source_eye.lerp_ticks_int, tgt.hit.source_eye.lerp_ticks_frac );
			}

			g_rage_stage = "spread correction";
			const auto corrected = g_shared.find_spread_correction( aim_angle, stamp_tick );
			if ( corrected.x == 0.0f && corrected.y == 0.0f && corrected.z == 0.0f )
			{
				// correction helper had no seed for this tick: still shoot at the target
				// instead of dropping the whole tick silently.
				aim_angle = math::helpers::calculate_angle( shoot_eye, tgt.hit.position );
			}
			else
			{
				aim_angle = corrected;
			}
		}

		g_shared.last_shoot_tick( ) = tick_base;

		if ( settings::g_misc.m_impacts.console_log.value )
		{
			const auto hitgroup_name = systems::g_hitboxes.hitgroup_to_name( tgt.hit.hitgroup );
			const auto bt_delta = g_shared.ctx( ).current_tick - tgt.hit.record->tick;
			logging::console::print(
				xs( "[rage] shot target hp {} for {:.0f} in {} (hc {:.0f}%, bt {}t{})" ),
				tgt.hit.health,
				tgt.hit.damage,
				hitgroup_name,
				tgt.hitchance * 100.0f,
				bt_delta,
				was_forced ? xs( ", forced" ) : "" );
		}

		g_rage_stage = "shot visuals";
		features::misc::g_impacts.on_boom( tgt.hit.pawn, tgt.hit.hitgroup, tgt.hit.damage, tgt.hitchance, shared_ctx.inaccuracy, shared_ctx.spread, aim_angle, shoot_eye, tgt.hit.record->tick, g_shared.lc( ).get_skeleton( *tgt.hit.record ), was_forced );
		features::esp::player::g_chams.os( ).push( tgt.hit.pawn, tgt.hit.record->bones, tgt.hit.record->bone_count );
		const auto record_time = cstypes::tick_fraction::from_value( tgt.hit.record->simulation_time / cstypes::tick_interval );
		const auto history_size = cmd->csgo_user_cmd.input_history_size( );

		for ( auto i = 0; i < history_size; ++i )
		{
			const auto entry = cmd->csgo_user_cmd.mutable_input_history( i );
			if ( !entry )
			{
				continue;
			}

			if ( const auto angles = entry->mutable_view_angles( ) )
			{
				angles->set_x( aim_angle.x - aim_punch.x );
				angles->set_y( aim_angle.y - aim_punch.y );

				if ( config.no_spread.value )
				{
					angles->set_z( aim_angle.z );
				}
			}

			entry->set_render_tick_count( record_time.tick + 1 );
			entry->set_render_tick_fraction( 0.0f );

			if ( !tgt.hit.source_eye.is_uninterpolated )
			{
				auto tick_add = [ ]( int t, float f, int tick_delta, float frac_delta )
					{
						f += frac_delta;
						auto carry = static_cast< int >( std::floor( f ) );
						f -= static_cast< float >( carry );
						return std::pair{ t + tick_delta + carry, f };
					};

				const auto [stamp_tick, stamp_frac] = tick_add( tgt.hit.source_eye.player_tick, tgt.hit.source_eye.player_frac, tgt.hit.source_eye.lerp_ticks_int, tgt.hit.source_eye.lerp_ticks_frac );

				entry->set_player_tick_count( stamp_tick );
				entry->set_player_tick_fraction( stamp_frac );
			}
			else
			{
				entry->set_player_tick_count( tick_base );
			}

			if ( entry->has_sv_interp0( ) )
			{
				const auto interp = entry->mutable_sv_interp0( );
				interp->set_src_tick( -1 );
				interp->set_dst_tick( -1 );
				interp->set_frac( 0.0f );
			}

			if ( entry->has_sv_interp1( ) )
			{
				const auto interp = entry->mutable_sv_interp1( );
				interp->set_src_tick( -1 );
				interp->set_dst_tick( -1 );
				interp->set_frac( 0.0f );
			}

			if ( entry->has_cl_interp( ) )
			{
				const auto interp = entry->mutable_cl_interp( );
				interp->set_frac( 0.0f );
			}
		}

		const auto is_revolver_secondary =
			( shared_ctx.item_def_idx == cstypes::item_definition_index::weapon_r8_revolver ) &&
			settings::g_combat.m_autos.revolver_secondary.value;

		if ( !subtick_attack )
		{
			const auto attack_btn =
				is_revolver_secondary
					? cstypes::command_buttons::in_second_attack
					: cstypes::command_buttons::in_attack;

			cmd->buttons.value |= attack_btn;
			cmd->buttons.value_changed |= attack_btn;
			cmd->buttons.value_scroll |= attack_btn;

			if ( history_size > 0 )
			{
				if ( is_revolver_secondary )
				{
					cmd->csgo_user_cmd.set_attack2_start_history_index( history_size - 1 );
					cmd->csgo_user_cmd.set_attack1_start_history_index( -1 );
				}
				else
				{
					cmd->csgo_user_cmd.set_attack1_start_history_index( history_size - 1 );
				}
			}
		}

		math::vector3 forward{};
		{
			if ( const auto angles = base->viewangles( ) )
			{
				math::helpers::angle_vectors_left( { angles->x( ), angles->y( ), angles->z( ) }, &forward );
			}
		}

		const auto punched_aim = math::vector3{ aim_angle.x - aim_punch.x, aim_angle.y - aim_punch.y, 0.0f };
		const auto facing_away = forward.dot( ( tgt.hit.record->origin - systems::g_prediction.pre( ).networked_origin ).normalized( ) ) < 0.707107f;

		auto command_aim = punched_aim;
		if ( !subtick_attack && facing_away && settings::g_combat.m_antiaim.hide_shots.value )
		{
			command_aim.x = 89.0f;
			command_aim.y = std::remainderf( punched_aim.y + 180.0f, 360.0f );
		}

		write_rage_angles( cmd, command_aim );

		if ( !config.silent.value )
		{
			systems::g_input.set_view_angles( punched_aim );
		}
	}

	void rage::fire_melee( systems::input::usercmd* cmd, const target& tgt, const systems::local::snapshot& local )
	{
		if ( !tgt.hit.record || !tgt.hit.record->valid || !cmd )
		{
			return;
		}

		this->m_firing_this_tick = true;

		const auto base = cmd->csgo_user_cmd.mutable_base( );
		(void)base;
		const auto tick_base = memory::safe_read<int>( local.controller + SCHEMA( "CBasePlayerController", "m_nTickBase"_hash ) ).value_or( 0 );

		g_shared.last_shoot_tick( ) = tick_base;

		const auto record_time = cstypes::tick_fraction::from_value( tgt.hit.record->simulation_time / cstypes::tick_interval );
		const auto history_index = cmd->csgo_user_cmd.input_history_size( ) - 1;
		const auto entry = history_index >= 0 ? cmd->csgo_user_cmd.mutable_input_history( history_index ) : nullptr;

		if ( entry )
		{
			if ( const auto angles = entry->mutable_view_angles( ) )
			{
				angles->set_x( tgt.hit.aim_angle.x );
				angles->set_y( tgt.hit.aim_angle.y );
			}

			entry->set_render_tick_count( record_time.tick + 1 );
			entry->set_render_tick_fraction( 0.0f );

			if ( !tgt.hit.source_eye.is_uninterpolated )
			{
				auto tick_add = [ ]( int t, float f, int tick_delta, float frac_delta )
					{
						f += frac_delta;
						auto carry = static_cast< int >( std::floor( f ) );
						f -= static_cast< float >( carry );
						return std::pair{ t + tick_delta + carry, f };
					};

				const auto [stamp_tick, stamp_frac] = tick_add( tgt.hit.source_eye.player_tick, tgt.hit.source_eye.player_frac, tgt.hit.source_eye.lerp_ticks_int, tgt.hit.source_eye.lerp_ticks_frac );

				entry->set_player_tick_count( stamp_tick );
				entry->set_player_tick_fraction( stamp_frac );
			}

			if ( entry->has_sv_interp0( ) )
			{
				const auto interp = entry->mutable_sv_interp0( );
				interp->set_src_tick( -1 );
				interp->set_dst_tick( -1 );
				interp->set_frac( 0.0f );
			}

			if ( entry->has_sv_interp1( ) )
			{
				const auto interp = entry->mutable_sv_interp1( );
				interp->set_src_tick( -1 );
				interp->set_dst_tick( -1 );
				interp->set_frac( 0.0f );
			}

			if ( entry->has_cl_interp( ) )
			{
				const auto interp = entry->mutable_cl_interp( );
				interp->set_frac( 0.0f );
			}
		}

		const auto is_secondary = tgt.hit.attack_type == 1;
		const auto attack_button = is_secondary
			? cstypes::command_buttons::in_second_attack
			: cstypes::command_buttons::in_attack;

		cmd->buttons.value |= attack_button;
		cmd->buttons.value_changed |= attack_button;
		cmd->buttons.value_scroll |= attack_button;

		if ( history_index >= 0 )
		{
			if ( is_secondary )
			{
				cmd->csgo_user_cmd.set_attack2_start_history_index( history_index );
			}
			else
			{
				cmd->csgo_user_cmd.set_attack1_start_history_index( history_index );
			}
		}

		write_rage_angles( cmd, tgt.hit.aim_angle );
	}

	std::vector<math::vector3> rage::generate_multipoints( const systems::hitboxes::entry& hitbox, const math::vector3& center, const math::quaternion& bone_rot, float pointscale, const math::vector3& shoot_pos, float inaccuracy ) const
	{
		std::vector<math::vector3> out;

		auto scale = std::clamp( pointscale / 100.0f, 0.0f, 1.0f );
		if ( scale <= 0.01f )
		{
			return out;
		}

		const auto hb_mid = ( hitbox.mins + hitbox.maxs ) * 0.5f;
		const auto capsule_a = center + bone_rot.rotate_vector( hitbox.mins - hb_mid );
		const auto capsule_b = center + bone_rot.rotate_vector( hitbox.maxs - hb_mid );

		const auto& config = settings::g_combat.m_ragebot.get_group( g_shared.ctx( ).weapon_type );
		if ( config.dynamic_pointscale.value && hitbox.radius > 0.001f )
		{
			const auto cone = std::max( inaccuracy + g_shared.ctx( ).spread, 0.0f );
			const auto cone_radius = std::tanf( cone ) * ( center - shoot_pos ).length( );
			const auto automatic_scale = std::clamp( 0.9f - cone_radius / hitbox.radius, 0.0f, 1.0f );
			scale = std::min( scale, automatic_scale );

			if ( scale <= 0.01f )
			{
				return out;
			}
		}

		const auto shoot_dir = ( center - shoot_pos ).normalized( );
		const auto ang = math::helpers::vector_to_angle( shoot_dir );

		math::vector3 left{}, up{};
		math::helpers::angle_vectors_left( ang, nullptr, &left, &up );

		const auto right = math::vector3{ -left.x, -left.y, -left.z };

		const auto surface_point = [ & ]( const math::vector3& direction ) -> math::vector3
		{
			const auto dir = direction.normalized( );

			if ( hitbox.radius > 0.001f )
			{
				const auto reach = ( capsule_b - capsule_a ).length( ) + hitbox.radius * 2.0f + 1.0f;
				const auto origin = center + dir * reach;
				const auto delta = dir * ( reach * -2.0f );
				auto fraction{ 1.0f };

				if ( g_shared.ray_vs_capsule( origin, delta, capsule_a, capsule_b, hitbox.radius, fraction ) )
				{
					return origin + delta * fraction;
				}
			}
			else
			{
				auto inverse = bone_rot;
				inverse.x = -inverse.x;
				inverse.y = -inverse.y;
				inverse.z = -inverse.z;
				const auto local_dir = inverse.rotate_vector( dir );
				const auto extents = ( hitbox.maxs - hitbox.mins ) * 0.5f;
				auto distance = 8192.0f;

				if ( std::fabs( local_dir.x ) > 1.0e-6f ) distance = std::min( distance, std::fabs( extents.x / local_dir.x ) );
				if ( std::fabs( local_dir.y ) > 1.0e-6f ) distance = std::min( distance, std::fabs( extents.y / local_dir.y ) );
				if ( std::fabs( local_dir.z ) > 1.0e-6f ) distance = std::min( distance, std::fabs( extents.z / local_dir.z ) );

				if ( distance < 8192.0f )
				{
					return center + dir * distance;
				}
			}

			return center;
		};

		const auto scaled_surface = [ & ]( const math::vector3& direction )
		{
			const auto surface = surface_point( direction );
			return center + ( surface - center ) * scale;
		};

		switch ( hitbox.index )
		{
		case 0:
		{
			out.reserve( 4 );
			out.push_back( scaled_surface( right ) );
			out.push_back( scaled_surface( -right ) );
			out.push_back( scaled_surface( up ) );
			out.push_back( scaled_surface( -up ) );
			break;
		}

		case 2: case 3:
		{
			out.reserve( 2 );
			out.push_back( scaled_surface( right ) );
			out.push_back( scaled_surface( -right ) );
			break;
		}

		case 4: case 5: case 6:
		{
			out.reserve( 3 );
			out.push_back( scaled_surface( right ) );
			out.push_back( scaled_surface( -right ) );
			if ( hitbox.index == 6 )
			{
				out.push_back( scaled_surface( up ) );
			}
			break;
		}

		case 7: case 8: case 9: case 10: case 11: case 12:
		{
			out.reserve( 2 );
			out.push_back( capsule_a );
			out.push_back( capsule_b );
			break;
		}

		case 13: case 14: case 15: case 16: case 17: case 18:
		{
			out.reserve( 1 );
			out.push_back( capsule_b );
			break;
		}

		default:
		{
			out.reserve( 2 );
			out.push_back( scaled_surface( right ) );
			out.push_back( scaled_surface( -right ) );
			break;
		}
		}

		return out;
	}

	bool rage::should_stop_movement( const aim_context& ctx ) const
	{
		const auto& shared_ctx = g_shared.ctx( );
		const auto& prestate = systems::g_prediction.pre( );
		const auto velocity = prestate.networked_velocity;

		if ( !shared_ctx.weapon_vdata )
		{
			return false;
		}

		if ( shared_ctx.weapon_type == cstypes::weapon_type::sniper && !ctx.is_scoped )
		{
			return false;
		}

		if ( ctx.on_ground )
		{
			const auto speed_2d = velocity.length_2d( );
			if ( speed_2d <= 0.1f )
			{
				return false;
			}

			const auto inaccuracy_move = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyMove"_hash ) ).value_or( 0.0f );
			const auto inaccuracy_stand = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyStand"_hash ) ).value_or( 0.0f );

			return speed_2d * inaccuracy_move > inaccuracy_stand;
		}

		if ( shared_ctx.weapon_type != cstypes::weapon_type::sniper )
		{
			return false;
		}

		if ( velocity.z > 140.0f )
		{
			return false;
		}

		const auto sv_gravity = CONVAR_VALUE( "sv_gravity", 800.0f );
		const auto sv_friction = CONVAR_VALUE( "sv_friction", 4.0f );
		const auto sv_stopspeed = CONVAR_VALUE( "sv_stopspeed", 80.0f );

		const auto inac_jump_initial = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyJumpInitial"_hash ) ).value_or( 0.0f );
		const auto inac_jump_apex = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyJumpApex"_hash ) ).value_or( 0.0f );
		const auto shootable_threshold = inac_jump_apex + 0.001f;
		const auto early_threshold = inac_jump_initial * 0.55f + inac_jump_apex * 0.45f;
		const auto air_inaccuracy = g_shared.get_air_inaccuracy( velocity.z, inac_jump_initial, inac_jump_apex );

		if ( air_inaccuracy <= shootable_threshold || air_inaccuracy <= early_threshold )
		{
			return true;
		}

		auto sim_vz = velocity.z;
		auto ticks_to_shootable{ 0 };

		for ( auto i = 1; i <= 32; ++i )
		{
			sim_vz -= sv_gravity * cstypes::tick_interval;

			if ( g_shared.get_air_inaccuracy( sim_vz, inac_jump_initial, inac_jump_apex ) <= shootable_threshold )
			{
				ticks_to_shootable = i;
				break;
			}
		}

		if ( ticks_to_shootable == 0 )
		{
			return false;
		}

		const auto speed_2d = velocity.length_2d( );
		const auto max_speed = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flMaxSpeed"_hash ) ).value_or( 250.0f );
		const auto accurate_threshold = max_speed * 0.34f;

		if ( speed_2d <= accurate_threshold )
		{
			return true;
		}

		auto sim_speed = speed_2d;
		auto ticks_to_stop{ 32 };

		for ( auto i = 1; i <= 32; ++i )
		{
			const auto drop = std::fmaxf( sim_speed, sv_stopspeed ) * sv_friction * cstypes::tick_interval;
			sim_speed -= drop;

			if ( sim_speed <= accurate_threshold )
			{
				ticks_to_stop = i;
				break;
			}
		}

		return ticks_to_shootable <= ticks_to_stop + 2;
	}

	float rage::get_min_damage( const settings::combat::ragebot::weapon_group& config, int target_health, bool override_active ) const
	{
		if ( override_active )
		{
			return static_cast< float >( config.min_damage_override_value );
		}

		const auto base = static_cast< float >( config.min_damage );
		const auto hp = static_cast< float >( target_health );
		if ( base > hp )
		{
			return hp;
		}

		return base;
	}

	float rage::get_knife_damage( float raw, int armor, float armor_ratio ) const
	{
		if ( armor <= 0 )
		{
			return raw;
		}

		const auto ratio = armor_ratio * 0.5f;
		auto damage_to_health = raw * ratio;
		const auto damage_to_armor = ( raw - damage_to_health ) * 0.5f;

		if ( damage_to_armor > static_cast< float >( armor ) )
		{
			damage_to_health = raw - static_cast< float >( armor ) * 2.0f;
		}

		return std::max( 0.0f, std::floorf( damage_to_health ) );
	}

	systems::tracing::result rage::trace_taser_hit( const math::vector3& origin, const math::vector3& forward, float range, std::uintptr_t target_pawn, std::uintptr_t local_pawn ) const
	{
		const auto end = origin + forward * range;
		const int filter_extras[ ]{ 0, 15 };

		for ( const auto extra : filter_extras )
		{
			const auto filter = extra == 0 ? systems::g_tracing.make_filter( local_pawn, 0x001c1003, 4 ) : systems::g_tracing.make_filter( local_pawn, 0x001c1003, 4, 15 );
			auto result = systems::g_tracing.trace( origin, end, filter );

			if ( ( result.fraction < 1.0f || result.all_solid ) && result.hit_entity == target_pawn )
			{
				return result;
			}

			for ( auto radius = 2.0f; radius <= 4.0f; radius += 2.0f )
			{
				const auto sweep_end = end - forward * radius;
				result = systems::g_tracing.trace_sphere( origin, sweep_end, radius, filter );

				if ( ( result.fraction < 1.0f || result.all_solid ) && result.hit_entity == target_pawn )
				{
					return result;
				}
			}
		}

		systems::tracing::result miss{};
		miss.fraction = 1.0f;
		miss.hit_entity = 0;
		return miss;
	}

	systems::tracing::result rage::trace_knife_hit( const math::vector3& origin, const math::vector3& forward, float reach, std::uintptr_t target_pawn, std::uintptr_t local_pawn ) const
	{
		const auto end = origin + forward * reach;
		const auto knife_filter = systems::g_tracing.make_filter( local_pawn, 0x0c3001, 4 );
		auto result = systems::g_tracing.trace( origin, end, knife_filter );

		if ( ( result.fraction < 1.0f || result.all_solid ) && result.hit_entity == target_pawn )
		{
			return result;
		}

		const auto weapon_filter = systems::g_tracing.make_filter( local_pawn, 0x0c3001, 4, 15 );
		result = systems::g_tracing.trace( origin, end, weapon_filter );

		if ( ( result.fraction < 1.0f || result.all_solid ) && result.hit_entity == target_pawn )
		{
			return result;
		}

		for ( auto radius = 14.0f; radius > 0.0f; radius -= 3.0f )
		{
			const auto sweep_end = end - forward * radius;
			result = systems::g_tracing.trace_sphere( origin, sweep_end, radius, weapon_filter );

			if ( ( result.fraction < 1.0f || result.all_solid ) && result.hit_entity == target_pawn )
			{
				return result;
			}
		}

		result.fraction = 1.0f;
		result.hit_entity = 0;
		return result;
	}

	// -------------------------------------------------------------------------
	// penetration crosshair
	// -------------------------------------------------------------------------

	void rage::update_penetration_crosshair( const systems::local::snapshot& local )
	{
		const auto& cfg = settings::g_combat.m_penetration_crosshair;
		const auto& ctx = g_shared.ctx( );

		if ( !cfg.enabled.value || !ctx.valid || !local.is_alive || local.team < 2
			|| !local.pawn || !ctx.weapon
			|| ctx.weapon_type < cstypes::weapon_type::pistol || ctx.weapon_type > cstypes::weapon_type::lmg )
		{
			this->m_penetration_crosshair_state.store( penetration_crosshair_state::unavailable, std::memory_order_relaxed );
			return;
		}

		const auto eye_pos = g_shared.get_eye_position( local.pawn );
		auto view_angles = systems::g_input.get_view_angles( );
		const auto aim_punch = g_shared.get_aim_punch( local.pawn );
		view_angles.x += aim_punch.x;
		view_angles.y += aim_punch.y;

		math::vector3 forward{};
		math::helpers::angle_vectors_left( view_angles, &forward );

		auto pen_damage{ 0.0f };
		const auto can_pen = g_shared.pen( ).can( eye_pos, forward, pen_damage, local );
		this->m_penetration_crosshair_state.store(
			can_pen ? penetration_crosshair_state::penetrable : penetration_crosshair_state::blocked,
			std::memory_order_relaxed );
	}

	void rage::draw_penetration_crosshair( xdraw::draw_list& draw_list ) const
	{
		const auto& cfg = settings::g_combat.m_penetration_crosshair;
		if ( !cfg.enabled.value )
		{
			return;
		}

		const auto state = this->m_penetration_crosshair_state.load( std::memory_order_relaxed );
		const auto local = systems::g_local.get( );
		if ( state == penetration_crosshair_state::unavailable || !local.is_alive || systems::g_local.is_in_cinematic( ) )
		{
			return;
		}

		const auto can_pen = state == penetration_crosshair_state::penetrable;

		const auto& fill = can_pen ? cfg.can_penetrate_fill : cfg.blocked_fill;
		const auto& outline = can_pen ? cfg.can_penetrate_outline : cfg.blocked_outline;
		const auto [ screen_w, screen_h ] = xdraw::viewport_size( );
		const auto cx = std::floorf( static_cast< float >( screen_w ) * 0.5f );
		const auto cy = std::floorf( static_cast< float >( screen_h ) * 0.5f );
		constexpr auto half_size{ 3.0f };
		constexpr auto outline_size{ 1.0f };

		if ( cfg.glow )
		{
			auto& glow = xdraw::get_glow( );
			const auto glow_a = static_cast< std::uint8_t >( static_cast< float >( outline.value.a ) * cfg.glow_strength );
			const auto glow_col = xdraw::color{ outline.value.r, outline.value.g, outline.value.b, glow_a };

			glow.rect_filled( cx - half_size - outline_size, cy - half_size - outline_size,
				( half_size + outline_size ) * 2.0f, ( half_size + outline_size ) * 2.0f, glow_col );
		}

		draw_list.rect_filled( cx - half_size - outline_size, cy - half_size - outline_size,
			( half_size + outline_size ) * 2.0f, ( half_size + outline_size ) * 2.0f, outline );
		draw_list.rect_filled( cx - half_size, cy - half_size, half_size * 2.0f, half_size * 2.0f, fill );
	}

	// -------------------------------------------------------------------------
	// peek visualization
	// -------------------------------------------------------------------------

	void rage::update_peek_viz( const systems::local::snapshot& local ) const
	{
		const auto& config = settings::g_combat.m_ragebot.get_group( g_shared.ctx( ).weapon_type );
		const auto eye = g_shared.get_eye_position( local.pawn );
		const auto needed_hc = config.hitchance_override.value
			? static_cast< float >( config.hitchance_override_value ) / 100.0f
			: static_cast< float >( config.hitchance ) / 100.0f;
		const auto min_dmg = this->get_min_damage( config, 100, config.min_damage_override.value );

		const auto& shared_ctx = g_shared.ctx( );
		auto inacc = shared_ctx.inaccuracy;
		const auto spread = shared_ctx.spread;
		if ( shared_ctx.weapon_vdata )
		{
			const auto stand = memory::safe_read<float>( shared_ctx.weapon_vdata + SCHEMA( "CCSWeaponBaseVData", "m_flInaccuracyStand"_hash ) ).value_or( 0.0f );
			if ( stand > 0.0f && stand < inacc )
			{
				inacc = stand;
			}
		}

		const auto steps = std::clamp( config.peek_steps.value, 4, 8 );
		(void)steps;
		const auto radius = std::max( 8.0f, config.peek_radius.value );

		g_rage_stage = "peek: candidates";
		auto candidates = this->gather_candidates( local );
		if ( candidates.empty( ) )
		{
			std::lock_guard lock( m_peek_mtx );
			m_peek_shapes.clear( );
			return;
		}

		std::sort( candidates.begin( ), candidates.end( ), [ & ]( const candidate& a, const candidate& b )
		{
			const auto da = a.record_count > 0 && a.records[ 0 ] ? ( a.records[ 0 ]->origin - eye ).length_sqr( ) : FLT_MAX;
			const auto db = b.record_count > 0 && b.records[ 0 ] ? ( b.records[ 0 ]->origin - eye ).length_sqr( ) : FLT_MAX;
			return da < db;
		} );
		if ( candidates.size( ) > 3 )
		{
			candidates.resize( 3 );
		}

		std::vector<peek_shape> all_shapes{};
		for ( const auto& cand : candidates )
		{
			shared::lagcomp::record* rec{};
			for ( auto ri = 0; ri < cand.record_count; ++ri )
			{
				if ( cand.records[ ri ] && cand.records[ ri ]->valid )
				{
					rec = cand.records[ ri ];
					break;
				}
			}
			if ( !rec )
			{
				continue;
			}

			auto target_dir = rec->origin - eye;
			target_dir.z = 0.0f;
			if ( target_dir.length_sqr( ) < 1.0f )
			{
				target_dir = { 1.0f, 0.0f, 0.0f };
			}
			target_dir = target_dir.normalized( );
			const math::vector3 side{ -target_dir.y, target_dir.x, 0.0f };

			const auto peek_distance = std::min( radius, 32.0f );
			const math::vector3 offsets[]{
				side * peek_distance,
				side * -peek_distance,
				target_dir * peek_distance,
				( side + target_dir ).normalized( ) * peek_distance
			};
			std::array<math::vector3, 5> sample_eyes{ eye };
			for ( auto i = 0; i < 4; ++i )
			{
				sample_eyes[ i + 1 ] = eye + offsets[ i ];
			}

			g_rage_stage = "peek: scan";
			const auto hitboxes = systems::g_hitboxes.query( rec->game_scene_node );
			const auto pen_ctx = g_shared.pen( ).prepare_target( cand.pawn, rec, &hitboxes );
			const auto skeleton = g_shared.lc( ).get_skeleton( *rec );
			const auto hp = static_cast< float >( cand.health );

			struct best_hitbox
			{
				float damage{};
				bool lethal{};
				systems::hitboxes::entry hitbox{};
				systems::bones::data bone{};
				bool found{};
			};
			std::array<best_hitbox, 20> best{};

			for ( std::size_t eye_index = 0; eye_index < sample_eyes.size( ); ++eye_index )
			{
				const auto& sample_eye = sample_eyes[ eye_index ];
				const auto current_eye = eye_index == 0;
				for ( const auto& hb : hitboxes )
				{
					if ( hb.index < 0 || hb.index >= static_cast< int >( best.size( ) ) || hb.bone < 0 || hb.bone >= 27 )
					{
						continue;
					}
					const auto& bone = skeleton[ hb.bone ];
					if ( bone.position.length_sqr( ) < 1.0f )
					{
						continue;
					}
					const auto center = bone.rotation.rotate_vector( ( hb.mins + hb.maxs ) * 0.5f ) + bone.position;
					shared::penetration::result damage{};
					if ( !guarded_pen_run( g_shared.pen( ), sample_eye, center, pen_ctx, local.pawn, local.team, damage ) || damage.damage < min_dmg )
					{
						continue;
					}

					auto point = center;
					auto angle = math::helpers::calculate_angle( sample_eye, center );
					float hitchance{};
					const auto required_hitchance = current_eye ? needed_hc : needed_hc * 0.5f;
					if ( !g_shared.hit_chance( sample_eye, point, angle, hb, bone, inacc, spread, 1.0f, damage.damage, hp, required_hitchance, &hitchance ) )
					{
						continue;
					}

					auto& slot = best[ hb.index ];
					if ( damage.damage > slot.damage )
					{
						slot = { damage.damage, damage.damage >= hp, hb, bone, true };
					}
				}
			}

			for ( const auto& hit : best )
			{
				if ( hit.found )
				{
					all_shapes.push_back( { cand.pawn, hit.hitbox, hit.bone, hit.damage, hit.lethal } );
				}
			}
		}

		std::lock_guard lock( m_peek_mtx );
		m_peek_shapes = std::move( all_shapes );
	}

}

