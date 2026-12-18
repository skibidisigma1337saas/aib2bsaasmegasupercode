#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>

#include <features/movement/locomotion.hpp>
#include <features/movement/edge_sim.hpp>
#include <game/game_addresses.hpp>

namespace features::movement {

	namespace {

		using body_t = edgebug_sim::body;
		using world_t = edgebug_sim::world;
		using input_t = edgebug_sim::input;
		using tick_result_t = edgebug_sim::tick_result;

		constexpr float k_stand_height = 72.0f;
		constexpr float k_crouch_height = 54.0f;
		constexpr int k_max_ahead = 128;
		constexpr int k_margin = 4;
		constexpr int k_max_path = k_max_ahead + k_margin;
		constexpr int k_trace_budget = 1200;
		constexpr float k_floor_tol = 1.0f;
		constexpr float k_steps[] = { 0.0625f, 0.125f, 0.25f, 0.5f, 1.0f };
		constexpr float k_front_steps[] = { 1.0f, 2.0f, 3.0f, 4.0f, 6.0f, 8.0f, 10.0f, 13.0f };
		constexpr int k_bisect = 9;
		constexpr int k_rim = 6;
		constexpr float k_hold_error = 0.5f;

		struct combo_t
		{
			int f, l;
			const char* name;
		};
		constexpr combo_t k_combos[ 9 ] = {
			{  0,  0, "none" },
			{  1,  0, "forward" },
			{  1,  1, "forward-left" },
			{  0,  1, "left" },
			{ -1,  1, "back-left" },
			{ -1,  0, "back" },
			{ -1, -1, "back-right" },
			{  0, -1, "right" },
			{  1, -1, "forward-right" }
		};
		constexpr int k_none = 0;

		inline float normalize_yaw( float angle )
		{
			while ( angle > 180.0f ) angle -= 360.0f;
			while ( angle < -180.0f ) angle += 360.0f;
			return angle;
		}

		inline math::vector3 combo_direction( int i, float view_yaw, float turn = 0.0f )
		{
			constexpr float deg2rad = 0.017453292519943295f;
			const float y = ( view_yaw + turn ) * deg2rad;
			const float cy = std::cos( y ), sy = std::sin( y );
			const float f = static_cast< float >( k_combos[ i ].f );
			const float l = static_cast< float >( k_combos[ i ].l );
			math::vector3 d{ f * cy - l * sy, f * sy + l * cy, 0.0f };
			const float len = std::sqrt( d.x * d.x + d.y * d.y );
			return len > 0.0f ? d * ( 1.0f / len ) : d;
		}

		struct choice_t
		{
			bool change = false;
			int change_tick = 0;
			float change_at = 0.0f;
			int dir = k_none;
			float amount = 0.0f;
			bool front = false;
			bool user = false;
		};

		enum class out_t { edgebug, landed, past, other };
		struct result_t
		{
			out_t out = out_t::other;
			int at = -1;
			float z = 0.0f;
			int up = -1;
		};

		inline input_t input_for( const choice_t& ch, int k, bool crouch0, const world_t& w, float view_yaw, float yaw_rate )
		{
			input_t in{};
			in.duck = ( ch.change && k >= ch.change_tick ) ? !crouch0 : crouch0;
			in.duck_at = ( ch.change && k == ch.change_tick ) ? ch.change_at : 0.0f;
			if ( ch.dir != k_none && ch.amount > 0.0f )
			{
				const float a = ch.front ? std::min( 1.0f, ch.amount - static_cast< float >( k ) ) : ch.amount;
				if ( a > 0.0f )
				{
					in.wish = combo_direction( ch.dir, view_yaw, ch.user ? yaw_rate * static_cast< float >( k ) : 0.0f ) * w.max_speed;
					in.wish_until = a >= 0.999f ? 1.0f : a;
				}
			}
			return in;
		}

		inline result_t follow( const body_t& b0, bool crouch0, const world_t& w, const edgebug_sim::trace_fn& trace, const choice_t& ch, int horizon, bool have_floor, float floor_z, float view_yaw, float yaw_rate, bool strict, math::vector3* path = nullptr, bool exact = false )
		{
			static const edgebug_sim::trace_fn open_air = []( const math::vector3&, const math::vector3& to, const math::vector3&, const math::vector3&, systems::tracing::result& out ) {
				out = systems::tracing::result{};
				out.end_pos = to;
				out.fraction = 1.0f;
				out.all_solid = false;
				return true;
			};

			world_t wf = w;
			wf.floor_known = have_floor;
			wf.floor_z = floor_z;
			body_t b = b0;
			bool in_air = false;
			math::vector3 chord_from{};
			int up = -1;

			const auto done = [&]( out_t o, int at, float z ) {
				result_t res{ o, at, z, up };
				return res;
			};

			for ( int k = 0; k < horizon; ++k )
			{
				const bool high = have_floor && !exact && b.origin.z > floor_z + 12.0f + 2.0f * std::fabs( b.velocity.z ) * w.dt;
				if ( high && !in_air )
				{
					in_air = true;
					chord_from = b.origin;
				}
				else if ( !high && in_air )
				{
					in_air = false;
					const math::vector3 lo{ b0.mins.x - 3.0f, b0.mins.y - 3.0f, b0.mins.z - 3.0f };
					const math::vector3 hi{ b0.maxs.x + 3.0f, b0.maxs.y + 3.0f, w.stand_height + 3.0f };
					systems::tracing::result t{};
					if ( !trace( chord_from, b.origin, lo, hi, t ) || t.all_solid || t.fraction < 1.0f )
						return follow( b0, crouch0, w, trace, ch, horizon, have_floor, floor_z, view_yaw, yaw_rate, strict, path, true );
				}

				const auto in = input_for( ch, k, crouch0, w, view_yaw, yaw_rate );
				const auto r = edgebug_sim::tick( b, wf, high ? open_air : trace, in );
				if ( path )
					path[ k ] = b.origin;

				if ( up < 0 && r.touched_up )
					up = k;

				if ( r.stuck )
					return done( out_t::other, k, b.origin.z );
				if ( edgebug_sim::caught( r, b, w, strict ) )
					return done( out_t::edgebug, k, b.origin.z );
				if ( r.on_ground )
				{
					if ( !have_floor || ( b.origin.z > floor_z - k_floor_tol && b.origin.z < floor_z + 2.5f ) )
						return done( out_t::landed, k, b.origin.z );
					return done( b.origin.z < floor_z ? out_t::past : out_t::other, k, b.origin.z );
				}
				if ( have_floor && b.origin.z < floor_z - k_floor_tol )
					return done( out_t::past, k, b.origin.z );
			}
			return done( out_t::other, horizon, b.origin.z );
		}

