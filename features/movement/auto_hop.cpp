#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>

#include <features/movement/locomotion.hpp>
#include <game/game_addresses.hpp>

namespace features::movement {

    namespace {

        inline void log_landing_nullopt( const char* why, float fraction, float normal_z, float vel_z )
        {
            static std::atomic<int> n{};
            const auto i = n.fetch_add( 1, std::memory_order_relaxed ) + 1;
            if ( i <= 5 || ( i % 256 ) == 0 )
            {
                logging::console::print( xs( "[bhop] landing nullopt #{} ({}): fraction={:.3f} normal_z={:.3f} vel_z={:.1f}" ), i, why, fraction, normal_z, vel_z );
            }
        }

        [[nodiscard]] std::optional<float> predict_landing_fraction(
            std::uintptr_t local_pawn,
            std::uintptr_t movement_services,
            const systems::prediction::state& prestate,
            bool holding_duck )
        {
            if ( prestate.networked_velocity.z > 0.0f )
            {
                log_landing_nullopt( "rising", 0.0f, 0.0f, prestate.networked_velocity.z );
                return std::nullopt;
            }

            const auto mins = memory::read<math::vector3>( local_pawn + SCHEMA( "C_BaseModelEntity", "m_Collision"_hash ) + SCHEMA( "CCollisionProperty", "m_vecMins"_hash ) );
            const auto maxs = memory::read<math::vector3>( local_pawn + SCHEMA( "C_BaseModelEntity", "m_Collision"_hash ) + SCHEMA( "CCollisionProperty", "m_vecMaxs"_hash ) );
            const auto trace_origin = prestate.networked_origin;

            auto trace_mask{ 0ull };
            {
                const auto pawn_ptr = memory::read<std::uintptr_t>( movement_services + 56 );
                trace_mask = memory::read<std::uintptr_t>( pawn_ptr + 0xd48 );
                if ( !trace_mask )
                {
                    trace_mask = memory::read<std::uintptr_t>( pawn_ptr + 0xd50 );
                }

                if ( !pawn_ptr || ( memory::read<std::uint32_t>( pawn_ptr + 0x3f8 ) & 0x10 ) || ( memory::read<std::uint32_t>( pawn_ptr + 0x3f4 ) & 0x10 ) )
                {
                    trace_mask |= 0x20;
                }
            }

            const auto filter = systems::g_tracing.make_player_movement_filter( local_pawn, trace_mask, 11 );
            const auto sv_gravity = CONVAR ("sv_gravity")->get<float>( );
            const auto sv_standable_normal = CONVAR ("sv_standable_normal")->get<float>( );
            const auto gravity_scale = memory::read<float>( local_pawn + SCHEMA( "C_BaseEntity", "m_flGravityScale"_hash ) );

            auto velocity = prestate.networked_velocity;
            velocity.z -= ( gravity_scale * sv_gravity * cstypes::tick_interval ) * 0.5f;

            const auto vel_delta_z = -velocity.z * cstypes::tick_interval;

            const math::vector3 trace_start = trace_origin;
            math::vector3 trace_end{
                trace_origin.x + velocity.x * cstypes::tick_interval,
                trace_origin.y + velocity.y * cstypes::tick_interval,
                trace_origin.z + velocity.z * cstypes::tick_interval - 2.0f
            };

            const auto result = systems::g_tracing.trace_player_bbox( trace_start, trace_end, { mins, maxs }, filter, movement_services );
            if ( result.all_solid || result.fraction <= 0.0f )
            {
                return 0.001f;
            }

            if ( result.fraction >= 1.0f || result.normal.z < sv_standable_normal )
            {
                log_landing_nullopt( "trace", result.fraction, result.normal.z, velocity.z );
                return std::nullopt;
            }

            const auto distance_to_ground = trace_start.z - result.position.z;
            float fraction = 0.001f;
            if ( vel_delta_z > 0.001f && distance_to_ground > 0.0f )
            {
                fraction = distance_to_ground / vel_delta_z;
            }
            else
            {
                fraction = result.fraction;
            }

            if ( fraction > 1.0f )
            {
                return std::nullopt;
            }

            return std::clamp( std::round( fraction * 64.0f ) / 64.0f, 0.001f, 63.0f / 64.0f );
        }

