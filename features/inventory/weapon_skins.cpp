#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <game/game_addresses.hpp>
#include <features/inventory/econ_attrs.hpp>

namespace features::changer {

	namespace detail {

		inline static std::uint32_t murmurhash2_lower( const char* str, int len, std::uint32_t seed )
		{
			constexpr auto m{ 0x5bd1e995 };
			constexpr auto r{ 24 };

			auto h = seed ^ len;
			auto i{ 0 };

			while ( len >= 4 )
			{
				auto k =
					static_cast< std::uint32_t >( ( str[ i ] >= 'A' && str[ i ] <= 'Z' ) ? str[ i ] + 32 : str[ i ] ) |
					( static_cast< std::uint32_t >( ( str[ i + 1 ] >= 'A' && str[ i + 1 ] <= 'Z' ) ? str[ i + 1 ] + 32 : str[ i + 1 ] ) << 8 ) |
					( static_cast< std::uint32_t >( ( str[ i + 2 ] >= 'A' && str[ i + 2 ] <= 'Z' ) ? str[ i + 2 ] + 32 : str[ i + 2 ] ) << 16 ) |
					( static_cast< std::uint32_t >( ( str[ i + 3 ] >= 'A' && str[ i + 3 ] <= 'Z' ) ? str[ i + 3 ] + 32 : str[ i + 3 ] ) << 24 );

				k *= m;
				k ^= k >> r;
				k *= m;

				h *= m;
				h ^= k;

				i += 4;
				len -= 4;
			}

			switch ( len )
			{
			case 3: h ^= static_cast< std::uint32_t >( ( str[ i + 2 ] >= 'A' && str[ i + 2 ] <= 'Z' ) ? str[ i + 2 ] + 32 : str[ i + 2 ] ) << 16; [[fallthrough]];
			case 2: h ^= static_cast< std::uint32_t >( ( str[ i + 1 ] >= 'A' && str[ i + 1 ] <= 'Z' ) ? str[ i + 1 ] + 32 : str[ i + 1 ] ) << 8; [[fallthrough]];
			case 1: h ^= static_cast< std::uint32_t >( ( str[ i ] >= 'A' && str[ i ] <= 'Z' ) ? str[ i ] + 32 : str[ i ] ); h *= m;
			}

			h ^= h >> 13;
			h *= m;
			h ^= h >> 15;

			return h;
		}

		inline static std::uint32_t make_subclass_token( std::int16_t def_index )
		{
			const auto s = std::to_string( def_index );
			return murmurhash2_lower( s.c_str( ), static_cast< int >( s.length( ) ), 0x31415926 );
		}

	}

	namespace {
		constexpr int k_skin_reapply_frames = 8;
	}

