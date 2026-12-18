#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <game/hooks.hpp>
#include <game/game_addresses.hpp>

#include <features/inventory/econ_inventory.hpp>
#include <features/inventory/loadout.hpp>
#include <features/inventory/econ_attrs.hpp>

namespace features::changer {

	bool changer_disabled( )
	{
		static const bool disabled = std::filesystem::exists( "estra_no_changer.txt" );
		return disabled;
	}

	c_econ_item* c_econ_item::create( )
	{
		const auto fn = PATTERN( patterns::create_econ_item );
		if ( !fn )
			return nullptr;

		return memory::call<c_econ_item*>( fn );
	}

	void c_econ_item::destruct( )
	{
		memory::call_vfunc<void>( reinterpret_cast<std::uintptr_t>( this ), 0, 1 );
	}

	static void* get_attribute_def_interface( int attr_id )
	{
		std::uintptr_t schema = 0;
		if ( const auto get_schema_fn = PATTERN( patterns::get_econ_item_schema ) )
		{
			__try
			{
				schema = memory::call<std::uintptr_t>( get_schema_fn );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				schema = 0;
			}
		}

		if ( !schema && addresses::globals::item_system )
		{
			const auto item_system = memory::call<std::uintptr_t>( addresses::globals::item_system );
			if ( item_system && memory::is_valid_address( item_system ) )
			{
				schema = memory::safe_read<std::uintptr_t>( item_system + 0x8 ).value_or( 0 );
			}
		}

		if ( !schema || !memory::is_valid_address( schema ) )
			return nullptr;

		if ( const auto fn = PATTERN( patterns::get_attribute_definition_interface ) )
		{
			__try
			{
				return memory::call<void*>( fn, schema, attr_id );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				return nullptr;
			}
		}

		return nullptr;
	}

	void c_econ_item::set_dynamic_attribute_value( int attr_id, const void* value )
	{
		if ( !memory::is_valid_address( reinterpret_cast<std::uintptr_t>( this ) ) || !value )
			return;

		void* attr_def = get_attribute_def_interface( attr_id );
		if ( !attr_def || !memory::is_valid_address( reinterpret_cast<std::uintptr_t>( attr_def ) ) )
			return;

		const auto fn = PATTERN( patterns::econ_item_set_dynamic_attribute_value_uint );
		if ( !fn )
			return;

		__try
		{
			memory::call<void>( fn, this, attr_def, value );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void c_econ_item::set_paint_kit( float kit )
	{
		this->set_dynamic_attribute_value( 6  , &kit );
	}

	void c_econ_item::set_paint_seed( float seed )
	{
		this->set_dynamic_attribute_value( 7  , &seed );
	}

	void c_econ_item::set_paint_wear( float wear )
	{
		this->set_dynamic_attribute_value( 8  , &wear );
	}

	void c_econ_item::set_stattrak( int count )
	{
		const auto c = static_cast<std::uint32_t>( count );
		this->set_dynamic_attribute_value( 80  , &c );
	}

	void c_econ_item::set_stattrak_type( int type )
	{
		const auto t = static_cast<std::uint32_t>( type );
		this->set_dynamic_attribute_value( 81  , &t );
	}

	void c_econ_item::set_stickers( const std::array<settings::changer::applied_sticker, 6>& stickers )
	{
		for ( std::size_t i = 0; i < stickers.size( ); ++i )
		{
			const auto& st = stickers[ i ];
			const auto base_attr = static_cast<int>( 113 + i * 4 );
			if ( st.enabled && st.kit > 0 )
			{
				const auto kit = static_cast<std::uint32_t>( st.kit );
				this->set_dynamic_attribute_value( base_attr, &kit );
				this->set_dynamic_attribute_value( base_attr + 1, &st.wear );
				this->set_dynamic_attribute_value( base_attr + 2, &st.scale );
				this->set_dynamic_attribute_value( base_attr + 3, &st.rotation );
			}
			else
			{
				const auto zero = 0u;
				this->set_dynamic_attribute_value( base_attr, &zero );
			}
		}
	}

	void c_econ_item::set_keychain( const settings::changer::applied_keychain& kc )
	{
		if ( kc.enabled && kc.id > 0 )
		{
			const auto id = static_cast<std::uint32_t>( kc.id );
			this->set_dynamic_attribute_value( 299  , &id );
			this->set_dynamic_attribute_value( 300  , &kc.offset_x );
			this->set_dynamic_attribute_value( 301  , &kc.offset_y );
			this->set_dynamic_attribute_value( 302  , &kc.offset_z );
			const auto seed = static_cast<std::uint32_t>( kc.seed );
			this->set_dynamic_attribute_value( 306  , &seed );
		}
		else
		{
			const auto zero = 0u;
			this->set_dynamic_attribute_value( 299  , &zero );
		}
	}

	void c_econ_item::set_custom_data( int paint_kit, float wear, int seed, int stattrak, int stattrak_type )
	{
		if ( paint_kit > 0 )
		{
			this->set_paint_kit( static_cast<float>( paint_kit ) );
			this->set_paint_seed( static_cast<float>( seed >= 0 ? seed : 0 ) );
			this->set_paint_wear( wear >= 0.0f ? wear : 0.01f );
		}

		if ( stattrak >= 0 )
		{
			this->set_stattrak( stattrak );
			this->set_stattrak_type( stattrak_type );
		}
	}

	bool c_gc_client_shared_object_type_cache::add_object( void* object )
	{
		return memory::call_vfunc<bool>( reinterpret_cast<std::uintptr_t>( this ), 1, object );
	}

	bool c_gc_client_shared_object_type_cache::remove_object( void* object )
	{
		return memory::call_vfunc<bool>( reinterpret_cast<std::uintptr_t>( this ), 3, object );
	}

	std::pair<c_econ_item**, int> c_gc_client_shared_object_type_cache::get_items( )
	{
		const auto count = *reinterpret_cast<int*>( reinterpret_cast<std::uintptr_t>( this ) + 0x8 );
		auto** items = *reinterpret_cast<c_econ_item***>( reinterpret_cast<std::uintptr_t>( this ) + 0x10 );
		return { items, count };
	}

	c_cs_player_inventory* c_cs_player_inventory::get( )
	{
		auto* manager = c_cs_inventory_manager::get( );
		if ( manager && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( manager ) ) )
		{
			auto* inv = manager->get_local_inventory( );
			if ( inv && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( inv ) ) )
				return inv;
		}

		if ( auto* cached = inventory_changer::get( ).cached_inventory( ) )
		{
			if ( memory::is_valid_address( reinterpret_cast<std::uintptr_t>( cached ) ) )
				return cached;
		}

		return nullptr;
	}