		struct plan_state_t
		{
			bool valid = false;
			std::int64_t start = -1;
			bool crouch0 = false;
			choice_t ch{};
			std::int64_t eb_tick = -1;
			float floor_z = 0.0f;
			math::vector3 path[ k_max_path ]{};
			int path_len = 0;
		};

		struct hold_state_t
		{
			bool on = false;
			std::int64_t start = -1, until = -1;
			bool crouch0 = false;
			choice_t ch{};
		};

		struct failed_state_t
		{
			std::int64_t tick = -1;
			math::vector3 path[ k_max_ahead ]{};
			int n = 0;
		};

		struct replay_state_t
		{
			std::int64_t tick = -1;
			input_t in{};
			choice_t ch{};
			bool duck_held = false;
			bool lock = false;
			bool fired = false;
		};

		struct sent_state_t
		{
			std::int64_t tick = -1;
			input_t in{};
		};

		struct lock_state_t
		{
			bool on = false;
			float yaw = 0.0f, pitch = 0.0f;
		};

		static plan_state_t g_plan{};
		static hold_state_t g_hold{};
		static failed_state_t g_failed{};
		static replay_state_t g_replay{};
		static sent_state_t g_sent[ 8 ]{};
		static lock_state_t g_lock{};
		static std::int64_t g_nothing_tick = -1;
		static std::int64_t g_acted_tick = -1;
		static float g_acted_vz = 0.0f;
		static math::vector3 g_acted_origin{}, g_acted_vel{}, g_acted_pred{};
		static std::int64_t g_judged_tick = -1;
		static math::vector3 g_seen_origin{}, g_seen_vel{};
		static std::int64_t g_seen_tick = -1;

		inline bool same_pos( const math::vector3& a, const math::vector3& b )
		{
			return a.x == b.x && a.y == b.y && a.z == b.z;
		}

		inline void reset_edgebug_states( )
		{
			g_acted_tick = -1;
			g_judged_tick = -1;
			g_seen_tick = -1;
			g_plan.valid = false;
			g_hold.on = false;
			g_failed.tick = -1;
			g_nothing_tick = -1;
			g_replay.tick = -1;
			g_lock.on = false;
			for ( auto& s : g_sent )
				s.tick = -1;
		}

		inline void strip_subtick_analog( proto::repeated_ptr_field<proto::subtick_move_step>* moves )
		{
			if ( !moves || !moves->m_rep ) return;
			const int n = moves->m_current_size;
			for ( int i = 0; i < n; ++i )
			{
				auto* step = proto::impl_ptr<proto::subtick_move_step>( moves->m_rep->elements[ i ] );
				if ( !step ) continue;
				step->m_has_bits.clear( 0x8u );
				step->m_has_bits.clear( 0x10u );
				step->m_analog_forward_delta = 0.0f;
				step->m_analog_left_delta = 0.0f;
			}
		}

		inline void strip_subtick_angles( proto::repeated_ptr_field<proto::subtick_move_step>* moves )
		{
			if ( !moves || !moves->m_rep ) return;
			const int n = moves->m_current_size;
			for ( int i = 0; i < n; ++i )
			{
				auto* step = proto::impl_ptr<proto::subtick_move_step>( moves->m_rep->elements[ i ] );
				if ( !step ) continue;
				step->m_has_bits.clear( 0x20u );
				step->m_has_bits.clear( 0x40u );
				step->m_pitch_delta = 0.0f;
				step->m_yaw_delta = 0.0f;
			}
		}