	void guns::on_frame_stage_notify( )
	{
		this->process_hud_clear( );

		const auto local = systems::g_local.get( );
		if ( local.controller && memory::is_valid_address( local.controller ) )
		{
			this->sync_lobby_inventory( local.controller );
		}

		if ( !local.is_alive || systems::g_local.is_in_cinematic( ) || !local.pawn || !local.controller )
		{
			return;
		}

		const auto weapon_services = memory::safe_read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pWeaponServices"_hash ) ).value_or( 0 );
		if ( !memory::is_valid_address( weapon_services ) )
		{
			return;
		}

		const auto weapons_base = weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hMyWeapons"_hash );
		const auto weapons_size = memory::safe_read<int>( weapons_base ).value_or( 0 );
		const auto weapons_data = memory::safe_read<std::uintptr_t>( weapons_base + 0x8 ).value_or( 0 );

		if ( !memory::is_valid_address( weapons_data ) || weapons_size <= 0 )
		{
			return;
		}

		const auto steam_id = memory::safe_read<std::uintptr_t>( local.controller + SCHEMA( "CBasePlayerController", "m_steamID"_hash ) ).value_or( 0 );
		const auto account_id = static_cast< std::uint32_t >( steam_id & 0xffffffff );
		const auto active_handle = memory::safe_read<std::uint32_t>( weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hActiveWeapon"_hash ) ).value_or( 0 );
		const auto active_weapon = systems::g_entities.lookup( active_handle );

		if ( this->m_tracked_pawn != local.pawn )
		{
			this->m_weapon_update_frames.clear( );
			this->m_last_active_handle = 0;
			this->m_tracked_pawn = local.pawn;
		}

		for ( auto i = 0; i < weapons_size; ++i )
		{
			const auto handle = memory::safe_read<std::uint32_t>( weapons_data + i * sizeof( std::uint32_t ) ).value_or( 0 );
			const auto weapon = systems::g_entities.lookup( handle );

			if ( !weapon || !memory::is_valid_address( weapon ) )
			{
				continue;
			}

			const auto iv = weapon + SCHEMA( "C_EconEntity", "m_AttributeManager"_hash ) + SCHEMA( "C_AttributeContainer", "m_Item"_hash );
			const auto current_def_index = memory::safe_read<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
			const auto current_def = g_econ_item_system.find_def( static_cast< std::int16_t >( current_def_index ) );

			if ( !current_def || current_def->category != econ_item_system::item_category::gun )
			{
				continue;
			}

			const auto skin_it = settings::g_changer.skins.data.find( current_def_index );
			if ( skin_it == settings::g_changer.skins.data.end( ) || skin_it->second.paint_kit_id <= 0 )
			{
				continue;
			}

			const auto& skin = skin_it->second;

			const auto cur_pk = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
			const auto cur_seed = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ) ).value_or( 0 );
			const auto cur_wear = memory::safe_read<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ) ).value_or( 0.0f );
			const auto id_high = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ) ).value_or( 0 );
			const auto id_low = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ) ).value_or( 0 );
			const auto initialized = memory::safe_read<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ) ).value_or( false );
			const auto attr_init = memory::safe_read<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ) ).value_or( false );

			const auto resolved_paint_kit = g_econ_item_system.resolve_variant( skin.paint_kit_id, skin.variant );

			const bool state_changed = ( cur_pk != resolved_paint_kit )
			                        || ( cur_seed != skin.seed )
			                        || ( std::abs( cur_wear - skin.wear ) > 0.0001f )
			                        || ( id_high != 0xFFFFFFFF )
			                        || ( id_low != 0xFFFFFFFF )
			                        || !initialized
			                        || !attr_init;

			auto& update_frames = this->m_weapon_update_frames[ handle ];
			if ( state_changed )
			{
				update_frames = k_skin_reapply_frames;
			}

			if ( update_frames <= 0 )
			{
				continue;
			}

			this->apply( weapon, iv, handle, active_handle, local.pawn, &skin, account_id, static_cast< std::int16_t >( current_def_index ) );
			update_frames--;
		}

		if ( active_handle != this->m_last_active_handle )
		{
			this->m_last_active_handle = active_handle;

			if ( active_weapon && memory::is_valid_address( active_weapon ) )
			{
				const auto iv = active_weapon + SCHEMA( "C_EconEntity", "m_AttributeManager"_hash ) + SCHEMA( "C_AttributeContainer", "m_Item"_hash );
				const auto def_index = memory::safe_read<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
				const auto def = g_econ_item_system.find_def( static_cast< std::int16_t >( def_index ) );

				if ( def && def->category == econ_item_system::item_category::gun )
				{
					this->m_weapon_update_frames[ active_handle ] = k_skin_reapply_frames;

					const auto paint_kit_id = memory::safe_read<int>( active_weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
					const auto pk = g_econ_item_system.find_paint_kit( paint_kit_id );
					this->update_view_model( active_weapon, local.pawn, pk );
				}
			}
		}
	}

	void guns::apply( std::uintptr_t weapon, std::uintptr_t iv, std::uint32_t handle, std::uint32_t active_handle, std::uintptr_t pawn, const settings::changer::applied_skin* skin, std::uint32_t account_id, std::int16_t def_index )
	{
		this->m_pending_hud_iv = 0;

		__try
		{
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), 0xFFFFFFFF );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), 0xFFFFFFFF );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), account_id );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), true );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash ), true );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bDisallowSOC"_hash ), false );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iEntityQuality"_hash ), 4 );

			const auto resolved_paint_kit = g_econ_item_system.resolve_variant( skin->paint_kit_id, skin->variant );

			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ), resolved_paint_kit );
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ), skin->seed );
			(void)memory::safe_write<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ), skin->wear );
			const auto stattrak_val = skin->stattrak ? skin->stattrak_value : -1;
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackStatTrak"_hash ), stattrak_val );
			econ_item_attribute_manager::sticker_array_t stk_arr{};
			for ( std::size_t s_idx = 0; s_idx < stk_arr.size( ) && s_idx < skin->stickers.size( ); ++s_idx )
			{
				stk_arr[ s_idx ].enabled = skin->stickers[ s_idx ].enabled;
				stk_arr[ s_idx ].kit = skin->stickers[ s_idx ].kit;
				stk_arr[ s_idx ].wear = skin->stickers[ s_idx ].wear;
				stk_arr[ s_idx ].scale = skin->stickers[ s_idx ].scale;
				stk_arr[ s_idx ].rotation = skin->stickers[ s_idx ].rotation;
				stk_arr[ s_idx ].offset_x = skin->stickers[ s_idx ].offset_x;
				stk_arr[ s_idx ].offset_y = skin->stickers[ s_idx ].offset_y;
				stk_arr[ s_idx ].schema = skin->stickers[ s_idx ].schema;
			}
			econ_item_attribute_manager::keychain_data_t kc_data{};
			kc_data.enabled = skin->keychain.enabled && skin->keychain.id > 0;
			kc_data.id = skin->keychain.id;
			kc_data.seed = skin->keychain.seed;
			kc_data.offset_x = skin->keychain.offset_x;
			kc_data.offset_y = skin->keychain.offset_y;
			kc_data.offset_z = skin->keychain.offset_z;
			econ_item_attribute_manager::overwrite(
				iv,
				resolved_paint_kit,
				skin->wear,
				skin->seed,
				stattrak_val,
				skin->stattrak_type,
				&stk_arr,
				&kc_data );
			(void)memory::safe_write<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ), true );
			(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidLow"_hash ), 0 );
			(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidHigh"_hash ), 0 );

			const auto pk = g_econ_item_system.find_paint_kit( resolved_paint_kit );

			this->update_model( weapon, iv, def_index, pawn );
			this->rebuild_paint( weapon, handle, active_handle, pawn, pk );
			this->schedule_hud_clear( iv );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void guns::update_model( std::uintptr_t weapon, std::uintptr_t iv, std::int16_t def_index, std::uintptr_t pawn )
	{

	}

	void guns::rebuild_paint( std::uintptr_t weapon, std::uint32_t handle, std::uint32_t active_handle, std::uintptr_t pawn, const econ_item_system::paint_kit* pk )
	{
		__try
		{
			const bool is_legacy = ( pk && pk->legacy_model ) || ( pk && pk->id > 0 && pk->id <= 1140 );
			const auto mesh_group = is_legacy ? std::uint64_t{ 2 } : std::uint64_t{ 1 };

			const auto weapon_scene_node = memory::safe_read<std::uintptr_t>( weapon + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
			if ( memory::is_valid_address( weapon_scene_node ) )
			{
				if ( const auto mesh_fn = PATTERN( patterns::weapon_set_mesh_group_mask ) )
				{
					memory::call<void>( mesh_fn, weapon_scene_node, mesh_group );
				}
			}

			const auto hud_weapon = this->find_hud_model_weapon( weapon, pawn );
			if ( hud_weapon && memory::is_valid_address( hud_weapon ) )
			{
				const auto hud_scene_node = memory::safe_read<std::uintptr_t>( hud_weapon + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
				if ( memory::is_valid_address( hud_scene_node ) )
				{
					if ( const auto mesh_fn = PATTERN( patterns::weapon_set_mesh_group_mask ) )
					{
						memory::call<void>( mesh_fn, hud_scene_node, mesh_group );
					}
				}

			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void guns::sync_lobby_inventory( std::uintptr_t controller )
	{
	}

	void guns::update_view_model( std::uintptr_t weapon, std::uintptr_t pawn, const econ_item_system::paint_kit* pk )
	{
		const auto view_model = this->find_hud_model_weapon( weapon, pawn );
		if ( !view_model )
		{
			return;
		}

		const auto view_model_scene_node = memory::safe_read<std::uintptr_t>( view_model + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
		if ( !memory::is_valid_address( view_model_scene_node ) )
		{
			return;
		}

		const bool is_legacy = ( pk && pk->legacy_model ) || ( pk && pk->id > 0 && pk->id <= 1140 );
		const auto mesh_group = is_legacy ? std::uint64_t{ 2 } : std::uint64_t{ 1 };

		if ( const auto mesh_fn = PATTERN( patterns::weapon_set_mesh_group_mask ) )
		{
			memory::call<void>( mesh_fn, view_model_scene_node, mesh_group );
		}
	}

	std::uintptr_t guns::find_hud_model_weapon( std::uintptr_t weapon, std::uintptr_t pawn )
	{
		__try
		{
			if ( const auto get_vm_fn = PATTERN( patterns::weapon_get_viewmodel ) )
			{
				const auto vm = memory::call<std::uintptr_t>( get_vm_fn, weapon );
				if ( vm && memory::is_valid_address( vm ) )
				{
					return vm;
				}
			}

			if ( pawn )
			{
				const auto vm_services = memory::safe_read<std::uintptr_t>( pawn + SCHEMA( "C_BasePlayerPawn", "m_pViewModelServices"_hash ) ).value_or( 0 );
				if ( vm_services )
				{
					const auto vm_handle = memory::safe_read<std::uint32_t>( vm_services + SCHEMA( "CPlayer_ViewModelServices", "m_hViewModel"_hash ) ).value_or( 0 );
					if ( vm_handle && vm_handle != 0xFFFFFFFF )
					{
						const auto vm = systems::g_entities.lookup( vm_handle );
						if ( vm && memory::is_valid_address( vm ) )
						{
							return vm;
						}
					}
				}
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return 0;
		}

		return 0;
	}

	void guns::clear_hud_icon( std::uintptr_t iv )
	{
		const auto invalidate = PATTERN( patterns::econ_item_view_invalidate_description );
		if ( iv && invalidate )
		{
			memory::call<void>( invalidate, iv );
		}
	}

	void guns::schedule_hud_clear( std::uintptr_t iv )
	{
		this->clear_hud_icon( iv );
		this->m_pending_hud_iv = 0;
	}

	void guns::process_hud_clear( )
	{
		this->m_pending_hud_iv = 0;
	}

}