	gcsdk::soid_t c_cs_player_inventory::get_owner( )
	{
		return *reinterpret_cast<gcsdk::soid_t*>( reinterpret_cast<std::uintptr_t>( this ) + 0x10 );
	}

	c_gc_client_shared_object_type_cache* c_cs_player_inventory::get_base_type_cache( )
	{
		const auto cache_addr = memory::safe_read<std::uintptr_t>( reinterpret_cast<std::uintptr_t>( this ) + 0x68 ).value_or( 0 );
		if ( !cache_addr || !memory::is_valid_address( cache_addr ) )
			return nullptr;

		const auto vtable = memory::safe_read<std::uintptr_t>( cache_addr ).value_or( 0 );
		if ( !vtable || !memory::is_valid_address( vtable ) )
			return nullptr;

		if ( const auto fn = PATTERN( patterns::create_base_type_cache ) )
		{
			__try
			{
				return memory::call<c_gc_client_shared_object_type_cache*>( fn, reinterpret_cast<void*>( cache_addr ), 1   );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				return nullptr;
			}
		}

		return nullptr;
	}

	bool c_cs_player_inventory::add_econ_item( c_econ_item* item )
	{
		if ( !item )
			return false;

		auto* type_cache = this->get_base_type_cache( );
		if ( !type_cache || !type_cache->add_object( item ) )
			return false;

		this->so_created( this->get_owner( ), item, gcsdk::e_so_cache_event_incremental );
		return true;
	}

	void c_cs_player_inventory::remove_econ_item( c_econ_item* item )
	{
		if ( !item )
			return;

		auto* type_cache = this->get_base_type_cache( );
		if ( !type_cache )
			return;

		this->so_destroyed( this->get_owner( ), item, gcsdk::e_so_cache_event_incremental );
		type_cache->remove_object( item );
		item->destruct( );
	}

	std::uintptr_t c_cs_player_inventory::get_item_view_for_item( std::uint64_t item_id )
	{
		const auto count = *reinterpret_cast<int*>( reinterpret_cast<std::uintptr_t>( this ) + 0x20 );
		auto** items = *reinterpret_cast<std::uintptr_t***>( reinterpret_cast<std::uintptr_t>( this ) + 0x28 );
		if ( !items || count <= 0 || count > 100000 )
			return 0;

		for ( int i = 0; i < count; ++i )
		{
			const auto item = reinterpret_cast<std::uintptr_t>( items[ i ] );
			if ( !item )
				continue;

			const auto id = memory::safe_read<std::uint64_t>( item + SCHEMA( "C_EconItemView", "m_iItemID"_hash ) ).value_or( 0 );
			if ( id == item_id )
				return item;
		}

		return 0;
	}

	c_econ_item* c_cs_player_inventory::get_soc_data_for_item( std::uint64_t item_id )
	{
		auto* type_cache = this->get_base_type_cache( );
		if ( !type_cache )
			return nullptr;

		auto [items, count] = type_cache->get_items( );
		if ( !items || count <= 0 || count > 100000 )
			return nullptr;

		for ( int i = 0; i < count; ++i )
		{
			if ( items[ i ] && items[ i ]->m_ulID == item_id )
				return items[ i ];
		}

		return nullptr;
	}

	std::pair<std::uint64_t, std::uint32_t> c_cs_player_inventory::get_highest_ids( )
	{
		std::uint64_t max_item_id = 0;
		std::uint32_t max_inv_id = 0;

		auto* type_cache = this->get_base_type_cache( );
		if ( type_cache )
		{
			auto [items, count] = type_cache->get_items( );
			if ( items && count > 0 && count < 100000 )
			{
				for ( int i = 0; i < count; ++i )
				{
					auto* it = items[ i ];
					if ( !it )
						continue;

					if ( ( it->m_ulID & 0xF000000000000000ULL ) != 0 )
						continue;

					max_item_id = ( std::max )( max_item_id, it->m_ulID );
					max_inv_id = ( std::max )( max_inv_id, it->m_unInventory );
				}
			}
		}

		if ( max_item_id == 0 )
			max_item_id = 20000000000ULL;

		return { max_item_id, max_inv_id };
	}

	std::uintptr_t c_cs_player_inventory::get_item_in_loadout( int team, int slot )
	{
		if ( const auto fn = PATTERN( patterns::econ_player_inventory_get_item_in_loadout ) )
		{
			return memory::call<std::uintptr_t>( fn, this, team, slot );
		}

		return 0;
	}

	void c_cs_player_inventory::so_created( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event )
	{
		memory::call_vfunc<void>( reinterpret_cast<std::uintptr_t>( this ), 0, &owner, object, event );
	}

	void c_cs_player_inventory::so_updated( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event )
	{
		memory::call_vfunc<void>( reinterpret_cast<std::uintptr_t>( this ), 1, &owner, object, event );
	}

	void c_cs_player_inventory::so_destroyed( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event )
	{
		memory::call_vfunc<void>( reinterpret_cast<std::uintptr_t>( this ), 2, &owner, object, event );
	}

	c_cs_inventory_manager* c_cs_inventory_manager::get( )
	{
		if ( const auto fn = PATTERN( patterns::inventory_manager_get ) )
		{
			return memory::call<c_cs_inventory_manager*>( fn );
		}

		return nullptr;
	}

