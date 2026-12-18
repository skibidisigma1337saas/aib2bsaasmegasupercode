#pragma once

#include <atomic>
#include <string>
#include <vector>

#include <core/settings.hpp>

namespace rendering {

	class context
	{
	public:
		bool initialize( IDXGISwapChain* swap_chain );
		void shutdown( );
		void on_present( IDXGISwapChain* swap_chain );
		void on_resize_buffers( );
		void on_resize_buffers_post( IDXGISwapChain* swap_chain );

		void request_scene_teardown( )
		{
			this->m_scene_teardown_pending.store( true, std::memory_order_release );
		}

		[[nodiscard]] HWND get_window( ) const { return this->m_window; }
		[[nodiscard]] ID3D11Device* get_device( ) const { return this->m_device; }
		[[nodiscard]] ID3D11DeviceContext* get_context( ) const { return this->m_context; }
		[[nodiscard]] bool is_initialized( ) const { return this->m_initialized; }
		[[nodiscard]] bool ui_assets_ready( ) const { return this->m_ui_assets_ready; }
        ID3D11RenderTargetView* get_rtv( ) const { return this->m_rtv; }

	private:
		void create_rtv( IDXGISwapChain* swap_chain );
		void setup_zdraw( HWND window );
		bool try_bind_ui_assets( );

		ID3D11Device* m_device{ nullptr };
		ID3D11DeviceContext* m_context{ nullptr };
		ID3D11RenderTargetView* m_rtv{ nullptr };
		HWND m_window{ nullptr };
		bool m_initialized{ false };
		bool m_ui_assets_ready{ false };
		std::atomic<bool> m_scene_teardown_pending{ false };
	};

    class menu
    {
    public:
        void initialize_graphics( );

        void draw( );
        void shutdown( ) const;

        void toggle( ) { this->m_open = !this->m_open; }
		[[nodiscard]] bool is_open( ) const { return this->m_open; }
		[[nodiscard]] int get_tab( ) const { return this->m_tab; }
		[[nodiscard]] int get_subtab( ) const { return this->m_subtab; }
		[[nodiscard]] bool is_skin_popup_open( ) const;
		void apply_saved_cursor( );

        enum class tab : int
        {
            ragebot, legitbot, player, world, skins, misc, config, count
        };

	private:
		bool draw_intro( );
        void draw_top_bar( float w, float y );
        void draw_subtab_bar( float w, float y );
        void draw_theme_swatches( float cx, float cy );
        void try_load_user_avatar( );
        void apply_theme_preset( int preset );
        void sync_theme_style( ) const;
        void draw_search_results( float x, float y, float w, float h );
        void rebuild_search_index( );
        void close_search( );
        void activate_search_result( std::size_t index );

        void draw_aimbot( float group_w ) const;
        void draw_player( float group_w ) const;
        void draw_esp_preview( float x, float y, float w, float h, int subtab ) const;
        void draw_world( float group_w ) const;
        void draw_skins( float group_w ) const;
        void draw_misc( float group_w ) const;
        void draw_config( float group_w );

        bool m_open{ true };
        bool m_config_modal_open{};
        bool m_config_cloud_refresh_pending{};
        bool m_config_advanced_open{};
        bool m_last_open{ true };
        float m_open_anim{ 1.0f };
        std::uint8_t m_saved_relative_mouse{};
		bool m_has_saved_cursor{};
		int m_saved_cursor_x{};
		int m_saved_cursor_y{};

        float m_x{ 100.0f };
        float m_y{ 100.0f };
        float m_w{ 690.0f };
        float m_h{ 594.0f };
        float m_body_x{};
        float m_body_y{};
        float m_body_w{};
        float m_body_h{};

        int m_tab{ 1 };
        int m_subtab{};
        bool m_visuals_world{};
        int m_combat_mode{};
        int m_render_mode{};
        bool m_ui_maximized{};
        int m_subtab_pill_tab{ -1 };
        float m_subtab_pill_x{ -1.0f };
		float m_intro_elapsed{};
		float m_intro_assets_ready_at{ -1.0f };
		float m_intro_bar_phase{};
		bool m_intro_base_graphics_ready{};
		bool m_intro_finished{};
		bool m_search_open{};
		mutable bool m_font_settings_open{};
		mutable int m_selected_font_index{ 0 };
		int m_theme_preset{ 1 };
		float m_user_avatar_retry_delay{};
		std::string m_search_query{};
		std::vector<std::size_t> m_search_visible_indices{};

		struct search_entry
		{
			std::string name{};
			std::string category{};
			std::string name_lower{};
			std::string category_lower{};
			int tab{};
			int subtab{};
			int bind_key{};
		};
		std::vector<search_entry> m_search_entries{};

        struct textures
        {
            struct entry
            {
                Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> resource{};
                int width{};
                int height{};
            };

