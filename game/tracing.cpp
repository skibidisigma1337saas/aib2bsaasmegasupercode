#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <game/game_addresses.hpp>
#include <game/systems.hpp>

namespace systems {

	bool tracing::is_visible( const math::vector3& start, const math::vector3& end, std::uintptr_t target_entity, std::uintptr_t skip_entity, std::uintptr_t mask ) const
	{
		auto current_start = start;
		auto entity_to_skip = skip_entity;

		constexpr auto max_penetrations{ 3 };

		for ( auto i = 0; i < max_penetrations; ++i )
		{
			const auto result = this->trace( current_start, end, entity_to_skip, mask );

			if ( result.hit_entity == target_entity || result.fraction > 0.97f )
			{
				return true;
			}

			if ( !result.hit_entity )
			{
				break;
			}

			const auto hit_health = memory::safe_read<int>( result.hit_entity + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) ).value_or( 0 );
			if ( hit_health > 0 && hit_health <= 100 )
			{
				entity_to_skip = result.hit_entity;
				current_start = result.end_pos + ( end - current_start ).normalized( );
				continue;
			}

			break;
		}

		return false;
	}

	tracing::result tracing::trace( const math::vector3& start, const math::vector3& end, std::uintptr_t skip_entity, std::uintptr_t mask, std::uint8_t layer ) const
	{
		auto filter = this->make_filter( skip_entity, mask, layer );
		return this->trace( start, end, filter );
	}

	tracing::result tracing::trace( const math::vector3& start, const math::vector3& end, const filter& filter ) const
	{
		// a zeroed filter (pattern missing) has no vtable; handing it to the game faults
		// inside client.dll where nothing of ours can catch it.
		if ( !filter.vtable )
		{
			result miss{};
			miss.end_pos = end;
			miss.fraction = 1.0f;
			return miss;
		}

		ray ray{};
		result result{};
		result.end_pos = end;
		result.fraction = 1.0f;

		const auto fn = PATTERN( patterns::trace_ray );
		const auto trace_mgr = addresses::globals::game_trace_manager ? memory::safe_read<std::uintptr_t>( addresses::globals::game_trace_manager ).value_or( 0 ) : 0;
		if ( !fn || !trace_mgr )
		{
			return result;
		}

		__try
		{
			memory::call<bool>( fn, trace_mgr, &ray, &start, &end, &filter, &result );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			result.end_pos = end;
			result.fraction = 1.0f;
		}

		return result;
	}

	tracing::result tracing::trace_hull( const math::vector3& start, const math::vector3& end, const math::vector3& mins, const math::vector3& maxs, std::uintptr_t skip_entity, std::uintptr_t mask, std::uint8_t layer ) const
	{
		const auto filter = this->make_filter( skip_entity, mask, layer );
		return this->trace_hull( start, end, mins, maxs, filter );
	}

	tracing::result tracing::trace_hull( const math::vector3& start, const math::vector3& end, const math::vector3& mins, const math::vector3& maxs, const filter& filter ) const
	{
		if ( !filter.vtable )
		{
			result miss{};
			miss.end_pos = end;
			miss.fraction = 1.0f;
			return miss;
		}

		ray ray{};
		ray.mins = mins;
		ray.maxs = maxs;
		ray.type = 2;

		result result{};
		result.end_pos = end;
		result.fraction = 1.0f;

		const auto fn = PATTERN( patterns::trace_ray );
		const auto trace_mgr = addresses::globals::game_trace_manager ? memory::safe_read<std::uintptr_t>( addresses::globals::game_trace_manager ).value_or( 0 ) : 0;
		if ( !fn || !trace_mgr )
		{
			return result;
		}

		__try
		{
			memory::call<bool>( fn, trace_mgr, &ray, &start, &end, &filter, &result );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			result.end_pos = end;
			result.fraction = 1.0f;
		}

		return result;
	}

	tracing::result tracing::trace_sphere( const math::vector3& start, const math::vector3& end, float radius, const filter& filter ) const
	{
		if ( !filter.vtable )
		{
			result miss{};
			miss.end_pos = end;
			miss.fraction = 1.0f;
			return miss;
		}

		ray ray{};
		ray.mins = {};
		*reinterpret_cast< float* >( reinterpret_cast< std::uintptr_t >( &ray ) + 12 ) = radius;
		ray.type = 1;

		result result{};
		result.end_pos = end;
		result.fraction = 1.0f;

		const auto fn = PATTERN( patterns::trace_ray );
		const auto trace_mgr = addresses::globals::game_trace_manager ? memory::safe_read<std::uintptr_t>( addresses::globals::game_trace_manager ).value_or( 0 ) : 0;
		if ( !fn || !trace_mgr )
		{
			return result;
		}

		__try
		{
			memory::call<bool>( fn, trace_mgr, &ray, &start, &end, &filter, &result );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			result.end_pos = end;
			result.fraction = 1.0f;
		}

		return result;
	}

	tracing::result tracing::trace_to_entity( const math::vector3& start, const math::vector3& end, std::uintptr_t target_entity, std::uintptr_t skip_entity, std::uintptr_t mask, std::uint8_t layer ) const
	{
		const auto filter = this->make_filter( skip_entity, mask, layer );
		return this->trace_to_entity( start, end, target_entity, filter );
	}

	tracing::result tracing::trace_to_entity( const math::vector3& start, const math::vector3& end, std::uintptr_t target_entity, const filter& filter ) const
	{
		if ( !filter.vtable )
		{
			result miss{};
			miss.end_pos = end;
			miss.fraction = 1.0f;
			return miss;
		}

		ray ray{};
		result result{};
		result.end_pos = end;
		result.fraction = 1.0f;

		const auto fn = PATTERN( patterns::trace_ray_entity );
		const auto trace_mgr = addresses::globals::game_trace_manager ? memory::safe_read<std::uintptr_t>( addresses::globals::game_trace_manager ).value_or( 0 ) : 0;
		if ( !fn || !trace_mgr )
		{
			return result;
		}

		__try
		{
			memory::call<bool>( fn, trace_mgr, &ray, &start, &end, target_entity, &filter, &result );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			result.end_pos = end;
			result.fraction = 1.0f;
		}

		return result;
	}

	tracing::filter tracing::make_filter( std::uintptr_t skip_entity, std::uintptr_t mask, std::uint8_t layer, int type ) const
	{
		filter filter{};

		const auto fn = PATTERN( patterns::trace_filter_init );
		if ( fn )
		{
			__try
			{
				memory::call<void>( fn, &filter, skip_entity, mask, layer, type );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
			}
		}

		return filter;
	}

	tracing::filter tracing::make_filter( std::uintptr_t skip_entity, std::uintptr_t mask, std::uint8_t layer ) const
	{
		filter filter{};

		const auto fn = PATTERN( patterns::trace_filter_init );
		if ( fn )
		{
			__try
			{
				memory::call<void>( fn, &filter, skip_entity, mask, layer, 7 );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
			}
		}

		return filter;
	}

	tracing::player_movement_filter tracing::make_player_movement_filter( std::uintptr_t entity, std::uintptr_t mask, std::uint8_t collision_group ) const
	{
		player_movement_filter filter{};

		memory::call<void>(PATTERN (patterns::trace_filter_set_collision), &filter, entity, mask, static_cast< int >( collision_group ) );

		return filter;
	}

	tracing::result tracing::trace_player_bbox( const math::vector3& start, const math::vector3& end, const bbox_collision& bbox, const player_movement_filter& filter, std::uintptr_t movement_services ) const
	{
		alignas( 16 ) std::uint8_t raw_result[ 0x400 ]{};
		result result{};
		result.fraction = 1.0f;
		result.end_pos = end;

		const auto fn = PATTERN( patterns::trace_hull );
		if ( !fn || !movement_services )
			return result;

		__try
		{
			memory::call<void>( fn, movement_services + 0x7b0, raw_result, &start, &end, &bbox, &filter );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return result;
		}

		std::memcpy( &result.hit_entity, raw_result + 0x08, sizeof( std::uintptr_t ) );
		std::memcpy( &result.end_pos, raw_result + 0x84, sizeof( math::vector3 ) );
		std::memcpy( &result.normal, raw_result + 0x90, sizeof( math::vector3 ) );
		std::memcpy( &result.position, raw_result + 0x9c, sizeof( math::vector3 ) );
		std::memcpy( &result.fraction, raw_result + 0xac, sizeof( float ) );
		result.all_solid = raw_result[ 0xbb ] != 0;

		return result;
	}

	void tracing::setup_trace( trace_data* trace_data, const math::vector3& start, const math::vector3& delta, const filter& filter, int penetration_count, bool trace_world ) const
	{
		memory::call<void>(PATTERN (patterns::trace_bullet_data_init), trace_data, start, delta, filter, penetration_count, trace_world );
	}

	void tracing::init_result( result* trace_result ) const
	{
		memory::call<void>(PATTERN (patterns::trace_bullet_free), trace_result );
	}

	void tracing::finalize_trace( trace_data* trace_data, result* hit, float unknown_float, void* unknown ) const
	{
		memory::call<void>(PATTERN (patterns::trace_bullet_update), trace_data, hit, unknown_float, unknown );
	}

}
