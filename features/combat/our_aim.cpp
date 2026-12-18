#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>

namespace features::combat {

	namespace {

		// antiaim rewrites the usercmd angles earlier in the tick; when we aim or trigger
		// we must put the real angles back so bullets follow the crosshair.
		void write_cmd_angles( systems::input::usercmd* cmd, const math::vector3& angles )
		{
			if ( !cmd )
			{
				return;
			}

			// antiaim may have remapped forward/left for its fake yaw; undo that because the
			// command angles are being replaced with the real ones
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

	bool our_aim::key_down( int vk )
	{
		if ( vk <= 0 )
		{
			return false;
		}

		return ( GetAsyncKeyState( vk ) & 0x8000 ) != 0;
	}

	std::uint32_t our_aim::bone_id( our_aim_settings::bone b )
	{
		switch ( b )
		{
		case our_aim_settings::bone::neck:
			return cstypes::bone_ids::neck;

		case our_aim_settings::bone::chest:
			return cstypes::bone_ids::spine_3;

		case our_aim_settings::bone::stomach:
			return cstypes::bone_ids::spine_2;

		case our_aim_settings::bone::head:
		default:
			return cstypes::bone_ids::head;
		}
	}

	float our_aim::smooth_step( float smooth_value, float dt )
	{
		// exact same curve the legacy Dll1 aimbot used (ComputeSmoothStepFraction).
		if ( smooth_value <= 1.05f )
		{
			return 1.0f;
		}

		const auto t = std::clamp( ( smooth_value - 1.0f ) / 9.0f, 0.0f, 1.0f );
		const auto lambda = 55.0f * std::powf( 1.8f / 55.0f, t );
		return std::clamp( 1.0f - std::expf( -lambda * dt ), 0.002f, 1.0f );
	}

	our_aim::target our_aim::find_target( const math::vector3& eye, const math::vector3& view_angles, float max_fov, float max_distance_units, const systems::local::snapshot& local ) const
	{
		target best{};

		const auto bone = bone_id( this->m_cfg.aim_bone.value );
		const auto max_distance_sq = max_distance_units * max_distance_units;

		for ( const auto& p : systems::g_entities.get_by_type( systems::entities::type::player ) )
		{
			if ( !p.ptr || p.ptr == local.controller )
			{
				continue;
			}

			if ( !memory::read<bool>( p.ptr + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ) )
			{
				continue;
			}

			const auto pawn_handle = memory::read<std::uint32_t>( p.ptr + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) );
			const auto pawn = systems::g_entities.lookup( pawn_handle );
			if ( !pawn || pawn == local.pawn )
			{
				continue;
			}

			const auto team = memory::read<std::int32_t>( pawn + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) );
			if ( !local.is_this_other_team( team ) )
			{
				continue;
			}

			const auto health = memory::read<std::int32_t>( pawn + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) );
			if ( health <= 0 )
			{
				continue;
			}

			if ( memory::read<bool>( pawn + SCHEMA( "C_CSPlayerPawn", "m_bGunGameImmunity"_hash ) ) )
			{
				continue;
			}

			const auto records = g_shared.lc( ).get_valid_records( pawn );
			if ( records.empty( ) )
			{
				continue;
			}

			const auto* record = records.front( );
			if ( !record || !record->valid )
			{
				continue;
			}

			const auto skeleton = g_shared.lc( ).get_skeleton( *record );
			const auto& bone_data = skeleton[ static_cast< std::size_t >( bone ) ];
			if ( bone_data.position.length_sqr( ) < 1.0f )
			{
				continue;
			}

			const auto to_target = bone_data.position - eye;
			if ( to_target.length_sqr( ) > max_distance_sq )
			{
				continue;
			}

			const auto aim = math::helpers::calculate_angle( eye, bone_data.position );
			const auto fov = math::helpers::angle_distance( view_angles, aim );
			if ( fov > max_fov )
			{
				continue;
			}

			if ( !best.valid || fov < best.fov )
			{
				best.pawn = pawn;
				best.position = bone_data.position;
				best.angle = aim;
				best.fov = fov;
				best.valid = true;
			}
		}