            entry logo{};
            entry user{};
            entry tabs[ 7 ]{};
            entry nav_tabs[ 5 ]{};
            entry expand{};
            entry search{};
            entry settings{};
            entry cfg_folder_on{};
            entry cfg_folder_off{};
            entry cfg_cloud_on{};
            entry cfg_cloud_off{};
            entry cfg_plus{};
			entry intro_splash{};
            entry visuals_enemy_on{};
            entry visuals_enemy_off{};
            entry visuals_team_on{};
            entry visuals_team_off{};
            entry visuals_local_on{};
            entry visuals_local_off{};
        } m_textures{};

        static constexpr auto k_max_subtabs{ 6 };

        struct subtab_info
        {
            const char* names[ k_max_subtabs ]{};
            int count{};
        };

        static constexpr subtab_info k_subtab_defs[ static_cast< int >( tab::count ) ]
        {
            { { "pistol", "smg", "rifle", "shotgun", "sniper", "lmg" }, 6 },
            { { "pistol", "smg", "rifle", "shotgun", "sniper", "lmg" }, 6 },
            { { "enemies", "allies", "local" },                         3 },
            { { "esp", "scene", "weather" },                            3 },
            { { "guns", "knives", "gloves", "agents", "music", "medals" }, 6 },
            { { "main", "camera", "hud", "music", "movement" },      5 },
            { { "general" },                                            1 }
        };
    };

	class widgets
	{
	public:
		void draw( );

		static inline std::string s_map_name{};

		struct event_log_entry
		{
			std::string prefix{};
			std::string highlight{};
			bool is_hit{ true };
			float time{ 0.0f };
			float alpha{ 0.0f };
			float y_offset{ 0.0f };
		};

		static void add_event_log( const std::string& prefix, const std::string& highlight, bool is_hit );

	private:
		void watermark( xdraw::draw_list& draw_list );
		void keybinds( xdraw::draw_list& draw_list );
		void keystrokes( xdraw::draw_list& draw_list );
		void velocity( xdraw::draw_list& draw_list );
		void velocity_graph( xdraw::draw_list& draw_list );
		void bomb_hud( xdraw::draw_list& draw_list );
		void event_logs( xdraw::draw_list& draw_list );
		void spectators( xdraw::draw_list& draw_list );
		void movement_indicators( xdraw::draw_list& draw_list );
		void draw_alignment_grid( xdraw::draw_list& draw_list );

	};

	class fonts
	{
	public:
		enum class size : std::uint8_t
		{
			petite,
			normal,
			big,
			count
		};

		struct family_t
		{
			std::array<xdraw::font*, static_cast< std::size_t >( size::count )> sizes{ };

			xdraw::font* operator[]( size size ) const { return this->sizes[ static_cast< std::size_t >( size ) ]; }
			xdraw::font*& operator[]( size size ) { return this->sizes[ static_cast< std::size_t >( size ) ]; }
		};

		void initialize( );

		[[nodiscard]] xdraw::font* get_inter_medium( float size_px );
		[[nodiscard]] xdraw::font* get_inter_bold( float size_px );
		[[nodiscard]] xdraw::font* get_nunito( float size_px );
		[[nodiscard]] xdraw::font* get_comfortaa_medium( float size_px );
		[[nodiscard]] xdraw::font* get_comfortaa_bold( float size_px );
		[[nodiscard]] xdraw::font* get_indicator_font( float size_px );
		[[nodiscard]] xdraw::font* get_esp_font( int index, size font_size = size::normal );

		family_t inter_medium{};
		family_t inter_bold{};
		family_t smallest_pixel7{};
		family_t nunito_semibold{};
		family_t bricolage_grotesque{};
		family_t cutive_mono{};
		family_t indie_flower{};
		family_t press_start_2p{};
		family_t rubik_spray_paint{};
		family_t gui_font{};
		family_t gui_font_bold{};

		void set_gui_font( int index );
		[[nodiscard]] int get_current_font_index( ) const { return this->m_current_font_index; }

	private:
		int m_current_font_index{ 0 };
		void load_family( family_t& family, std::span<const std::byte> data, const std::array<float, static_cast< std::size_t >( size::count )>& sizes );
	};

	struct hud_grid_state_t
	{
		bool is_dragging{ false };
		float snap_line_x{ -1.0f };
		float snap_line_y{ -1.0f };
	};

	inline hud_grid_state_t g_hud_grid{};

	inline xdraw::color hud_accent( )
	{
		return settings::g_misc.m_hud_accent.color.value;
	}

	inline xdraw::color hud_accent_dim( std::uint8_t a )
	{
		return hud_accent( ).alpha( a );
	}

	inline xdraw::color hud_accent_scaled( float sr, float sg, float sb, std::uint8_t a = 255 )
	{
		const auto c = hud_accent( );
		return xdraw::color{ static_cast< std::uint8_t >( c.r * sr ), static_cast< std::uint8_t >( c.g * sg ), static_cast< std::uint8_t >( c.b * sb ), a };
	}

	inline context g_context{};
	inline menu g_menu{};
	inline widgets g_widgets{};
	inline fonts g_fonts{};
	[[nodiscard]] ID3D11ShaderResourceView* get_player_avatar( std::uint64_t steam_id );

	namespace detail {
		void sync_agent_preview_gear( int side, const std::string& model_player = "", int agent_def = 0 );
	}

}
