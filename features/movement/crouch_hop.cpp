#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <game/world_trace.hpp>

#include <features/movement/locomotion.hpp>
#include <game/game_addresses.hpp>

namespace features::movement {

	namespace {

		constexpr auto k_jump_mask = cstypes::command_buttons::in_jump;
		constexpr auto k_duck_mask = cstypes::command_buttons::in_duck;

		constexpr float k_grid = 1.0f / 64.0f;
		constexpr std::size_t k_capacity = 32;
		constexpr float k_probe = 2.0f;
		constexpr float k_stand_clearance = 1.0f;
		constexpr float k_max_contact = 4.0f;
		constexpr float k_highest_press = 1.0f - k_grid;
		constexpr float k_highest_leading = 1.0f - 2.0f * k_grid;
		constexpr float k_landing_offset = 3.0f * k_grid;
		constexpr float k_min_duck_speed = 1.5f;

		float snap( float when )
		{
			return ( when + 131072.0f ) - 131072.0f;
		}

		enum class shape
		{
			in_tick,
			across,
			across_jump
		};

		struct plan_t
		{
			shape m_shape{};
			float m_duck{};
			float m_stand{};
			float m_landing{};
			bool m_landing_edge{ false };

			[[nodiscard]] std::size_t steps( ) const { return m_shape == shape::in_tick ? ( m_landing_edge ? 6u : 5u ) : 2u; }
		};

		float after_contact( float contact )
		{
			return std::max( std::min( snap( contact + k_landing_offset ), k_highest_leading ), contact + k_grid );
		}

		std::optional<plan_t> plan_in_tick( float contact_ticks, float fall, float floor, float penalty )
		{
			if ( !( fall > 0.0f ) || !( contact_ticks > 0.0f && contact_ticks < 1.0f + k_probe / fall ) )
			{
				return {};
			}
			const float duck = std::max( floor, 0.0f );
			const float contact = snap( contact_ticks );
			const float aimed = contact_ticks - k_stand_clearance / fall;
			const float aimed_point = aimed > 0.0f ? std::floor( aimed / k_grid ) * k_grid : 0.0f;
			const float stand = std::max( std::min( aimed_point, k_highest_leading ), duck + k_grid );
			if ( !( stand < contact ) || !( stand <= k_highest_press ) )
			{
				return {};
			}
			if ( !( ( contact_ticks - duck ) * fall > k_probe ) )
			{
				return {};
			}
			const float clearance = ( contact_ticks - stand ) * fall;
			if ( !( clearance > 0.0f && clearance < k_probe ) )
			{
				return {};
			}
			const float landing = after_contact( contact_ticks < 1.0f ? contact : stand );
			if ( !( landing > stand ) || !( landing <= k_highest_press ) )
			{
				return {};
			}
			return plan_t{ shape::in_tick, duck, stand, landing, ( landing - stand ) * cstypes::tick_interval > penalty };
		}

		std::optional<plan_t> plan_across( float contact_ticks, float fall, float floor )
		{
			if ( !( fall > 0.0f ) || !( contact_ticks >= 1.0f && contact_ticks < 1.0f + k_probe / fall ) )
			{
				return {};
			}
			const float duck = std::max( floor, 0.0f );
			if ( !( ( contact_ticks - duck ) * fall > k_probe ) || !( duck + k_grid <= 1.0f ) )
			{
				return {};
			}
			if ( !( ( contact_ticks - 1.0f ) * fall >= k_stand_clearance ) )
			{
				return {};
			}
			return plan_t{ shape::across, duck, 1.0f, 0.0f, false };
		}

		enum class key
		{
			other,
			jump,
			duck
		};

		struct step_t
		{
			int m_source{ -1 };
			float m_when{};
			key m_key{};
			bool m_down{};
		};

		struct native_step_t
		{
			float m_when{};
			std::uint64_t m_button{};
			bool m_pressed{};
			proto::subtick_move_step m_snapshot;
		};

		struct batch_t
		{
			step_t m_steps[ k_capacity ]{};
			std::size_t m_count{};
		};

		void emit( const plan_t& plan, batch_t& b )
		{
			const auto push = [ & ]( float when, key k, bool down )
			{
				if ( b.m_count < k_capacity )
				{
					b.m_steps[ b.m_count++ ] = { -1, when, k, down };
				}
			};
			switch ( plan.m_shape )
			{
				case shape::in_tick:
					push( plan.m_duck, key::duck, true );
					push( plan.m_stand, key::duck, false );
					push( plan.m_stand, key::jump, false );
					push( plan.m_stand, key::jump, true );
					if ( plan.m_landing_edge )
					{
						push( plan.m_landing, key::jump, false );
					}
					push( plan.m_landing, key::jump, true );
					break;
				case shape::across:
					push( plan.m_duck, key::duck, true );
					push( 1.0f, key::duck, false );
					break;
				case shape::across_jump:
					push( 0.0f, key::jump, false );
					push( 0.0f, key::jump, true );
					break;
			}
		}