		inline bool write_input( systems::input::usercmd* cmd, const input_t& in, const choice_t& plan_ch, bool duck_held, float last_fwd, float last_left, float plan_yaw = 0.0f, bool rebase = false )
		{
			const auto base = cmd->csgo_user_cmd.mutable_base( );
			if ( !base ) return false;

			const auto moves = base->mutable_subtick_moves( );
			if ( moves && moves->m_current_size > 0 )
			{
				systems::g_input.subtick_replace( moves, nullptr, 0 );
			}

			if ( in.duck != duck_held )
			{
				if ( !systems::g_input.subtick_add_button( moves, cstypes::command_buttons::in_duck, in.duck, std::clamp( in.duck_at, 0.0f, 0.99f ) ) )
				{
					return false;
				}
			}

			if ( in.duck )
				cmd->buttons.value |= cstypes::command_buttons::in_duck;
			else
				cmd->buttons.value &= ~cstypes::command_buttons::in_duck;

			cmd->buttons.value &= ~cstypes::command_buttons::in_jump;
			cmd->buttons.value_scroll &= ~cstypes::command_buttons::in_jump;

			const bool pushing = plan_ch.dir != k_none && plan_ch.amount > 0.0f;
			const float kf = pushing ? static_cast< float >( k_combos[ plan_ch.dir ].f ) : 0.0f;
			const float kl = pushing ? static_cast< float >( k_combos[ plan_ch.dir ].l ) : 0.0f;

			cmd->buttons.value &= ~( cstypes::command_buttons::in_forward | cstypes::command_buttons::in_back | cstypes::command_buttons::in_moveleft | cstypes::command_buttons::in_moveright );

			float cmd_fwd = kf;
			float cmd_left = kl;
			if ( rebase && pushing )
			{
				const auto w = combo_direction( plan_ch.dir, plan_yaw );
				const float ry = ( base->viewangles( ) ? base->viewangles( )->y( ) : systems::g_input.get_view_angles( ).y ) * 0.017453292519943295f;
				const float cy = std::cos( ry ), sy = std::sin( ry );
				cmd_fwd = w.x * cy + w.y * sy;
				cmd_left = -w.x * sy + w.y * cy;
			}

			if ( !pushing || in.wish_until >= 1.0f )
			{
				base->set_forwardmove( cmd_fwd );
				base->set_leftmove( cmd_left );

				if ( kf > 0.01f ) cmd->buttons.value |= cstypes::command_buttons::in_forward;
				else if ( kf < -0.01f ) cmd->buttons.value |= cstypes::command_buttons::in_back;
				if ( kl > 0.01f ) cmd->buttons.value |= cstypes::command_buttons::in_moveleft;
				else if ( kl < -0.01f ) cmd->buttons.value |= cstypes::command_buttons::in_moveright;

				if ( moves )
				{
					strip_subtick_analog( moves );
					const float df = cmd_fwd - last_fwd;
					const float dl = cmd_left - last_left;
					if ( df != 0.0f || dl != 0.0f )
					{
						systems::g_input.subtick_add_analog( moves, 0.0f, df, dl );
					}
				}
			}
			else
			{
				base->set_forwardmove( 0.0f );
				base->set_leftmove( 0.0f );

				if ( moves )
				{
					strip_subtick_analog( moves );
					const float df = cmd_fwd - last_fwd;
					const float dl = cmd_left - last_left;
					if ( df != 0.0f || dl != 0.0f )
					{
						systems::g_input.subtick_add_analog( moves, 0.0f, df, dl );
					}
					systems::g_input.subtick_add_analog( moves, in.wish_until, -cmd_fwd, -cmd_left );
				}
			}
			return true;
		}

		inline void write_lock( systems::input::usercmd* cmd, float lock_yaw, float lock_pitch )
		{
			const auto base = cmd->csgo_user_cmd.mutable_base( );
			if ( base )
			{
				if ( auto* moves = base->mutable_subtick_moves( ) )
				{
					strip_subtick_angles( moves );
				}
				if ( auto* va = base->mutable_viewangles( ) )
				{
					va->set_y( lock_yaw );
					va->set_x( lock_pitch );
				}
			}
			systems::g_input.set_view_angles( math::vector3{ lock_pitch, lock_yaw, 0.0f } );
		}

	}

	void edgebug::reset( )
	{
		this->m_active_this_tick = false;
		this->m_approaching = false;
		this->m_notified = false;
		this->m_route.valid = false;
		this->m_visual.has = false;
		this->m_camera_lock_active = false;
		reset_edgebug_states( );
	}

	void edgebug::on_create_move( systems::input::usercmd* cmd )
	{
		this->m_active_this_tick = false;
		this->m_approaching = false;

		if ( !settings::g_movement.edgebug.value )
		{
			this->m_notified = false;
			this->m_route.valid = false;
			this->m_visual.has = false;
			this->m_camera_lock_active = false;
			reset_edgebug_states( );
			return;
		}

		if ( features::movement::g_jumpbug.preparing( ) || features::movement::g_jumpbug.active_this_tick( ) )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.is_valid( ) || !local.pawn )
		{
			return;
		}

		const auto move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
		if ( move_type == cstypes::move_type::ladder || move_type == cstypes::move_type::noclip )
		{
			g_plan.valid = false;
			g_hold.on = false;
			return;
		}

		const auto& prestate = systems::g_prediction.pre( );
		const bool s_on_ground = ( prestate.flags & cstypes::entity_flags::on_ground ) != 0;

		const auto base = cmd->csgo_user_cmd.mutable_base( );

		std::int64_t tick = base ? base->client_tick( ) : 0;
		if ( tick <= 0 && addresses::globals::global_vars )
		{
			if ( const auto gv = memory::read<std::uintptr_t>( addresses::globals::global_vars ) )
				tick = memory::read<int>( gv + 0x44 );
		}

		const auto vel0 = prestate.networked_velocity;
		const auto origin0 = prestate.networked_origin;

		const int g_ahead = std::clamp( settings::g_movement.edgebug_ticks.value, 8, k_max_ahead );
		const bool g_strict = settings::g_movement.edgebug_only_velocity.value;
		const int budget = std::max( k_trace_budget, g_ahead * 16 );

		float g_view_yaw = ( base && base->viewangles( ) ) ? base->viewangles( )->y( ) : systems::g_input.get_view_angles( ).y;
		float cur_pitch = ( base && base->viewangles( ) ) ? base->viewangles( )->x( ) : systems::g_input.get_view_angles( ).x;

		static float last_yaw = 0.0f;
		static std::int64_t last_yaw_tick = -1;
		float g_yaw_rate = ( last_yaw_tick == tick - 1 ) ? std::clamp( normalize_yaw( g_view_yaw - last_yaw ), -12.0f, 12.0f ) : 0.0f;
		last_yaw = g_view_yaw;
		last_yaw_tick = tick;

		const bool lock = settings::g_movement.edgebug_lock_camera.value || settings::g_movement.edgebug_free_yaw.value;
		if ( lock )
		{
			g_yaw_rate = 0.0f;
			if ( g_lock.on )
				g_view_yaw = g_lock.yaw;
		}

		bool holding = false;
		struct release_guard {
			bool& h;
			~release_guard( ) {
				if ( !h ) g_lock.on = false;
			}
		} rel{ holding };

