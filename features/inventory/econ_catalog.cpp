#include <core/pch.hpp>
#define STB_IMAGE_STATIC
#define STBI_NO_STDIO

#define STBI_NO_THREAD_LOCALS
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <core/threadpool.hpp>
#include <game/game_path.hpp>
#include <features/inventory/loadout.hpp>

namespace features::changer {

	bool econ_item_system::initialize( )
	{
		std::uintptr_t schema{};
		auto schema_ready{ false };
		constexpr auto max_attempts{ 300 };
		constexpr auto retry_delay{ std::chrono::milliseconds( 100 ) };

		for ( auto attempt = 0; attempt < max_attempts; ++attempt )
		{
			const auto system = addresses::globals::item_system
				? memory::call<std::uintptr_t>( addresses::globals::item_system )
				: 0;
			schema = system
				? memory::safe_read<std::uintptr_t>( system + 0x8 ).value_or( 0 )
				: 0;

			if ( schema )
			{
				const auto item_count = memory::safe_read<int>( schema + 0x128 ).value_or( 0 );
				const auto item_array = memory::safe_read<std::uintptr_t>( schema + 0x130 ).value_or( 0 );
				const auto paint_count = ( std::max )( memory::safe_read<int>( schema + 0x2A0 ).value_or( 0 ), memory::safe_read<int>( schema + 0x2B4 ).value_or( 0 ) );
				const auto paint_nodes = memory::safe_read<std::uintptr_t>( schema + 0x2A8 ).value_or( 0 );

				if ( item_count > 0 && item_count <= 10000 && item_array
					&& paint_count > 0 && paint_count <= 10000 && paint_nodes )
				{
					schema_ready = true;
					break;
				}
			}

			if ( attempt == 0 )
			{
				logging::console::print( xs( "[econ] waiting for item schema" ) );
			}

			std::this_thread::sleep_for( retry_delay );
		}

		if ( !schema_ready )
		{
			logging::console::print( xs( "[econ] timed out waiting for item schema" ) );
			return false;
		}

		if ( !this->parse_item_defs( schema ) )
		{
			logging::console::print( xs( "[econ] failed to parse item definitions" ) );
			return false;
		}

		if ( !this->parse_paint_kits( schema ) )
		{
			logging::console::print( xs( "[econ] failed to parse paint kits" ) );
			return false;
		}

		this->build_indices( );
		this->resolve_localized_names( );

		if ( !this->build_vpk_index( ) )
		{
			logging::console::print( xs( "[econ] failed to build VPK index" ) );
			return false;
		}

		this->build_skin_index( );
		this->parse_items_game( );

		return true;
	}

	const econ_item_system::item_def* econ_item_system::find_def( std::int16_t def_index ) const
	{
		const auto it = this->m_def_index_map.find( def_index );
		if ( it != this->m_def_index_map.end( ) )
		{
			return &this->m_item_defs[ it->second ];
		}

		for ( const auto& m : this->m_music_kit_defs )
		{
			if ( m.def_index == def_index )
			{
				return &m;
			}
		}

		return nullptr;
	}

	const econ_item_system::paint_kit* econ_item_system::find_paint_kit( int id ) const
	{
		const auto it = this->m_paint_kit_map.find( id );
		if ( it == this->m_paint_kit_map.end( ) )
		{
			return nullptr;
		}

		return &this->m_paint_kits[ it->second ];
	}

	const econ_item_system::sticker_kit* econ_item_system::find_sticker_kit( int id ) const
	{
		const auto it = this->m_sticker_kit_map.find( id );
		if ( it == this->m_sticker_kit_map.end( ) )
		{
			return nullptr;
		}

		return &this->m_sticker_kits[ it->second ];
	}

	const econ_item_system::keychain_def* econ_item_system::find_keychain( int id ) const
	{
		const auto it = this->m_keychain_map.find( id );
		if ( it == this->m_keychain_map.end( ) )
		{
			return nullptr;
		}

		return &this->m_keychains[ it->second ];
	}

	const econ_item_system::skin_image* econ_item_system::get_skin_image( const std::string& image_inventory )
	{
		if ( image_inventory.empty( ) )
		{
			return nullptr;
		}

		std::lock_guard lock( this->m_image_mutex );

		auto it = this->m_image_cache.find( image_inventory );
		if ( it == this->m_image_cache.end( ) )
		{
			auto entry = std::make_unique<image_entry>( );
			it = this->m_image_cache.emplace( image_inventory, std::move( entry ) ).first;
			this->request_decode( image_inventory );
			return nullptr;
		}

		const auto state = it->second->state.load( std::memory_order_acquire );
		if ( state == image_state::ready )
		{
			return &it->second->image;
		}

		if ( state == image_state::decoded )
		{
			if ( this->finalize_texture( *it->second ) )
			{
				return &it->second->image;
			}
		}

		return nullptr;
	}

	const econ_item_system::skin_image* econ_item_system::get_skin_image( std::int16_t def_index, int paint_kit_id )
	{
		const auto def = this->find_def( def_index );
		if ( !def )
		{
			return nullptr;
		}

		const auto pk = ( paint_kit_id != 0 ) ? this->find_paint_kit( paint_kit_id ) : nullptr;
		const auto path = this->build_skin_image_path( def, pk );

		return this->get_skin_image( path );
	}

	int econ_item_system::combined_rarity( std::int16_t def_index, int paint_kit_id ) const
	{
		auto weapon_rarity{ 0 };
		auto paint_rarity{ 0 };
		auto category{ item_category::other };

		if ( const auto def = this->find_def( def_index ) )
		{
			weapon_rarity = def->rarity;
			category = def->category;
		}

		if ( const auto pk = this->find_paint_kit( paint_kit_id ) )
		{
			paint_rarity = pk->rarity;
		}

		if ( category == item_category::knife )
		{
			return 5;
		}

		return std::clamp( weapon_rarity + paint_rarity - 2, 0, 7 );
	}

	void econ_item_system::flush_skin_images( )
	{
		{
			std::lock_guard lock( this->m_image_mutex );
			this->m_image_cache.clear( );
		}

		{
			std::lock_guard lock( this->m_vpk_mutex );
			this->m_archive_handles.clear( );
		}
	}

	bool econ_item_system::parse_item_defs( std::uintptr_t schema )
	{
		const auto count = memory::read<int>( schema + 0x128 );
		const auto array = memory::read<std::uintptr_t>( schema + 0x130 );

		if ( !array || count <= 0 || count > 10000 )
		{
			return false;
		}

		this->m_item_defs.reserve( count );

		for ( auto i = 0; i < count; i++ )
		{
			const auto entry_base = array + static_cast< std::uintptr_t >( 32 * i );
			const auto def_index = memory::read<int>( entry_base + 16 );

			if ( def_index < -1 )
			{
				continue;
			}

			const auto def_ptr = memory::read<std::uintptr_t>( entry_base + 24 );
			if ( !memory::is_valid_address( def_ptr ) )
			{
				continue;
			}

			item_def item{};
			item.def_index = memory::read<std::int16_t>( def_ptr + 0x10 );
			item.loadout_slot = memory::read<int>( def_ptr + 0x338 );
			item.used_by_classes = memory::read<std::uint32_t>( def_ptr + 0x368 );
			item.rarity = memory::read<std::uint8_t>( def_ptr + 0x42 );

			std::string item_type{};
			if ( const auto type_ptr = memory::read<std::uintptr_t>( def_ptr + 0x80 ); type_ptr )
			{
				item_type = memory::read_string( type_ptr );
			}

			if ( const auto name_ptr = memory::read<std::uintptr_t>( def_ptr + 0x260 ); name_ptr )
			{
				item.name = memory::read_string( name_ptr );
				item.item_class = item.name;
			}
			else if ( const auto base_name_ptr = memory::read<std::uintptr_t>( def_ptr + 0x70 ); base_name_ptr )
			{
				item.name = memory::read_string( base_name_ptr );
				item.item_class = item.name;
			}

			if ( const auto class_ptr = memory::read<std::uintptr_t>( def_ptr + 0x248 ); class_ptr )
			{
				const auto cls = memory::read_string( class_ptr );
				if ( !cls.empty( ) )
				{
					item.item_class = cls;
				}
			}

			if ( const auto model_ptr = memory::read<std::uintptr_t>( def_ptr + 0x148 ); model_ptr )
			{
				item.model_player = memory::read_string( model_ptr );
			}

			if ( const auto img_ptr = memory::read<std::uintptr_t>( def_ptr + 0xA8 ); img_ptr )
			{
				item.image_inventory = memory::read_string( img_ptr );
			}
			else if ( const auto icon_ptr = memory::read<std::uintptr_t>( def_ptr + 0x188 ); icon_ptr )
			{
				item.image_inventory = memory::read_string( icon_ptr );
			}

			if ( const auto token_ptr = memory::read<std::uintptr_t>( def_ptr + 0x70 ); token_ptr )
			{
				const auto token = memory::read_string( token_ptr );
				item.localized_name = item.name;

				if ( addresses::globals::localize && !token.empty( ) )
				{
					const char* lookup = token.c_str( );
					if ( *lookup == '#' ) ++lookup;
					const auto localized_ptr = memory::call_vfunc<const char*>( addresses::globals::localize, 17, lookup );
					if ( localized_ptr && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( localized_ptr ) ) )
					{
						const auto localized = memory::read_string( reinterpret_cast<std::uintptr_t>( localized_ptr ) );
						if ( !localized.empty( ) && localized != token && localized != lookup )
						{
							item.localized_name = localized;
						}
					}
				}
			}
			else
			{
				item.localized_name = item.name;
			}

			if ( item.def_index == 42 )
			{
				item.localized_name = "CT Knife";
			}
			else if ( item.def_index == 59 )
			{
				item.localized_name = "T Knife";
			}

			item.category = this->classify( item.item_class.c_str( ), item_type.c_str( ), item.loadout_slot, item.image_inventory, item.def_index );
			if ( item.category == item_category::medal && item.loadout_slot <= 0 )
			{
				item.loadout_slot = 55;
			}
			else if ( item.category == item_category::music_kit && item.loadout_slot <= 0 )
			{
				item.loadout_slot = 54;
			}
			this->m_item_defs.push_back( std::move( item ) );
		}

