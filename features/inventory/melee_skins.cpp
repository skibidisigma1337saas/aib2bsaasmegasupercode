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

		inline static std::uint32_t get_knife_subclass_id( std::uint16_t def_index )
		{
			switch ( def_index )
			{
			case 500: return 3933374535u;
			case 503: return 3787235507u;
			case 505: return 4046390180u;
			case 506: return 2047704618u;
			case 507: return 1731408398u;
			case 508: return 1638561588u;
			case 509: return 2282479884u;
			case 512: return 3412259219u;
			case 514: return 2511498851u;
			case 515: return 1353709123u;
			case 516: return 4269888884u;
			case 517: return 1105782941u;
			case 518: return 275962944u;
			case 519: return 1338637359u;
			case 520: return 3230445913u;
			case 521: return 3206681373u;
			case 522: return 2595277776u;
			case 523: return 4029975521u;
			case 525: return 365028728u;
			case 526: return 3845286452u;
			default: return 0;
			}
		}

	}

	namespace {
		constexpr int k_skin_reapply_frames = 8;
	}

	void knives::on_frame_stage_notify( )
	{
		this->process_hud_clear( );

		const auto local = systems::g_local.get( );
		if ( !local.is_alive || systems::g_local.is_in_cinematic( ) || !local.pawn || !local.controller )
		{
			return;
		}

		const auto weapon_services = memory::safe_read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pWeaponServices"_hash ) ).value_or( 0 );
		if ( !memory::is_valid_address( weapon_services ) )
		{
			return;
		}

		const settings::changer::applied_skin* selected_skin{ nullptr };
		const econ_item_system::item_def* selected_knife_def{ nullptr };

		for ( const auto& [def_idx, skin] : settings::g_changer.skins.data )
		{
			const auto def = g_econ_item_system.find_def( def_idx );
			if ( !def || def->category != econ_item_system::item_category::knife )
			{
				continue;
			}

			selected_skin = &skin;
			selected_knife_def = def;
			break;
		}

		const auto weapons_base = weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hMyWeapons"_hash );
		const auto weapons_size = memory::safe_read<int>( weapons_base ).value_or( 0 );
		const auto weapons_data = memory::safe_read<std::uintptr_t>( weapons_base + 0x8 ).value_or( 0 );

		if ( !memory::is_valid_address( weapons_data) || weapons_size <= 0 )
		{
			return;
		}

		const auto active_handle = memory::safe_read<std::uint32_t>( weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hActiveWeapon"_hash ) ).value_or( 0 );
		const auto active_weapon = systems::g_entities.lookup( active_handle );

		if ( this->m_tracked_pawn != local.pawn )
		{
			this->m_original = {};
			this->m_overridden = false;
			this->m_last_active_handle = 0;
			this->m_knife_update_frames = 0;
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

			if ( !current_def || current_def->category != econ_item_system::item_category::knife )
			{
				continue;
			}

			if ( !selected_knife_def )
			{
				this->restore( weapon, iv, active_weapon, local.pawn );
				break;
			}

			if ( !this->m_overridden )
			{
				this->capture_original( weapon, iv );
			}

			const auto target_token = detail::get_knife_subclass_id( static_cast< std::uint16_t >( selected_knife_def->def_index ) );
			const auto current_subclass = memory::safe_read<std::uint32_t>( weapon + SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash ) ).value_or( 0 );
			const auto current_pk = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
			const auto id_high = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ) ).value_or( 0 );
			const auto id_low = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ) ).value_or( 0 );
			const auto initialized = memory::safe_read<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ) ).value_or( false );
			const auto attr_init = memory::safe_read<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ) ).value_or( false );

			const auto raw_selected_pk = selected_skin ? selected_skin->paint_kit_id : 0;
			const auto selected_variant = selected_skin ? selected_skin->variant : 0;
			const auto target_pk = g_econ_item_system.resolve_variant( raw_selected_pk, selected_variant );

			const bool state_changed = ( current_def_index != selected_knife_def->def_index )
			                        || ( current_subclass != target_token )
			                        || ( current_pk != target_pk )
			                        || ( id_high != 0xFFFFFFFF )
			                        || ( id_low != 0xFFFFFFFF )
			                        || !initialized
			                        || !attr_init;

			if ( state_changed )
			{
				this->m_knife_update_frames = k_skin_reapply_frames;
			}

			if ( this->m_knife_update_frames <= 0 )
			{
				break;
			}

			const auto steam_id = memory::safe_read<std::uintptr_t>( local.controller + SCHEMA( "CBasePlayerController", "m_steamID"_hash ) ).value_or( 0 );
			const auto account_id = static_cast< std::uint32_t >( steam_id & 0xffffffff );

			this->apply( weapon, iv, selected_knife_def, selected_skin, account_id, active_weapon, local.pawn );
			this->m_knife_update_frames--;
			break;
		}

		if ( active_handle != this->m_last_active_handle )
		{
			this->m_last_active_handle = active_handle;

			if ( this->m_overridden && active_weapon && memory::is_valid_address( active_weapon ) )
			{
				const auto iv = active_weapon + SCHEMA( "C_EconEntity", "m_AttributeManager"_hash ) + SCHEMA( "C_AttributeContainer", "m_Item"_hash );
				const auto def_index = memory::safe_read<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
				const auto def = g_econ_item_system.find_def( static_cast< std::int16_t >( def_index ) );

				if ( def && def->category == econ_item_system::item_category::knife )
				{
					const auto paint_kit_id = memory::safe_read<int>( active_weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
					const auto pk = g_econ_item_system.find_paint_kit( paint_kit_id );
					this->update_view_model( active_weapon, local.pawn, pk );
				}
			}
		}
	}

	void knives::capture_original( std::uintptr_t weapon, std::uintptr_t iv )
	{
		if ( this->m_original.captured )
		{
			return;
		}

		this->m_original.def_index = memory::safe_read<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
		this->m_original.id_high = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ) ).value_or( 0 );
		this->m_original.id_low = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ) ).value_or( 0 );
		this->m_original.account_id = memory::safe_read<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ) ).value_or( 0 );
		this->m_original.initialized = memory::safe_read<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ) ).value_or( false );
		this->m_original.paint_kit = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
		this->m_original.seed = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ) ).value_or( 0 );
		this->m_original.wear = memory::safe_read<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ) ).value_or( 0.0f );
		this->m_original.stattrak = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackStatTrak"_hash ) ).value_or( -1 );
		this->m_original.captured = true;
	}

	void knives::apply( std::uintptr_t weapon, std::uintptr_t iv, const econ_item_system::item_def* def, const settings::changer::applied_skin* skin, std::uint32_t account_id, std::uintptr_t active_weapon, std::uintptr_t pawn )
	{
		this->m_pending_hud_iv = 0;

		__try
		{
			(void)memory::safe_write<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), static_cast< std::uint16_t >( def->def_index ) );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), 0xFFFFFFFF );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), 0xFFFFFFFF );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), account_id );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), true );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash ), true );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bDisallowSOC"_hash ), false );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iEntityQuality"_hash ), 3 );

			const auto raw_pk_id = skin ? skin->paint_kit_id : 0;
			const auto variant = skin ? skin->variant : 0;
			const auto pk_id = g_econ_item_system.resolve_variant( raw_pk_id, variant );
			const auto wear = skin ? skin->wear : 0.0001f;
			const auto seed = skin ? skin->seed : 0;
			const auto stattrak = skin ? skin->stattrak : false;

			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ), pk_id );
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ), seed );
			(void)memory::safe_write<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ), wear );
			const auto stattrak_val = stattrak ? ( skin ? skin->stattrak_value : 0 ) : -1;
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackStatTrak"_hash ), stattrak_val );
			econ_item_attribute_manager::overwrite(
				iv,
				pk_id,
				wear,
				seed,
				stattrak_val,
				skin ? skin->stattrak_type : 0,
				nullptr,
				nullptr );
			(void)memory::safe_write<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ), true );
			(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidLow"_hash ), 0 );
			(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidHigh"_hash ), 0 );

			const auto pk = g_econ_item_system.find_paint_kit( pk_id );

			this->update_model( weapon, iv, static_cast< std::uint16_t >( def->def_index ), pawn );
			this->rebuild_paint( weapon, active_weapon, pawn, pk );
			this->schedule_hud_clear( iv );

			this->m_overridden = true;
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void knives::restore( std::uintptr_t weapon, std::uintptr_t iv, std::uintptr_t active_weapon, std::uintptr_t pawn )
	{
		if ( !this->m_overridden || !this->m_original.captured )
		{
			return;
		}

		this->m_pending_hud_iv = 0;

		__try
		{
			(void)memory::safe_write<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), this->m_original.def_index );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), this->m_original.id_high );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), this->m_original.id_low );
			(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), this->m_original.account_id );
			(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), this->m_original.initialized );

			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ), this->m_original.paint_kit );
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ), this->m_original.seed );
			(void)memory::safe_write<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ), this->m_original.wear );
			(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackStatTrak"_hash ), this->m_original.stattrak );

			const auto pk = g_econ_item_system.find_paint_kit( this->m_original.paint_kit );

			this->update_model( weapon, iv, this->m_original.def_index, pawn );
			this->rebuild_paint( weapon, active_weapon, pawn, pk );
			this->schedule_hud_clear( iv );

			this->m_overridden = false;
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void knives::update_model( std::uintptr_t weapon, std::uintptr_t iv, std::uint16_t def_index, std::uintptr_t pawn )
	{
		if ( !weapon || !iv )
		{
			return;
		}

		__try
		{
			const auto token = detail::get_knife_subclass_id( def_index );
			const auto knife_def = g_econ_item_system.find_def( static_cast<std::int16_t>( def_index ) );

			const auto get_model_path = PATTERN( patterns::weapon_get_model_path );
			const auto model_path = get_model_path ? memory::call<const char*>( get_model_path, iv ) : nullptr;
			const char* final_path = ( model_path && *model_path ) ? model_path : ( knife_def ? knife_def->model_player.c_str( ) : nullptr );

			if ( final_path && *final_path )
			{
				if ( const auto set_model = PATTERN( patterns::set_player_model ) )
				{
					memory::call<void>( set_model, weapon, final_path );

					const auto hud_weapon = this->find_hud_model_weapon( weapon, pawn );
					if ( hud_weapon && memory::is_valid_address( hud_weapon ) )
					{
						memory::call<void>( set_model, hud_weapon, final_path );
					}
				}
			}

			(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash ), token );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void knives::rebuild_paint( std::uintptr_t weapon, std::uintptr_t active_weapon, std::uintptr_t pawn, const econ_item_system::paint_kit* pk )
	{
		__try
		{
			const auto iv = weapon + SCHEMA( "C_EconEntity", "m_AttributeManager"_hash ) + SCHEMA( "C_AttributeContainer", "m_Item"_hash );

			const auto mesh_group = std::uint64_t{ 1 };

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

	void knives::update_view_model( std::uintptr_t weapon, std::uintptr_t pawn, const econ_item_system::paint_kit* pk )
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

		if ( const auto mesh_fn = PATTERN( patterns::weapon_set_mesh_group_mask ) )
		{
			memory::call<void>( mesh_fn, view_model_scene_node, std::uint64_t{ 1 } );
		}
	}

	std::uintptr_t knives::find_hud_model_weapon( std::uintptr_t weapon, std::uintptr_t pawn )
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

	void knives::clear_hud_icon( std::uintptr_t iv )
	{
		const auto invalidate = PATTERN( patterns::econ_item_view_invalidate_description );
		if ( iv && invalidate )
		{
			memory::call<void>( invalidate, iv );
		}
	}

	void knives::schedule_hud_clear( std::uintptr_t iv )
	{
		this->clear_hud_icon( iv );
		this->m_pending_hud_iv = 0;
	}

	void knives::process_hud_clear( )
	{
		this->m_pending_hud_iv = 0;
	}

}