        int clear_jump_subticks( proto::base_usercmd_pb* base )
        {
            const auto subtick_moves = base->mutable_subtick_moves( );
            if ( !subtick_moves )
            {
                return -1;
            }
			constexpr int k_capacity = 32;
			proto::subtick_move_step preserved[ k_capacity ]{};
			int preserved_count = 0;
			const auto native_count = std::clamp( subtick_moves->m_current_size, 0, k_capacity );
			for ( int i = 0; i < native_count; ++i )
			{
				auto* native = proto::impl_ptr<proto::subtick_move_step>( subtick_moves->m_rep->elements[ i ] );
				if ( native->button( ) != cstypes::command_buttons::in_jump )
				{
					preserved[ preserved_count++ ] = *native;
				}
			}

			for ( int i = 0; i < preserved_count; ++i )
			{
				*proto::impl_ptr<proto::subtick_move_step>( subtick_moves->m_rep->elements[ i ] ) = preserved[ i ];
			}
			subtick_moves->m_current_size = preserved_count;
			return preserved_count;
		}

		void apply_landing_jump( proto::base_usercmd_pb* base, float when )
		{
			const auto subtick_moves = base->mutable_subtick_moves( );
			if ( !subtick_moves )
			{
				return;
			}

			const auto jump_when = std::clamp( when, 0.0f, 0.985f );
			const auto preserved_count = clear_jump_subticks( base );
			if ( preserved_count < 0 )
			{
				return;
			}

            if ( const auto jump_up = systems::g_input.acquire_subtick_step( subtick_moves ) )
            {
                jump_up->set_button( cstypes::command_buttons::in_jump );
                jump_up->set_pressed( false );
                jump_up->set_when( jump_when );
            }
            else
            {
                subtick_moves->m_current_size = preserved_count;
				return;
			}

            if ( const auto jump_down = systems::g_input.acquire_subtick_step( subtick_moves ) )
            {
                jump_down->set_button( cstypes::command_buttons::in_jump );
                jump_down->set_pressed( true );
                jump_down->set_when( jump_when );
            }
			else
			{
				subtick_moves->m_current_size = preserved_count;
			}
        }

    }

    void bhop::on_create_move( systems::input::usercmd* cmd )
    {
        this->m_active_this_tick = false;
        this->m_approaching = false;

        if ( !settings::g_movement.bhop.value )
        {
            return;
        }

        if ( CONVAR ("sv_autobunnyhopping")->get<bool>( ) )
        {
            return;
        }

        const auto local = systems::g_local.get( );
        if ( !local.pawn )
        {
            return;
        }

        const auto move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
        if ( move_type == cstypes::move_type::ladder || move_type == cstypes::move_type::noclip )
        {
            return;
        }

        const auto jump = cstypes::command_buttons::in_jump;
        if ( !( cmd->buttons.value & jump ) && !( cmd->buttons.value_scroll & jump ) )
        {
            return;
        }

        if ( features::movement::g_jumpbug.active_this_tick( )
             || features::movement::g_jumpbug.preparing( )
             || features::movement::g_edgebug.active_this_tick( )
             || features::movement::g_edgebug.approaching( ) )
        {
            return;
        }

        const auto movement_services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
        if ( !movement_services )
        {
            return;
        }

        const auto base = cmd->csgo_user_cmd.mutable_base( );
        if ( !base )
        {
            return;
        }

		clear_jump_subticks( base );

        const auto& prestate = systems::g_prediction.pre( );
        const auto live_ground = ( prestate.flags & cstypes::entity_flags::on_ground ) != 0;

        if ( live_ground )
        {
            this->m_active_this_tick = true;
            cmd->buttons.value |= jump;
            cmd->buttons.value_changed |= jump;
            if ( base->buttons_pb( ) )
            {
                auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
                pb->set_buttonstate1( pb->buttonstate1( ) | jump );
            }
            apply_landing_jump( base, 0.0f );
            return;
        }

        const auto holding_duck = ( cmd->buttons.value & cstypes::command_buttons::in_duck ) != 0;
        const auto landing = predict_landing_fraction( local.pawn, movement_services, prestate, holding_duck );

        auto will_land = landing.has_value( );
        float when = landing.value_or( 0.001f );

        if ( !will_land )
        {
            systems::g_prediction.simulate( cmd, local, [ & ]
            {
                const auto flags = memory::read<std::uint32_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_fFlags"_hash ) );
                if ( flags & cstypes::entity_flags::on_ground )
                {
                    will_land = true;
                    when = 0.99f;
                }
            } );
        }

        if ( will_land )
        {
            this->m_approaching = true;
            this->m_active_this_tick = true;
            cmd->buttons.value |= jump;
            cmd->buttons.value_changed |= jump;
            if ( base->buttons_pb( ) )
            {
                auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
                pb->set_buttonstate1( pb->buttonstate1( ) | jump );
            }
            apply_landing_jump( base, when );
        }
        else
        {
            cmd->buttons.value &= ~jump;
            cmd->buttons.value_changed &= ~jump;
            if ( base->buttons_pb( ) )
            {
                auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
                pb->set_buttonstate1( pb->buttonstate1( ) & ~jump );
            }
        }
    }

}