	c_cs_player_inventory* c_cs_inventory_manager::get_local_inventory( )
	{
		__try
		{

			if ( const auto inv = memory::call_vfunc<c_cs_player_inventory*>( reinterpret_cast<std::uintptr_t>( this ), 72 ) )
			{
				if ( memory::is_valid_address( reinterpret_cast<std::uintptr_t>( inv ) ) )
					return inv;
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}

		const auto inv_addr = memory::safe_read<std::uintptr_t>( reinterpret_cast<std::uintptr_t>( this ) + 0x528D0 ).value_or( 0 );
		if ( inv_addr && memory::is_valid_address( inv_addr ) )
			return reinterpret_cast<c_cs_player_inventory*>( inv_addr );

		return nullptr;
	}

	bool c_cs_inventory_manager::equip_item_in_loadout( int team, int slot, std::uint64_t item_id )
	{
		__try
		{
			if ( hooks::cheat::original_equip_item_in_loadout( this, team, slot, item_id ) )
			{
				return true;
			}

			if ( const auto fn = PATTERN( patterns::equip_item_in_loadout ) )
			{
				return memory::call<bool>( fn, this, team, slot, item_id );
			}
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return false;
		}

		return false;
	}

	inventory_changer& inventory_changer::get( )
	{
		static inventory_changer instance{};
		return instance;
	}

	void inventory_changer::on_so_cache_subscribed( void* player_inventory, const gcsdk::soid_t* owner )
	{
		if ( changer_disabled( ) )
		{
			return;
		}

		auto* inventory = reinterpret_cast<c_cs_player_inventory*>( player_inventory );
		if ( !inventory || !owner )
			return;

		this->m_cached_inventory = inventory;

		const auto inv_owner = inventory->get_owner( );
		if ( inv_owner.id == owner->id && inv_owner.type == owner->type )
		{
			logging::console::print( xs( "[inventory] SOCacheSubscribed for local player (id: {:X})" ), owner->id );
			this->apply_all_items( );
		}
	}

	static std::uintptr_t safe_get_loadout_item( c_cs_player_inventory* inv, int team, int slot )
	{
		__try
		{
			return inv->get_item_in_loadout( team, slot );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return 0;
		}
	}

	void inventory_changer::on_equip_item_in_loadout( int team, int slot, std::uint64_t item_id )
	{
		if ( changer_disabled( ) )
		{
			return;
		}

		static bool in_equip = false;
		if ( in_equip )
			return;

		in_equip = true;
		__try
		{
			this->on_equip_item_in_loadout_impl( team, slot, item_id );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
		in_equip = false;
	}

	void inventory_changer::on_equip_item_in_loadout_impl( int team, int slot, std::uint64_t item_id )
	{
		auto* manager = c_cs_inventory_manager::get( );
		if ( !manager )
			return;

		auto* inventory = c_cs_player_inventory::get( );
		if ( !inventory )
			return;

		auto it = this->m_added_items.find( item_id );
		if ( it == this->m_added_items.end( ) )
			return;

		this->m_applied_weapon_items.clear( );
		this->m_applied_hud_items.clear( );

		const auto item_view = inventory->get_item_view_for_item( item_id );
		if ( !item_view || !memory::is_valid_address( item_view ) )
			return;

		const auto item_in_loadout = safe_get_loadout_item( inventory, team, slot );
		if ( !item_in_loadout || !memory::is_valid_address( item_in_loadout ) )
			return;

		const auto loadout_def = memory::safe_read<std::uint16_t>( item_in_loadout + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
		const auto target_def = memory::safe_read<std::uint16_t>( item_view + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );

		const auto def = g_econ_item_system.find_def( static_cast<std::int16_t>( loadout_def ) );
		const bool is_knife = def && ( def->category == econ_item_system::item_category::knife );
		const bool is_glove = def && ( def->category == econ_item_system::item_category::glove );

		if ( is_glove || is_knife || loadout_def == target_def )
		{
			return;
		}

		const std::uint64_t default_item_id = ( std::uint64_t{ 0xF } << 60 ) | target_def;
		manager->equip_item_in_loadout( team, slot, default_item_id );

		const auto loadout_item_id = memory::safe_read<std::uint64_t>( item_in_loadout + SCHEMA( "C_EconItemView", "m_iItemID"_hash ) ).value_or( 0 );
		auto* soc_data = inventory->get_soc_data_for_item( loadout_item_id );
		if ( soc_data && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( soc_data ) ) )
		{
			inventory->so_updated( inventory->get_owner( ), soc_data, gcsdk::e_so_cache_event_incremental );
		}
	}

	void inventory_changer::equip_item( int team, int slot, std::uint64_t item_id )
	{
		this->on_equip_item_in_loadout( team, slot, item_id );

		if ( auto* manager = c_cs_inventory_manager::get( ) )
		{
			manager->equip_item_in_loadout( team, slot, item_id );
		}
	}

	void inventory_changer::request_update( )
	{
		this->m_needs_update.store( true, std::memory_order_release );
	}

	void inventory_changer::apply_or_request_update( )
	{
		const bool in_game = ( systems::g_local.get( ).controller != 0 );
		if ( in_game )
		{
			this->request_update( );
		}
		else
		{
			this->apply_all_items( );
		}
	}

	bool inventory_changer::has_added_items( )
	{
		std::lock_guard lock( this->m_mutex );
		return !this->m_added_items.empty( );
	}

	void inventory_changer::apply_all_items( )
	{
		if ( changer_disabled( ) )
		{
			return;
		}

		std::lock_guard lock( this->m_mutex );
		this->m_needs_update.store( false, std::memory_order_release );

		auto* inventory = c_cs_player_inventory::get( );
		if ( !inventory )
			return;

		auto* manager = c_cs_inventory_manager::get( );
		if ( !manager )
			return;

		const auto owner = inventory->get_owner( );
		if ( owner.id == 0 )
			return;

		std::vector<std::uint64_t> ids_to_remove;
		for ( auto& [id, entry] : this->m_added_items )
		{
			if ( entry.def_index == static_cast<std::uint16_t>( settings::g_changer.agents.ct_def ) ||
				 entry.def_index == static_cast<std::uint16_t>( settings::g_changer.agents.t_def ) )
			{
				continue;
			}

			const auto skin_it = settings::g_changer.skins.data.find( entry.def_index );
			if ( skin_it == settings::g_changer.skins.data.end( ) )
			{
				ids_to_remove.push_back( id );
			}
		}

		for ( const auto id : ids_to_remove )
		{
			auto it = this->m_added_items.find( id );
			if ( it != this->m_added_items.end( ) )
			{
				if ( it->second.item )
				{
					inventory->remove_econ_item( it->second.item );
				}
				this->m_added_items.erase( it );
			}
		}

		for ( const auto& [def_index, skin] : settings::g_changer.skins.data )
		{
			const auto def = g_econ_item_system.find_def( def_index );
			if ( !def )
				continue;

			if ( skin.paint_kit_id <= 0 && def->category == econ_item_system::item_category::gun )
				continue;

			const auto resolved_paint_kit = ( skin.paint_kit_id > 0 ) ? g_econ_item_system.resolve_variant( skin.paint_kit_id, skin.variant ) : 0;
			const auto pk = ( skin.paint_kit_id > 0 ) ? g_econ_item_system.find_paint_kit( skin.paint_kit_id ) : nullptr;

			added_item_entry* existing_entry = nullptr;
			std::uint64_t existing_id = 0;
			for ( auto& [id, entry] : this->m_added_items )
			{
				if ( entry.def_index == static_cast<std::uint16_t>( def_index ) )
				{
					existing_entry = &entry;
					existing_id = id;
					break;
				}
			}

			if ( existing_entry && existing_entry->item )
			{
				const bool changed = ( existing_entry->paint_kit != resolved_paint_kit ) ||
				                     ( std::abs( existing_entry->wear - skin.wear ) > 0.0001f ) ||
				                     ( existing_entry->seed != skin.seed ) ||
				                     ( existing_entry->stattrak != skin.stattrak ) ||
				                     ( existing_entry->stattrak_value != ( skin.stattrak ? skin.stattrak_value : -1 ) ) ||
				                     ( existing_entry->stickers != skin.stickers ) ||
				                     ( !( existing_entry->keychain == skin.keychain ) );
				if ( changed )
				{
					existing_entry->item->set_custom_data( resolved_paint_kit, skin.wear, skin.seed, skin.stattrak ? skin.stattrak_value : -1, skin.stattrak_type );
					existing_entry->item->set_stickers( skin.stickers );
					existing_entry->item->set_keychain( skin.keychain );
					existing_entry->stattrak = skin.stattrak;
					existing_entry->stattrak_value = skin.stattrak ? skin.stattrak_value : -1;
					existing_entry->stickers = skin.stickers;
					existing_entry->keychain = skin.keychain;
					existing_entry->paint_kit = resolved_paint_kit;
					existing_entry->wear = skin.wear;
					existing_entry->seed = skin.seed;
					existing_entry->is_legacy_model = pk ? pk->legacy_model : false;

					inventory->so_updated( owner, existing_entry->item, gcsdk::e_so_cache_event_incremental );

					if ( def->category == econ_item_system::item_category::glove )
					{
						const int glove_slot = ( def->loadout_slot >= 0 ) ? def->loadout_slot : 41  ;
						this->equip_item( 2  , glove_slot, existing_entry->item->m_ulID );
						this->equip_item( 3  , glove_slot, existing_entry->item->m_ulID );

						this->m_last_applied_glove_id = 0;
						this->m_glove_update_frames = 3;
					}
					else if ( def->category == econ_item_system::item_category::knife )
					{
						this->equip_item( 2  , 0  , existing_entry->item->m_ulID );
						this->equip_item( 3  , 0  , existing_entry->item->m_ulID );
					}
					else
					{
						const auto target_def = static_cast<std::uint16_t>( def_index );
						const auto try_equip_for_team = [&]( int team_num )
						{
							for ( int s = 0; s <= 55; ++s )
							{
								const auto item_in_loadout = safe_get_loadout_item( inventory, team_num, s );
								if ( !item_in_loadout || !memory::is_valid_address( item_in_loadout ) )
									continue;

								const auto ldef = memory::safe_read<std::uint16_t>( item_in_loadout + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
								if ( ldef == target_def )
								{
									this->equip_item( team_num, s, existing_entry->item->m_ulID );
									break;
								}
							}
						};

						if ( def->team( ) == 0 )
						{
							try_equip_for_team( 2   );
							try_equip_for_team( 3   );
						}
						else
						{
							try_equip_for_team( def->team( ) );
						}
					}

					this->m_applied_weapon_states.clear( );
					this->m_applied_weapon_items.clear( );
					this->m_applied_hud_items.clear( );
				}
				continue;
			}

			auto* item = c_econ_item::create( );
			if ( !item )
				continue;

			auto [max_item_id, max_inv_id] = inventory->get_highest_ids( );
			item->m_ulID = max_item_id + 1;
			item->m_unInventory = max_inv_id + 1;
			item->m_unAccountID = static_cast<std::uint32_t>( owner.id );
			item->m_unDefIndex = static_cast<std::uint16_t>( def_index );

			const bool is_knife = ( def->category == econ_item_system::item_category::knife );
			const bool is_glove = ( def->category == econ_item_system::item_category::glove );

			if ( is_knife || is_glove )
			{
				item->m_nQuality = 3;
			}

			const auto skin_rarity = pk ? pk->rarity : 0;
			item->m_nRarity = static_cast<std::uint16_t>( std::clamp( def->rarity + skin_rarity - 1, 0, ( skin_rarity == 7 ) ? 7 : 6 ) );

			item->set_custom_data( resolved_paint_kit, skin.wear, skin.seed, skin.stattrak ? skin.stattrak_value : -1, skin.stattrak_type );
			item->set_stickers( skin.stickers );
			item->set_keychain( skin.keychain );

			if ( inventory->add_econ_item( item ) )
			{
				added_item_entry entry{};
				entry.def_index = static_cast<std::uint16_t>( def_index );
				entry.paint_kit = resolved_paint_kit;
				entry.wear = skin.wear;
				entry.seed = skin.seed;
				entry.stattrak = skin.stattrak;
				entry.stattrak_value = skin.stattrak ? skin.stattrak_value : -1;
				entry.stickers = skin.stickers;
				entry.keychain = skin.keychain;
				entry.is_knife = is_knife;
				entry.is_legacy_model = pk ? pk->legacy_model : false;
				entry.item = item;

				this->m_added_items[ item->m_ulID ] = entry;

				if ( is_knife )
				{
					this->equip_item( 2  , 0  , item->m_ulID );
					this->equip_item( 3  , 0  , item->m_ulID );
				}
				else if ( is_glove )
				{
					const int glove_slot = ( def->loadout_slot >= 0 ) ? def->loadout_slot : 41  ;
					this->equip_item( 2  , glove_slot, item->m_ulID );
					this->equip_item( 3  , glove_slot, item->m_ulID );

					this->m_last_applied_glove_id = 0;
					this->m_glove_update_frames = 3;
				}
				else
				{

					const auto target_def = static_cast<std::uint16_t>( def_index );
					const auto try_equip_for_team = [&]( int team_num )
					{
						for ( int s = 0; s <= 55; ++s )
						{
							const auto item_in_loadout = safe_get_loadout_item( inventory, team_num, s );
							if ( !item_in_loadout || !memory::is_valid_address( item_in_loadout ) )
								continue;

							const auto ldef = memory::safe_read<std::uint16_t>( item_in_loadout + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
							if ( ldef == target_def )
							{
								this->equip_item( team_num, s, item->m_ulID );
								break;
							}
						}
					};

					if ( def->team( ) == 0 )
					{
						try_equip_for_team( 2   );
						try_equip_for_team( 3   );
					}
					else
					{
						try_equip_for_team( def->team( ) );
					}
				}

				this->m_applied_weapon_states.clear( );
				this->m_applied_weapon_items.clear( );
				this->m_applied_hud_items.clear( );
			}
		}

		const auto add_agent_item = [ & ]( std::int16_t agent_def_index, int team_num )
		{
			if ( agent_def_index <= 0 )
				return;

			for ( auto& [id, entry] : this->m_added_items )
			{
				if ( entry.def_index == static_cast<std::uint16_t>( agent_def_index ) )
					return;
			}

			const auto def = g_econ_item_system.find_def( agent_def_index );
			if ( !def )
				return;

			auto* item = c_econ_item::create( );
			if ( !item )
				return;

			auto [max_item_id, max_inv_id] = inventory->get_highest_ids( );
			item->m_ulID = max_item_id + 1;
			item->m_ulOriginalID = 0;
			item->m_pCustomDataOptimizedObject = nullptr;
			item->m_unInventory = max_inv_id + 1;
			item->m_unAccountID = static_cast<std::uint32_t>( owner.id );
			item->m_unDefIndex = static_cast<std::uint16_t>( agent_def_index );
			item->m_nRarity = static_cast<std::uint16_t>( def->rarity );

			if ( inventory->add_econ_item( item ) )
			{
				added_item_entry entry{};
				entry.def_index = static_cast<std::uint16_t>( agent_def_index );
				entry.item = item;
				this->m_added_items[ item->m_ulID ] = entry;

				const int loadout_slot = def->loadout_slot >= 0 ? def->loadout_slot : 38  ;
				this->equip_item( team_num, loadout_slot, item->m_ulID );
			}
		};

		add_agent_item( settings::g_changer.agents.ct_def, 3   );
		add_agent_item( settings::g_changer.agents.t_def, 2   );

		logging::console::print( xs( "[inventory] applied {} custom items to inventory" ), this->m_added_items.size( ) );
	}

	namespace {
		inline std::uint32_t get_knife_subclass_id( std::uint16_t def_index )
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

		inline bool is_knife_definition( std::uint16_t def_index )
		{
			return def_index == 41 || def_index == 42 || def_index == 59 || ( def_index >= 500 && def_index <= 526 );
		}
	}

	std::uintptr_t inventory_changer::get_hud_model_weapon( std::uintptr_t pawn, std::uintptr_t weapon )
	{
		if ( !pawn || !weapon )
			return 0;

		__try
		{
			const auto arms_handle = memory::safe_read<std::uint32_t>( pawn + SCHEMA( "C_CSPlayerPawn", "m_hHudModelArms"_hash ) ).value_or( 0 );
			if ( arms_handle && arms_handle != 0xFFFFFFFF )
			{
				const auto hud_arms = systems::g_entities.lookup( arms_handle );
				if ( hud_arms && memory::is_valid_address( hud_arms ) )
				{
					const auto arms_node = memory::safe_read<std::uintptr_t>( hud_arms + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
					if ( arms_node && memory::is_valid_address( arms_node ) )
					{
						const auto child_offset = SCHEMA( "CGameSceneNode", "m_pChild"_hash );
						const auto sibling_offset = SCHEMA( "CGameSceneNode", "m_pNextSibling"_hash );
						const auto owner_node_offset = SCHEMA( "CGameSceneNode", "m_pOwner"_hash );
						const auto owner_entity_offset = SCHEMA( "C_BaseEntity", "m_hOwnerEntity"_hash );

						if ( child_offset && sibling_offset && owner_node_offset && owner_entity_offset )
						{
							for ( auto node = memory::safe_read<std::uintptr_t>( arms_node + child_offset ).value_or( 0 );
							      node && memory::is_valid_address( node );
							      node = memory::safe_read<std::uintptr_t>( node + sibling_offset ).value_or( 0 ) )
							{
								const auto node_owner = memory::safe_read<std::uintptr_t>( node + owner_node_offset ).value_or( 0 );
								if ( !node_owner || !memory::is_valid_address( node_owner ) )
									continue;

								const auto owner_handle = memory::safe_read<std::uint32_t>( node_owner + owner_entity_offset ).value_or( 0 );
								if ( !owner_handle || owner_handle == 0xFFFFFFFF )
									continue;

								const auto owner_entity = systems::g_entities.lookup( owner_handle );
								if ( owner_entity == weapon )
								{
									return node_owner;
								}
							}
						}
					}
				}
			}

			if ( const auto get_vm_fn = PATTERN( patterns::weapon_get_viewmodel ) )
			{
				const auto vm = memory::call<std::uintptr_t>( get_vm_fn, weapon );
				if ( vm && memory::is_valid_address( vm ) )
				{
					return vm;
				}
			}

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
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return 0;
		}

		return 0;
	}

	static void build_weapon_skin_material( std::uintptr_t item_view, std::uintptr_t entity )
	{
		if ( !item_view || !entity || !memory::is_valid_address( item_view ) || !memory::is_valid_address( entity ) )
			return;

		if ( const auto fn = PATTERN( patterns::build_modern_weapon_skin ) )
		{
			using build_modern_weapon_skin_fn = void( __fastcall* )( void*, void*, std::int64_t, int, char, char, void* );
			__try
			{
				reinterpret_cast<build_modern_weapon_skin_fn>( fn )(
					reinterpret_cast<void*>( item_view ),
					reinterpret_cast<void*>( entity ),
					0, 2048, 0, 0, nullptr );
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
			}
		}
	}

	void inventory_changer::on_level_shutdown( )
	{
		std::lock_guard lock( this->m_mutex );
		this->m_needs_update.store( false, std::memory_order_release );
		this->m_applied_weapon_states.clear( );
		this->m_applied_weapon_items.clear( );
		this->m_applied_hud_items.clear( );
		this->m_weapon_retry_frames.clear( );
		this->m_last_active_weapon_handle = 0;
		this->m_tracked_pawn = 0;
		this->m_last_applied_glove_id = 0;
		this->m_glove_update_frames = 0;
	}

	void inventory_changer::on_round_start_safe( )
	{

		std::lock_guard lock( this->m_mutex );
		this->m_applied_weapon_states.clear( );
		this->m_weapon_retry_frames.clear( );
		this->m_last_active_weapon_handle = 0;
		this->m_last_applied_glove_id = 0;
		this->m_glove_update_frames = 3;
	}

	void inventory_changer::on_weapon_bought_or_picked( )
	{
		std::lock_guard lock( this->m_mutex );
		this->m_applied_weapon_states.clear( );
		this->m_weapon_retry_frames.clear( );
		this->m_last_active_weapon_handle = 0;
	}

	void inventory_changer::set_mesh_group( std::uintptr_t entity, std::uint64_t mask )
	{
		if ( !entity || !memory::is_valid_address( entity ) )
			return;

		const auto scene_node = memory::safe_read<std::uintptr_t>( entity + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
		if ( !scene_node || !memory::is_valid_address( scene_node ) )
			return;

		if ( const auto fn = PATTERN( patterns::weapon_set_mesh_group_mask ) )
		{
			memory::call<void>( fn, scene_node, mask );
		}
		else if ( const auto fn = PATTERN( patterns::game_scene_node_set_mesh_group ) )
		{
			memory::call<void>( fn, scene_node, mask );
		}
	}

	static void safe_set_attribute_value_by_name( std::uintptr_t fn, std::uintptr_t iv, const char* name, float value )
	{
		__try
		{
			memory::call<void>( fn, iv, name, value );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	static void safe_invalidate_description( std::uintptr_t fn, std::uintptr_t iv )
	{
		__try
		{
			memory::call<void>( fn, iv );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	static void safe_update_composite_material( std::uintptr_t fn, std::uintptr_t weapon )
	{
		__try
		{
			memory::call<void>( fn, weapon, 1 );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
		}
	}

	void inventory_changer::on_frame_stage_notify( )
	{
		if ( changer_disabled( ) )
		{
			return;
		}

		if ( this->m_needs_update.exchange( false, std::memory_order_acq_rel ) )
		{
			this->apply_all_items( );
		}

		std::lock_guard lock( this->m_mutex );

		static std::uint64_t last_check_time = 0;
		const auto current_time = GetTickCount64( );

		auto* inventory = c_cs_player_inventory::get( );
		if ( inventory && this->m_added_items.empty( ) && !settings::g_changer.skins.data.empty( ) && ( current_time - last_check_time > 1000 ) )
		{
			last_check_time = current_time;
			const auto owner = inventory->get_owner( );
			if ( owner.id != 0 )
			{
				this->apply_all_items( );
			}
		}

		const auto local = systems::g_local.get( );
		if ( !local.is_alive || !local.pawn || !local.controller )
			return;

		if ( this->m_tracked_pawn != local.pawn )
		{
			this->m_applied_weapon_states.clear( );
			this->m_last_applied_glove_id = 0;
			this->m_glove_update_frames = 3;
			this->m_tracked_pawn = local.pawn;
		}

		const auto owner = inventory ? inventory->get_owner( ) : gcsdk::soid_t{};
		const auto steam_id = memory::safe_read<std::uint64_t>( local.controller + SCHEMA( "CBasePlayerController", "m_steamID"_hash ) ).value_or( 0 );
		const auto account_id = owner.id != 0 ? static_cast<std::uint32_t>( owner.id ) : static_cast<std::uint32_t>( steam_id );

		const auto econ_gloves = local.pawn + SCHEMA( "C_CSPlayerPawn", "m_EconGloves"_hash );
		if ( econ_gloves )
		{
			const added_item_entry* glove_entry = nullptr;
			for ( const auto& [id, entry] : this->m_added_items )
			{
				const auto def = g_econ_item_system.find_def( entry.def_index );
				if ( def && def->category == econ_item_system::item_category::glove )
				{
					glove_entry = &entry;
					break;
				}
			}

			if ( glove_entry && glove_entry->item )
			{
				if ( this->m_last_applied_glove_id != glove_entry->item->m_ulID )
				{
					this->m_last_applied_glove_id = glove_entry->item->m_ulID;
					this->m_glove_update_frames = 3;

					(void)memory::safe_write<std::uint16_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), glove_entry->def_index );
					(void)memory::safe_write<std::uint64_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iItemID"_hash ), glove_entry->item->m_ulID );
					(void)memory::safe_write<std::uint32_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), static_cast<std::uint32_t>( glove_entry->item->m_ulID & 0xFFFFFFFF ) );
					(void)memory::safe_write<std::uint32_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), static_cast<std::uint32_t>( glove_entry->item->m_ulID >> 32 ) );
					(void)memory::safe_write<std::uint32_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), account_id );
					(void)memory::safe_write<bool>( econ_gloves + SCHEMA( "C_EconItemView", "m_bDisallowSOC"_hash ), false );
					(void)memory::safe_write<bool>( econ_gloves + SCHEMA( "C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash ), true );
					(void)memory::safe_write<std::uint32_t>( econ_gloves + SCHEMA( "C_EconItemView", "m_iEntityQuality"_hash ), 3 );

					if ( const auto set_attr_fn = PATTERN( patterns::econ_item_view_set_attribute_value_by_name ) )
					{
						safe_set_attribute_value_by_name( set_attr_fn, econ_gloves, "set item texture prefab", static_cast<float>( glove_entry->paint_kit ) );
						safe_set_attribute_value_by_name( set_attr_fn, econ_gloves, "set item texture wear", glove_entry->wear );
						safe_set_attribute_value_by_name( set_attr_fn, econ_gloves, "set item texture seed", static_cast<float>( glove_entry->seed ) );
					}
					else if ( const auto set_attr_legacy = PATTERN( patterns::econ_item_view_set_attribute ) )
					{
						memory::call<void>( set_attr_legacy, econ_gloves, "set item texture prefab", static_cast<float>( glove_entry->paint_kit ) );
						memory::call<void>( set_attr_legacy, econ_gloves, "set item texture wear", glove_entry->wear );
						memory::call<void>( set_attr_legacy, econ_gloves, "set item texture seed", static_cast<float>( glove_entry->seed ) );
					}
				}

				if ( this->m_glove_update_frames > 0 )
				{
					(void)memory::safe_write<bool>( econ_gloves + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), true );

					if ( const auto inv_fn = PATTERN( patterns::econ_item_view_invalidate_description ) )
					{
						safe_invalidate_description( inv_fn, econ_gloves );
					}

					(void)memory::safe_write<bool>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_bNeedToReApplyGloves"_hash ), true );

					memory::call_vfunc<void>( local.pawn, 10, 1 );

					if ( const auto set_bodygroup = PATTERN( patterns::set_bodygroup ) )
					{
						memory::call<void>( set_bodygroup, local.pawn, "first_or_third_person", 1u );
					}

					this->m_glove_update_frames--;
				}
			}
		}

		const auto weapon_services = memory::safe_read<std::uintptr_t>( local.pawn + SCHEMA( "C_BasePlayerPawn", "m_pWeaponServices"_hash ) ).value_or( 0 );
		if ( !memory::is_valid_address( weapon_services ) )
			return;

		const auto weapons_base = weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hMyWeapons"_hash );
		const auto weapons_size = memory::safe_read<int>( weapons_base ).value_or( 0 );
		const auto weapons_data = memory::safe_read<std::uintptr_t>( weapons_base + 0x8 ).value_or( 0 );
		if ( !memory::is_valid_address( weapons_data ) || weapons_size <= 0 )
			return;
		const auto active_handle = memory::safe_read<std::uint32_t>( weapon_services + SCHEMA( "CPlayer_WeaponServices", "m_hActiveWeapon"_hash ) ).value_or( 0 );
		if ( active_handle != this->m_last_active_weapon_handle )
		{
			this->m_last_active_weapon_handle = active_handle;
			if ( active_handle && active_handle != 0xFFFFFFFF )
			{
				const auto active_wpn = systems::g_entities.lookup( active_handle );
				if ( active_wpn && memory::is_valid_address( active_wpn ) )
				{
					this->m_applied_weapon_states.erase( active_wpn );
				}
				this->m_weapon_retry_frames[ active_handle ] = 12;
			}
		}

		const settings::changer::applied_skin* selected_knife_skin = nullptr;
		std::uint16_t target_knife_def = 0;
		for ( const auto& [def_idx, skin] : settings::g_changer.skins.data )
		{
			const auto def = g_econ_item_system.find_def( def_idx );
			if ( def && def->category == econ_item_system::item_category::knife )
			{
				selected_knife_skin = &skin;
				target_knife_def = static_cast<std::uint16_t>( def_idx );
				break;
			}
		}

		for ( auto i = 0; i < weapons_size; ++i )
		{
			const auto handle = memory::safe_read<std::uint32_t>( weapons_data + i * sizeof( std::uint32_t ) ).value_or( 0 );
			const auto weapon = systems::g_entities.lookup( handle );
			if ( !weapon || !memory::is_valid_address( weapon ) )
				continue;

			const auto iv = weapon + SCHEMA( "C_EconEntity", "m_AttributeManager"_hash ) + SCHEMA( "C_AttributeContainer", "m_Item"_hash );
			const auto def_index = memory::safe_read<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ) ).value_or( 0 );
			if ( def_index == 0 )
				continue;

			const bool is_knife = is_knife_definition( def_index );

			if ( is_knife )
			{
				const added_item_entry* knife_entry = nullptr;
				for ( const auto& [id, entry] : this->m_added_items )
				{
					if ( entry.is_knife && ( entry.def_index == target_knife_def || target_knife_def == 0 ) )
					{
						knife_entry = &entry;
						break;
					}
				}

				if ( target_knife_def == 0 && knife_entry )
				{
					target_knife_def = knife_entry->def_index;
				}

				if ( target_knife_def >= 500 )
				{
					const auto target_subclass_id = get_knife_subclass_id( target_knife_def );
					const auto cur_subclass = memory::safe_read<std::uint32_t>( weapon + SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash ) ).value_or( 0 );

					if ( def_index != target_knife_def || cur_subclass != target_subclass_id )
					{
						const auto knife_item = g_econ_item_system.find_def( target_knife_def );
						if ( knife_item )
						{
							(void)memory::safe_write<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), target_knife_def );
							(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iEntityQuality"_hash ), 3   );
							(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash ), target_subclass_id );

							if ( const auto update_subclass_fn = PATTERN( patterns::update_subclass ) )
							{
								memory::call<void>( update_subclass_fn, weapon );
							}

							const char* model_path = nullptr;
							if ( const auto get_model_fn = PATTERN( patterns::weapon_get_model_path ) )
							{
								model_path = memory::call<const char*>( get_model_fn, iv );
							}
							if ( ( !model_path || !*model_path ) && !knife_item->model_player.empty( ) )
							{
								model_path = knife_item->model_player.c_str( );
							}

							if ( model_path && *model_path )
							{
								if ( const auto set_model_fn = PATTERN( patterns::set_player_model ) )
								{
									memory::call<void>( set_model_fn, weapon, model_path );

								}
							}

							this->m_applied_weapon_states.erase( weapon );
						}
					}
				}

				if ( knife_entry && knife_entry->item )
				{
					const auto resolved_pk = knife_entry->paint_kit;
					const auto item_id = knife_entry->item->m_ulID;

					applied_state_t desired_state{};
					desired_state.paint_kit = resolved_pk;
					desired_state.seed = knife_entry->seed;
					desired_state.wear = knife_entry->wear;
					desired_state.stattrak = knife_entry->stattrak;
					desired_state.knife_def = target_knife_def;
					if ( selected_knife_skin )
					{
						desired_state.stattrak_type = selected_knife_skin->stattrak_type;
						desired_state.stattrak_value = selected_knife_skin->stattrak_value;
						desired_state.nametag_enabled = selected_knife_skin->nametag_enabled;
						desired_state.nametag = selected_knife_skin->nametag;
					}

					auto& current_state = this->m_applied_weapon_states[ weapon ];
					if ( current_state != desired_state )
					{
						(void)memory::safe_write<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), target_knife_def ? target_knife_def : def_index );
						(void)memory::safe_write<std::uint64_t>( iv + SCHEMA( "C_EconItemView", "m_iItemID"_hash ), item_id );
						(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), static_cast<std::uint32_t>( item_id & 0xFFFFFFFF ) );
						(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), static_cast<std::uint32_t>( item_id >> 32 ) );
						(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), account_id );
						(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bDisallowSOC"_hash ), false );
						(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash ), true );
						(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), true );
						(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iEntityQuality"_hash ), knife_entry->stattrak ? 9 : 3 );

						if ( selected_knife_skin && selected_knife_skin->nametag_enabled && !selected_knife_skin->nametag.empty( ) )
						{
							if ( const auto name_offset = SCHEMA( "C_EconItemView", "m_szCustomName"_hash ) )
							{
								if ( char* name_dst = reinterpret_cast<char*>( iv + name_offset ) )
								{
									strncpy_s( name_dst, 161, selected_knife_skin->nametag.c_str( ), _TRUNCATE );
								}
							}
						}

						this->set_mesh_group( weapon, 1ULL );

						const auto hud_weapon = this->get_hud_model_weapon( local.pawn, weapon );
						if ( hud_weapon && memory::is_valid_address( hud_weapon ) )
						{
							this->set_mesh_group( hud_weapon, 1ULL );
						}

						if ( const auto inv_fn = PATTERN( patterns::econ_item_view_invalidate_description ) )
						{
							safe_invalidate_description( inv_fn, iv );
						}

						build_weapon_skin_material( iv, weapon );

						current_state = desired_state;
					}
				}
				continue;
			}

			const added_item_entry* gun_entry = nullptr;
			for ( const auto& [id, entry] : this->m_added_items )
			{
				if ( entry.def_index == def_index )
				{
					gun_entry = &entry;
					break;
				}
			}

			if ( gun_entry && gun_entry->item )
			{
				const auto skin_it = settings::g_changer.skins.data.find( def_index );
				const auto resolved_pk = gun_entry->paint_kit;
				const auto item_id = gun_entry->item->m_ulID;

				applied_state_t desired_state{};
				desired_state.paint_kit = resolved_pk;
				desired_state.seed = gun_entry->seed;
				desired_state.wear = gun_entry->wear;
				desired_state.stattrak = gun_entry->stattrak;
				if ( skin_it != settings::g_changer.skins.data.end( ) )
				{
					desired_state.stattrak_type = skin_it->second.stattrak_type;
					desired_state.stattrak_value = skin_it->second.stattrak_value;
					desired_state.nametag_enabled = skin_it->second.nametag_enabled;
					desired_state.nametag = skin_it->second.nametag;
				}

				auto& current_state = this->m_applied_weapon_states[ weapon ];
				auto& retries = this->m_weapon_retry_frames[ handle ];

				if ( current_state != desired_state && retries <= 0 )
				{
					retries = 12;
				}

				const auto cur_item_id = memory::safe_read<std::uint64_t>( iv + SCHEMA( "C_EconItemView", "m_iItemID"_hash ) ).value_or( 0 );
				const auto cur_fallback_pk = memory::safe_read<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ) ).value_or( 0 );
				const auto initialized = memory::safe_read<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ) ).value_or( false );
				const auto attr_init = memory::safe_read<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ) ).value_or( false );

				const bool needs_apply = ( current_state != desired_state )
				                      || ( retries > 0 )
				                      || ( cur_item_id != item_id )
				                      || ( cur_fallback_pk != resolved_pk )
				                      || !initialized
				                      || !attr_init;

				if ( needs_apply )
				{
					(void)memory::safe_write<std::uint16_t>( iv + SCHEMA( "C_EconItemView", "m_iItemDefinitionIndex"_hash ), def_index );
					(void)memory::safe_write<std::uint64_t>( iv + SCHEMA( "C_EconItemView", "m_iItemID"_hash ), item_id );
					(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDLow"_hash ), static_cast<std::uint32_t>( item_id & 0xFFFFFFFF ) );
					(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iItemIDHigh"_hash ), static_cast<std::uint32_t>( item_id >> 32 ) );
					(void)memory::safe_write<std::uint32_t>( iv + SCHEMA( "C_EconItemView", "m_iAccountID"_hash ), account_id );
					(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bDisallowSOC"_hash ), false );
					(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bRestoreCustomMaterialAfterPrecache"_hash ), true );
					(void)memory::safe_write<bool>( iv + SCHEMA( "C_EconItemView", "m_bInitialized"_hash ), true );

					(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackPaintKit"_hash ), resolved_pk );
					(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackSeed"_hash ), gun_entry->seed );
					(void)memory::safe_write<float>( weapon + SCHEMA( "C_EconEntity", "m_flFallbackWear"_hash ), gun_entry->wear );
					(void)memory::safe_write<int>( weapon + SCHEMA( "C_EconEntity", "m_nFallbackStatTrak"_hash ), gun_entry->stattrak ? 0 : -1 );
					(void)memory::safe_write<bool>( weapon + SCHEMA( "C_EconEntity", "m_bAttributesInitialized"_hash ), true );
					(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidLow"_hash ), 0 );
					(void)memory::safe_write<std::uint32_t>( weapon + SCHEMA( "C_EconEntity", "m_OriginalOwnerXuidHigh"_hash ), 0 );

				if ( skin_it != settings::g_changer.skins.data.end( ) && skin_it->second.nametag_enabled && !skin_it->second.nametag.empty( ) )
					{
						if ( const auto name_offset = SCHEMA( "C_EconItemView", "m_szCustomName"_hash ) )
						{
							if ( char* name_dst = reinterpret_cast<char*>( iv + name_offset ) )
							{
								strncpy_s( name_dst, 161, skin_it->second.nametag.c_str( ), _TRUNCATE );
							}
						}
					}

					const auto pk = g_econ_item_system.find_paint_kit( resolved_pk );
					const bool is_legacy = ( pk && pk->legacy_model ) || ( gun_entry && gun_entry->is_legacy_model ) || ( resolved_pk > 0 && resolved_pk <= 1140 );
					const auto mesh_group = is_legacy ? std::uint64_t{ 2 } : std::uint64_t{ 1 };

					this->set_mesh_group( weapon, mesh_group );

					const auto hud_weapon = this->get_hud_model_weapon( local.pawn, weapon );
					if ( hud_weapon && memory::is_valid_address( hud_weapon ) )
					{
						this->set_mesh_group( hud_weapon, mesh_group );
					}

					if ( const auto inv_fn = PATTERN( patterns::econ_item_view_invalidate_description ) )
					{
						safe_invalidate_description( inv_fn, iv );
					}

					build_weapon_skin_material( iv, weapon );

					if ( const auto comp_fn = PATTERN( patterns::weapon_update_composite_material ) )
					{
						safe_update_composite_material( comp_fn, weapon );
					}

					if ( retries > 0 )
					{
						retries--;
					}

					if ( retries <= 0 && ( handle != active_handle || hud_weapon != 0 ) )
					{
						current_state = desired_state;
					}
				}
			}
		}

		if ( local.controller )
		{
			static int last_applied_music = -1;
			for ( const auto& [def_index, skin] : settings::g_changer.skins.data )
			{
				const auto def = g_econ_item_system.find_def( def_index );
				if ( def && def->category == econ_item_system::item_category::music_kit )
				{
					if ( last_applied_music != static_cast<int>( def_index ) )
					{
						last_applied_music = static_cast<int>( def_index );
						(void)memory::safe_write<int>( local.controller + SCHEMA( "CCSPlayerController", "m_iMusicKitID"_hash ), def_index );
						(void)memory::safe_write<bool>( local.controller + SCHEMA( "CCSPlayerController", "m_bMvpNoMusic"_hash ), false );

						const auto inv_services = memory::safe_read<std::uintptr_t>( local.controller + SCHEMA( "CCSPlayerController", "m_pInventoryServices"_hash ) ).value_or( 0 );
						if ( inv_services && memory::is_valid_address( inv_services ) )
						{
							(void)memory::safe_write<std::uint16_t>( inv_services + SCHEMA( "CCSPlayerController_InventoryServices", "m_unMusicID"_hash ), static_cast<std::uint16_t>( def_index ) );
						}
					}
					break;
				}
			}
		}
	}

}