		bool merge( const native_step_t* native, std::size_t native_count, const std::optional<plan_t>& plan, batch_t& output )
		{
			batch_t batch{};
			if ( native_count > k_capacity )
			{
				return false;
			}

			for ( std::size_t i = 0; i < native_count; ++i )
			{
				const auto& step = native[ i ];
				if ( !std::isfinite( step.m_when ) || step.m_when < 0.0f || step.m_when > 1.0f )
				{
					return false;
				}

				const auto k = step.m_button == k_jump_mask ? key::jump : step.m_button == k_duck_mask ? key::duck : key::other;
				if ( plan && k != key::other )
				{
					continue;
				}

				batch.m_steps[ batch.m_count++ ] = { static_cast< int >( i ), step.m_when, k, step.m_pressed };
			}

			if ( plan )
			{
				if ( batch.m_count + plan->steps( ) > k_capacity )
				{
					return false;
				}
				emit( *plan, batch );
			}

			for ( std::size_t i = 1; i < batch.m_count; ++i )
			{
				const auto value = batch.m_steps[ i ];
				std::size_t j = i;
				while ( j != 0 && batch.m_steps[ j - 1 ].m_when > value.m_when )
				{
					batch.m_steps[ j ] = batch.m_steps[ j - 1 ];
					--j;
				}
				batch.m_steps[ j ] = value;
			}
			output = batch;
			return true;
		}

		std::intptr_t g_decided_command = -1;
		std::optional<plan_t> g_plan;

	}

	void jumpbug::reset( )
	{
		this->m_active_this_tick = false;
		this->m_preparing = false;
		this->m_notified = false;
		this->m_attempted_this_fall = false;
		this->m_across_command = -1;
		this->m_attempt_jump_tick = -1;
	}

