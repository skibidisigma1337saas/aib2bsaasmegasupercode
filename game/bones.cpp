#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>

#include <game/systems.hpp>

namespace systems {

	bones::data bones::get( std::uintptr_t entity, std::uint32_t bone_id )
	{
		data result{};

		auto count{ 0 };
		const auto cache = this->get_bone_cache( entity, &count );

		if ( !cache || bone_id >= count )
		{
			return result;
		}

		const auto& bone = *reinterpret_cast< data* >( cache + static_cast< std::size_t >( bone_id ) * sizeof( data ) );
		result.position = bone.position;
		result.rotation = bone.rotation;

		return result;
	}

	std::array<bones::data, 32> bones::get_skeleton( std::uintptr_t entity )
	{
		static constexpr std::array<std::uint32_t, 21> k_bones
		{
			cstypes::bone_ids::pelvis,
			cstypes::bone_ids::spine_1,
			cstypes::bone_ids::spine_2,
			cstypes::bone_ids::spine_3,
			cstypes::bone_ids::spine_4,
			cstypes::bone_ids::neck,
			cstypes::bone_ids::head,
			cstypes::bone_ids::left_clavicle,
			cstypes::bone_ids::left_shoulder,
			cstypes::bone_ids::left_elbow,
			cstypes::bone_ids::left_hand,
			cstypes::bone_ids::right_clavicle,
			cstypes::bone_ids::right_shoulder,
			cstypes::bone_ids::right_elbow,
			cstypes::bone_ids::right_hand,
			cstypes::bone_ids::left_hip,
			cstypes::bone_ids::left_knee,
			cstypes::bone_ids::left_foot,
			cstypes::bone_ids::right_hip,
			cstypes::bone_ids::right_knee,
			cstypes::bone_ids::right_foot
		};

		std::array<data, 32> skeleton{};

		auto count{ 0 };
		const auto cache = this->get_bone_cache( entity, &count );

		if ( !cache || count <= 0 )
		{
			return skeleton;
		}

		for ( const auto bone_id : k_bones )
		{
			if ( bone_id >= count )
			{
				continue;
			}

			const auto& bone = *reinterpret_cast< data* >( cache + static_cast< std::size_t >( bone_id ) * sizeof( data ) );
			skeleton[ bone_id ].position = bone.position;
			skeleton[ bone_id ].rotation = bone.rotation;
		}

		return skeleton;
	}

	std::uintptr_t bones::get_bone_cache( std::uintptr_t entity, int* out_count )
	{
		// called from the render thread too: a dead pawn or a node torn down mid-frame
		// must not fault the draw list.
		const auto game_scene_node = memory::safe_read<std::uintptr_t>( entity + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
		if ( !game_scene_node || !memory::is_valid_address( game_scene_node ) )
		{
			return 0;
		}

		const auto model_state = game_scene_node + SCHEMA( "CSkeletonInstance", "m_modelState"_hash );
		const auto bone_cache = memory::safe_read<std::uintptr_t>( model_state + 0x80 ).value_or( 0 );
		if ( !bone_cache || !memory::is_valid_address( bone_cache ) )
		{
			return 0;
		}

		if ( out_count )
		{
			const auto count = memory::safe_read<int>( model_state + 0x8c ).value_or( 0 );
			*out_count = count > 0 ? std::min( count, 256 ) : 0;
		}

		return bone_cache;
	}

}