		if ( g_seen_tick < 0 || !same_pos( origin0, g_seen_origin ) || !same_pos( vel0, g_seen_vel ) || tick < g_seen_tick )
		{
			g_seen_origin = origin0;
			g_seen_vel = vel0;
			g_seen_tick = tick;
		}
		const std::int64_t behind = tick - g_seen_tick;

		const bool fresh = !same_pos( origin0, g_acted_origin ) || !same_pos( vel0, g_acted_vel );
		if ( g_acted_tick >= 0 && tick > g_acted_tick && g_judged_tick != g_acted_tick && ( ( fresh && behind == 0 ) || tick > g_acted_tick + 4 ) )
		{
			g_judged_tick = g_acted_tick;
			const bool hit = !s_on_ground && ( g_strict ? vel0.z > g_acted_vz * 0.5f && vel0.z > -40.0f : vel0.z > g_acted_vz );
			if ( hit && !this->m_notified )
			{
				this->m_notified = true;

				static unsigned long long last_hit_ms = 0;
				static int combo = 0;
				const auto now_ms = GetTickCount64( );
				combo = ( now_ms - last_hit_ms <= 5000 ) ? combo + 1 : 1;
				last_hit_ms = now_ms;

				const auto accent = rendering::hud_accent( );
				std::string msg;
				const char* label = "estra";
				for ( auto i = 0u; i < 5; ++i )
				{
					const auto t = static_cast< float >( i ) / 4.0f;
					const auto r = static_cast< std::uint8_t >( 255 + ( static_cast< int >( accent.r ) - 255 ) * t );
					const auto g = static_cast< std::uint8_t >( 255 + ( static_cast< int >( accent.g ) - 255 ) * t );
					const auto b = static_cast< std::uint8_t >( 255 + ( static_cast< int >( accent.b ) - 255 ) * t );
					char tag[ 64 ];
					std::snprintf( tag, sizeof( tag ), "<font color='#%02X%02X%02X'>%c</font>", r, g, b, label[ i ] );
					msg += tag;
				}
				msg += "<font color='#FFFFFF'> | edgebugged";
				if ( combo > 1 )
					msg += " x" + std::to_string( combo );
				msg += "</font>";
				logging::chat::print_html( msg.c_str( ) );
			}
			else if ( !hit && !s_on_ground && tick == g_acted_tick + 1 )
			{

				static std::int64_t last_miss_log = -100;
				if ( tick - last_miss_log > 64 )
				{
					last_miss_log = tick;
					logging::chat::print_fmt( xs( "[edgebug diag] miss: vz {:+.2f} -> {:+.2f} (acted {:+.2f}, strict {}, dt {})" ),
						g_acted_vz, vel0.z, g_acted_vz, g_strict, static_cast< std::int64_t >( tick - g_acted_tick ) );
				}
			}
		}

		if ( s_on_ground )
		{
			this->m_notified = false;
			this->m_visual.has = false;
			g_plan.valid = false;
			g_hold.on = false;
			g_failed.tick = -1;
			return;
		}

		if ( !s_on_ground && vel0.z <= 0.0f && ( g_plan.valid || g_hold.on ) )
		{
			this->m_approaching = true;
			cmd->buttons.value &= ~cstypes::command_buttons::in_jump;
			cmd->buttons.value_scroll &= ~cstypes::command_buttons::in_jump;
		}

		if ( g_hold.on && tick > g_hold.until )
			g_hold.on = false;

		if ( !g_plan.valid && g_nothing_tick == tick && behind == 0 )
			return;

		const auto movement_services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
		if ( !movement_services )
			return;

		const auto collision = local.pawn + SCHEMA( "C_BaseModelEntity", "m_Collision"_hash );
		const auto mins = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMins"_hash ) );
		const auto maxs = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMaxs"_hash ) );

		const float max_speed = memory::read<float>( movement_services + SCHEMA( "CPlayer_MovementServices", "m_flMaxspeed"_hash ) );
		const float eff_max_speed = max_speed > 1.0f ? max_speed : 250.0f;

		if ( g_replay.tick == tick && behind == 0 )
		{
			if ( !write_input( cmd, g_replay.in, g_replay.ch, g_replay.duck_held, prestate.last_movement_impulses.x, prestate.last_movement_impulses.y, g_lock.yaw, settings::g_movement.edgebug_free_yaw.value && !settings::g_movement.edgebug_lock_camera.value ) )
				return;
			if ( g_replay.lock && g_lock.on )
			{
				holding = true;
				if ( settings::g_movement.edgebug_lock_camera.value )
					write_lock( cmd, g_lock.yaw, g_lock.pitch );
			}
			this->m_active_this_tick = true;
			this->m_approaching = ( g_replay.fired == false );
			return;
		}

		if ( !g_plan.valid && !g_hold.on && g_failed.tick >= 0 && behind == 0 )
		{
			const std::int64_t k = tick - g_failed.tick;
			if ( k >= 1 && k <= g_failed.n && ( origin0 - g_failed.path[ k - 1 ] ).length( ) < 0.05f )
				return;
			g_failed.tick = -1;
		}

		if ( behind > 2 )
			return;

