#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <game/systems.hpp>
#include <core/settings.hpp>
#include <game/game_addresses.hpp>
#include <features/world/atmosphere.hpp>

namespace features::world {
	namespace {
		struct particle_transform {
			float px{};
			float py{};
			float pz{};
			float pw{};
			float qx{};
			float qy{};
			float qz{};
			float qw{ 1.0f };
		};
		static_assert (sizeof (particle_transform) == 0x20);
	}

	void weather::on_frame_stage_notify( )
	{

		this->update_environment( );

		if ( !settings::g_world.m_weather.enabled.value )
		{
			if ( this->m_effect_index != invalid_effect_index )
			{
				this->release_particles( );
			}

			this->m_last_particle_type = -1;
			return;
		}

		const auto game_rules = memory::read<std::uintptr_t>( addresses::globals::game_rules );
		if ( !game_rules )
		{
			this->release_particles( );
			return;
		}

		const auto round_start_time = memory::read<float>( game_rules + SCHEMA( "C_CSGameRules", "m_fRoundStartTime"_hash ) );
		if ( round_start_time != this->m_last_round_start_time )
		{
			this->release_particles( );
			this->m_last_round_start_time = round_start_time;
		}

		this->update_particles( );
	}

	void weather::update_environment( )
	{
		struct map_info_originals
		{
			bool rain_trace_to_sky{};
			float rain{};
			float ripple{};
			float ripple_direction{};
			float coverage{};
			float drying{};
		};
		struct env_wind_originals
		{
			std::uint16_t min_wind{};
			std::uint16_t max_wind{};
			std::uint16_t initial_direction{};
			float initial_speed{};
		};
		static std::unordered_map<std::uintptr_t, map_info_originals> map_info_cache;
		static std::unordered_map<std::uintptr_t, env_wind_originals> wind_cache;
		static ULONGLONG last_scan{};
		static std::uintptr_t cached_game_rules{};

		const auto now = GetTickCount64( );
		const bool scan_entities = now - last_scan >= 250;
		if ( scan_entities )
		{
			last_scan = now;
		}
		const auto game_rules = memory::safe_read<std::uintptr_t>( addresses::globals::game_rules ).value_or( 0 );
		if ( cached_game_rules && game_rules != cached_game_rules )
		{

			map_info_cache.clear( );
			wind_cache.clear( );
		}
		cached_game_rules = game_rules;

		const auto& config = settings::g_world.m_weather;
		const bool wetness_enabled = config.wetness.value;
		const bool wind_enabled = config.wind.value;
		const auto wetness = std::clamp( config.wetness_density.value / 3.0f, 0.0f, 1.0f );
		const auto drying = std::clamp( 1.0f - config.wetness_speed.value, 0.0f, 1.0f );
		const auto angle = std::fmod( config.wind_direction.value, 360.0f );
		const auto direction = static_cast<std::uint16_t>(
			static_cast<int>( std::lround( angle < 0.0f ? angle + 360.0f : angle ) ) % 360 );
		const auto strength = static_cast<std::uint16_t>(
			std::clamp( std::lround( config.wind_strength.value * 100.0f ), 0l, 65535l ) );

		if ( !scan_entities )
		{
			for ( const auto& [entity, original] : map_info_cache )
			{
				(void)memory::safe_write<bool>( entity + 0x619, wetness_enabled ? true : original.rain_trace_to_sky );
				(void)memory::safe_write<float>( entity + 0x61C, wetness_enabled ? wetness : original.rain );
				(void)memory::safe_write<float>( entity + 0x620, wetness_enabled ? wetness : original.ripple );
				(void)memory::safe_write<float>( entity + 0x624, original.ripple_direction );
				(void)memory::safe_write<float>( entity + 0x628, wetness_enabled ? wetness : original.coverage );
				(void)memory::safe_write<float>( entity + 0x62C, wetness_enabled ? drying : original.drying );
			}
			for ( const auto& [entity, original] : wind_cache )
			{
				(void)memory::safe_write<std::uint16_t>( entity + 0x610, wind_enabled ? strength : original.min_wind );
				(void)memory::safe_write<std::uint16_t>( entity + 0x612, wind_enabled ? strength : original.max_wind );
				(void)memory::safe_write<std::uint16_t>( entity + 0x62A, wind_enabled ? direction : original.initial_direction );
				(void)memory::safe_write<float>( entity + 0x62C, wind_enabled ? config.wind_strength.value : original.initial_speed );
			}
			return;
		}

		for ( int index = 0; index < 2048; ++index )
		{
			const auto entity = systems::g_entities.get_by_index( index );
			if ( !entity )
			{
				continue;
			}

			const auto* name = systems::g_entities.get_schema_name( entity );
			if ( !name )
			{
				continue;
			}

			if ( std::strcmp( name, "CMapInfo" ) == 0 )
			{
				constexpr std::uintptr_t rain_trace_to_sky_offset = 0x619;
				constexpr std::uintptr_t rain_offset = 0x61C;
				constexpr std::uintptr_t ripple_offset = 0x620;
				constexpr std::uintptr_t ripple_direction_offset = 0x624;
				constexpr std::uintptr_t coverage_offset = 0x628;
				constexpr std::uintptr_t drying_offset = 0x62C;
				auto [it, inserted] = map_info_cache.try_emplace( entity );
				if ( inserted )
				{
					it->second = {
						memory::safe_read<bool>( entity + rain_trace_to_sky_offset ).value_or( false ),
						memory::safe_read<float>( entity + rain_offset ).value_or( 0.0f ),
						memory::safe_read<float>( entity + ripple_offset ).value_or( 0.0f ),
						memory::safe_read<float>( entity + ripple_direction_offset ).value_or( 0.0f ),
						memory::safe_read<float>( entity + coverage_offset ).value_or( 0.0f ),
						memory::safe_read<float>( entity + drying_offset ).value_or( 0.0f )
					};
				}

				const auto& original = it->second;
				(void)memory::safe_write<bool>( entity + rain_trace_to_sky_offset,
					wetness_enabled ? true : original.rain_trace_to_sky );
				(void)memory::safe_write<float>( entity + rain_offset, wetness_enabled ? wetness : original.rain );
				(void)memory::safe_write<float>( entity + ripple_offset, wetness_enabled ? wetness : original.ripple );
				(void)memory::safe_write<float>( entity + ripple_direction_offset, original.ripple_direction );
				(void)memory::safe_write<float>( entity + coverage_offset, wetness_enabled ? wetness : original.coverage );
				(void)memory::safe_write<float>( entity + drying_offset, wetness_enabled ? drying : original.drying );
			}
			else if ( std::strcmp( name, "C_EnvWind" ) == 0 || std::strcmp( name, "C_EnvWindClientside" ) == 0 )
			{
				constexpr std::uintptr_t shared_offset = 0x600;
				constexpr std::uintptr_t min_wind_offset = shared_offset + 0x10;
				constexpr std::uintptr_t max_wind_offset = shared_offset + 0x12;
				constexpr std::uintptr_t initial_direction_offset = shared_offset + 0x2A;
				constexpr std::uintptr_t initial_speed_offset = shared_offset + 0x2C;
				auto [it, inserted] = wind_cache.try_emplace( entity );
				if ( inserted )
				{
					it->second = {
						memory::safe_read<std::uint16_t>( entity + min_wind_offset ).value_or( 0 ),
						memory::safe_read<std::uint16_t>( entity + max_wind_offset ).value_or( 0 ),
						memory::safe_read<std::uint16_t>( entity + initial_direction_offset ).value_or( 0 ),
						memory::safe_read<float>( entity + initial_speed_offset ).value_or( 0.0f )
					};
				}

				const auto& original = it->second;
				(void)memory::safe_write<std::uint16_t>( entity + min_wind_offset, wind_enabled ? strength : original.min_wind );
				(void)memory::safe_write<std::uint16_t>( entity + max_wind_offset, wind_enabled ? strength : original.max_wind );
				(void)memory::safe_write<std::uint16_t>( entity + initial_direction_offset, wind_enabled ? direction : original.initial_direction );
				(void)memory::safe_write<float>( entity + initial_speed_offset,
					wind_enabled ? config.wind_strength.value : original.initial_speed );
			}
		}
	}