		return best;
	}

	void our_aim::run_triggerbot( systems::input::usercmd* cmd, const math::vector3& view_angles, const math::vector3& aim_punch, const systems::local::snapshot& local )
	{
		const auto now = g_shared.ctx( ).current_time;

		if ( !this->m_cfg.triggerbot.value || !key_down( this->m_cfg.trigger_key.value ) || !g_shared.can_shoot( cmd, local.controller ) )
		{
			this->m_trigger_start = -1.0f;
			this->m_trigger_pawn = 0;
			return;
		}

		auto detection_angles = view_angles;
		detection_angles.x += aim_punch.x;
		detection_angles.y += aim_punch.y;
		math::helpers::normalize_angles( detection_angles );

		const auto aim_fov = static_cast< float >( this->m_cfg.fov.value );
		const auto trigger_fov = std::clamp( static_cast< float >( this->m_cfg.trigger_fov.value ), 0.05f, aim_fov );
		const auto shoot_position = g_shared.get_interpolated_shoot_position( local.pawn, false );
		const auto max_distance_units = static_cast< float >( this->m_cfg.max_distance.value ) / 0.01905f;

		const auto found = this->find_target( shoot_position, detection_angles, aim_fov, max_distance_units, local );
		if ( !found.valid || found.fov > trigger_fov )
		{
			this->m_trigger_start = -1.0f;
			this->m_trigger_pawn = 0;
			return;
		}

		if ( this->m_trigger_pawn != found.pawn || this->m_trigger_start < 0.0f )
		{
			this->m_trigger_pawn = found.pawn;
			this->m_trigger_start = now;
		}

		const auto elapsed_ms = ( now - this->m_trigger_start ) * 1000.0f;
		if ( elapsed_ms < static_cast< float >( std::max( 0, this->m_cfg.trigger_delay.value ) ) )
		{
			return;
		}

		cmd->buttons.value |= cstypes::command_buttons::in_attack;
		cmd->buttons.value_changed |= cstypes::command_buttons::in_attack;
		cmd->buttons.value_scroll |= cstypes::command_buttons::in_attack;
		write_cmd_angles( cmd, view_angles );

		const auto history_size = cmd->csgo_user_cmd.input_history_size( );
		if ( history_size > 0 )
		{
			cmd->csgo_user_cmd.set_attack1_start_history_index( history_size - 1 );
		}
	}


	void our_aim::on_create_move( systems::input::usercmd* cmd )
	{
		if ( !cmd )
		{
			return;
		}

		const auto& ctx = g_shared.ctx( );
		if ( !ctx.valid )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.is_alive || !local.pawn || !local.controller )
		{
			return;
		}

		const auto now = ctx.current_time;
		const auto dt = this->m_last_time > 0.0f
			? std::clamp( now - this->m_last_time, 0.0f, 0.1f )
			: ( 1.0f / 64.0f );
		this->m_last_time = now;

		auto view_angles = systems::g_input.get_view_angles( );
		const math::vector3 aim_punch = this->m_cfg.triggerbot.value ? g_shared.get_aim_punch( local.pawn ) : math::vector3{};

		if ( this->m_cfg.enabled.value && key_down( this->m_cfg.key.value ) && g_shared.can_shoot( cmd, local.controller, false ) )
		{
			const auto shoot_position = g_shared.get_interpolated_shoot_position( local.pawn, false );
			const auto max_distance_units = static_cast< float >( this->m_cfg.max_distance.value ) / 0.01905f;

			const auto found = this->find_target( shoot_position, view_angles, static_cast< float >( this->m_cfg.fov.value ), max_distance_units, local );
			if ( found.valid )
			{
				auto delta = found.angle - view_angles;
				math::helpers::normalize_angles( delta );

				const auto step = smooth_step( static_cast< float >( this->m_cfg.smooth.value ), dt );
				auto new_angles = view_angles + delta * step;
				new_angles.z = 0.0f;
				math::helpers::normalize_angles( new_angles );
				new_angles.x = std::clamp( new_angles.x, -89.0f, 89.0f );

				systems::g_input.set_view_angles( new_angles );
				write_cmd_angles( cmd, new_angles );
				view_angles = new_angles;
			}
		}

		this->run_triggerbot( cmd, view_angles, aim_punch, local );
	}

	void our_aim::on_render( xdraw::draw_list& draw_list )
	{
		if ( !this->m_cfg.enabled.value || !this->m_cfg.draw_fov.value )
		{
			return;
		}

		const auto& ctx = g_shared.ctx( );
		if ( !ctx.valid )
		{
			return;
		}

		const auto camera_fov = systems::g_view.fov( );
		if ( camera_fov <= 0.0f || camera_fov >= 179.0f )
		{
			return;
		}

		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		if ( screen_w <= 0 || screen_h <= 0 )
		{
			return;
		}

		const auto aim_fov_rad = math::helpers::deg_to_rad( this->m_cfg.fov.value );
		const auto camera_fov_rad = math::helpers::deg_to_rad( camera_fov );
		const auto radius = std::tanf( aim_fov_rad ) / std::tanf( camera_fov_rad * 0.5f ) * ( static_cast< float >( screen_w ) * 0.5f );
		if ( radius <= 0.5f || radius > 4000.0f )
		{
			return;
		}

		draw_list.circle( static_cast< float >( screen_w ) * 0.5f, static_cast< float >( screen_h ) * 0.5f, radius, this->m_cfg.fov_color.value, 1.5f, 64 );
	}

}