		auto trace_mask{ 0ull };
		{
			const auto attr = collision + SCHEMA( "CCollisionProperty", "m_collisionAttribute"_hash );
			trace_mask = memory::read<std::uint64_t>( attr + SCHEMA( "VPhysicsCollisionAttribute_t", "m_nInteractsWith"_hash ) );
			if ( !trace_mask )
				trace_mask = memory::read<std::uint64_t>( local.pawn + 0xd50 );

			const auto flags = memory::read<std::uint32_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_fFlags"_hash ) );
			if ( flags & 0x10 )
				trace_mask |= 0x20;
		}
		const auto filter = systems::g_tracing.make_player_movement_filter( local.pawn, trace_mask, 11 );
		int traces = 0;
		const edgebug_sim::trace_fn trace = [&]( const math::vector3& from, const math::vector3& to, const math::vector3& tr_mins, const math::vector3& tr_maxs, systems::tracing::result& out ) -> bool {
			if ( ++traces > budget ) return false;
			const systems::tracing::bbox_collision bbox{ tr_mins, tr_maxs };
			out = systems::g_tracing.trace_player_bbox( from, to, bbox, filter, movement_services );
			if ( !std::isfinite( out.fraction ) || out.fraction < -0.01f || out.fraction > 1.01f )
				return false;
			if ( out.fraction < 1.0f )
			{
				const float n2 = out.normal.dot( out.normal );
				if ( !( n2 > 0.8f && n2 < 1.2f ) )
					return false;
			}
			return true;
		};

		world_t w;
		const auto sv_grav = CONVAR( "sv_gravity" );
		const auto sv_stand = CONVAR( "sv_standable_normal" );
		const auto sv_airacc = CONVAR( "sv_airaccelerate" );
		const auto sv_aircap = CONVAR( "sv_air_max_wishspeed" );
		const auto sv_tbd = CONVAR( "sv_timebetweenducks" );

		const float grav_scale = memory::read<float>( local.pawn + SCHEMA( "C_BaseEntity", "m_flGravityScale"_hash ) );
		w.gravity = ( grav_scale > 0.0f ? grav_scale : 1.0f ) * ( sv_grav ? sv_grav->get<float>( ) : 800.0f );
		w.standable_normal = sv_stand ? sv_stand->get<float>( ) : 0.7f;
		w.stand_height = k_stand_height;
		w.crouch_height = k_crouch_height;
		w.air_accelerate = sv_airacc ? sv_airacc->get<float>( ) : 12.0f;
		w.air_cap = sv_aircap ? sv_aircap->get<float>( ) : 30.0f;
		w.max_speed = eff_max_speed;
		w.time_between_ducks = sv_tbd ? sv_tbd->get<float>( ) : 0.4f;

		body_t now;
		now.origin = origin0;
		now.velocity = vel0;
		now.mins = mins;
		now.maxs = maxs;
		const bool desires_duck = memory::read<bool>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_bDesiresDuck"_hash ) );
		now.crouched = maxs.z < k_stand_height - 1.0f;
		now.duck_held = desires_duck;
		now.duck_speed = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flDuckSpeed"_hash ) );
		now.last_duck_time = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flLastDuckTime"_hash ) );
		now.time = static_cast< float >( tick - behind ) * w.dt;

		for ( std::int64_t k = 0; k < behind; ++k )
		{
			const std::int64_t t = tick - behind + k;
			const auto& sent = g_sent[ t & 7 ];
			input_t in{};
			if ( sent.tick == t )
				in = sent.in;
			else
				in.duck = desires_duck;
			const auto r = edgebug_sim::tick( now, w, trace, in );
			if ( r.stuck || r.on_ground || r.touched_floor || edgebug_sim::fall_slowed( r, now ) )
				return;
		}

		choice_t plan_ch;
		result_t plan_res;
		bool crouch0 = now.crouched;
		bool found = false, kept = false, have_floor = false;
		float floor_z = 0.0f;
		math::vector3 path[ k_max_path ];
		int horizon = g_ahead, contact = -1;

		const auto eval = [&]( const choice_t& ch ) {
			return follow( now, crouch0, w, trace, ch, horizon, have_floor, floor_z, g_view_yaw, g_yaw_rate, g_strict, path );
		};
		const auto take = [&]( const choice_t& ch, const result_t& r ) {
			plan_ch = ch;
			plan_res = r;
			found = true;
		};

		const bool keys_ok = now.velocity.length_2d( ) > 30.0f;
		float dots[ 9 ] = {};
		int order[ 8 ] = {}, n_order = 0;
		{
			const float hs = now.velocity.length_2d( );
			const math::vector3 back = hs > 1.0f ? math::vector3{ -now.velocity.x / hs, -now.velocity.y / hs, 0.0f } : math::vector3{};
			int idx[ 8 ];
			for ( int i = 1; i <= 8; ++i )
			{
				const auto d = combo_direction( i, g_view_yaw );
				dots[ i ] = d.x * back.x + d.y * back.y;
				idx[ i - 1 ] = i;
			}
			std::sort( idx, idx + 8, [&]( int a, int b ) { return dots[ a ] > dots[ b ]; } );
			order[ n_order++ ] = idx[ 0 ];
			if ( dots[ idx[ 1 ] ] > 0.5f )
				order[ n_order++ ] = idx[ 1 ];
			for ( int i = 0; i < 8 && n_order < 6; ++i )
				if ( std::fabs( dots[ idx[ i ] ] ) < 0.45f )
					order[ n_order++ ] = idx[ i ];
			for ( int i = 7; i >= 0 && n_order < 8; --i )
				if ( dots[ idx[ i ] ] < -0.3f )
					order[ n_order++ ] = idx[ i ];
		}
		const int brake_combo = order[ 0 ];
		int user_combo = k_none;
		{
			int f = 0, l = 0;
			if ( cmd->buttons.value & cstypes::command_buttons::in_forward ) f += 1;
			if ( cmd->buttons.value & cstypes::command_buttons::in_back ) f -= 1;
			if ( cmd->buttons.value & cstypes::command_buttons::in_moveleft ) l += 1;
			if ( cmd->buttons.value & cstypes::command_buttons::in_moveright ) l -= 1;
			if ( f == 0 && base )
			{
				if ( base->forwardmove( ) > 0.5f ) f = 1;
				else if ( base->forwardmove( ) < -0.5f ) f = -1;
			}
			if ( l == 0 && base )
			{
				if ( base->leftmove( ) > 0.5f ) l = 1;
				else if ( base->leftmove( ) < -0.5f ) l = -1;
			}
			for ( int i = 1; i <= 8; ++i )
				if ( k_combos[ i ].f == f && k_combos[ i ].l == l )
					user_combo = i;
		}

