#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/math.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <game/game_addresses.hpp>

namespace features::movement {

	void edgejump::on_create_move( systems::input::usercmd* cmd )
	{
		this->m_active_this_tick = false;
		this->m_approaching = false;

		if ( !settings::g_movement.edgejump.value || !cmd )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.pawn || !local.controller || !local.is_alive )
		{
			return;
		}

		const auto move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
		if ( move_type == cstypes::move_type::ladder || move_type == cstypes::move_type::noclip || move_type == cstypes::move_type::observer )
		{
			return;
		}

		const auto& prestate = systems::g_prediction.pre( );
		const auto velocity2d = prestate.networked_velocity.length_2d( );
		if ( velocity2d < 5.0f )
		{
			return;
		}

		if ( !( prestate.flags & cstypes::entity_flags::on_ground ) )
		{
			return;
		}

		const auto movement_services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pMovementServices"_hash ) );
		if ( movement_services )
		{
			const auto collision = local.pawn + SCHEMA( "C_BaseModelEntity", "m_Collision"_hash );
			const auto mins = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMins"_hash ) );
			const auto maxs = memory::read<math::vector3>( collision + SCHEMA( "CCollisionProperty", "m_vecMaxs"_hash ) );
			const auto pawn_ptr = memory::read<std::uintptr_t>( movement_services + 56 );
			auto trace_mask = memory::read<std::uintptr_t>( pawn_ptr + 0xd48 );
			if ( !pawn_ptr || ( memory::read<std::uint32_t>( pawn_ptr + 0x3f8 ) & 0x10 ) )
			{
				trace_mask |= 0x20;
			}
			const auto filter = systems::g_tracing.make_player_movement_filter( local.pawn, trace_mask, 11 );
			const auto sv_standable_normal = CONVAR ("sv_standable_normal")->get<float>( );

			auto pred_pos = prestate.networked_origin;
			pred_pos.x += prestate.networked_velocity.x * cstypes::tick_interval * 3.0f;
			pred_pos.y += prestate.networked_velocity.y * cstypes::tick_interval * 3.0f;
			const auto start = math::vector3{ pred_pos.x, pred_pos.y, pred_pos.z + 2.0f };
			const auto end = math::vector3{ pred_pos.x, pred_pos.y, pred_pos.z - 16.0f };
			const auto res = systems::g_tracing.trace_player_bbox( start, end, { mins, maxs }, filter, movement_services );
			if ( res.fraction >= 1.0f || res.normal.z < sv_standable_normal )
			{
				this->m_approaching = true;
			}
		}

		bool will_fall = false;

		const bool simulated = systems::g_prediction.simulate( cmd, local, [ & ]( ) {
			const auto post_flags = memory::read<std::uint32_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_fFlags"_hash ) );
			will_fall = !( post_flags & cstypes::entity_flags::on_ground );
		} );

		if ( !simulated || !will_fall )
		{
			return;
		}

		cmd->buttons.value |= cstypes::command_buttons::in_jump;
		cmd->buttons.value_changed |= cstypes::command_buttons::in_jump;

		if ( auto* base = cmd->csgo_user_cmd.mutable_base( ) )
		{
			if ( base->buttons_pb( ) )
			{
				auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
				pb->set_buttonstate1( pb->buttonstate1( ) | cstypes::command_buttons::in_jump );
			}

			if ( const auto step = systems::g_input.acquire_subtick_step( base->mutable_subtick_moves( ) ) )
			{
				step->set_button( cstypes::command_buttons::in_jump );
				step->set_pressed( true );
				step->set_when( 0.0f );
				step->set_analog_forward_delta( 0.0f );
				step->set_analog_left_delta( 0.0f );
			}
		}

		this->m_active_this_tick = true;
	}

	void ladder_edgejump::on_create_move( systems::input::usercmd* cmd )
	{
		this->m_active_this_tick = false;

		if ( !settings::g_movement.ladder_edgejump.value || !cmd )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.pawn || !local.controller || !local.is_alive )
		{
			return;
		}

		const auto pre_move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
		const auto global_vars = memory::safe_read<std::uintptr_t>( addresses::globals::global_vars ).value_or( 0 );
		const auto current_tick = global_vars ? memory::read<int>( global_vars + 68 ) : 0;

		auto* base = cmd->csgo_user_cmd.mutable_base( );
		if ( !base )
		{
			return;
		}

		constexpr auto mov_mask =
			cstypes::command_buttons::in_forward
			| cstypes::command_buttons::in_back
			| cstypes::command_buttons::in_moveright
			| cstypes::command_buttons::in_moveleft;

		if ( pre_move_type == cstypes::move_type::ladder )
		{
			std::uint8_t post_move_type = pre_move_type;

			const bool simulated = systems::g_prediction.simulate( cmd, local, [ & ]( ) {
				post_move_type = memory::read<std::uint8_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_nActualMoveType"_hash ) );
			} );

			if ( simulated && post_move_type != cstypes::move_type::ladder )
			{
				this->m_saved_tick = current_tick;
				this->m_active_this_tick = true;

				cmd->buttons.value |= cstypes::command_buttons::in_jump;
				cmd->buttons.value_changed |= cstypes::command_buttons::in_jump;
				cmd->buttons.value &= ~mov_mask;
				cmd->buttons.value_changed |= mov_mask;

				base->set_forwardmove( 0.0f );
				base->set_leftmove( 0.0f );

				if ( base->buttons_pb( ) )
				{
					auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
					auto b = pb->buttonstate1( );
					b |= cstypes::command_buttons::in_jump;
					b &= ~mov_mask;
					pb->set_buttonstate1( b );
				}

				if ( const auto step = systems::g_input.acquire_subtick_step( base->mutable_subtick_moves( ) ) )
				{
					step->set_button( cstypes::command_buttons::in_jump );
					step->set_pressed( true );
					step->set_when( 0.0f );
					step->set_analog_forward_delta( 0.0f );
					step->set_analog_left_delta( 0.0f );
				}
				return;
			}
		}

		if ( this->m_saved_tick > 0 && current_tick > 0 )
		{
			const auto diff = current_tick - this->m_saved_tick;
			if ( diff > 1 && diff < 15 )
			{
				this->m_active_this_tick = true;
				base->set_forwardmove( 0.0f );
				base->set_leftmove( 0.0f );

				cmd->buttons.value &= ~mov_mask;
				cmd->buttons.value_changed |= mov_mask;
				cmd->buttons.value |= cstypes::command_buttons::in_duck;
				cmd->buttons.value_changed |= cstypes::command_buttons::in_duck;

				if ( base->buttons_pb( ) )
				{
					auto* pb = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
					auto b = pb->buttonstate1( );
					b &= ~mov_mask;
					b |= cstypes::command_buttons::in_duck;
					pb->set_buttonstate1( b );
				}

				if ( const auto step = systems::g_input.acquire_subtick_step( base->mutable_subtick_moves( ) ) )
				{
					step->set_button( cstypes::command_buttons::in_duck );
					step->set_pressed( true );
					step->set_when( 0.0f );
					step->set_analog_forward_delta( 0.0f );
					step->set_analog_left_delta( 0.0f );
				}
			}
			else if ( diff >= 15 )
			{
				this->m_saved_tick = 0;
			}
		}
	}

}
