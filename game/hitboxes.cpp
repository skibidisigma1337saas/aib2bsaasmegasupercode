#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>

#include <game/systems.hpp>

namespace systems {

    hitboxes::set hitboxes::query( std::uintptr_t game_scene_node, bool seh )
    {
        (void)seh;
        set result{};

        if ( !game_scene_node || !memory::is_valid_address( game_scene_node ) )
        {
            return result;
        }

        // every read goes through safe_read: the pointer chain lives in game memory
        // and a stale/invalid node must never take the caller down.
        const auto read_ptr = [ ]( std::uintptr_t address ) -> std::uintptr_t
        {
            return memory::safe_read<std::uintptr_t>( address ).value_or( 0 );
        };
        const auto read_i32 = [ ]( std::uintptr_t address ) -> int
        {
            return memory::safe_read<int>( address ).value_or( 0 );
        };
        const auto read_f32 = [ ]( std::uintptr_t address ) -> float
        {
            return memory::safe_read<float>( address ).value_or( 0.0f );
        };

        auto model_handle = read_ptr( game_scene_node + 0x1E0 );
        if ( !model_handle )
        {
            model_handle = read_ptr( game_scene_node + 0x210 );
        }

        if ( !model_handle || !memory::is_valid_address( model_handle ) )
        {
            return result;
        }

        const auto cmodel = read_ptr( model_handle );
        if ( !cmodel || !memory::is_valid_address( cmodel ) )
        {
            return result;
        }

        const auto render_mesh_array = read_ptr( cmodel + 0x78 );
        if ( !render_mesh_array || !memory::is_valid_address( render_mesh_array ) )
        {
            return result;
        }

        const auto render_meshes = read_ptr( render_mesh_array );
        if ( !render_meshes || !memory::is_valid_address( render_meshes ) )
        {
            return result;
        }

        std::uintptr_t hitbox_set{};

        const auto set_count = read_i32( render_meshes + 0x174 );
        if ( set_count > 0 && set_count <= 32 )
        {
            const auto storage_flags = memory::safe_read<std::uint32_t>( render_meshes + 0x164 ).value_or( 0u );
            hitbox_set = ( storage_flags & 0x7fffffff )
                ? read_ptr( render_meshes + 0x168 )
                : render_meshes + 0x168;
        }

        if ( !hitbox_set )
        {
            hitbox_set = read_ptr( render_meshes + 0x150 );
        }

        if ( !hitbox_set || !memory::is_valid_address( hitbox_set ) )
        {
            return result;
        }

        const auto count = read_i32( hitbox_set + 0x28 );
        if ( count <= 0 || count > 20 )
        {
            return result;
        }

        const auto array_ptr = read_ptr( hitbox_set + 0x30 );
        if ( !array_ptr || !memory::is_valid_address( array_ptr ) )
        {
            return result;
        }

        const auto remap_count = read_i32( cmodel + 0x220 );
        const auto remap_table = read_ptr( cmodel + 0x228 );
        const auto mesh_a = read_ptr( cmodel + 0x240 );
        const auto mesh_b = read_ptr( cmodel + 0x2F0 );

        constexpr auto k_hitbox_stride{ 0x70 };

        for ( auto i = 0; i < count; ++i )
        {
            const auto base = array_ptr + static_cast< std::size_t >( i ) * k_hitbox_stride;

            auto bone = -1;

            if ( remap_table && mesh_a && mesh_b && remap_count > 0 )
            {
                const auto hb_idx = memory::safe_read<std::uint16_t>( base + 0x48 ).value_or( 0 );
                const auto ofs_a = memory::safe_read<std::uint16_t>( mesh_a ).value_or( 0 );
                const auto ofs_b = memory::safe_read<std::uint16_t>( mesh_b ).value_or( 0 );
                const auto slot = static_cast< std::size_t >( hb_idx + ofs_a + ofs_b );

                if ( slot < static_cast< std::size_t >( remap_count ) )
                {
                    bone = memory::safe_read<std::int16_t>( remap_table + 2 * slot ).value_or( -1 );
                }
            }

            if ( bone < 0 )
            {
                continue;
            }

            const auto radius = read_f32( base + 0x30 );
            if ( radius < 0.0f || radius > 100.0f )
            {
                continue;
            }

            if ( result.count >= static_cast< int >( result.entries.size( ) ) )
            {
                break;
            }

            auto& hb = result.entries[ result.count++ ];
            hb.index = i;
            hb.bone = bone;
            hb.mins = memory::safe_read<math::vector3>( base + 0x18 ).value_or( math::vector3{} );
            hb.maxs = memory::safe_read<math::vector3>( base + 0x24 ).value_or( math::vector3{} );
            hb.radius = radius;
            hb.shape_type = memory::safe_read<std::uint8_t>( base + 0x3C ).value_or( 0 );
            hb.translation_only = memory::safe_read<std::uint8_t>( base + 0x3D ).value_or( 0 ) != 0;
        }

        return result;
    }

	int hitboxes::hitgroup_from_hitbox( int hitbox )
	{
		switch ( hitbox )
		{
		case 0:  return 1;
		case 1:  return 8;
		case 2:  return 3;
		case 3:  return 3;
		case 4:  return 2;
		case 5:  return 2;
		case 6:  return 2;
		case 7:  return 7;
		case 8:  return 6;
		case 9:  return 7;
		case 10: return 6;
		case 11: return 7;
		case 12: return 6;
		case 13: return 5;
		case 14: return 4;
		case 15: return 5;
		case 16: return 5;
		case 17: return 4;
		case 18: return 4;
		default: return 0;
		}
	}

	const char* hitboxes::hitgroup_to_name( int hitgroup )
	{
		constexpr const char* k_names[ ]{ "body", "head", "chest", "stomach", "left arm", "right arm", "left leg", "right leg", "neck" };
		return hitgroup < 9 ? k_names[ hitgroup ] : "body";
	}

}
