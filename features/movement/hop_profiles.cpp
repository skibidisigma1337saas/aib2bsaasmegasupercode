#include <core/pch.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <core/math.hpp>

#include <features/movement/locomotion.hpp>

namespace features::movement {

namespace
{
		constexpr auto k_jump = cstypes::command_buttons::in_jump;
		constexpr auto k_duck = cstypes::command_buttons::in_duck;
		float normalize_yaw( float value )
		{
			while ( value > 180.0f ) value -= 360.0f;
			while ( value < -180.0f ) value += 360.0f;
			return value;
		}

		void set_duck( systems::input::usercmd* cmd, proto::base_usercmd_pb* base, bool down )
		{
			if ( down )
			{
				cmd->buttons.value |= k_duck;
			}
			else
			{
				cmd->buttons.value &= ~k_duck;
			}
			cmd->buttons.value_changed |= k_duck;
			if ( const auto pb = base->mutable_buttons_pb( ) )
			{
				const auto state = pb->buttonstate1( );
				pb->set_buttonstate1( down ? ( state | k_duck ) : ( state & ~k_duck ) );
			}
		}
	}

	void jump_styles::on_create_move( systems::input::usercmd* cmd )
	{
		this->m_mini_jump_active = false;
		this->m_long_jump_active = false;
		this->m_crouch_hop_active = false;

		if ( !cmd || cmd->command_number == this->m_last_command )
		{
			return;
		}
		this->m_last_command = cmd->command_number;

		const auto& movement = settings::g_movement;
		if ( !movement.mini_jump.value && !movement.long_jump.value && !movement.crouch_hop.value )
		{
			this->m_long_jump_started = false;
			this->m_adaptive_armed = false;
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.pawn )
		{
			return;
		}
		const auto base = cmd->csgo_user_cmd.mutable_base( );
		if ( !base )
		{
			return;
		}

		const auto& state = systems::g_prediction.pre( );
		const bool grounded = ( state.flags & cstypes::entity_flags::on_ground ) != 0;
		if ( grounded )
		{
			this->m_ticks_in_air = 0;
		}
		else if ( this->m_was_grounded )
		{
			this->m_ticks_in_air = 1;
		}
		else
		{
			++this->m_ticks_in_air;
		}
		this->m_was_grounded = grounded;

		const bool user_duck = ( cmd->buttons.value & k_duck ) != 0;
		const bool jumping = grounded && ( ( cmd->buttons.value | cmd->buttons.value_scroll ) & k_jump ) != 0;
		const bool jump_style_owns_duck = !user_duck && !features::movement::g_jumpbug.active_this_tick( )
			&& !features::movement::g_edgebug.active_this_tick( ) && !features::movement::g_pixelsurf.active_this_tick( );

		if ( movement.crouch_hop.value && !grounded && !user_duck && jump_style_owns_duck
			&& ( cmd->buttons.value & k_jump ) )
		{
			set_duck( cmd, base, true );
			this->m_crouch_hop_active = true;
		}

		if ( movement.mini_jump.value && jump_style_owns_duck )
		{
			if ( jumping )
			{
				set_duck( cmd, base, true );
				this->m_mini_jump_active = true;
			}
			else if ( !grounded && this->m_ticks_in_air <= 1 )
			{
				set_duck( cmd, base, false );
				this->m_mini_jump_active = true;
			}
		}

		bool long_jump_takeoff = false;
		if ( movement.long_jump.value )
		{
			if ( grounded )
			{
				this->m_long_jump_started = jumping;
			}
			if ( jump_style_owns_duck && ( jumping || ( !grounded && this->m_ticks_in_air <= ( this->m_long_jump_started ? 1 : 2 ) ) ) )
			{
				set_duck( cmd, base, true );
				long_jump_takeoff = jumping || this->m_ticks_in_air == 1;
				this->m_long_jump_active = true;
			}
		}

		if ( !movement.long_jump.value || !movement.long_jump_adaptive.value )
		{
			this->m_adaptive_armed = false;
			return;
		}

		const auto tick = base->client_tick( );
		if ( !this->m_adaptive_armed && grounded )
		{
			this->m_adaptive_key = 0;
			const auto velocity = state.networked_velocity;
			if ( velocity.length_2d( ) > 1.0f )
			{
				const auto yaw = systems::g_input.get_view_angles( ).y;
				const auto velocity_yaw = std::atan2f( velocity.y, velocity.x ) * 57.2957795f;
				const auto relative = normalize_yaw( yaw - velocity_yaw );
				if ( std::fabsf( relative ) <= 45.0f )
				{
					this->m_adaptive_key = cstypes::command_buttons::in_forward;
				}
				else if ( std::fabsf( relative ) >= 135.0f )
				{
					this->m_adaptive_key = cstypes::command_buttons::in_back;
				}
				else
				{
					this->m_adaptive_key = relative < 0.0f ? cstypes::command_buttons::in_moveleft : cstypes::command_buttons::in_moveright;
				}
			}
		}
		if ( !this->m_adaptive_armed && long_jump_takeoff && this->m_adaptive_key )
		{
			this->m_adaptive_armed = true;
			this->m_adaptive_tick = tick;
		}
		if ( !this->m_adaptive_armed )
		{
			return;
		}

		const bool let_go = movement.long_jump_stop_let_go.value;
		const bool timed = movement.long_jump_stop_time.value;
		const bool landed_stop = movement.long_jump_stop_landed.value || ( !let_go && !timed );
		const bool landed = tick > this->m_adaptive_tick && grounded;
		const auto timeout_ticks = static_cast<int>( std::lroundf( movement.long_jump_adaptive_time.value / cstypes::tick_interval ) );
		if ( movement.m_test_strafer.enabled.value || ( let_go && !( cmd->buttons.value & this->m_adaptive_key ) )
			|| ( landed_stop && landed ) || ( timed && tick - this->m_adaptive_tick >= timeout_ticks ) )
		{
			this->m_adaptive_armed = false;
			return;
		}

		this->m_long_jump_active = true;
		if ( this->m_adaptive_key == cstypes::command_buttons::in_forward || this->m_adaptive_key == cstypes::command_buttons::in_back )
		{
			base->set_forwardmove( 0.0f );
		}
		else
		{
			base->set_leftmove( 0.0f );
		}
		cmd->buttons.value &= ~this->m_adaptive_key;
		cmd->buttons.value_changed |= this->m_adaptive_key;
		if ( const auto pb = base->mutable_buttons_pb( ) )
		{
			pb->set_buttonstate1( pb->buttonstate1( ) & ~this->m_adaptive_key );
		}
	}

}