		const auto center = [&]( ) {
			if ( !keys_ok || plan_ch.user || traces > budget - 150 )
				return;
			choice_t ch = plan_ch;
			if ( ch.dir == k_none )
			{
				ch.dir = brake_combo;
				ch.amount = 0.0f;
				ch.front = false;
			}
			const float k0 = ch.amount;
			const float bottom = ch.front ? std::max( 0.0f, k0 - 1.5f ) : 0.0f, top = ch.front ? k0 + 1.5f : 1.0f;
			float x = bottom, y = k0, lo = k0;
			if ( k0 > bottom )
			{
				ch.amount = bottom;
				if ( eval( ch ).out == out_t::edgebug )
				{
					lo = bottom;
				}
				else
				{
					for ( int i = 0; i < k_rim; ++i )
					{
						ch.amount = ( x + y ) * 0.5f;
						( eval( ch ).out == out_t::edgebug ? y : x ) = ch.amount;
					}
					lo = y;
				}
			}
			else
			{
				lo = bottom;
			}
			x = k0;
			y = top;
			ch.amount = top;
			float hi = top;
			if ( eval( ch ).out != out_t::edgebug )
			{
				for ( int i = 0; i < k_rim; ++i )
				{
					ch.amount = ( x + y ) * 0.5f;
					( eval( ch ).out == out_t::edgebug ? x : y ) = ch.amount;
				}
				hi = x;
			}
			ch.amount = ( lo + hi ) * 0.5f;
			if ( std::fabs( ch.amount - k0 ) < 0.004f || ( plan_ch.dir == k_none && hi < 0.01f ) )
				return;
			const auto r = eval( ch );
			if ( r.out == out_t::edgebug )
				take( ch, r );
		};

		if ( g_plan.valid && tick > g_plan.start && tick <= g_plan.eb_tick )
		{
			const int e = static_cast< int >( tick - g_plan.start );
			choice_t ch = g_plan.ch;
			ch.change_tick -= e;
			if ( ch.front )
				ch.amount = std::max( 0.0f, ch.amount - static_cast< float >( e ) );
			const float err = e - 1 < g_plan.path_len ? ( now.origin - g_plan.path[ e - 1 ] ).length( ) : 0.0f;
			crouch0 = g_plan.crouch0;
			floor_z = g_plan.floor_z;
			have_floor = true;
			contact = static_cast< int >( g_plan.eb_tick - tick );
			horizon = std::min( k_max_path, contact + k_margin );

			const auto r = ch.user && ch.dir != user_combo ? result_t{} : eval( ch );
			if ( r.out == out_t::edgebug )
			{
				take( ch, r );
				kept = true;
				if ( err > 0.02f || contact <= 6 || ( e & 3 ) == 0 )
					center( );
			}
			else
			{
				if ( err < k_hold_error && !ch.user )
					g_hold = hold_state_t{ true, g_plan.start, g_plan.eb_tick, g_plan.crouch0, g_plan.ch };
				crouch0 = now.crouched;
				have_floor = false;
			}
			g_plan.valid = false;
		}

		const auto nothing = [&]( ) {
			if ( g_hold.on )
			{
				const int e = static_cast< int >( tick - g_hold.start );
				choice_t ch = g_hold.ch;
				ch.change_tick -= e;
				if ( ch.front )
					ch.amount = std::max( 0.0f, ch.amount - static_cast< float >( e ) );
				const auto in = input_for( ch, 0, g_hold.crouch0, w, g_view_yaw, g_yaw_rate );
				if ( write_input( cmd, in, ch, now.duck_held, prestate.last_movement_impulses.x, prestate.last_movement_impulses.y, g_lock.yaw, settings::g_movement.edgebug_free_yaw.value && !settings::g_movement.edgebug_lock_camera.value ) )
				{
					g_sent[ tick & 7 ] = sent_state_t{ tick, in };
					g_replay = replay_state_t{ tick, in, ch, now.duck_held, false, false };
					this->m_active_this_tick = true;
					this->m_approaching = true;
					return;
				}
			}
			if ( behind == 0 )
				g_nothing_tick = tick;
		};