	void jumpbug::on_create_move( systems::input::usercmd* cmd )
	{
		this->m_active_this_tick = false;
		this->m_preparing = false;

		if ( !cmd )
		{
			return;
		}

		const auto command = static_cast< std::intptr_t >( cmd->command_number );

		if ( !settings::g_movement.jumpbug.value )
		{
			if ( g_decided_command != command )
			{
				g_decided_command = command;
				g_plan.reset( );
				this->m_notified = false;
				this->m_across_command = -1;
				this->m_attempted_this_fall = false;
			}
			return;
		}

		const auto base = cmd->csgo_user_cmd.mutable_base( );
		if ( !base )
		{
			this->m_across_command = -1;
			return;
		}

		if ( g_decided_command != command )
		{
			g_decided_command = command;
			g_plan.reset( );

			auto& buttons = cmd->buttons;

			const auto in_jump = ( ( buttons.value | buttons.value_scroll ) & k_jump_mask ) != 0;
			const auto duck_held = ( buttons.value & k_duck_mask ) != 0;

		const auto local = systems::g_local.get( );
		if ( !local.pawn )
		{
			return;
		}

		const auto move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
		if ( move_type == cstypes::move_type::ladder || move_type == cstypes::move_type::noclip || move_type == cstypes::move_type::observer )
		{
			return;
		}

		const auto& prestate = systems::g_prediction.pre( );
		const auto grounded = ( prestate.flags & cstypes::entity_flags::on_ground ) != 0;

		const auto movement_services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
		if ( !movement_services )
		{
			return;
		}

		const auto duck_amount = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flDuckAmount"_hash ) );
		const auto duck_speed = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flDuckSpeed"_hash ) );
		const auto last_duck_time = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flLastDuckTime"_hash ) );
		const auto last_jump_tick = memory::read<int>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_nLastJumpTick"_hash ) );

		const auto sv_timebetweenducks = CONVAR( "sv_timebetweenducks" )->get<float>( );
		const auto jump_spam_penalty = CONVAR( "sv_jump_spam_penalty_time" )->get<float>( );

		const auto global_vars = memory::read<std::uintptr_t>( addresses::globals::global_vars );
		const auto client_tick = base->client_tick( );
		const auto tick_num = client_tick > 0 ? client_tick : ( global_vars ? memory::read<int>( global_vars + 68 ) : 0 );
		const auto sim_time = static_cast< float >( tick_num ) * cstypes::tick_interval;

		const auto duck_ready = std::isfinite( duck_speed ) && std::isfinite( last_duck_time ) && std::isfinite( sv_timebetweenducks )
			&& sv_timebetweenducks >= 0.0f
			&& duck_speed >= k_min_duck_speed
			&& ( duck_amount > 0.5f || sim_time >= last_duck_time + sv_timebetweenducks );

		float contact_ticks = 0.0f, fall_per_tick = 0.0f, drop = 0.0f;
		bool has_contact = false;

		if ( !grounded && !duck_held )
		{
			const auto sv_standable_normal = CONVAR ( "sv_standable_normal" )->get<float>( );
			const auto sv_gravity = CONVAR ( "sv_gravity" )->get<float>( );
			const auto gravity_scale = memory::read<float>( local.pawn + SCHEMA( "C_BaseEntity", "m_flGravityScale"_hash ) );

			auto velocity = prestate.networked_velocity;
			velocity.z -= ( gravity_scale * sv_gravity * cstypes::tick_interval );
			const auto trace_travel = velocity * cstypes::tick_interval;

			const auto collision = local.pawn + SCHEMA( "C_BaseModelEntity", "m_Collision"_hash );
			auto mins = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMins"_hash ) );
			auto maxs = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMaxs"_hash ) );
			if ( mins.length_sqr( ) < 0.001f || maxs.length_sqr( ) < 0.001f )
			{
				mins = { -16.0f, -16.0f, 0.0f };
				maxs = { 16.0f, 16.0f, duck_amount > 0.5f ? 54.0f : 72.0f };
			}
			const auto attr = collision + SCHEMA( "CCollisionProperty", "m_collisionAttribute"_hash );
			auto trace_mask = memory::read<std::uint64_t>( attr + SCHEMA( "VPhysicsCollisionAttribute_t", "m_nInteractsWith"_hash ) );
			const auto flags = memory::read<std::uint32_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_fFlags"_hash ) );
			if ( flags & 0x10 )
				trace_mask |= 0x20;

			constexpr float probe = 2.0f;
			const math::vector3 end{ prestate.networked_origin.x + trace_travel.x, prestate.networked_origin.y + trace_travel.y, prestate.networked_origin.z + trace_travel.z - probe };

			const auto filter = systems::g_tracing.make_player_movement_filter( local.pawn, trace_mask, 11 );
			const systems::tracing::bbox_collision bbox{ mins, maxs };
			const auto res = systems::g_tracing.trace_player_bbox( prestate.networked_origin, end, bbox, filter, movement_services );

			if ( !res.all_solid && std::isfinite( res.fraction ) && res.fraction > 0.0f && res.fraction < 1.0f )
			{
				const float n2 = res.normal.dot( res.normal );
				if ( n2 > 0.8f && n2 < 1.2f && res.normal.z >= sv_standable_normal )
				{
					const float tick_dot = res.normal.dot( trace_travel );
					const float segment = tick_dot - probe * res.normal.z;
					if ( tick_dot < 0.0f )
					{
						const float ticks = res.fraction * segment / tick_dot;
						if ( ticks > 0.0f && ticks < k_max_contact )
						{
							contact_ticks = ticks;
							fall_per_tick = -tick_dot / res.normal.z;
							drop = -trace_travel.z;
							has_contact = true;
						}
					}
				}
			}
		}

		if ( grounded || prestate.networked_velocity.z > 0.0f || ( last_jump_tick > 0 && last_jump_tick != this->m_attempt_jump_tick ) )
		{
			this->m_attempted_this_fall = false;
			this->m_attempt_jump_tick = last_jump_tick;
		}

		const bool owed = this->m_across_command == command;
		this->m_across_command = -1;

		if ( !in_jump || duck_held )
		{

		}
		else if ( owed )
		{
			g_plan = plan_t{ shape::across_jump, 0.0f, 0.0f, 0.0f, false };
		}
		else if ( !grounded && has_contact && ( prestate.networked_velocity.z < 0.0f || drop > 0.0f ) && !this->m_attempted_this_fall && duck_ready
			&& std::isfinite( jump_spam_penalty ) && jump_spam_penalty >= 0.0f )
		{

			float floor_when = 0.0f;
			std::size_t native_count = 0;
			if ( const auto moves = base->mutable_subtick_moves( ) )
			{
				native_count = static_cast< std::size_t >( moves->m_current_size );
				for ( std::size_t i = 0; i < native_count; ++i )
				{
					floor_when = std::max( floor_when, proto::impl_ptr<proto::subtick_move_step>( moves->m_rep->elements[ i ] )->when( ) );
				}
			}
			const std::size_t room = native_count < k_capacity ? k_capacity - native_count : 0;

			if ( contact_ticks >= 1.0f )
			{
				g_plan = plan_across( contact_ticks, fall_per_tick, floor_when );
			}
			if ( !g_plan )
			{
				g_plan = plan_in_tick( contact_ticks, fall_per_tick, floor_when, jump_spam_penalty );
			}
			if ( g_plan && g_plan->steps( ) > room )
			{
				g_plan.reset( );
			}
		}

		if ( g_plan && g_plan->m_shape != shape::across )
		{
			this->m_attempted_this_fall = true;
			this->m_attempt_jump_tick = last_jump_tick;
		}
		if ( g_plan && g_plan->m_shape == shape::across )
		{
			this->m_across_command = command + 1;
		}

		}

		if ( !g_plan )
		{
			return;
		}

		const auto moves = base->mutable_subtick_moves( );
		if ( !moves )
		{
			return;
		}

		native_step_t native[ k_capacity ]{};
		const std::size_t native_count = static_cast< std::size_t >( std::max( 0, moves->m_current_size ) );
		if ( native_count > k_capacity )
		{
			return;
		}
		for ( std::size_t i = 0; i < native_count; ++i )
		{
			const auto step = proto::impl_ptr<proto::subtick_move_step>( moves->m_rep->elements[ i ] );
			native[ i ].m_when = step->when( );
			native[ i ].m_button = step->button( );
			native[ i ].m_pressed = step->pressed( );
			native[ i ].m_snapshot = *step;
		}

		batch_t batch{};
		if ( !merge( native, native_count, g_plan, batch ) )
		{
			return;
		}

		std::vector<systems::input::subtick_step_spec> specs( batch.m_count );
		for ( std::size_t j = 0; j < batch.m_count; ++j )
		{
			const auto& spec = batch.m_steps[ j ];
			specs[ j ].source = spec.m_source;
			specs[ j ].when = spec.m_when;
			specs[ j ].button = spec.m_key == key::jump ? k_jump_mask : ( spec.m_key == key::duck ? k_duck_mask : 0 );
			specs[ j ].pressed = spec.m_down;
		}

		if ( !systems::g_input.subtick_replace( moves, specs.data( ), batch.m_count ) )
		{
			return;
		}

		if ( g_plan->m_shape == shape::across )
		{
			this->m_preparing = true;
		}
		else
		{
			this->m_active_this_tick = true;
			this->m_preparing = true;
			this->m_landing_fraction = g_plan->m_shape == shape::across_jump ? 0.0f : g_plan->m_stand;
			if ( !this->m_notified )
			{
				this->m_notified = true;
				logging::chat::print( "\x03" "jumpbugged\x0E:3" );
			}
		}
	}

