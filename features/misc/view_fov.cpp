#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <core/settings.hpp>

#include <features/misc/utility_core.hpp>
#include <game/game_addresses.hpp>

namespace features::misc {
	namespace {
		constexpr std::ptrdiff_t k_fov_offset{ 0x498 };
		constexpr std::ptrdiff_t k_aspect_ratio_offset{ 0x4d4 };
		constexpr std::ptrdiff_t k_view_flags_offset{ 0x551 };
		constexpr std::uint8_t k_explicit_aspect_ratio_flag{ 1u << 1 };

		[[nodiscard]] float scale_horizontal_fov( float fov, float aspect_ratio )
		{
			constexpr auto degrees_to_half_radians{ std::numbers::pi_v<float> / 360.0f };
			constexpr auto half_radians_to_degrees{ 360.0f / std::numbers::pi_v<float> };
			constexpr auto four_by_three_inverse{ 0.75f };

			return std::atan( std::tan( fov * degrees_to_half_radians ) * aspect_ratio * four_by_three_inverse ) * half_radians_to_degrees;
		}
	}

	void camera::on_override_view( std::uintptr_t view_setup )
	{
		const auto local = systems::g_local.get( );
		if ( local.is_alive && !systems::g_local.is_in_cinematic( ) && local.team >= 2 && local.pawn )
		{
			this->do_thirdperson( view_setup, local.pawn );
			this->do_fov_change( view_setup, local.pawn );
		}
		else
		{
			this->m_current_distance = 0.0f;
		}

		this->do_aspect_ratio_change( view_setup );
	}

	void camera::update_fov_sensitivity( std::uintptr_t player_pawn ) const
	{
		if ( !settings::g_misc.m_camera.change_fov.value )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( player_pawn != local.pawn )
		{
			return;
		}

		const auto& cfg = settings::g_misc.m_camera;
		const auto is_scoped = memory::read<bool>( player_pawn + SCHEMA( "C_CSPlayerPawn", "m_bIsScoped"_hash ) );
		const auto target_fov = ( is_scoped && cfg.scoped_fov_override.value ) ? cfg.scoped_fov.value : cfg.fov.value;

		if ( is_scoped == this->m_cached_scoped && target_fov == this->m_cached_target_fov && this->m_cached_fov_sensitivity >= 0.0f )
		{
			const auto current_adjust = memory::read<float>( player_pawn + SCHEMA( "C_BasePlayerPawn", "m_flFOVSensitivityAdjust"_hash ) );
			if ( std::fabsf( current_adjust - this->m_cached_fov_sensitivity ) < 0.0001f )
			{
				return;
			}
		}

		this->m_cached_scoped = is_scoped;
		this->m_cached_target_fov = target_fov;

		const auto ratio = CONVAR ("zoom_sensitivity_ratio")->get<float>( );
		const auto desired = ratio * ( target_fov / 90.0f );

		this->m_cached_fov_sensitivity = desired;
		memory::write<float>( player_pawn + SCHEMA( "C_BasePlayerPawn", "m_flFOVSensitivityAdjust"_hash ), desired );
	}

	void camera::do_thirdperson( std::uintptr_t view_setup, std::uintptr_t local_pawn )
	{
		const auto& cfg = settings::g_misc.m_camera;

		const auto now = std::chrono::high_resolution_clock::now( );
		if ( this->m_last_time.time_since_epoch( ).count( ) == 0 )
		{
			this->m_last_time = now;
		}
		const float dt = std::clamp( std::chrono::duration<float>( now - this->m_last_time ).count( ), 0.0001f, 0.1f );
		this->m_last_time = now;

		const auto game_scene_node = memory::read<std::uintptr_t>( local_pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
		const auto origin = memory::read<math::vector3>( game_scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
		const auto view_offset = memory::read<math::vector3>( local_pawn + SCHEMA( "C_BaseModelEntity", "m_vecViewOffset"_hash ) );
		const auto eye_position = origin + view_offset;
		const auto view_angles = systems::g_input.get_view_angles( );

		math::vector3 forward{};
		math::helpers::angle_vectors_left( view_angles, &forward );

		float target_distance = 0.0f;
		if ( cfg.thirdperson.value )
		{
			target_distance = cfg.thirdperson_distance.value;

			const auto max_camera_pos = eye_position - forward * target_distance;
			const auto hull_size = cfg.thirdperson_hull_size.value;
			const auto mins = math::vector3{ -hull_size, -hull_size, -hull_size };
			const auto maxs = math::vector3{ hull_size, hull_size, hull_size };
			const auto result = systems::g_tracing.trace_hull( eye_position, max_camera_pos, mins, maxs, local_pawn );

			if ( result.fraction < 1.0f )
			{
				const auto world = systems::g_entities.get_by_index( 0 );
				if ( result.hit_entity == world || result.fraction < 0.999f )
				{
					target_distance = std::max( 0.0f, ( target_distance * result.fraction ) - 2.0f );
				}
			}
		}

		if ( cfg.smooth_transition.value )
		{
			const float speed = cfg.smooth_speed.value;
			const float interp_speed = ( target_distance < this->m_current_distance ) ? ( speed * 1.35f ) : speed;
			const float factor = 1.0f - std::exp( -interp_speed * dt );
			this->m_current_distance = std::lerp( this->m_current_distance, target_distance, factor );

			if ( std::abs( this->m_current_distance - target_distance ) < 0.05f )
			{
				this->m_current_distance = target_distance;
			}
		}
		else
		{
			this->m_current_distance = target_distance;
		}

		if ( this->m_current_distance <= 0.01f )
		{
			return;
		}

		const auto camera_position = eye_position - forward * this->m_current_distance;
		memory::write<math::vector3>( view_setup + 0x4a0, camera_position );
	}

	void camera::do_fov_change( std::uintptr_t view_setup, std::uintptr_t local_pawn ) const
	{
		const auto& cfg = settings::g_misc.m_camera;
		if ( !cfg.change_fov.value )
		{
			return;
		}

		const auto is_scoped = memory::read<bool>( local_pawn + SCHEMA( "C_CSPlayerPawn", "m_bIsScoped"_hash ) );
		const auto target_fov = ( is_scoped && cfg.scoped_fov_override.value ) ? cfg.scoped_fov.value : cfg.fov.value;

		memory::write<float>( view_setup + k_fov_offset, target_fov );

		this->update_fov_sensitivity( local_pawn );
	}

	void camera::do_aspect_ratio_change( std::uintptr_t view_setup )
	{
		const auto& cfg = settings::g_misc.m_camera;

		if ( cfg.change_aspect_ratio.value )
		{
			const auto base_fov = memory::read<float>( view_setup + k_fov_offset );
			const auto flags = memory::read<std::uint8_t>( view_setup + k_view_flags_offset );

			memory::write<float>( view_setup + k_fov_offset, scale_horizontal_fov( base_fov, cfg.aspect_ratio ) );
			memory::write<float>( view_setup + k_aspect_ratio_offset, cfg.aspect_ratio );
			memory::write<std::uint8_t>( view_setup + k_view_flags_offset, flags | k_explicit_aspect_ratio_flag );
		}
		else
		{
			const auto flags = memory::read<std::uint8_t>( view_setup + k_view_flags_offset );
			memory::write<std::uint8_t>( view_setup + k_view_flags_offset,
				flags & static_cast<std::uint8_t>( ~k_explicit_aspect_ratio_flag ) );
		}
	}

}
