#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/systems.hpp>
#include <features/inventory/econ_attrs.hpp>

namespace features::changer::econ_item_attribute_manager {

	namespace detail {

		struct econ_item_attribute_t
		{
			char          pad_0000[ 0x30 ];
			std::uint16_t def_index;
			char          pad_0032[ 2 ];
			float         value;
			float         init_value;
			std::int32_t  refundable_currency;
			bool          set_bonus;
			char          pad_0041[ 7 ];
		};

		struct attribute_vector_t
		{
			std::int32_t size;
			std::int32_t pad;
			std::uintptr_t data;
			std::int32_t allocation_count;
			std::int32_t grow_size_and_flags;
		};

		constexpr std::int32_t UTL_VECTOR_FIXED_FLAGS = static_cast<std::int32_t>( 0x40000000u );

		enum : std::uint16_t
		{
			ATTR_PAINT                  = 6,
			ATTR_PATTERN                = 7,
			ATTR_WEAR                   = 8,
			ATTR_KILL_EATER             = 80,
			ATTR_KILL_EATER_SCORE_TYPE  = 81,
			ATTR_STICKER_SLOT_0_ID      = 113,
			ATTR_STICKER_SLOT_STRIDE    = 4,
			ATTR_STICKER_0_OFFSET_X     = 278,
			ATTR_STICKER_OFFSET_STRIDE  = 2,
			ATTR_STICKER_0_SCHEMA       = 290,
			ATTR_KEYCHAIN_SLOT_0_ID     = 299,
			ATTR_KEYCHAIN_SLOT_0_OFF_X  = 300,
			ATTR_KEYCHAIN_SLOT_0_OFF_Y  = 301,
			ATTR_KEYCHAIN_SLOT_0_OFF_Z  = 302,
			ATTR_KEYCHAIN_SLOT_0_SEED   = 306,
		};

		using alloc_fn = void*( __fastcall* )( std::size_t );
		using free_fn  = void( __fastcall* )( void* );

		void* game_alloc( std::size_t size )
		{
			static const auto alloc = reinterpret_cast< alloc_fn >(
				GetProcAddress( GetModuleHandleA( "tier0.dll" ), "MemAlloc_AllocFunc" ) );
			return alloc ? alloc( size ) : nullptr;
		}

		void game_free( void* ptr )
		{
			if ( !ptr ) return;
			static const auto free = reinterpret_cast< free_fn >(
				GetProcAddress( GetModuleHandleA( "tier0.dll" ), "MemAlloc_FreeFunc" ) );
			if ( free ) free( ptr );
		}

		attribute_vector_t* get_attribute_vector( std::uintptr_t item_view )
		{
			if ( !memory::is_valid_address( item_view ) )
				return nullptr;

			const auto attr_list_offset = SCHEMA( "C_EconItemView", "m_AttributeList"_hash );
			if ( !attr_list_offset )
				return nullptr;

			const auto attrs_offset = SCHEMA( "CAttributeList", "m_Attributes"_hash );
			const auto vec_addr = item_view + attr_list_offset + attrs_offset;
			if ( !memory::is_valid_address( vec_addr ) )
				return nullptr;

			return reinterpret_cast<attribute_vector_t*>( vec_addr );
		}

		econ_item_attribute_t* get_attributes( attribute_vector_t* vec )
		{
			if ( !vec || vec->size <= 0 || !memory::is_valid_address( vec->data ) )
				return nullptr;

			return reinterpret_cast<econ_item_attribute_t*>( vec->data );
		}

		inline void set_float_attr( econ_item_attribute_t& attr, std::uint16_t def_index, float val )
		{
			attr.def_index = def_index;
			attr.value = val;
			attr.init_value = val;
		}

		inline void set_int_attr( econ_item_attribute_t& attr, std::uint16_t def_index, std::int32_t val )
		{
			const float raw_val = std::bit_cast<float>( val );
			attr.def_index = def_index;
			attr.value = raw_val;
			attr.init_value = raw_val;
		}

		std::size_t get_sticker_attribute_count( const sticker_array_t* stickers )
		{
			if ( !stickers )
				return 0;

			std::size_t count = 0;
			for ( const auto& s : *stickers )
			{
				if ( !s.enabled || s.kit <= 0 )
					continue;

				count += 4;
				if ( s.offset_x != 0.0f || s.offset_y != 0.0f )
					count += 2;
				if ( s.schema >= 0 || s.offset_x != 0.0f || s.offset_y != 0.0f )
					count += 1;
			}
			return count;
		}