	float jumpbug::get_impulse_mul( std::uintptr_t local_pawn ) const
	{
		const auto movement_services = memory::read<std::uintptr_t>( local_pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
		if ( !movement_services )
		{
			return 0.0f;
		}

		const auto stamina = memory::read<float>( movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_flStamina"_hash ) );

		if (CONVAR ("sv_legacy_jump")->get<bool>( ) )
		{
			if ( stamina <= 0.0f )
			{
				return 1.0f;
			}

			return std::clamp( 1.0f - ( stamina / 100.0f ), 0.0f, 1.0f );
		}

		const auto current_tick = memory::read<int>( memory::read<std::uintptr_t>( addresses::globals::global_vars ) + 0x44 );
		const auto modern_jump = movement_services + SCHEMA( "CCSPlayer_MovementServices", "m_ModernJump"_hash );
		const auto landing_vel_z = memory::read<float>( modern_jump + SCHEMA( "CCSPlayerModernJump", "m_flLastLandedVelocityZ"_hash ) );
		const auto landed_tick = memory::read<std::uint32_t>( modern_jump + SCHEMA( "CCSPlayerModernJump", "m_nLastLandedTick"_hash ) );
		const auto base = std::clamp( ( landing_vel_z * 0.0005f ) + 1.0f, 0.02f, 1.0f );
		const auto ticks_since_landing = static_cast< float >( current_tick - landed_tick );

		auto result = std::clamp( base + ( ticks_since_landing * 0.6f ), 0.0f, 1.0f );

		if ( stamina > 0.0f )
		{
			result *= std::clamp( 1.0f - ( stamina / 100.0f ), 0.0f, 1.0f );
		}

		return result;
	}

}
