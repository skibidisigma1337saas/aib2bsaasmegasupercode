#pragma once

#include <cstdint>
#include <cstddef>
#include <array>
#include <string>

namespace features::changer::econ_item_attribute_manager {

	constexpr std::size_t STICKER_SLOT_COUNT = 6;

	namespace detail {
		void* game_alloc( std::size_t size );
		void game_free( void* ptr );
	}

	struct sticker_data_t
	{
		bool enabled{ false };
		int kit{ 0 };
		float wear{ 0.0f };
		float scale{ 1.0f };
		float rotation{ 0.0f };
		float offset_x{ 0.0f };
		float offset_y{ 0.0f };
		int schema{ -1 };
	};

	struct keychain_data_t
	{
		bool enabled{ false };
		int id{ 0 };
		int seed{ 0 };
		float offset_x{ 0.0f };
		float offset_y{ 0.0f };
		float offset_z{ 0.0f };
	};

	using sticker_array_t = std::array<sticker_data_t, STICKER_SLOT_COUNT>;

	void create( std::uintptr_t item_view, int paint_kit, float wear, int seed, int stat_trak = -1, int stat_trak_type = 0, const sticker_array_t* stickers = nullptr, const keychain_data_t* keychain = nullptr );
	void remove( std::uintptr_t item_view );

	inline void overwrite( std::uintptr_t item_view, int paint_kit, float wear, int seed, int stat_trak = -1, int stat_trak_type = 0, const sticker_array_t* stickers = nullptr, const keychain_data_t* keychain = nullptr )
	{
		remove( item_view );
		create( item_view, paint_kit, wear, seed, stat_trak, stat_trak_type, stickers, keychain );
	}
	bool sync_stickers( std::uintptr_t item_view, const sticker_array_t& stickers );
	bool set_keychain_id( std::uintptr_t item_view, int id );
	int get_keychain_id( std::uintptr_t item_view, bool include_main_list = true );
	int read_paint_kit( std::uintptr_t item_view, float& wear_out, int& seed_out );

}