		return !this->m_item_defs.empty( );
	}

	bool econ_item_system::parse_paint_kits( std::uintptr_t schema )
	{
		const auto count = ( std::max )( memory::read<int>( schema + 0x2A0 ), memory::read<int>( schema + 0x2B4 ) );
		const auto nodes = memory::read<std::uintptr_t>( schema + 0x2A8 );

		if ( !nodes || count <= 0 || count > 10000 )
		{
			return false;
		}

		this->m_paint_kits.reserve( count );

		for ( auto i = 0; i < count; i++ )
		{
			const auto node_base = nodes + static_cast< std::uintptr_t >( 32 * i );
			const auto pk_ptr = memory::read<std::uintptr_t>( node_base + 24 );

			if ( !memory::is_valid_address( pk_ptr ) )
			{
				continue;
			}

			paint_kit pk{};
			pk.id = memory::read<int>( pk_ptr + 0x00 );
			pk.wear_min = memory::read<float>( pk_ptr + 0x6C );
			pk.wear_max = memory::read<float>( pk_ptr + 0x70 );
			pk.legacy_model = memory::read<bool>( pk_ptr + 0xAE );
			pk.rarity = static_cast< std::uint8_t >( memory::read<int>( pk_ptr + 0x44 ) & 0xFF );

			if ( const auto name_ptr = memory::read<std::uintptr_t>( pk_ptr + 0x08 ); name_ptr && memory::is_valid_address( name_ptr ) )
			{
				pk.name = memory::read_string( name_ptr );
			}

			if ( const auto desc_ptr = memory::read<std::uintptr_t>( pk_ptr + 0x10 ); desc_ptr && memory::is_valid_address( desc_ptr ) )
			{
				pk.desc_token = memory::read_string( desc_ptr );
			}

			if ( const auto name_token_ptr = memory::read<std::uintptr_t>( pk_ptr + 0x18 ); name_token_ptr && memory::is_valid_address( name_token_ptr ) )
			{
				pk.name_token = memory::read_string( name_token_ptr );
			}

			this->m_paint_kits.push_back( std::move( pk ) );
		}

		return !this->m_paint_kits.empty( );
	}

	void econ_item_system::build_indices( )
	{
		for ( auto i = 0ull; i < this->m_item_defs.size( ); i++ )
		{
			const auto& def = this->m_item_defs[ i ];
			if ( def.def_index <= 0 )
			{
				continue;
			}

			this->m_def_index_map[ def.def_index ] = i;

			switch ( def.category )
			{
			case item_category::knife:
				if ( def.def_index == 41 || def.def_index == 42 || def.def_index == 59 )
				{
					break;
				}
				this->m_knives.push_back( &def );
				break;
			case item_category::glove:
				if ( def.def_index == 5028 || def.def_index == 5029 )
				{
					break;
				}
				this->m_gloves.push_back( &def );
				break;
			case item_category::agent:
				this->m_agents.push_back( &def );
				break;
			case item_category::gun:
				this->m_guns.push_back( &def );
				break;
			case item_category::music_kit:
				this->m_music_kits.push_back( &def );
				break;
			case item_category::medal:
				this->m_medals.push_back( &def );
				break;
			default:
				break;
			}
		}

		for ( auto i = 0ull; i < this->m_paint_kits.size( ); i++ )
		{
			if ( this->m_paint_kits[ i ].id <= 0 )
			{
				continue;
			}
			this->m_paint_kit_map[ this->m_paint_kits[ i ].id ] = i;
		}
	}

	void econ_item_system::resolve_localized_names( )
	{
		auto resolved{ 0 };
		auto fallback{ 0 };

		for ( auto& pk : this->m_paint_kits )
		{
			if ( addresses::globals::localize )
			{
				if ( !pk.name_token.empty( ) )
				{
					const char* token = pk.name_token.c_str( );
					const auto localized = memory::call_vfunc<const char*>( addresses::globals::localize, 17, token );
					if ( localized && *localized && std::strcmp( localized, token ) != 0 )
					{
						pk.localized_name = localized;
						resolved++;
						continue;
					}

					if ( token[ 0 ] == '#' )
					{
						const auto loc2 = memory::call_vfunc<const char*>( addresses::globals::localize, 17, token + 1 );
						if ( loc2 && *loc2 && std::strcmp( loc2, token + 1 ) != 0 )
						{
							pk.localized_name = loc2;
							resolved++;
							continue;
						}
					}
					else
					{
						const std::string hash_token = "#" + pk.name_token;
						const auto loc2 = memory::call_vfunc<const char*>( addresses::globals::localize, 17, hash_token.c_str( ) );
						if ( loc2 && *loc2 && std::strcmp( loc2, hash_token.c_str( ) ) != 0 )
						{
							pk.localized_name = loc2;
							resolved++;
							continue;
						}
					}
				}

				if ( !pk.name.empty( ) )
				{
					const std::string tag_token = "#PaintKit_" + pk.name + "_Tag";
					const auto loc3 = memory::call_vfunc<const char*>( addresses::globals::localize, 17, tag_token.c_str( ) );
					if ( loc3 && *loc3 && std::strcmp( loc3, tag_token.c_str( ) ) != 0 )
					{
						pk.localized_name = loc3;
						resolved++;
						continue;
					}

					const std::string tag_token2 = "#PaintKit_" + pk.name;
					const auto loc4 = memory::call_vfunc<const char*>( addresses::globals::localize, 17, tag_token2.c_str( ) );
					if ( loc4 && *loc4 && std::strcmp( loc4, tag_token2.c_str( ) ) != 0 )
					{
						pk.localized_name = loc4;
						resolved++;
						continue;
					}
				}
			}

			pk.localized_name = pk.name;
			fallback++;
		}
	}

	bool econ_item_system::build_vpk_index( )
	{
		if ( this->m_vpk_indexed )
		{
			return !this->m_vpk_index.empty( );
		}

		this->m_vpk_indexed = true;

		const auto csgo_directory = game_path::csgo_directory( );
		if ( !csgo_directory )
		{
			return false;
		}

		std::ifstream file( *csgo_directory / L"pak01_dir.vpk", std::ios::binary );

		if ( !file.is_open( ) )
		{
			return false;
		}

		this->m_vpk_directory = *csgo_directory;

#pragma pack( push, 1 )
		struct vpk_header
		{
			std::uint32_t signature;
			std::uint32_t version;
			std::uint32_t tree_size;
			std::uint32_t file_data_section_size;
			std::uint32_t archive_md5_section_size;
			std::uint32_t other_md5_section_size;
			std::uint32_t signature_section_size;
		};

		struct vpk_entry
		{
			std::uint32_t crc;
			std::uint16_t preload_bytes;
			std::uint16_t archive_index;
			std::uint32_t entry_offset;
			std::uint32_t entry_length;
			std::uint16_t terminator;
		};
#pragma pack( pop )

		vpk_header header{};
		file.read( reinterpret_cast< char* >( &header ), sizeof( header ) );

		if ( header.signature != 0x55AA1234 || header.version != 2 )
		{
			return false;
		}

		const auto tree_end = static_cast< std::streamoff >( sizeof( vpk_header ) ) + static_cast< std::streamoff >( header.tree_size );

		while ( file.tellg( ) < tree_end )
		{
			std::string extension;
			std::getline( file, extension, '\0' );

			if ( extension.empty( ) )
			{
				break;
			}

			const auto is_vtex = extension == xs( "vtex_c" );

			while ( true )
			{
				std::string dir_path;
				std::getline( file, dir_path, '\0' );

				if ( dir_path.empty( ) )
				{
					break;
				}

				const auto is_econ = is_vtex && ( dir_path.find( xs( "panorama/images/econ" ) ) != std::string::npos || dir_path.find( xs( "panorama/images/tournaments" ) ) != std::string::npos || dir_path.find( xs( "panorama/images/status_icons" ) ) != std::string::npos );

				while ( true )
				{
					std::string filename;
					std::getline( file, filename, '\0' );

					if ( filename.empty( ) )
					{
						break;
					}

					vpk_entry entry{};
					file.read( reinterpret_cast< char* >( &entry ), sizeof( entry ) );

					if ( entry.preload_bytes > 0 )
					{
						file.seekg( entry.preload_bytes, std::ios::cur );
					}

					if ( !is_econ )
					{
						continue;
					}

					constexpr auto prefix_len = std::string_view( "panorama/images/" ).size( );
					auto key = dir_path.substr( prefix_len ) + "/" + filename;

					this->m_vpk_index[ std::move( key ) ] = vpk_file_entry
					{
						entry.archive_index,
						entry.entry_offset,
						entry.entry_length
					};
				}
			}
		}

		return !this->m_vpk_index.empty( );
	}

	void econ_item_system::build_skin_index( )
	{
		std::unordered_map<std::string, int> pk_by_name;
		pk_by_name.reserve( this->m_paint_kits.size( ) );

		for ( const auto& pk : this->m_paint_kits )
		{
			if ( pk.id > 0 && !pk.name.empty( ) )
			{
				pk_by_name.emplace( pk.name, pk.id );
			}
		}

		std::unordered_map<std::string, std::int16_t> def_by_name;
		def_by_name.reserve( this->m_item_defs.size( ) * 4 );

		def_by_name[ "studded_bloodhound_gloves" ] = 5027;
		def_by_name[ "glove_bloodhound" ] = 5027;
		def_by_name[ "glove_bloodhound_gloves" ] = 5027;
		def_by_name[ "sporty_gloves" ] = 5030;
		def_by_name[ "glove_sport" ] = 5030;
		def_by_name[ "glove_sporty" ] = 5030;
		def_by_name[ "glove_sporty_gloves" ] = 5030;
		def_by_name[ "slick_gloves" ] = 5031;
		def_by_name[ "glove_driver" ] = 5031;
		def_by_name[ "glove_slick" ] = 5031;
		def_by_name[ "glove_slick_gloves" ] = 5031;
		def_by_name[ "leather_handwraps" ] = 5032;
		def_by_name[ "glove_handwrap" ] = 5032;
		def_by_name[ "glove_handwrap_leathers" ] = 5032;
		def_by_name[ "glove_leather_handwraps" ] = 5032;
		def_by_name[ "motorcycle_gloves" ] = 5033;
		def_by_name[ "glove_motorcycle" ] = 5033;
		def_by_name[ "glove_motorcycle_gloves" ] = 5033;
		def_by_name[ "specialist_gloves" ] = 5034;
		def_by_name[ "glove_specialist" ] = 5034;
		def_by_name[ "glove_specialist_gloves" ] = 5034;
		def_by_name[ "studded_hydra_gloves" ] = 5035;
		def_by_name[ "glove_hydra" ] = 5035;
		def_by_name[ "glove_hydra_gloves" ] = 5035;
		def_by_name[ "studded_brokenfang_gloves" ] = 4725;
		def_by_name[ "glove_brokenfang" ] = 4725;
		def_by_name[ "glove_brokenfang_gloves" ] = 4725;

		def_by_name[ "weapon_deagle" ] = 1;
		def_by_name[ "deagle" ] = 1;
		def_by_name[ "weapon_elite" ] = 2;
		def_by_name[ "elite" ] = 2;
		def_by_name[ "weapon_fiveseven" ] = 3;
		def_by_name[ "fiveseven" ] = 3;
		def_by_name[ "weapon_glock" ] = 4;
		def_by_name[ "glock" ] = 4;
		def_by_name[ "weapon_ak47" ] = 7;
		def_by_name[ "ak47" ] = 7;
		def_by_name[ "weapon_aug" ] = 8;
		def_by_name[ "aug" ] = 8;
		def_by_name[ "weapon_awp" ] = 9;
		def_by_name[ "awp" ] = 9;
		def_by_name[ "weapon_famas" ] = 10;
		def_by_name[ "famas" ] = 10;
		def_by_name[ "weapon_g3sg1" ] = 11;
		def_by_name[ "g3sg1" ] = 11;
		def_by_name[ "weapon_galilar" ] = 13;
		def_by_name[ "galilar" ] = 13;
		def_by_name[ "galil" ] = 13;
		def_by_name[ "weapon_m249" ] = 14;
		def_by_name[ "m249" ] = 14;
		def_by_name[ "weapon_m4a1" ] = 16;
		def_by_name[ "m4a1" ] = 16;
		def_by_name[ "m4a4" ] = 16;
		def_by_name[ "weapon_mac10" ] = 17;
		def_by_name[ "mac10" ] = 17;
		def_by_name[ "weapon_p90" ] = 19;
		def_by_name[ "p90" ] = 19;
		def_by_name[ "weapon_mp5sd" ] = 23;
		def_by_name[ "mp5sd" ] = 23;
		def_by_name[ "weapon_ump45" ] = 24;
		def_by_name[ "ump45" ] = 24;
		def_by_name[ "weapon_xm1014" ] = 25;
		def_by_name[ "xm1014" ] = 25;
		def_by_name[ "weapon_bizon" ] = 26;
		def_by_name[ "bizon" ] = 26;
		def_by_name[ "weapon_mag7" ] = 27;
		def_by_name[ "mag7" ] = 27;
		def_by_name[ "weapon_negev" ] = 28;
		def_by_name[ "negev" ] = 28;
		def_by_name[ "weapon_sawedoff" ] = 29;
		def_by_name[ "sawedoff" ] = 29;
		def_by_name[ "weapon_tec9" ] = 30;
		def_by_name[ "tec9" ] = 30;
		def_by_name[ "weapon_hkp2000" ] = 32;
		def_by_name[ "hkp2000" ] = 32;
		def_by_name[ "p2000" ] = 32;
		def_by_name[ "weapon_mp7" ] = 33;
		def_by_name[ "mp7" ] = 33;
		def_by_name[ "weapon_mp9" ] = 34;
		def_by_name[ "mp9" ] = 34;
		def_by_name[ "weapon_nova" ] = 35;
		def_by_name[ "nova" ] = 35;
		def_by_name[ "weapon_p250" ] = 36;
		def_by_name[ "p250" ] = 36;
		def_by_name[ "weapon_scar20" ] = 38;
		def_by_name[ "scar20" ] = 38;
		def_by_name[ "weapon_sg556" ] = 39;
		def_by_name[ "sg556" ] = 39;
		def_by_name[ "sg553" ] = 39;
		def_by_name[ "weapon_ssg08" ] = 40;
		def_by_name[ "ssg08" ] = 40;
		def_by_name[ "weapon_m4a1_silencer" ] = 60;
		def_by_name[ "m4a1_silencer" ] = 60;
		def_by_name[ "m4a1_s" ] = 60;
		def_by_name[ "weapon_usp_silencer" ] = 61;
		def_by_name[ "usp_silencer" ] = 61;
		def_by_name[ "usp_s" ] = 61;
		def_by_name[ "weapon_cz75a" ] = 63;
		def_by_name[ "cz75a" ] = 63;
		def_by_name[ "weapon_revolver" ] = 64;
		def_by_name[ "revolver" ] = 64;

		def_by_name[ "weapon_bayonet" ] = 500;
		def_by_name[ "bayonet" ] = 500;
		def_by_name[ "weapon_knife_css" ] = 503;
		def_by_name[ "knife_css" ] = 503;
		def_by_name[ "weapon_knife_flip" ] = 505;
		def_by_name[ "knife_flip" ] = 505;
		def_by_name[ "weapon_knife_gut" ] = 506;
		def_by_name[ "knife_gut" ] = 506;
		def_by_name[ "weapon_knife_karambit" ] = 507;
		def_by_name[ "knife_karambit" ] = 507;
		def_by_name[ "weapon_knife_m9_bayonet" ] = 508;
		def_by_name[ "knife_m9_bayonet" ] = 508;
		def_by_name[ "weapon_knife_tactical" ] = 509;
		def_by_name[ "knife_tactical" ] = 509;
		def_by_name[ "weapon_knife_falchion" ] = 512;
		def_by_name[ "knife_falchion" ] = 512;
		def_by_name[ "weapon_knife_survival_bowie" ] = 514;
		def_by_name[ "knife_survival_bowie" ] = 514;
		def_by_name[ "weapon_knife_butterfly" ] = 515;
		def_by_name[ "knife_butterfly" ] = 515;
		def_by_name[ "weapon_knife_push" ] = 516;
		def_by_name[ "knife_push" ] = 516;
		def_by_name[ "weapon_knife_cord" ] = 517;
		def_by_name[ "knife_cord" ] = 517;
		def_by_name[ "weapon_knife_canis" ] = 518;
		def_by_name[ "knife_canis" ] = 518;
		def_by_name[ "weapon_knife_ursus" ] = 519;
		def_by_name[ "knife_ursus" ] = 519;
		def_by_name[ "weapon_knife_gypsy_jackknife" ] = 520;
		def_by_name[ "knife_gypsy_jackknife" ] = 520;
		def_by_name[ "weapon_knife_outdoor" ] = 521;
		def_by_name[ "knife_outdoor" ] = 521;
		def_by_name[ "weapon_knife_stiletto" ] = 522;
		def_by_name[ "knife_stiletto" ] = 522;
		def_by_name[ "weapon_knife_widowmaker" ] = 523;
		def_by_name[ "knife_widowmaker" ] = 523;
		def_by_name[ "weapon_knife_skeleton" ] = 525;
		def_by_name[ "knife_skeleton" ] = 525;
		def_by_name[ "weapon_knife_kukri" ] = 526;
		def_by_name[ "knife_kukri" ] = 526;

		for ( const auto& d : this->m_item_defs )
		{
			if ( d.def_index <= 0 )
			{
				continue;
			}

			if ( !d.name.empty( ) )
			{
				def_by_name.try_emplace( d.name, d.def_index );
				if ( d.name.starts_with( "weapon_" ) )
				{
					def_by_name.try_emplace( d.name.substr( 7 ), d.def_index );
				}
				else
				{
					def_by_name.try_emplace( "weapon_" + d.name, d.def_index );
				}
			}

			if ( !d.item_class.empty( ) && d.item_class != d.name )
			{
				def_by_name.try_emplace( d.item_class, d.def_index );
				if ( d.item_class.starts_with( "weapon_" ) )
				{
					def_by_name.try_emplace( d.item_class.substr( 7 ), d.def_index );
				}
				else
				{
					def_by_name.try_emplace( "weapon_" + d.item_class, d.def_index );
				}
			}

			if ( !d.image_inventory.empty( ) )
			{
				auto img = d.image_inventory;
				const auto slash_pos = img.rfind( '/' );
				if ( slash_pos != std::string::npos )
				{
					img = img.substr( slash_pos + 1 );
				}
				if ( !img.empty( ) )
				{
					def_by_name.try_emplace( img, d.def_index );
					if ( img.starts_with( "weapon_" ) )
					{
						def_by_name.try_emplace( img.substr( 7 ), d.def_index );
					}
					else
					{
						def_by_name.try_emplace( "weapon_" + img, d.def_index );
					}
				}
			}
		}

		constexpr std::string_view prefix{ "econ/default_generated/" };
		constexpr std::string_view suffix{ "_light_png" };

		this->m_skins.clear( );

		for ( const auto& [path, _] : this->m_vpk_index )
		{
			if ( !path.starts_with( prefix ) || !path.ends_with( suffix ) )
			{
				continue;
			}

			std::string_view stem( path );
			stem.remove_prefix( prefix.size( ) );
			stem.remove_suffix( suffix.size( ) );

			std::int16_t def_idx{ -1 };
			std::string_view pk_name;

			for ( auto i = stem.find( '_', 1 ); i != std::string_view::npos; i = stem.find( '_', i + 1 ) )
			{
				const auto candidate = std::string( stem.substr( 0, i ) );
				const auto it = def_by_name.find( candidate );

				if ( it == def_by_name.end( ) )
				{
					continue;
				}

				def_idx = it->second;
				pk_name = stem.substr( i + 1 );
			}

			if ( def_idx <= 0 || pk_name.empty( ) )
			{
				continue;
			}

			const auto pk_it = pk_by_name.find( std::string( pk_name ) );
			if ( pk_it == pk_by_name.end( ) )
			{
				continue;
			}

			this->m_skins.push_back( { def_idx, pk_it->second } );
		}
	}

	static std::string normalize_vpk_key( std::string_view path )
	{
		while ( true )
		{
			if ( path.starts_with( "materials/" ) ) { path.remove_prefix( 10 ); continue; }
			if ( path.starts_with( "panorama/" ) ) { path.remove_prefix( 9 ); continue; }
			if ( path.starts_with( "images/" ) ) { path.remove_prefix( 7 ); continue; }
			break;
		}

		if ( path.ends_with( ".vtex_c" ) )
		{
			path.remove_suffix( 7 );
		}
		else if ( path.ends_with( ".vtex" ) )
		{
			path.remove_suffix( 5 );
		}
		if ( path.ends_with( ".png" ) )
		{
			path.remove_suffix( 4 );
		}

		std::string result( path );
		if ( !result.ends_with( "_png" ) )
		{
			result += "_png";
		}
		return result;
	}

	void econ_item_system::request_decode( const std::string& image_inventory )
	{
		const auto key = normalize_vpk_key( image_inventory );

		std::vector<std::byte> data;
		{
			std::lock_guard lock( this->m_vpk_mutex );
			data = this->read_vpk( key );
		}

		if ( data.empty( ) )
		{
			this->m_image_cache[ image_inventory ]->state.store( image_state::failed, std::memory_order_release );
			return;
		}

		this->m_image_cache[ image_inventory ]->state.store( image_state::loading, std::memory_order_release );

		threadpool::run( [ this, inv = image_inventory, buf = std::move( data ) ]( )
			{
				std::lock_guard lock( this->m_image_mutex );

				const auto it = this->m_image_cache.find( inv );
				if ( it == this->m_image_cache.end( ) )
				{
					return;
				}

				if ( this->decode_vtex( std::span<const std::byte>( buf.data( ), buf.size( ) ), *it->second ) )
				{
					it->second->state.store( image_state::decoded, std::memory_order_release );
				}
				else
				{
					it->second->state.store( image_state::failed, std::memory_order_release );
				}
			} );
	}

	bool econ_item_system::finalize_texture( image_entry& entry )
	{
		const auto device = xdraw::device( );
		if ( !device )
		{
			entry.state.store( image_state::failed, std::memory_order_release );
			return false;
		}

		if ( entry.mip_buffers.empty( ) )
		{
			entry.state.store( image_state::failed, std::memory_order_release );
			return false;
		}

		auto upload_format = entry.format;
		std::vector<std::uint8_t> rgba_pixels;

		if ( entry.format == DXGI_FORMAT_BC7_UNORM )
		{
			rgba_pixels.resize( static_cast< std::size_t >( entry.width ) * entry.height * 4 );
			bc7::decode_image( entry.mip_buffers[ 0 ].data( ), rgba_pixels.data( ), static_cast< int >( entry.width ), static_cast< int >( entry.height ) );
			upload_format = DXGI_FORMAT_R8G8B8A8_UNORM;
		}

		const auto upload_data = upload_format == DXGI_FORMAT_R8G8B8A8_UNORM && !rgba_pixels.empty( ) ? rgba_pixels.data( ) : entry.mip_buffers[ 0 ].data( );

		UINT row_pitch = 0;
		if ( upload_format == DXGI_FORMAT_R8G8B8A8_UNORM || upload_format == DXGI_FORMAT_B8G8R8A8_UNORM )
		{
			row_pitch = entry.width * 4;
		}
		else if ( upload_format == DXGI_FORMAT_BC1_UNORM || upload_format == DXGI_FORMAT_BC4_UNORM )
		{
			row_pitch = ( ( entry.width + 3 ) / 4 ) * 8;
		}
		else
		{
			row_pitch = ( ( entry.width + 3 ) / 4 ) * 16;
		}

		D3D11_TEXTURE2D_DESC td{};
		td.Width = entry.width;
		td.Height = entry.height;
		td.MipLevels = 1;
		td.ArraySize = 1;
		td.Format = upload_format;
		td.SampleDesc.Count = 1;
		td.SampleDesc.Quality = 0;
		td.Usage = D3D11_USAGE_IMMUTABLE;
		td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
		td.CPUAccessFlags = 0;
		td.MiscFlags = 0;

		D3D11_SUBRESOURCE_DATA init_data{};
		init_data.pSysMem = upload_data;
		init_data.SysMemPitch = row_pitch;
		init_data.SysMemSlicePitch = 0;

		Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
		if ( FAILED( device->CreateTexture2D( &td, &init_data, &tex ) ) )
		{
			entry.state.store( image_state::failed, std::memory_order_release );
			return false;
		}

		D3D11_SHADER_RESOURCE_VIEW_DESC sv{};
		sv.Format = upload_format;
		sv.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
		sv.Texture2D.MostDetailedMip = 0;
		sv.Texture2D.MipLevels = 1;

		Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> srv;
		if ( FAILED( device->CreateShaderResourceView( tex.Get( ), &sv, &srv ) ) )
		{
			entry.state.store( image_state::failed, std::memory_order_release );
			return false;
		}

		entry.image.srv = std::move( srv );
		entry.image.width = static_cast< int >( entry.width );
		entry.image.height = static_cast< int >( entry.height );
		entry.mip_buffers.clear( );
		entry.mip_buffers.shrink_to_fit( );
		entry.state.store( image_state::ready, std::memory_order_release );

		return true;
	}

	econ_item_system::item_category econ_item_system::classify( const char* item_class, const char* item_type, int loadout_slot, const std::string& image_inventory, std::int16_t def_index )
	{
		if ( loadout_slot == 54 ||
		     image_inventory.starts_with( "econ/music_kits" ) ||
		     std::strncmp( item_class, xs( "musickit" ), 8 ) == 0 ||
		     ( item_type && std::strstr( item_type, xs( "Music" ) ) != nullptr ) )
		{
			return item_category::music_kit;
		}

		if ( loadout_slot == 55 ||
		     image_inventory.starts_with( "econ/status_icons" ) ||
		     image_inventory.starts_with( "econ/premier_seasons" ) ||
		     image_inventory.starts_with( "econ/tournaments" ) ||
		     image_inventory.starts_with( "econ/challenges" ) ||
		     std::strncmp( item_class, xs( "csl_pin" ), 7 ) == 0 ||
		     std::strncmp( item_class, xs( "csl_medal" ), 9 ) == 0 ||
		     std::strncmp( item_class, xs( "tournament_pass" ), 15 ) == 0 ||
		     std::strncmp( item_class, xs( "csl_trophy" ), 10 ) == 0 ||
		     std::strncmp( item_class, xs( "csl_badge" ), 9 ) == 0 ||
		     std::strncmp( item_class, xs( "collectible" ), 11 ) == 0 ||
		     ( item_type && ( std::strstr( item_type, xs( "Collectible" ) ) || std::strstr( item_type, xs( "Medal" ) ) || std::strstr( item_type, xs( "Pin" ) ) ) ) )
		{
			return item_category::medal;
		}

		if ( ( item_type && std::strcmp( item_type, xs( "#Type_Hands" ) ) == 0 ) ||
		     ( def_index >= 5027 && def_index <= 5035 ) ||
		     loadout_slot == 41 ||
		     std::strncmp( item_class, xs( "gloves" ), 6 ) == 0 ||
		     image_inventory.starts_with( "econ/gloves" ) )
		{
			return item_category::glove;
		}

		if ( ( item_type && std::strcmp( item_type, xs( "#CSGO_Type_Knife" ) ) == 0 ) ||
		     ( def_index >= 500 && def_index <= 526 ) || def_index == 41 || def_index == 42 || def_index == 59 ||
		     std::strncmp( item_class, xs( "weapon_knife" ), 12 ) == 0 ||
		     std::strcmp( item_class, xs( "weapon_bayonet" ) ) == 0 )
		{
			return item_category::knife;
		}

		if ( ( ( item_type && std::strcmp( item_type, xs( "#Type_CustomPlayer" ) ) == 0 ) ||
		       std::strcmp( item_class, xs( "customplayer" ) ) == 0 ||
		       ( loadout_slot == 38 && std::strncmp( item_class, xs( "customplayer_patch" ), 18 ) != 0 ) ) &&
		     std::strncmp( item_class, xs( "customplayer_patch" ), 18 ) != 0 )
		{
			return item_category::agent;
		}

		if ( std::strncmp( item_class, xs( "weapon_" ), 7 ) == 0 )
		{
			if (
				std::strcmp( item_class, xs( "weapon_flashbang" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_hegrenade" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_smokegrenade" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_molotov" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_decoy" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_incgrenade" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_c4" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_healthshot" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_taser" ) ) == 0 ||
				std::strcmp( item_class, xs( "weapon_knifegg" ) ) == 0
				)
			{
				return item_category::other;
			}

			return item_category::gun;
		}

		if ( item_type && (
			std::strcmp( item_type, xs( "#CSGO_Type_Pistol" ) ) == 0 ||
			std::strcmp( item_type, xs( "#CSGO_Type_Rifle" ) ) == 0 ||
			std::strcmp( item_type, xs( "#CSGO_Type_SMG" ) ) == 0 ||
			std::strcmp( item_type, xs( "#CSGO_Type_Shotgun" ) ) == 0 ||
			std::strcmp( item_type, xs( "#CSGO_Type_SniperRifle" ) ) == 0 ||
			std::strcmp( item_type, xs( "#CSGO_Type_Machinegun" ) ) == 0 ) )
		{
			return item_category::gun;
		}

		return item_category::other;
	}

	std::vector<std::byte> econ_item_system::read_vpk( const std::string& path )
	{
		auto try_lookup = [&]( const std::string& candidate ) -> decltype( this->m_vpk_index.find( "" ) ) {
			auto it = this->m_vpk_index.find( candidate );
			if ( it != this->m_vpk_index.end( ) ) return it;
			if ( !candidate.ends_with( "_png" ) ) {
				it = this->m_vpk_index.find( candidate + "_png" );
				if ( it != this->m_vpk_index.end( ) ) return it;
			} else {
				it = this->m_vpk_index.find( candidate.substr( 0, candidate.size( ) - 4 ) );
				if ( it != this->m_vpk_index.end( ) ) return it;
			}
			return this->m_vpk_index.end( );
		};

		auto it = try_lookup( path );
		if ( it == this->m_vpk_index.end( ) )
		{
			static const std::string prefixes[] = {
				"econ/stickers/",
				"stickers/",
				"econ/keychains/",
				"keychains/",
				"econ/music_kits/",
				"econ/musickits/",
				"music_kits/",
				"musickits/",
				"econ/status_icons/",
				"status_icons/",
				"econ/tournaments/",
				"tournaments/",
				"econ/characters/",
				"characters/",
				"econ/premier_seasons/",
				"premier_seasons/",
				"econ/challenges/",
				"challenges/",
				"econ/weapons/",
				"weapons/",
				"econ/"
			};

			std::string stripped = path;
			if ( stripped.starts_with( "econ/" ) ) stripped = stripped.substr( 5 );

			const auto slash = path.find_last_of( '/' );
			const std::string bare = ( slash != std::string::npos ) ? path.substr( slash + 1 ) : path;

			for ( const auto& pfx : prefixes )
			{
				it = try_lookup( pfx + stripped );
				if ( it != this->m_vpk_index.end( ) )
					break;
				it = try_lookup( pfx + bare );
				if ( it != this->m_vpk_index.end( ) )
					break;
				if ( stripped != path )
				{
					it = try_lookup( pfx + path );
					if ( it != this->m_vpk_index.end( ) )
						break;
				}
			}
		}

		if ( it == this->m_vpk_index.end( ) )
		{
			return {};
		}

		const auto& entry = it->second;
		auto& stream = this->m_archive_handles[ entry.archive_index ];

		if ( !stream.is_open( ) )
		{
			char archive_name[ 32 ];
			std::snprintf( archive_name, sizeof( archive_name ), xs( "pak01_%03d.vpk" ), entry.archive_index );

			stream.open( this->m_vpk_directory / archive_name, std::ios::binary );
			if ( !stream.is_open( ) )
			{
				return {};
			}
		}

		stream.seekg( entry.offset );

		std::vector<std::byte> data( entry.length );
		stream.read( reinterpret_cast< char* >( data.data( ) ), entry.length );

		return data;
	}

	bool econ_item_system::decode_vtex( std::span<const std::byte> data, image_entry& out )
	{
		const auto raw = reinterpret_cast< const std::uint8_t* >( data.data( ) );
		const auto size = data.size( );

		if ( size < 28 )
		{
			return false;
		}

		const auto file_size = *reinterpret_cast< const std::uint32_t* >( raw + 0x00 );
		const auto header_version = *reinterpret_cast< const std::uint16_t* >( raw + 0x04 );
		const auto block_count = *reinterpret_cast< const std::uint32_t* >( raw + 0x0C );

		if ( header_version != 12 || block_count == 0 || block_count > 64 )
		{
			return false;
		}

		constexpr auto block_header_size{ 16u };
		constexpr auto block_entry_size{ 12u };
		constexpr auto data_fourcc{ 'D' | ( 'A' << 8 ) | ( 'T' << 16 ) | ( 'A' << 24 ) };

		const std::uint8_t* data_block{ nullptr };
		auto data_block_offset{ 0ull };

		for ( auto i = 0u; i < block_count; i++ )
		{
			const auto entry_pos = block_header_size + i * block_entry_size;
			if ( static_cast< std::size_t >( entry_pos ) + block_entry_size > size )
			{
				break;
			}

			const auto type = *reinterpret_cast< const std::uint32_t* >( raw + entry_pos );
			const auto offset = *reinterpret_cast< const std::uint32_t* >( raw + entry_pos + 4 );

			if ( type != data_fourcc )
			{
				continue;
			}

			const auto data_start = entry_pos + 4 + offset;
			if ( static_cast< std::size_t >( data_start ) + 0x28 > size )
			{
				return false;
			}

			data_block = raw + data_start;
			data_block_offset = data_start;
			break;
		}

		if ( !data_block )
		{
			return false;
		}

		const auto width = static_cast< std::uint32_t >( *reinterpret_cast< const std::uint16_t* >( data_block + 0x14 ) );
		const auto height = static_cast< std::uint32_t >( *reinterpret_cast< const std::uint16_t* >( data_block + 0x16 ) );
		const auto format = *reinterpret_cast< const std::uint8_t* >( data_block + 0x1A );
		const auto mip_count = static_cast< std::uint32_t >( *reinterpret_cast< const std::uint8_t* >( data_block + 0x1B ) );
		const auto extra_data_offset = *reinterpret_cast< const std::uint32_t* >( data_block + 0x20 );
		const auto extra_data_count = *reinterpret_cast< const std::uint32_t* >( data_block + 0x24 );

		if ( format == 15 || format == 16 )
		{
			const std::uint8_t png_sig[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
			const std::uint8_t jpg_sig[] = { 0xFF, 0xD8, 0xFF };
			auto it = std::search( raw, raw + size, std::begin( png_sig ), std::end( png_sig ) );
			if ( it == raw + size )
			{
				it = std::search( raw, raw + size, std::begin( jpg_sig ), std::end( jpg_sig ) );
			}
			const auto offset = ( it != raw + size ) ? static_cast< std::size_t >( it - raw ) : static_cast< std::size_t >( file_size );

			if ( offset < size )
			{
				int img_w = 0, img_h = 0, channels = 0;
				auto* rgba = stbi_load_from_memory( raw + offset, static_cast< int >( size - offset ), &img_w, &img_h, &channels, 4 );
				if ( rgba && img_w > 0 && img_h > 0 )
				{
					std::vector<std::vector<std::uint8_t>> mip_buffers( 1 );
					mip_buffers[ 0 ].resize( static_cast< std::size_t >( img_w ) * img_h * 4 );
					std::memcpy( mip_buffers[ 0 ].data( ), rgba, static_cast< std::size_t >( img_w ) * img_h * 4 );
					stbi_image_free( rgba );

					out.mip_buffers = std::move( mip_buffers );
					out.width = static_cast< std::uint32_t >( img_w );
					out.height = static_cast< std::uint32_t >( img_h );
					out.format = DXGI_FORMAT_R8G8B8A8_UNORM;
					return true;
				}
				if ( rgba ) stbi_image_free( rgba );
			}
			return false;
		}

		if ( width == 0 || height == 0 || mip_count == 0 )
		{
			return false;
		}

		auto dxgi_format{ DXGI_FORMAT_UNKNOWN };
		auto block_bytes{ 0u };
		auto bytes_per_pixel{ 0u };

		switch ( format )
		{
		case 1:
			dxgi_format = DXGI_FORMAT_BC1_UNORM;
			block_bytes = 8;
			break;
		case 2:
			dxgi_format = DXGI_FORMAT_BC3_UNORM;
			block_bytes = 16;
			break;
		case 4:
			dxgi_format = DXGI_FORMAT_R8G8B8A8_UNORM;
			bytes_per_pixel = 4;
			break;
		case 19:
			dxgi_format = DXGI_FORMAT_BC6H_UF16;
			block_bytes = 16;
			break;
		case 20:
			dxgi_format = DXGI_FORMAT_BC7_UNORM;
			block_bytes = 16;
			break;
		case 27:
			dxgi_format = DXGI_FORMAT_BC4_UNORM;
			block_bytes = 8;
			break;
		case 28:
			dxgi_format = DXGI_FORMAT_B8G8R8A8_UNORM;
			bytes_per_pixel = 4;
			break;
		default:
		{
			const std::uint8_t png_sig[] = { 0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n' };
			const std::uint8_t jpg_sig[] = { 0xFF, 0xD8, 0xFF };
			auto it = std::search( raw, raw + size, std::begin( png_sig ), std::end( png_sig ) );
			if ( it == raw + size )
			{
				it = std::search( raw, raw + size, std::begin( jpg_sig ), std::end( jpg_sig ) );
			}
			if ( it != raw + size )
			{
				const auto offset = static_cast< std::size_t >( it - raw );
				int img_w = 0, img_h = 0, channels = 0;
				auto* rgba = stbi_load_from_memory( raw + offset, static_cast< int >( size - offset ), &img_w, &img_h, &channels, 4 );
				if ( rgba && img_w > 0 && img_h > 0 )
				{
					std::vector<std::vector<std::uint8_t>> mip_buffers( 1 );
					mip_buffers[ 0 ].resize( static_cast< std::size_t >( img_w ) * img_h * 4 );
					std::memcpy( mip_buffers[ 0 ].data( ), rgba, static_cast< std::size_t >( img_w ) * img_h * 4 );
					stbi_image_free( rgba );

					out.mip_buffers = std::move( mip_buffers );
					out.width = static_cast< std::uint32_t >( img_w );
					out.height = static_cast< std::uint32_t >( img_h );
					out.format = DXGI_FORMAT_R8G8B8A8_UNORM;
					return true;
				}
				if ( rgba ) stbi_image_free( rgba );
			}
			return false;
		}
		}

		auto calc_mip_size = [ & ]( std::uint32_t w, std::uint32_t h ) -> std::uint32_t
			{
				if ( block_bytes > 0 )
				{
					const auto bw = std::max( 4u, ( w + 3u ) & ~3u );
					const auto bh = std::max( 4u, ( h + 3u ) & ~3u );
					return ( bw / 4 ) * ( bh / 4 ) * block_bytes;
				}

				return w * h * bytes_per_pixel;
			};

		constexpr auto extra_compressed_mip_size{ 4u };
		auto is_compressed{ false };
		const std::uint32_t* compressed_sizes{ nullptr };
		auto compressed_sizes_count{ 0u };

		if ( extra_data_count > 0 )
		{
			const auto table_pos = static_cast< std::size_t >( 0x20 ) + extra_data_offset;

			for ( auto i = 0u; i < extra_data_count; i++ )
			{
				const auto entry_pos = table_pos + static_cast< std::size_t >( i ) * 12;
				if ( data_block_offset + entry_pos + 12 > size )
				{
					return false;
				}

				const auto etype = *reinterpret_cast< const std::uint32_t* >( data_block + entry_pos );
				const auto eoff = *reinterpret_cast< const std::uint32_t* >( data_block + entry_pos + 4 );
				const auto esize = *reinterpret_cast< const std::uint32_t* >( data_block + entry_pos + 8 );

				if ( etype != extra_compressed_mip_size )
				{
					continue;
				}

				const auto body_pos = entry_pos + 4 + eoff;
				if ( data_block_offset + body_pos + 12 > size || esize < 12 )
				{
					return false;
				}

				const auto int1 = *reinterpret_cast< const std::uint32_t* >( data_block + body_pos );
				const auto mips_offset = *reinterpret_cast< const std::uint32_t* >( data_block + body_pos + 4 );
				const auto mips_count_in_table = *reinterpret_cast< const std::uint32_t* >( data_block + body_pos + 8 );

				if ( int1 > 1 || mips_count_in_table != mip_count )
				{
					return false;
				}

				const auto array_pos = body_pos + 4 + mips_offset;
				if ( data_block_offset + array_pos + mips_count_in_table * 4u > size )
				{
					return false;
				}

				is_compressed = ( int1 == 1 );
				compressed_sizes = reinterpret_cast< const std::uint32_t* >( data_block + array_pos );
				compressed_sizes_count = mips_count_in_table;
				break;
			}
		}

		const auto pixel_start = static_cast< std::size_t >( file_size );
		if ( pixel_start >= size )
		{
			return false;
		}

		auto on_disk_size_for = [ & ]( std::uint32_t mip_level ) -> std::uint32_t
			{
				const auto mw = std::max( 1u, width >> mip_level );
				const auto mh = std::max( 1u, height >> mip_level );
				const auto uncompressed = calc_mip_size( mw, mh );

				if ( !is_compressed || compressed_sizes == nullptr || mip_level >= compressed_sizes_count )
				{
					return uncompressed;
				}

				const auto compressed = compressed_sizes[ mip_level ];
				return ( compressed >= uncompressed ) ? uncompressed : compressed;
			};

		std::vector<std::vector<std::uint8_t>> mip_buffers( 1 );
		auto cursor = pixel_start;

		for ( auto j = mip_count; j-- > 0u; )
		{
			const auto on_disk = on_disk_size_for( j );

			if ( cursor + on_disk > size )
			{
				return false;
			}

			if ( j == 0 )
			{
				const auto uncompressed = calc_mip_size( width, height );
				mip_buffers[ 0 ].resize( uncompressed );

				if ( !is_compressed || on_disk >= uncompressed )
				{
					if ( on_disk != uncompressed )
					{
						return false;
					}

					std::memcpy( mip_buffers[ 0 ].data( ), raw + cursor, uncompressed );
				}
				else
				{
					const auto decoded = LZ4_decompress_safe( reinterpret_cast< const char* >( raw + cursor ), reinterpret_cast< char* >( mip_buffers[ 0 ].data( ) ), static_cast< int >( on_disk ), static_cast< int >( uncompressed ) );
					if ( decoded != static_cast< int >( uncompressed ) )
					{
						return false;
					}
				}
			}

			cursor += on_disk;
		}

		out.mip_buffers = std::move( mip_buffers );
		out.width = width;
		out.height = height;
		out.format = dxgi_format;

		return true;
	}

	std::string econ_item_system::build_skin_image_path( const item_def* def, const paint_kit* pk ) const
	{
		if ( !pk || pk->id == 0 )
		{
			if ( def && def->category == item_category::glove )
			{
				int def_pk = 0;
				switch ( def->def_index )
				{
				case 4725: def_pk = 10085; break;
				case 5027: def_pk = 10006; break;
				case 5030: def_pk = 10018; break;
				case 5031: def_pk = 10013; break;
				case 5032: def_pk = 10021; break;
				case 5033: def_pk = 10026; break;
				case 5034: def_pk = 10033; break;
				case 5035: def_pk = 10057; break;
				default: break;
				}
				if ( def_pk > 0 )
				{
					if ( const auto* fpk = this->find_paint_kit( def_pk ) )
						return this->build_skin_image_path( def, fpk );
				}
			}
			return def ? def->image_inventory : "";
		}

		std::string_view base = def->image_inventory;
		if ( base.empty( ) )
		{
			base = def->name;
		}

		auto slash = base.find_last_of( '/' );
		std::string_view stem = ( slash == std::string_view::npos ) ? base : base.substr( slash + 1 );

		std::string prefix_stem( stem );
		if ( def->category == item_category::glove )
		{
			switch ( def->def_index )
			{
			case 5027: prefix_stem = "studded_bloodhound_gloves"; break;
			case 5030: prefix_stem = "sporty_gloves"; break;
			case 5031: prefix_stem = "slick_gloves"; break;
			case 5032: prefix_stem = "leather_handwraps"; break;
			case 5033: prefix_stem = "motorcycle_gloves"; break;
			case 5034: prefix_stem = "specialist_gloves"; break;
			case 5035: prefix_stem = "studded_hydra_gloves"; break;
			case 4725: prefix_stem = "studded_brokenfang_gloves"; break;
			default: break;
			}
		}
		else if ( def->category == item_category::knife )
		{
			switch ( def->def_index )
			{
			case 500: prefix_stem = "weapon_bayonet"; break;
			case 503: prefix_stem = "weapon_knife_css"; break;
			case 505: prefix_stem = "weapon_knife_flip"; break;
			case 506: prefix_stem = "weapon_knife_gut"; break;
			case 507: prefix_stem = "weapon_knife_karambit"; break;
			case 508: prefix_stem = "weapon_knife_m9_bayonet"; break;
			case 509: prefix_stem = "weapon_knife_tactical"; break;
			case 512: prefix_stem = "weapon_knife_falchion"; break;
			case 514: prefix_stem = "weapon_knife_survival_bowie"; break;
			case 515: prefix_stem = "weapon_knife_butterfly"; break;
			case 516: prefix_stem = "weapon_knife_push"; break;
			case 517: prefix_stem = "weapon_knife_cord"; break;
			case 518: prefix_stem = "weapon_knife_canis"; break;
			case 519: prefix_stem = "weapon_knife_ursus"; break;
			case 520: prefix_stem = "weapon_knife_gypsy_jackknife"; break;
			case 521: prefix_stem = "weapon_knife_outdoor"; break;
			case 522: prefix_stem = "weapon_knife_stiletto"; break;
			case 523: prefix_stem = "weapon_knife_widowmaker"; break;
			case 525: prefix_stem = "weapon_knife_skeleton"; break;
			case 526: prefix_stem = "weapon_knife_kukri"; break;
			default: break;
			}
		}
		else if ( def->category == item_category::gun )
		{
			switch ( def->def_index )
			{
			case 1:  prefix_stem = "weapon_deagle"; break;
			case 2:  prefix_stem = "weapon_elite"; break;
			case 3:  prefix_stem = "weapon_fiveseven"; break;
			case 4:  prefix_stem = "weapon_glock"; break;
			case 7:  prefix_stem = "weapon_ak47"; break;
			case 8:  prefix_stem = "weapon_aug"; break;
			case 9:  prefix_stem = "weapon_awp"; break;
			case 10: prefix_stem = "weapon_famas"; break;
			case 11: prefix_stem = "weapon_g3sg1"; break;
			case 13: prefix_stem = "weapon_galilar"; break;
			case 14: prefix_stem = "weapon_m249"; break;
			case 16: prefix_stem = "weapon_m4a1"; break;
			case 17: prefix_stem = "weapon_mac10"; break;
			case 19: prefix_stem = "weapon_p90"; break;
			case 23: prefix_stem = "weapon_mp5sd"; break;
			case 24: prefix_stem = "weapon_ump45"; break;
			case 25: prefix_stem = "weapon_xm1014"; break;
			case 26: prefix_stem = "weapon_bizon"; break;
			case 27: prefix_stem = "weapon_mag7"; break;
			case 28: prefix_stem = "weapon_negev"; break;
			case 29: prefix_stem = "weapon_sawedoff"; break;
			case 30: prefix_stem = "weapon_tec9"; break;
			case 32: prefix_stem = "weapon_hkp2000"; break;
			case 33: prefix_stem = "weapon_mp7"; break;
			case 34: prefix_stem = "weapon_mp9"; break;
			case 35: prefix_stem = "weapon_nova"; break;
			case 36: prefix_stem = "weapon_p250"; break;
			case 38: prefix_stem = "weapon_scar20"; break;
			case 39: prefix_stem = "weapon_sg556"; break;
			case 40: prefix_stem = "weapon_ssg08"; break;
			case 60: prefix_stem = "weapon_m4a1_silencer"; break;
			case 61: prefix_stem = "weapon_usp_silencer"; break;
			case 63: prefix_stem = "weapon_cz75a"; break;
			case 64: prefix_stem = "weapon_revolver"; break;
			default: break;
			}
		}

		return std::string( xs( "econ/default_generated/" ) ) + prefix_stem + "_" + pk->name + xs( "_light" );
	}

	int econ_item_system::resolve_variant( int base_paint, int variant_kind ) const
	{
		if ( base_paint <= 0 || variant_kind <= 0 )
		{
			return base_paint;
		}

		struct pair_key
		{
			int paint;
			int variant;
			bool operator==( const pair_key& o ) const = default;
		};
		struct pair_hash
		{
			std::size_t operator()( const pair_key& k ) const noexcept
			{
				return ( static_cast< std::size_t >( k.paint ) << 8 ) ^ static_cast< std::size_t >( k.variant );
			}
		};
		static std::unordered_map<pair_key, int, pair_hash> cache{};

		const pair_key key{ base_paint, variant_kind };
		const auto it = cache.find( key );
		if ( it != cache.end( ) )
		{
			return it->second;
		}

		const auto base_pk = this->find_paint_kit( base_paint );
		if ( !base_pk || base_pk->name.empty( ) )
		{
			return base_paint;
		}

		std::string base_name = base_pk->name;
		static const char* suffixes[] = { "_holo", "_foil", "_glitter" };
		std::string lower = base_name;
		for ( auto& c : lower ) c = static_cast<char>( std::tolower( static_cast<unsigned char>( c ) ) );
		for ( const auto* suf : suffixes )
		{
			const auto n = std::strlen( suf );
			if ( lower.size( ) > n && lower.compare( lower.size( ) - n, n, suf ) == 0 )
			{
				base_name = base_name.substr( 0, base_name.size( ) - n );
				break;
			}
		}

		const char* target_suffix = nullptr;
		switch ( variant_kind )
		{
		case 1: target_suffix = "_holo"; break;
		case 2: target_suffix = "_foil"; break;
		case 3: target_suffix = "_glitter"; break;
		default: break;
		}

		if ( !target_suffix )
		{
			cache[ key ] = base_paint;
			return base_paint;
		}

		const std::string wanted_name = base_name + target_suffix;
		auto resolved_id = base_paint;
		for ( const auto& pk : this->m_paint_kits )
		{
			if ( pk.name == wanted_name )
			{
				resolved_id = pk.id;
				break;
			}
		}

		cache[ key ] = resolved_id;
		return resolved_id;
	}

	namespace {
		class kv_tokenizer
		{
		public:
			explicit kv_tokenizer( std::string_view input ) : m_input( input ) {}

			bool next( std::string& token )
			{
				token.clear( );
				skip_whitespace_and_comments( );

				if ( m_position >= m_input.size( ) )
					return false;

				const char c = m_input[ m_position ];

				if ( c == '{' || c == '}' )
				{
					token.assign( 1, c );
					++m_position;
					return true;
				}

				if ( c == '"' )
				{
					++m_position;
					while ( m_position < m_input.size( ) )
					{
						const char current = m_input[ m_position++ ];
						if ( current == '"' )
							return true;

						if ( current == '\\' && m_position < m_input.size( ) )
						{
							const char escaped = m_input[ m_position++ ];
							switch ( escaped )
							{
							case 'n': token.push_back( '\n' ); break;
							case 'r': token.push_back( '\r' ); break;
							case 't': token.push_back( '\t' ); break;
							case '\\': token.push_back( '\\' ); break;
							case '"': token.push_back( '"' ); break;
							default:
								token.push_back( '\\' );
								token.push_back( escaped );
								break;
							}
							continue;
						}
						token.push_back( current );
					}
					return true;
				}

				const auto start = m_position;
				while ( m_position < m_input.size( ) && !std::isspace( static_cast<unsigned char>( m_input[ m_position ] ) ) &&
					m_input[ m_position ] != '{' && m_input[ m_position ] != '}' && m_input[ m_position ] != '"' )
				{
					++m_position;
				}

				token.assign( m_input.substr( start, m_position - start ) );
				return true;
			}

		private:
			void skip_whitespace_and_comments( )
			{
				while ( m_position < m_input.size( ) )
				{
					while ( m_position < m_input.size( ) && std::isspace( static_cast<unsigned char>( m_input[ m_position ] ) ) )
						++m_position;

					if ( m_position + 1 >= m_input.size( ) || m_input[ m_position ] != '/' )
						return;

					if ( m_input[ m_position + 1 ] == '/' )
					{
						m_position += 2;
						while ( m_position < m_input.size( ) && m_input[ m_position ] != '\n' )
							++m_position;
						continue;
					}

					if ( m_input[ m_position + 1 ] == '*' )
					{
						m_position += 2;
						while ( m_position + 1 < m_input.size( ) &&
							!( m_input[ m_position ] == '*' && m_input[ m_position + 1 ] == '/' ) )
						{
							++m_position;
						}
						if ( m_position + 1 < m_input.size( ) )
							m_position += 2;
						continue;
					}

					return;
				}
			}

			std::string_view m_input;
			std::size_t m_position{ 0 };
		};

		template <typename OnValue>
		void parse_kv_entry( kv_tokenizer& tokenizer, OnValue on_val )
		{
			std::string token;
			int depth = 1;
			while ( depth > 0 && tokenizer.next( token ) )
			{
				if ( token == "{" ) { ++depth; continue; }
				if ( token == "}" ) { --depth; continue; }
				if ( depth == 1 )
				{
					std::string key = token;
					if ( tokenizer.next( token ) )
					{
						if ( token == "{" ) { ++depth; continue; }
						if ( token == "}" ) { --depth; continue; }
						on_val( key, token );
					}
				}
			}
		}

		template <typename OnEntry>
		void parse_kv_section( kv_tokenizer& tokenizer, OnEntry on_entry )
		{
			std::string token;
			while ( tokenizer.next( token ) )
			{
				if ( token == "}" )
					break;

				int id = 0;
				try { id = std::stoi( token ); } catch ( ... ) { id = 0; }

				if ( !tokenizer.next( token ) )
					break;

				if ( token != "{" )
					continue;

				on_entry( id );
			}
		}

		inline std::uint8_t parse_rarity_str( const std::string& name )
		{
			if ( name == "default" || name == "common" ) return 1;
			if ( name == "uncommon" ) return 2;
			if ( name == "rare" ) return 3;
			if ( name == "mythical" ) return 4;
			if ( name == "legendary" ) return 5;
			if ( name == "ancient" ) return 6;
			if ( name == "immortal" ) return 7;
			return 1;
		}

		inline std::string humanize_str( std::string val )
		{
			for ( char& c : val )
			{
				if ( c == '_' || c == '-' ) c = ' ';
			}
			bool cap = true;
			for ( char& c : val )
			{
				if ( std::isspace( static_cast<unsigned char>( c ) ) ) cap = true;
				else if ( cap ) { c = static_cast<char>( std::toupper( static_cast<unsigned char>( c ) ) ); cap = false; }
			}
			return val;
		}

		inline std::string localize_tok( const std::string& tok, const char* strip_prefix = nullptr )
		{
			if ( !addresses::globals::localize || tok.empty( ) )
				return {};

			const char* lookup = tok.c_str( );
			if ( *lookup == '#' ) ++lookup;

			const auto res = memory::call_vfunc<const char*>( addresses::globals::localize, 17, lookup );
			if ( !res || !*res || std::strcmp( res, lookup ) == 0 || std::strcmp( res, tok.c_str( ) ) == 0 )
				return {};

			std::string text = res;
			if ( strip_prefix && text.rfind( strip_prefix, 0 ) == 0 )
			{
				text.erase( 0, std::strlen( strip_prefix ) );
			}
			return text;
		}
	}

	bool econ_item_system::parse_items_game( )
	{
		std::string text;
		if ( addresses::globals::file_system )
		{
			const auto handle = memory::call_vfunc<void*>( addresses::globals::file_system, 13, "scripts/items/items_game.txt", "rb", "GAME" );
			if ( handle )
			{
				const auto size = memory::call_vfunc<std::uint64_t>( addresses::globals::file_system, 18, handle );
				if ( size > 0 && size < 64ULL * 1024ULL * 1024ULL )
				{
					text.resize( static_cast<std::size_t>( size ) );
					const auto bytes = memory::call_vfunc<int>( addresses::globals::file_system, 11, text.data( ), static_cast<int>( size ), handle );
					memory::call_vfunc<void>( addresses::globals::file_system, 14, handle );
					if ( bytes != static_cast<int>( size ) )
					{
						text.clear( );
					}
				}
				else
				{
					memory::call_vfunc<void>( addresses::globals::file_system, 14, handle );
				}
			}
		}

		if ( text.empty( ) )
		{
			const auto vpk_bytes = this->read_vpk( "scripts/items/items_game.txt" );
			if ( !vpk_bytes.empty( ) )
			{
				text.assign( reinterpret_cast<const char*>( vpk_bytes.data( ) ), vpk_bytes.size( ) );
			}
		}

		if ( text.empty( ) )
		{
			logging::console::print( xs( "[econ] failed to read items_game.txt" ) );
			return false;
		}

		std::map<int, sticker_kit> stickers_map;
		std::map<int, keychain_def> keychains_map;
		std::map<int, item_def> music_map;

		kv_tokenizer tokenizer( text );
		std::string token;
		int depth = 0;

		while ( tokenizer.next( token ) )
		{
			if ( token == "{" ) { ++depth; continue; }
			if ( token == "}" ) { --depth; continue; }

			if ( depth == 1 )
			{
				const std::string section = token;
				if ( !tokenizer.next( token ) || token != "{" )
					continue;

				if ( section == "sticker_kits" )
				{
					parse_kv_section( tokenizer, [&]( int id )
					{
						sticker_kit info{};
						info.id = id;
						parse_kv_entry( tokenizer, [&]( const std::string& k, const std::string& v )
						{
							if ( k == "name" ) info.name = v;
							else if ( k == "item_name" ) info.item_name = v;
							else if ( k == "sticker_material" ) info.material = v;
							else if ( k == "item_rarity" ) info.rarity = parse_rarity_str( v );
						} );
						if ( info.id > 0 && !info.material.empty( ) )
							stickers_map[ info.id ] = std::move( info );
					} );
				}
				else if ( section == "keychain_definitions" )
				{
					parse_kv_section( tokenizer, [&]( int id )
					{
						keychain_def info{};
						info.id = id;
						parse_kv_entry( tokenizer, [&]( const std::string& k, const std::string& v )
						{
							if ( k == "name" ) info.name = v;
							else if ( k == "loc_name" ) info.loc_name = v;
							else if ( k == "image_inventory" ) info.image_inventory = v;
							else if ( k == "base" ) info.base = v;
							else if ( k == "item_rarity" ) info.rarity = parse_rarity_str( v );
						} );
						if ( info.id > 0 )
							keychains_map[ info.id ] = std::move( info );
					} );
				}
				else if ( section == "music_definitions" )
				{
					parse_kv_section( tokenizer, [&]( int id )
					{
						item_def info{};
						info.def_index = static_cast<std::int16_t>( 20000 + id );
						info.category = item_category::music_kit;
						info.loadout_slot = 54;
						info.rarity = 4;
						parse_kv_entry( tokenizer, [&]( const std::string& k, const std::string& v )
						{
							if ( k == "name" ) info.name = v;
							else if ( k == "loc_name" ) info.localized_name = v;
							else if ( k == "image_inventory" ) info.image_inventory = v;
						} );
						if ( info.image_inventory.empty( ) )
						{
							info.image_inventory = "econ/music_kits/" + info.name;
						}
						else if ( !info.image_inventory.starts_with( "econ/" ) )
						{
							if ( info.image_inventory.starts_with( "music_kits/" ) )
								info.image_inventory = "econ/" + info.image_inventory;
							else
								info.image_inventory = "econ/music_kits/" + info.image_inventory;
						}
						if ( info.localized_name.empty( ) )
							info.localized_name = humanize_str( info.name );

						if ( id > 0 )
							music_map[ id ] = std::move( info );
					} );
				}
				else
				{
					int skip_depth = 1;
					while ( skip_depth > 0 && tokenizer.next( token ) )
					{
						if ( token == "{" ) ++skip_depth;
						else if ( token == "}" ) --skip_depth;
					}
				}
			}
		}

		this->m_sticker_kits.clear( );
		this->m_sticker_kits.reserve( stickers_map.size( ) );
		for ( auto& [id, s] : stickers_map )
		{
			s.localized_name = localize_tok( s.item_name, "Sticker | " );
			if ( s.localized_name.empty( ) )
				s.localized_name = humanize_str( s.name );
			this->m_sticker_kits.push_back( std::move( s ) );
		}

		std::sort( this->m_sticker_kits.begin( ), this->m_sticker_kits.end( ), []( const sticker_kit& a, const sticker_kit& b )
		{
			if ( a.rarity != b.rarity )
				return a.rarity > b.rarity;
			return a.localized_name < b.localized_name;
		} );

		this->m_sticker_kit_map.clear( );
		for ( std::size_t i = 0; i < this->m_sticker_kits.size( ); ++i )
		{
			this->m_sticker_kit_map[ this->m_sticker_kits[ i ].id ] = i;
		}

		std::unordered_map<std::string, const keychain_def*> kc_by_name;
		for ( const auto& [id, kc] : keychains_map )
		{
			kc_by_name[ kc.name ] = &kc;
		}

		this->m_keychains.clear( );
		this->m_keychains.reserve( keychains_map.size( ) );
		for ( auto& [id, kc] : keychains_map )
		{
			kc.localized_name = localize_tok( kc.loc_name, "Charm | " );
			if ( kc.localized_name.empty( ) )
				kc.localized_name = humanize_str( kc.name );

			if ( !kc.base.empty( ) )
			{
				const auto it = kc_by_name.find( kc.base );
				if ( it != kc_by_name.end( ) )
				{
					if ( kc.image_inventory.empty( ) )
						kc.image_inventory = it->second->image_inventory;
					if ( kc.rarity <= 1 )
						kc.rarity = it->second->rarity;
				}
			}

			if ( kc.image_inventory.empty( ) )
			{
				kc.image_inventory = "econ/keychains/" + kc.name;
			}
			else if ( !kc.image_inventory.starts_with( "econ/" ) )
			{
				if ( kc.image_inventory.starts_with( "keychains/" ) )
					kc.image_inventory = "econ/" + kc.image_inventory;
				else
					kc.image_inventory = "econ/keychains/" + kc.image_inventory;
			}

			this->m_keychains.push_back( std::move( kc ) );
		}

		std::sort( this->m_keychains.begin( ), this->m_keychains.end( ), []( const keychain_def& a, const keychain_def& b )
		{
			if ( a.rarity != b.rarity )
				return a.rarity > b.rarity;
			return a.localized_name < b.localized_name;
		} );

		this->m_keychain_map.clear( );
		for ( std::size_t i = 0; i < this->m_keychains.size( ); ++i )
		{
			this->m_keychain_map[ this->m_keychains[ i ].id ] = i;
		}

		this->m_music_kit_defs.clear( );
		this->m_music_kit_defs.reserve( music_map.size( ) );
		for ( auto& [id, m] : music_map )
		{
			std::string loc = localize_tok( m.localized_name, "Music Kit | " );
			if ( loc.empty( ) )
				loc = localize_tok( "#CSGO_MusicKit_" + m.name, "Music Kit | " );
			if ( !loc.empty( ) )
				m.localized_name = loc;
			else if ( m.localized_name.empty( ) || m.localized_name.starts_with( "#" ) )
				m.localized_name = humanize_str( m.name );
			this->m_music_kit_defs.push_back( std::move( m ) );
		}

		std::sort( this->m_music_kit_defs.begin( ), this->m_music_kit_defs.end( ), []( const item_def& a, const item_def& b )
		{
			return a.localized_name < b.localized_name;
		} );

		this->m_music_kits.clear( );
		this->m_music_kits.reserve( this->m_music_kit_defs.size( ) );
		for ( const auto& def : this->m_music_kit_defs )
		{
			this->m_music_kits.push_back( &def );
		}

		logging::console::print( xs( "[econ] parsed %zu stickers, %zu keychains, %zu music kits" ), this->m_sticker_kits.size( ), this->m_keychains.size( ), this->m_music_kits.size( ) );
		return true;
	}

}
