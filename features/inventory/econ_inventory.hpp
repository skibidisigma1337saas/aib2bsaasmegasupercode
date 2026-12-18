#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>
#include <utility>

namespace features::changer {

	namespace gcsdk {

		struct soid_t
		{
			std::uint64_t id{ 0 };
			std::uint32_t type{ 0 };
			std::uint32_t padding{ 0 };

			bool operator==( const soid_t& rhs ) const noexcept
			{
				return this->id == rhs.id && this->type == rhs.type;
			}

			bool operator!=( const soid_t& rhs ) const noexcept
			{
				return !( *this == rhs );
			}
		};

		enum e_so_cache_event : int
		{
			e_so_cache_event_none = 0,
			e_so_cache_event_subscribed = 1,
			e_so_cache_event_unsubscribed = 2,
			e_so_cache_event_resubscribed = 3,
			e_so_cache_event_incremental = 4,
			e_so_cache_event_listener_added = 5,
			e_so_cache_event_listener_removed = 6
		};

	}

	class c_econ_item
	{
	public:
		static c_econ_item* create( );
		void destruct( );

		void set_dynamic_attribute_value( int attr_id, const void* value );

		void set_paint_kit( float kit );
		void set_paint_seed( float seed );
		void set_paint_wear( float wear );
		void set_stattrak( int count );
		void set_stattrak_type( int type );
		void set_stickers( const std::array<settings::changer::applied_sticker, 6>& stickers );
		void set_keychain( const settings::changer::applied_keychain& kc );

		void set_custom_data( int paint_kit, float wear, int seed, int stattrak = -1, int stattrak_type = 0 );

		void* m_vtable1;
		void* m_vtable2;
		std::uint64_t m_ulID;
		std::uint64_t m_ulOriginalID;
		void* m_pCustomDataOptimizedObject;
		std::uint32_t m_unAccountID;
		std::uint32_t m_unInventory;
		std::uint16_t m_unDefIndex;
		std::uint16_t m_unOrigin : 5;
		std::uint16_t m_nQuality : 4;
		std::uint16_t m_unLevel : 2;
		std::uint16_t m_nRarity : 4;
		std::uint16_t m_dirtybitInUse : 1;
		std::int16_t m_iItemSet;
		int m_bSOUpdateFrame;
		std::uint8_t m_unFlags;
	};

	class c_gc_client_shared_object_type_cache
	{
	public:
		bool add_object( void* object );
		bool remove_object( void* object );
		std::pair<c_econ_item**, int> get_items( );
	};

	class c_cs_player_inventory
	{
	public:
		static c_cs_player_inventory* get( );

		gcsdk::soid_t get_owner( );
		c_gc_client_shared_object_type_cache* get_base_type_cache( );

		bool add_econ_item( c_econ_item* item );
		void remove_econ_item( c_econ_item* item );
		std::pair<std::uint64_t, std::uint32_t> get_highest_ids( );

		std::uintptr_t get_item_in_loadout( int team, int slot );
		std::uintptr_t get_item_view_for_item( std::uint64_t item_id );
		c_econ_item* get_soc_data_for_item( std::uint64_t item_id );

		void so_created( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event );
		void so_updated( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event );
		void so_destroyed( gcsdk::soid_t owner, const void* object, gcsdk::e_so_cache_event event );
	};

	class c_cs_inventory_manager
	{
	public:
		static c_cs_inventory_manager* get( );
		c_cs_player_inventory* get_local_inventory( );
		bool equip_item_in_loadout( int team, int slot, std::uint64_t item_id );
	};

	class inventory_changer
	{
	public:
		struct added_item_entry
		{
			std::uint16_t def_index{};
			int paint_kit{};
			float wear{};
			int seed{};
			bool stattrak{};
			int stattrak_value{ -1 };
			std::array<settings::changer::applied_sticker, 6> stickers{};
			settings::changer::applied_keychain keychain{};
			bool is_knife{};
			bool is_legacy_model{};
			c_econ_item* item{};
		};

		static inventory_changer& get( );

		void on_so_cache_subscribed( void* player_inventory, const gcsdk::soid_t* owner );
		void on_equip_item_in_loadout( int team, int slot, std::uint64_t item_id );
		void on_equip_item_in_loadout_impl( int team, int slot, std::uint64_t item_id );
		void equip_item( int team, int slot, std::uint64_t item_id );
		void apply_all_items( );
		void request_update( );
		void apply_or_request_update( );

		void on_frame_stage_notify( );
		void on_level_shutdown( );
		void on_round_start_safe( );
		void on_weapon_bought_or_picked( );

		[[nodiscard]] bool has_added_items( );

		[[nodiscard]] const std::unordered_map<std::uint64_t, added_item_entry>& added_items( ) const
		{
			return this->m_added_items;
		}

		[[nodiscard]] c_cs_player_inventory* cached_inventory( ) const
		{
			return this->m_cached_inventory;
		}

	private:
		mutable std::recursive_mutex m_mutex{};
		std::atomic<bool> m_needs_update{ false };
		[[nodiscard]] std::uintptr_t get_hud_model_weapon( std::uintptr_t pawn, std::uintptr_t weapon );
		void set_mesh_group( std::uintptr_t entity, std::uint64_t mask );

		struct applied_state_t
		{
			int paint_kit{ -1 };
			int seed{ -1 };
			float wear{ -1.0f };
			bool stattrak{ false };
			int stattrak_type{ 0 };
			int stattrak_value{ 0 };
			std::uint16_t knife_def{ 0 };
			bool nametag_enabled{ false };
			std::string nametag{};

			bool operator==( const applied_state_t& ) const = default;
		};

		std::unordered_map<std::uint64_t, added_item_entry> m_added_items{};
		std::unordered_map<std::uint32_t, std::uint64_t> m_applied_weapon_items{};
		std::unordered_map<std::uintptr_t, std::uint64_t> m_applied_hud_items{};
		std::unordered_map<std::uintptr_t, applied_state_t> m_applied_weapon_states{};
		std::unordered_map<std::uint32_t, int> m_weapon_retry_frames{};
		std::uint32_t m_last_active_weapon_handle{ 0 };
		std::uintptr_t m_tracked_pawn{};
		std::uint64_t m_last_applied_glove_id{ 0 };
		int m_glove_update_frames{ 0 };
		c_cs_player_inventory* m_cached_inventory{ nullptr };
	};

}