		if ( !found )
		{
			const choice_t keep{};
			horizon = g_ahead;
			contact = -1;
			const auto plain = eval( keep );
			float plain_z[ k_max_ahead ];
			math::vector3 plain_path[ k_max_ahead ];
			for ( int k = 0; k < g_ahead; ++k )
			{
				plain_z[ k ] = path[ k ].z;
				plain_path[ k ] = path[ k ];
			}
			bool fell_past = false;
			if ( plain.out == out_t::edgebug )
			{
				floor_z = plain.z;
				contact = plain.at;
				have_floor = true;
			}
			else if ( plain.out == out_t::landed || ( plain.out == out_t::other && plain.at >= g_ahead ) )
			{
				const int path_n = plain.out == out_t::landed ? plain.at + 1 : g_ahead;
				const float end_z = path[ path_n - 1 ].z;
				float best = -1e9f;
				for ( int k = 0; k < path_n - 1; k += 2 )
				{
					systems::tracing::result d{};
					const math::vector3 below{ path[ k ].x, path[ k ].y, path[ k ].z - 160.0f };
					if ( trace( path[ k ], below, now.mins, now.maxs, d ) && !d.all_solid && d.fraction < 1.0f && d.normal.z >= w.standable_normal &&
						d.end_pos.z > end_z + 2.5f && d.end_pos.z > best )
						best = d.end_pos.z;
				}
				if ( best > -1e8f )
				{
					floor_z = best;
					have_floor = fell_past = true;
					for ( int k = 0; k < path_n; ++k )
						if ( plain_z[ k ] < floor_z ) {
							contact = k;
							break;
						}
				}
				else if ( plain.out == out_t::landed )
				{
					floor_z = plain.z;
					systems::tracing::result d{};
					const math::vector3 at = path[ plain.at ], below{ at.x, at.y, at.z - 4.0f };
					if ( trace( at, below, now.mins, now.maxs, d ) && !d.all_solid && d.fraction < 1.0f )
						floor_z = d.end_pos.z;
					contact = plain.at;
					have_floor = true;
				}
			}

			if ( !have_floor || contact < 0 )
			{
				const int last = plain.up >= 0 ? plain.up : g_ahead - 1;
				int first = 0;
				if ( !now.crouched )
				{
					first = -1;
					for ( int k = 0; k <= last; ++k )
					{
						body_t probe = now;
						probe.duck_speed = std::max( 0.0f, probe.duck_speed - ( probe.duck_held ? 0.0f : edgebug_sim::duck_speed_change ) );
						if ( edgebug_sim::crouch_ready( probe, w, now.time + static_cast< float >( k ) * w.dt ) )
						{
							first = k;
							break;
						}
					}
				}
				if ( first >= 0 )
				{
					horizon = plain.up >= 0 ? std::min( k_max_path, plain.up + k_margin ) : g_ahead;
					const int at[ 4 ] = { first, plain.up - 2, plain.up - 1, plain.up };
					for ( int i = 0; i < ( plain.up >= 0 ? 4 : 1 ) && !found && traces <= budget; ++i )
					{
						if ( at[ i ] < first || ( i > 0 && at[ i ] == at[ i - 1 ] ) || ( i > 1 && at[ i ] <= at[ 0 ] ) )
							continue;
						const choice_t ch{ true, at[ i ], 0.0f, k_none, 0.0f };
						const auto r = eval( ch );
						if ( r.out == out_t::edgebug )
						{
							take( ch, r );
							floor_z = r.z;
							contact = r.at;
							have_floor = true;
						}
					}
				}
				if ( !found )
				{
					nothing( );
					return;
				}
			}

			horizon = std::min( k_max_path, contact + k_margin );
			if ( found )
			{
			}
			else if ( plain.out == out_t::edgebug )
			{
				take( keep, plain );
				center( );
			}
			else
			{
				const auto r_plain = fell_past ? result_t{ out_t::past, contact, floor_z } : plain;
				choice_t bases[ 3 ] = { keep, keep, keep };
				result_t base_res[ 3 ] = { r_plain, {}, {} };
				int nb = 1;
				if ( now.crouched )
				{
					int late = -1;
					for ( int k = 0; k < contact && k < g_ahead; ++k )
						if ( ( k == 0 ? now.origin.z : plain_z[ k - 1 ] ) > floor_z + 9.5f )
							late = k;
					if ( late > 0 )
						bases[ nb++ ] = choice_t{ true, late, 0.0f, k_none, 0.0f };
					if ( late >= 0 )
						bases[ nb++ ] = choice_t{ true, 0, 0.0f, k_none, 0.0f };
				}
				else
				{
					int first = -1;
					for ( int k = 0; k < contact; ++k )
					{
						body_t probe = now;
						probe.duck_speed = std::max( 0.0f, probe.duck_speed - ( probe.duck_held ? 0.0f : edgebug_sim::duck_speed_change ) );
						if ( edgebug_sim::crouch_ready( probe, w, now.time + static_cast< float >( k ) * w.dt ) )
						{
							first = k;
							break;
						}
					}
					if ( first >= 0 )
					{
						const int late = std::max( first, contact - 2 );
						bases[ nb++ ] = choice_t{ true, late, 0.0f, k_none, 0.0f };
						if ( late != first )
							bases[ nb++ ] = choice_t{ true, first, 0.0f, k_none, 0.0f };
					}
				}

				if ( user_combo != k_none )
				{
					for ( int i = 0; i < nb && !found; ++i )
					{
						choice_t ch = bases[ i ];
						ch.dir = user_combo;
						ch.amount = 1.0f;
						ch.user = true;
						const auto r = eval( ch );
						if ( r.out == out_t::edgebug )
							take( ch, r );
					}
				}

				for ( int i = 1; i < nb && !found; ++i )
				{
					base_res[ i ] = eval( bases[ i ] );
					if ( base_res[ i ].out == out_t::edgebug )
					{
						take( bases[ i ], base_res[ i ] );
						center( );
					}
				}

				const auto boundary = [&]( const choice_t& base, int dir, const result_t& r0, bool front ) {
					if ( r0.out != out_t::past && r0.out != out_t::landed )
						return false;
					float lo = 0.0f;
					const float* steps = front ? k_front_steps : k_steps;
					const int n_steps = front ? static_cast< int >( sizeof( k_front_steps ) / sizeof( float ) ) : static_cast< int >( sizeof( k_steps ) / sizeof( float ) );
					for ( int si = 0; si < n_steps; ++si )
					{
						const float k = steps[ si ];
						if ( traces > budget || ( front && k > static_cast< float >( contact + 1 ) ) )
							break;
						choice_t ch = base;
						ch.dir = dir;
						ch.amount = k;
						ch.front = front;
						const auto r = eval( ch );
						if ( r.out == out_t::edgebug )
						{
							take( ch, r );
							center( );
							return true;
						}
						if ( r.out == out_t::other )
							return false;
						if ( r.out != r0.out )
						{
							float a = lo, b = k;
							for ( int i = 0; i < k_bisect && traces <= budget; ++i )
							{
								ch.amount = ( a + b ) * 0.5f;
								const auto m = eval( ch );
								if ( m.out == out_t::edgebug )
								{
									take( ch, m );
									center( );
									return true;
								}
								if ( m.out == out_t::other )
									return false;
								( m.out == r0.out ? a : b ) = ch.amount;
							}
							return false;
						}
						lo = k;
					}
					return false;
				};

				if ( keys_ok )
				{
					for ( int o = 0; o < n_order && !found; ++o )
						for ( const bool front : { false, true } )
							for ( int i = 0; i < nb && !found; ++i )
								boundary( bases[ i ], order[ o ], base_res[ i ], front );
				}

				if ( !found && traces <= budget && behind == 0 && !g_hold.on )
				{
					g_failed.tick = tick;
					g_failed.n = std::min( contact + 1, g_ahead );
					for ( int k = 0; k < g_failed.n; ++k )
						g_failed.path[ k ] = plain_path[ k ];
				}
			}
		}