	void weather::release( )
	{
		this->release_particles( );
	}

	void weather::create_particle( )
	{
		const auto particle_manager = memory::read<std::uintptr_t>( addresses::globals::particle_manager );
		if ( !particle_manager )
		{
			return;
		}

		std::string particle_path = "";

		switch ( settings::g_world.m_weather.type )
		{
		case settings::world::weather::weather_type::snow:
			particle_path = xs( "particles/embedded/snow.vpcf" );
			break;
		case settings::world::weather::weather_type::rain:
			particle_path = xs( "particles/embedded/rain.vpcf" );
			break;
		case settings::world::weather::weather_type::stars:
			particle_path = xs( "particles/embedded/stars.vpcf" );
			break;
		default:
			return;
		}

		struct buffer_string
		{
			std::uint32_t m_unknown1{};
			std::uint32_t m_unknown2{ 0xc00000c8 };

			union
			{
				std::uintptr_t m_str_ptr;
				std::uint8_t data[ 0xc8 ];
			};

			std::uintptr_t m_unknown3{};
			std::uintptr_t m_unknown4{};
		} buffer;

		memory::call<void>(PATTERN (patterns::init_particle_path_buffer_alt), &buffer, particle_path.c_str() );

		buffer.m_unknown4 = 'fcpv';

		memory::call<void>(PATTERN (patterns::resource_system_load), addresses::globals::resource_system, &buffer, "" );

		auto effect_index{ invalid_effect_index };
		memory::call<int*>(PATTERN (patterns::particle_create_effect), particle_manager, &effect_index, particle_path.c_str (), 8, 0ll, 0ll, 0ll, 0 );

		this->m_effect_index = effect_index;
		this->m_last_particle_type = static_cast< int >( settings::g_world.m_weather.type.value );
	}