		void add_sticker_attributes( econ_item_attribute_t* attrs, std::size_t& idx, const sticker_array_t& stickers )
		{
			for ( std::size_t slot = 0; slot < stickers.size(); ++slot )
			{
				const auto& s = stickers[ slot ];
				if ( !s.enabled || s.kit <= 0 )
					continue;

				const auto base_def = static_cast<std::uint16_t>( ATTR_STICKER_SLOT_0_ID + slot * ATTR_STICKER_SLOT_STRIDE );
				set_int_attr( attrs[ idx++ ], base_def + 0, static_cast<std::int32_t>( s.kit ) );
				set_float_attr( attrs[ idx++ ], base_def + 1, std::clamp( s.wear, 0.0f, 1.0f ) );
				set_float_attr( attrs[ idx++ ], base_def + 2, std::clamp( s.scale, 0.1f, 5.0f ) );
				set_float_attr( attrs[ idx++ ], base_def + 3, std::clamp( s.rotation, -180.0f, 180.0f ) );

				if ( s.offset_x != 0.0f || s.offset_y != 0.0f )
				{
					const auto off_def = static_cast<std::uint16_t>( ATTR_STICKER_0_OFFSET_X + slot * ATTR_STICKER_OFFSET_STRIDE );
					set_float_attr( attrs[ idx++ ], off_def + 0, std::clamp( s.offset_x, -1.0f, 1.0f ) );
					set_float_attr( attrs[ idx++ ], off_def + 1, std::clamp( s.offset_y, -1.0f, 1.0f ) );
				}

				if ( s.schema >= 0 || s.offset_x != 0.0f || s.offset_y != 0.0f )
				{
					const auto schema_def = static_cast<std::uint16_t>( ATTR_STICKER_0_SCHEMA + slot );
					const auto schema_val = s.schema >= 0 ? s.schema : static_cast<int>( slot );
					set_int_attr( attrs[ idx++ ], schema_def, schema_val );
				}
			}
		}

		void add_keychain_attributes( econ_item_attribute_t* attrs, std::size_t& idx, const keychain_data_t& k )
		{
			set_int_attr( attrs[ idx++ ], ATTR_KEYCHAIN_SLOT_0_ID, static_cast<std::int32_t>( k.id ) );
			set_float_attr( attrs[ idx++ ], ATTR_KEYCHAIN_SLOT_0_OFF_X, k.offset_x );
			set_float_attr( attrs[ idx++ ], ATTR_KEYCHAIN_SLOT_0_OFF_Y, k.offset_y );
			set_float_attr( attrs[ idx++ ], ATTR_KEYCHAIN_SLOT_0_OFF_Z, k.offset_z );
			set_int_attr( attrs[ idx++ ], ATTR_KEYCHAIN_SLOT_0_SEED, static_cast<std::int32_t>( std::clamp( k.seed, 0, 100000 ) ) );
		}

	}