		if ( !found )
		{
			nothing( );
			return;
		}

		g_hold.on = false;
		follow( now, crouch0, w, trace, plan_ch, horizon, have_floor, floor_z, g_view_yaw, g_yaw_rate, g_strict, path );

		const auto in = input_for( plan_ch, 0, crouch0, w, g_view_yaw, g_yaw_rate );
		if ( !write_input( cmd, in, plan_ch, now.duck_held, prestate.last_movement_impulses.x, prestate.last_movement_impulses.y, g_view_yaw, settings::g_movement.edgebug_free_yaw.value && !settings::g_movement.edgebug_lock_camera.value ) )
			return;

		g_sent[ tick & 7 ] = sent_state_t{ tick, in };
		if ( lock )
		{
			if ( !g_lock.on )
				g_lock = lock_state_t{ true, g_view_yaw, cur_pitch };
			holding = true;
			if ( settings::g_movement.edgebug_lock_camera.value )
				write_lock( cmd, g_lock.yaw, g_lock.pitch );
		}

		g_replay = replay_state_t{ tick, in, plan_ch, now.duck_held, lock, plan_res.at == 0 };

		this->m_visual.has = true;
		const int n_pts = std::min( plan_res.at + 1, static_cast< int >( visual::k_max_path ) - 1 );
		this->m_visual.path_count = n_pts + 1;
		this->m_visual.path[ 0 ] = origin0;
		for ( int k = 0; k < n_pts; ++k )
			this->m_visual.path[ k + 1 ] = path[ k ];
		this->m_visual.edge = path[ std::max( 0, plan_res.at ) ];
		this->m_visual.edge_tick = plan_res.at;

		const std::int64_t eb_tick = tick + plan_res.at;
		g_plan.valid = plan_res.at > 0;
		g_plan.start = tick;
		g_plan.crouch0 = crouch0;
		g_plan.ch = plan_ch;
		g_plan.eb_tick = eb_tick;
		g_plan.floor_z = floor_z;
		g_plan.path_len = std::min( horizon, k_max_path );
		for ( int k = 0; k < g_plan.path_len; ++k )
			g_plan.path[ k ] = path[ k ];

		this->m_active_this_tick = true;
		this->m_approaching = ( plan_res.at > 0 );

		if ( plan_res.at == 0 )
		{
			if ( g_acted_tick != tick )
			{
				g_acted_tick = tick;
				g_acted_vz = vel0.z;
				g_acted_origin = origin0;
				g_acted_vel = vel0;
				g_acted_pred = path[ 0 ];
			}
		}
	}

	void edgebug::on_late_move( systems::input::usercmd* cmd )
	{
		if ( !settings::g_movement.edgebug.value )
			return;

		if ( ( this->m_active_this_tick || this->m_approaching ) && g_replay.tick >= 0 )
		{
			const auto& prestate = systems::g_prediction.pre( );
			write_input( cmd, g_replay.in, g_replay.ch, g_replay.duck_held, prestate.last_movement_impulses.x, prestate.last_movement_impulses.y, g_lock.yaw, settings::g_movement.edgebug_free_yaw.value && !settings::g_movement.edgebug_lock_camera.value );
		}

		if ( settings::g_movement.edgebug_lock_camera.value && g_lock.on )
		{
			write_lock( cmd, g_lock.yaw, g_lock.pitch );
		}
	}

	void edgebug::on_render( xdraw::draw_list& draw_list )
	{
		if ( !settings::g_movement.edgebug.value )
		{
			return;
		}

		if ( settings::g_movement.edgebug_draw_path.value && this->m_visual.has )
		{
			const auto& edge = this->m_visual.edge;
			const auto user_col = settings::g_movement.edgebug_color.value;

			constexpr int k_segments = 36;
			constexpr float k_world_radius = 24.0f;
			constexpr float k_step = ( 2.0f * 3.14159265f ) / static_cast< float >( k_segments );

			math::vector2 screen_pts[ k_segments ];
			bool valid_pts[ k_segments ];

			for ( int i = 0; i < k_segments; ++i )
			{
				const float angle = static_cast< float >( i ) * k_step;
				const math::vector3 world_pos{
					edge.x + std::cosf( angle ) * k_world_radius,
					edge.y + std::sinf( angle ) * k_world_radius,
					edge.z + 1.0f
				};
				screen_pts[ i ] = systems::g_view.project( world_pos );
				valid_pts[ i ] = systems::g_view.projection_valid( screen_pts[ i ] );
			}

			for ( int i = 0; i < k_segments; ++i )
			{
				const int next = ( i + 1 ) % k_segments;
				if ( valid_pts[ i ] && valid_pts[ next ] )
				{

					draw_list.line( screen_pts[ i ].x, screen_pts[ i ].y, screen_pts[ next ].x, screen_pts[ next ].y, user_col, 2.0f );

					xdraw::get_glow( ).line( screen_pts[ i ].x, screen_pts[ i ].y, screen_pts[ next ].x, screen_pts[ next ].y, user_col.alpha( 170 ), 4.0f );
					xdraw::get_glow( ).line( screen_pts[ i ].x, screen_pts[ i ].y, screen_pts[ next ].x, screen_pts[ next ].y, user_col.alpha( 80 ), 7.0f );
				}
			}
		}
	}

}