	void weather::update_particles( )
	{
		const auto current_type = static_cast< int >( settings::g_world.m_weather.type.value );

		if ( this->m_effect_index != invalid_effect_index && this->m_last_particle_type != current_type )
		{
			this->release_particles( );
		}

		if ( this->m_effect_index == invalid_effect_index )
		{
			this->create_particle( );

			if ( this->m_effect_index == invalid_effect_index )
			{
				return;
			}
		}

		const auto particle_manager = memory::read<std::uintptr_t>( addresses::globals::particle_manager );
		const auto view_pawn = systems::g_local.get( ).view_pawn( );

		if ( !view_pawn || !particle_manager )
		{
			return;
		}

		const auto game_scene_node = memory::read<std::uintptr_t>( view_pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
		if ( !game_scene_node )
		{
			return;
		}

		const auto origin = memory::read<math::vector3>( game_scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
		const auto& weather = settings::g_world.m_weather;
		if ( weather.type.value == settings::world::weather::weather_type::rain && weather.wind.value )
		{
			const auto direction = weather.wind_direction.value * ( std::numbers::pi_v<float> / 180.0f );
			const auto strength = std::clamp( weather.wind_strength.value / 5.0f, 0.0f, 1.0f );
			const auto turbulence = std::clamp( weather.wind_turbulence.value / 5.0f, 0.0f, 1.0f );
			float vx = strength * std::cos( direction );
			float vy = strength * std::sin( direction );

			if ( turbulence > 0.0f )
			{
				const auto time = static_cast<double>( GetTickCount64( ) ) * 0.0006;
				const auto noise_x = static_cast<float>(
					0.60 * std::sin( time * 0.90 + 0.3 ) +
					0.30 * std::sin( time * 2.30 + 1.7 ) +
					0.15 * std::sin( time * 5.10 + 4.2 ) );
				const auto noise_y = static_cast<float>(
					0.60 * std::sin( time * 1.10 + 2.0 ) +
					0.30 * std::sin( time * 2.70 + 0.5 ) +
					0.15 * std::sin( time * 4.60 + 3.1 ) );
				vx += turbulence * 0.9f * noise_x;
				vy += turbulence * 0.9f * noise_y;
			}

			const auto magnitude = std::min( std::sqrt( vx * vx + vy * vy ), 1.0f );
			const auto tilt = magnitude * 80.0f * ( std::numbers::pi_v<float> / 180.0f );
			const auto heading = vx != 0.0f || vy != 0.0f ? std::atan2( vy, vx ) : 0.0f;
			const auto sine = std::sin( tilt * 0.5f );
			const particle_transform transform{
				origin.x, origin.y, origin.z, 0.0f,
				std::sin( heading ) * sine,
				-std::cos( heading ) * sine,
				0.0f,
				std::cos( tilt * 0.5f )
			};
			memory::call<bool>( PATTERN( patterns::particle_set_transform ), particle_manager, this->m_effect_index, 0, &transform, 0 );
		}
		else
		{
			memory::call<bool>( PATTERN( patterns::particle_set_control_point ), particle_manager, this->m_effect_index, 0, &origin, 0 );
		}

		const auto color = math::vector3{ static_cast< float >( settings::g_world.m_weather.color.value.r ), static_cast< float >( settings::g_world.m_weather.color.value.g ), static_cast< float >( settings::g_world.m_weather.color.value.b ) };
		memory::call<bool>(PATTERN (patterns::particle_set_control_point), particle_manager, this->m_effect_index, 1, &color, 0 );
	}

	void weather::release_particles( )
	{
		if ( this->m_effect_index == invalid_effect_index )
		{
			return;
		}

		const auto particle_manager = memory::read<std::uintptr_t>( addresses::globals::particle_manager );
		if ( particle_manager )
		{
			memory::call<void>(PATTERN (patterns::particle_destroy_effect), particle_manager, this->m_effect_index, true, true );
		}

		this->m_effect_index = invalid_effect_index;
		this->m_last_particle_type = -1;
		this->m_particle_loaded = false;
	}

}