	void create( std::uintptr_t item_view, int paint_kit, float wear, int seed, int stat_trak, int stat_trak_type, const sticker_array_t* stickers, const keychain_data_t* keychain )
	{
		if ( !memory::is_valid_address( item_view ) )
			return;

		auto* vec = detail::get_attribute_vector( item_view );
		if ( !vec || vec->size != 0 || vec->data != 0 )
			return;

		const bool has_paint = paint_kit > 0;
		const bool has_stattrak = stat_trak >= 0;
		const bool has_keychain = keychain && keychain->enabled && keychain->id > 0;

		const std::size_t paint_count = has_paint ? 3 : 0;
		const std::size_t stattrak_count = has_stattrak ? 2 : 0;
		const std::size_t sticker_count = detail::get_sticker_attribute_count( stickers );
		const std::size_t keychain_count = has_keychain ? 5 : 0;

		const std::size_t total_count = paint_count + stattrak_count + sticker_count + keychain_count;
		if ( total_count == 0 )
			return;

		constexpr std::size_t EXTRA_CAPACITY = 8;
		const std::size_t capacity = total_count + EXTRA_CAPACITY;

		auto* attrs = static_cast<detail::econ_item_attribute_t*>( detail::game_alloc( capacity * sizeof( detail::econ_item_attribute_t ) ) );
		if ( !attrs )
			return;

		std::memset( attrs, 0, capacity * sizeof( detail::econ_item_attribute_t ) );

		std::size_t idx = 0;
		if ( has_paint )
		{
			detail::set_float_attr( attrs[ idx++ ], detail::ATTR_PAINT, static_cast<float>( paint_kit ) );
			detail::set_float_attr( attrs[ idx++ ], detail::ATTR_PATTERN, static_cast<float>( seed >= 0 ? seed : 0 ) );
			detail::set_float_attr( attrs[ idx++ ], detail::ATTR_WEAR, wear >= 0.0f ? wear : 0.01f );
		}

		if ( has_stattrak )
		{
			detail::set_int_attr( attrs[ idx++ ], detail::ATTR_KILL_EATER, static_cast<std::int32_t>( stat_trak ) );
			detail::set_int_attr( attrs[ idx++ ], detail::ATTR_KILL_EATER_SCORE_TYPE, static_cast<std::int32_t>( stat_trak_type ) );
		}

		if ( stickers )
		{
			detail::add_sticker_attributes( attrs, idx, *stickers );
		}

		if ( has_keychain )
		{
			detail::add_keychain_attributes( attrs, idx, *keychain );
		}

		vec->size = static_cast<std::int32_t>( total_count );
		vec->pad = 0;
		vec->data = reinterpret_cast<std::uintptr_t>( attrs );
		vec->allocation_count = static_cast<std::int32_t>( capacity );
		vec->grow_size_and_flags = detail::UTL_VECTOR_FIXED_FLAGS;
	}

	void remove( std::uintptr_t item_view )
	{
		if ( !memory::is_valid_address( item_view ) )
			return;

		auto* vec = detail::get_attribute_vector( item_view );
		if ( !vec || ( vec->size == 0 && vec->data == 0 ) )
			return;

		void* ptr = reinterpret_cast<void*>( vec->data );
		vec->size = 0;
		vec->pad = 0;
		vec->data = 0;
		vec->allocation_count = 0;
		vec->grow_size_and_flags = 0;

		if ( ptr && memory::is_valid_address( reinterpret_cast<std::uintptr_t>( ptr ) ) )
		{
			detail::game_free( ptr );
		}
	}

	bool set_keychain_id( std::uintptr_t item_view, int id )
	{
		auto* vec = detail::get_attribute_vector( item_view );
		auto* attrs = detail::get_attributes( vec );
		if ( !vec || !attrs )
			return false;

		for ( std::int32_t i = 0; i < vec->size; ++i )
		{
			if ( attrs[ i ].def_index != detail::ATTR_KEYCHAIN_SLOT_0_ID )
				continue;

			detail::set_int_attr( attrs[ i ], detail::ATTR_KEYCHAIN_SLOT_0_ID, id );
			return true;
		}

		return false;
	}

	int get_keychain_id( std::uintptr_t item_view, bool include_main_list )
	{
		if ( !memory::is_valid_address( item_view ) )
			return 0;

		auto* vec = detail::get_attribute_vector( item_view );
		auto* attrs = detail::get_attributes( vec );
		if ( !vec || !attrs )
			return 0;

		for ( std::int32_t i = 0; i < vec->size; ++i )
		{
			if ( attrs[ i ].def_index == detail::ATTR_KEYCHAIN_SLOT_0_ID )
			{
				return std::bit_cast<std::int32_t>( attrs[ i ].value );
			}
		}

		return 0;
	}

	int read_paint_kit( std::uintptr_t item_view, float& wear_out, int& seed_out )
	{
		wear_out = -1.0f;
		seed_out = 0;

		if ( !memory::is_valid_address( item_view ) )
			return 0;

		auto* vec = detail::get_attribute_vector( item_view );
		auto* attrs = detail::get_attributes( vec );
		if ( !vec || !attrs || vec->size <= 0 )
			return 0;

		int paint_kit = 0;
		for ( std::int32_t i = 0; i < vec->size; ++i )
		{
			if ( attrs[ i ].def_index == detail::ATTR_PAINT )
				paint_kit = static_cast<int>( attrs[ i ].value );
			else if ( attrs[ i ].def_index == detail::ATTR_PATTERN )
				seed_out = static_cast<int>( attrs[ i ].value );
			else if ( attrs[ i ].def_index == detail::ATTR_WEAR )
				wear_out = attrs[ i ].value;
		}

		return paint_kit;
	}

}
