#include <core/pch.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>

#include <ui/assets/skin_collections.hpp>
#include <ui/menu/skin_assets_manager.hpp>

#include <ui/render_mgr.hpp>

namespace rendering {

	namespace detail {

		inline static auto& skin_map( ) { return settings::g_changer.skins.data; }

		void sync_agent_preview_gear( int side, const std::string& model_player, int agent_def )
		{
			auto& econ = features::changer::g_econ_item_system;
			const auto ag = agent_def ? agent_def : ( ( side == 0 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def );
			const auto* ag_def = econ.find_def( ag );
			int resolved_ag = ag;
			if ( resolved_ag <= 0 )
			{
				resolved_ag = ( side == 0 ) ? 5105 : 5205;
			}
			const std::string default_ct = "agents/models/ctm_sas/ctm_sas_variantf.vmdl";
			const std::string default_t = "agents/models/tm_leet/tm_leet_variantg.vmdl";
			const std::string model = !model_player.empty( ) ? model_player : ( ag_def ? ag_def->model_player : ( ( side == 0 ) ? default_ct : default_t ) );

			int w_def = 507;
			int w_paint = 0;
			for ( const auto& [d, sk] : skin_map( ) )
			{
				const auto* itm = econ.find_def( d );
				if ( itm && itm->category == features::changer::econ_item_system::item_category::knife )
				{
					w_def = d;
					w_paint = sk.paint_kit_id;
					break;
				}
			}

			int g_def = 5030;
			int g_paint = 0;
			for ( const auto& [d, sk] : skin_map( ) )
			{
				if ( d >= 5027 && d <= 5035 )
				{
					g_def = d;
					g_paint = sk.paint_kit_id;
					break;
				}
			}

			systems::g_agent_preview.set_team( ( side == 0 ) ? 3 : 2, model, resolved_ag, w_def, w_paint, g_def, g_paint );
			systems::g_model_preview.set_team( ( side == 0 ) ? 3 : 2, model, resolved_ag, w_def, w_paint, g_def, g_paint );
		}

		enum class skins_page : int
		{
			grid,
			browser,
			configure
		};

		struct skins_state
		{
			skins_page current{ skins_page::grid };
			skins_page target{ skins_page::grid };
			float fade{ 1.0f };

			std::int16_t browsing_def{};
			int browsing_agent_team{};
			std::string search_buf{};

			int loadout_team{ 0 };
			int category_filter{ 0 };
		};

		skins_state skins_ui{};

		constexpr xdraw::color k_rarity_colors[ 8 ]
		{
			xdraw::color{ 235, 235, 235, 255 },
			xdraw::color{ 138, 173, 233, 255 },
			xdraw::color{  77, 116, 196, 255 },
			xdraw::color{ 138,  86, 207, 255 },
			xdraw::color{ 211,  44, 230, 255 },
			xdraw::color{ 235,  75,  75, 255 },
			xdraw::color{ 228, 174,  57, 255 },
			xdraw::color{ 255, 215,   0, 255 }
		};

		constexpr auto k_card_w_ref{ 118.0f };
		constexpr auto k_card_h_ref{ 100.0f };
		constexpr auto k_card_gap{ 8.0f };
		constexpr auto k_columns{ 5 };
		constexpr auto k_image_h_ratio{ 0.70f };
		constexpr auto k_rarity_bar_h{ 2.0f };

		static inline const char* wear_tier( float w )
		{
			if ( w <= 0.07f )
			{
				return "FN";
			}

			if ( w <= 0.15f )
			{
				return "MW";
			}

			if ( w <= 0.38f )
			{
				return "FT";
			}

			if ( w <= 0.45f )
			{
				return "WW";
			}

			return "BS";
		}

		static inline const char* wear_tier_full( float w )
		{
			if ( w <= 0.07f )
			{
				return "Factory New";
			}

			if ( w <= 0.15f )
			{
				return "Minimal Wear";
			}

			if ( w <= 0.38f )
			{
				return "Field-Tested";
			}

			if ( w <= 0.45f )
			{
				return "Well-Worn";
			}

			return "Battle-Scarred";
		}

		enum class weapon_group_filter : int
		{
			all = 0,
			pistols,
			mid_tier,
			rifles
		};

		static inline weapon_group_filter get_weapon_filter_group( std::int16_t def_index )
		{
			switch ( def_index )
			{
			case 1: case 2: case 3: case 4: case 30: case 32: case 36: case 61: case 63: case 64:
				return weapon_group_filter::pistols;
			case 14: case 17: case 19: case 23: case 24: case 25: case 26: case 27: case 28: case 29: case 33: case 34: case 35:
				return weapon_group_filter::mid_tier;
			default:
				return weapon_group_filter::rifles;
			}
		}

		static inline bool draw_toggle_switch( const xui::rect& r, bool& val, float alpha = 1.0f )
		{
			const auto id = reinterpret_cast< std::uintptr_t >( &val );
			const auto& input = xui::ctx( ).input;
			const bool hovered = !xui::ctx( ).overlay_blocking( ) && input.in_rect( r );
			if ( hovered && input.mouse_clicked )
			{
				val = !val;
			}
			const float anim = xui::anim::lerp( id, val ? 1.0f : 0.0f, 14.0f );
			auto& dl = xui::draw::current( );
			const auto off_bg = xdraw::color{ 42, 45, 58, static_cast< std::uint8_t >( 255.0f * alpha ) };
			const auto on_bg = xdraw::color{ 110, 85, 235, static_cast< std::uint8_t >( 255.0f * alpha ) };
			const auto bg = xui::lerp( off_bg, on_bg, anim );
			dl.rect_filled( r.x, r.y, r.w, r.h, bg, xdraw::corner_radius{ r.h * 0.5f } );
			const float knob_r = r.h * 0.5f - 2.0f;
			const float knob_x = r.x + 2.0f + knob_r + anim * ( r.w - r.h );
			const float knob_y = r.y + r.h * 0.5f;
			dl.circle_filled( knob_x, knob_y, knob_r, xdraw::color{ 245, 245, 255, static_cast< std::uint8_t >( 255.0f * alpha ) } );
			return hovered && input.mouse_clicked;
		}

		static inline bool draw_custom_slider( const char* id_str, const char* label, float& val, float min_v, float max_v, const char* fmt, const xui::rect& r, float alpha )
		{
			auto& dl = xui::draw::current( );
			const auto& input = xui::ctx( ).input;
			const auto id = xui::fnv1a( id_str );

			char val_buf[ 32 ]{};
			std::snprintf( val_buf, sizeof( val_buf ), fmt, val );

			const auto [lw, lh] = xdraw::measure_text( label );
			const auto [vw, vh] = xdraw::measure_text( val_buf );

			auto lcol = tokens::col_text_dim;
			lcol.a = static_cast< std::uint8_t >( lcol.a * alpha );
			auto vcol = tokens::col_text;
			vcol.a = static_cast< std::uint8_t >( vcol.a * alpha );

			dl.text( r.x, r.y, label, lcol );
			dl.text( r.right( ) - vw, r.y, val_buf, vcol );

			const auto track_y = r.y + lh + 5.0f;
			const auto track_h = 6.0f;
			const auto track_rect = xui::rect{ r.x, track_y, r.w, track_h };

			static std::uintptr_t active_slider{ 0 };
			if ( input.mouse_clicked && input.in_rect( track_rect ) )
			{
				active_slider = id;
			}
			if ( !input.mouse_down && active_slider == id )
			{
				active_slider = 0;
			}

			if ( active_slider == id && input.mouse_down )
			{
				const float frac = std::clamp( ( input.mouse_x - track_rect.x ) / track_rect.w, 0.0f, 1.0f );
				val = min_v + frac * ( max_v - min_v );
			}

			const float frac = std::clamp( ( val - min_v ) / ( max_v - min_v ), 0.0f, 1.0f );

			auto track_bg = xdraw::color{ 36, 38, 50, static_cast< std::uint8_t >( 255.0f * alpha ) };
			dl.rect_filled( track_rect.x, track_rect.y, track_rect.w, track_rect.h, track_bg, xdraw::corner_radius{ track_h * 0.5f } );

			auto fill_col = xdraw::color{ 120, 95, 235, static_cast< std::uint8_t >( 255.0f * alpha ) };
			dl.rect_filled( track_rect.x, track_rect.y, track_rect.w * frac, track_rect.h, fill_col, xdraw::corner_radius{ track_h * 0.5f } );

			const float knob_x = track_rect.x + track_rect.w * frac;
			const float knob_y = track_rect.y + track_h * 0.5f;
			const float knob_r = 6.5f;
			auto knob_col = xdraw::color{ 175, 155, 255, static_cast< std::uint8_t >( 255.0f * alpha ) };
			dl.circle_filled( knob_x, knob_y, knob_r, knob_col );
			dl.circle( knob_x, knob_y, knob_r, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 200.0f * alpha ) }, 1.2f );

			return active_slider == id;
		}

		static inline bool draw_custom_slider_int( const char* id_str, const char* label, int& val, int min_v, int max_v, const xui::rect& r, float alpha )
		{
			float f_val = static_cast< float >( val );
			const bool changed = draw_custom_slider( id_str, label, f_val, static_cast< float >( min_v ), static_cast< float >( max_v ), "%d", r, alpha );
			val = static_cast< int >( std::round( f_val ) );
			return changed;
		}

		struct charm_info
		{
			int id;
			const char* name;
		};

		static constexpr charm_info k_cs2_charms[]
		{
			{ 1, "Hot Wurst" },
			{ 2, "Lil' Squirt" },
			{ 3, "Chicken A La King" },
			{ 4, "Die-cast AK" },
			{ 5, "Semi-Precious" },
			{ 6, "T-Minus" },
			{ 7, "Porko" },
			{ 8, "Baby's AK" },
			{ 9, "Whittle Knife" },
			{ 10, "Hot Dogger" },
			{ 11, "Stitch-Loaded" },
			{ 12, "Diamond Dog" },
			{ 13, "Big Kev" },
			{ 14, "Diner Dog" },
			{ 15, "Lil' Monster" },
			{ 16, "Pinch O' Salt" },
			{ 17, "POP Art" },
			{ 18, "Glamour Shot" },
			{ 19, "Backstab" },
			{ 20, "T-Cat" },
			{ 21, "Baby Karambit" },
			{ 22, "Hot Howl" },
			{ 23, "That's Bananas" },
			{ 24, "Disco MAC" },
			{ 25, "Lil' Squatch" },
			{ 26, "Lil' Teacup" },
			{ 27, "T-Snack" },
			{ 28, "Lil' Sandy" },
			{ 29, "Hot Hands" },
			{ 30, "Lil' Piggy" },
			{ 31, "Hot Lid" },
			{ 32, "Lil' Crass" },
			{ 33, "POP Target" },
			{ 37, "Sticker Slab" }
		};

		struct sticker_preset
		{
			int id;
			const char* name;
		};

		static constexpr sticker_preset k_sticker_presets[]
		{
			{ 0, "None / Clear" },
			{ 60, "Titan (Holo) | Katowice 2014" },
			{ 59, "iBUYPOWER (Holo) | Katowice 2014" },
			{ 64, "Reason Gaming (Holo) | Katowice 2014" },
			{ 63, "Vox Eminor (Holo) | Katowice 2014" },
			{ 61, "Team Dignitas (Holo) | Katowice 2014" },
			{ 62, "HellRaisers (Holo) | Katowice 2014" },
			{ 9,  "Crown (Foil)" },
			{ 3,  "Howling Dawn" },
			{ 21, "Flammable (Foil)" },
			{ 22, "Headhunter (Foil)" },
			{ 23, "Swag (Foil)" },
			{ 3892, "Gold Web (Foil)" },
			{ 5815, "Team Liquid (Gold) | 2020" },
			{ 5797, "Natus Vincere (Gold) | 2020" }
		};

		struct skin_popup_state
		{
			bool open{ false };
			std::int16_t def_index{ 0 };
			int current_tab{ 0 };
			int custom_tab{ 0 };
			int sticker_slot{ 0 };
			int rarity_filter{ 0 };
			int collection_filter{ 0 };
			std::string collection_filter_name{};
			bool rarity_dropdown{ false };
			bool collection_dropdown{ false };
			bool weapon_dropdown{ false };
			bool wear_dropdown{ false };
			bool stattrak_dropdown{ false };
			bool options_open{ false };
			bool stickers_open{ false };
			bool charms_open{ false };
			bool inspect_fullscreen{ false };
			std::string search_buf{};
			std::string sticker_search{};
			std::string charm_search{};
			float scroll_y{ 0.0f };
			float scroll_target{ 0.0f };
			float sticker_scroll_y{ 0.0f };
			float sticker_scroll_target{ 0.0f };
			float charm_scroll_y{ 0.0f };
			float charm_scroll_target{ 0.0f };
			float custom_scroll_y{ 0.0f };
			float custom_scroll_target{ 0.0f };
			float model_orbit_x{ 0.0f };
			float model_orbit_y{ 0.0f };
			int hovered_card_kit{ -1 };
			float hovered_card_x{ 0.0f };
			float hovered_card_y{ 0.0f };
		};

		inline static skin_popup_state g_skin_popup{};
		inline static int current_side = 1;
		inline static std::int16_t cur_medal_def = 874;
		inline static std::int16_t cur_music_def = 1314;

		static inline void open_skin_popup( std::int16_t def, int tab = 0 )
		{
			g_skin_popup.open = true;
			g_skin_popup.def_index = def;
			g_skin_popup.current_tab = tab;
			g_skin_popup.rarity_dropdown = false;
			g_skin_popup.weapon_dropdown = false;
			g_skin_popup.wear_dropdown = false;
			g_skin_popup.stattrak_dropdown = false;
			g_skin_popup.options_open = false;
			g_skin_popup.stickers_open = false;
			g_skin_popup.charms_open = false;
			g_skin_popup.inspect_fullscreen = false;
			g_skin_popup.search_buf.clear( );
			g_skin_popup.sticker_search.clear( );
			g_skin_popup.charm_search.clear( );
			g_skin_popup.scroll_y = 0.0f;
			g_skin_popup.scroll_target = 0.0f;
			g_skin_popup.sticker_scroll_y = 0.0f;
			g_skin_popup.sticker_scroll_target = 0.0f;
			g_skin_popup.charm_scroll_y = 0.0f;
			g_skin_popup.charm_scroll_target = 0.0f;
			g_skin_popup.hovered_card_kit = -1;
			xui::ctx( ).input.mouse_clicked = false;
			xui::ctx( ).input.mouse_down = false;
		}

		static inline std::string format_wear( float w )
		{
			char buf[ 32 ]{};
			std::snprintf( buf, sizeof( buf ), "%.4f %s", w, wear_tier( w ) );
			return std::string{ buf };
		}

		static inline void request_page( skins_page p, std::int16_t def = 0 )
		{
			if ( skins_ui.current == p && skins_ui.target == p )
			{
				return;
			}

			skins_ui.target = p;
			skins_ui.fade = 1.0f;

			if ( p == skins_page::browser || p == skins_page::configure )
			{
				if ( def != 0 )
				{
					skins_ui.browsing_def = def;
				}
			}
			else
			{
				skins_ui.browsing_agent_team = 0;
			}
		}

		static inline const std::vector<const features::changer::econ_item_system::item_def*>& select_weapons( int subtab )
		{
			auto& econ = features::changer::g_econ_item_system;

			switch ( subtab )
			{
			case 1: return econ.knives( );
			case 2: return econ.gloves( );
			case 3: return econ.agents( );
			case 4: return econ.music_kits( );
			case 5: return econ.medals( );
			default: return econ.guns( );
			}
		}

		class wear_sub_overlay : public xui::overlay
		{
		public:
			wear_sub_overlay( std::uintptr_t id, const xui::rect& anchor, std::int16_t def ) : overlay{ id, anchor }, m_def{ def } {}

			[[nodiscard]] bool hit_test( float x, float y ) const override
			{
				return this->get_popup( ).contains( x, y );
			}

			bool process_input( const xui::input_state& input ) override
			{
				if ( this->m_closing )
				{
					return false;
				}

				const auto popup = this->get_popup( );
				if ( input.mouse_clicked && !popup.contains( input.mouse_x, input.mouse_y ) )
				{
					this->m_closing = true;
					return false;
				}

				return popup.contains( input.mouse_x, input.mouse_y );
			}

			void render( const xui::style& style, const xui::input_state& ) override
			{
				const auto dt = xdraw::delta_time( );
				const auto popup = this->get_popup( );

				const auto speed = this->m_closing ? 18.0f : 16.0f;
				const auto target = this->m_closing ? 0.0f : 1.0f;
				this->m_open_anim += ( target - this->m_open_anim ) * std::min( speed * dt, 1.0f );

				if ( this->m_open_anim < 0.01f && this->m_closing )
				{
					this->m_closed = true;
					return;
				}

				const auto et = xui::ease::out_cubic( this->m_open_anim );
				const auto alpha_mult = et;
				const auto animated_h = popup.h * et;
				const auto pr = style.popup_rounding;

				auto& dl = xdraw::get( xdraw::layer::top );

				auto bg = style.popup_bg;
				bg.a = static_cast< std::uint8_t >( bg.a * alpha_mult );
				auto border = xui::lighten( style.popup_border, 1.1f );
				border.a = static_cast< std::uint8_t >( border.a * alpha_mult );

				if ( !this->m_closing )
				{
					dl.rect_filled_blurred( popup.x, popup.y, popup.w, animated_h, xdraw::corner_radius{ pr } );
				}

				dl.rect_filled( popup.x, popup.y, popup.w, animated_h, bg, xdraw::corner_radius{ pr } );
				dl.rect( popup.x, popup.y, popup.w, animated_h, border, xdraw::corner_radius{ pr } );

				if ( et < 0.2f )
				{
					return;
				}

				xui::draw::push_layer( xdraw::layer::top );
				dl.push_clip( popup.x, popup.y, popup.w, animated_h );

				xui::window_state ws{};
				ws.title = "##wear_sub";
				ws.bounds = popup;
				ws.cursor_x = style.window_pad_x;
				ws.cursor_y = style.window_pad_y;
				ws.is_child = true;

				auto& c = xui::ctx( );
				c.windows.push_back( std::move( ws ) );
				xui::push_id( this->m_id );

				const auto prev_inside = c.inside_overlay;
				c.inside_overlay = this->m_id;

				const auto it = skin_map( ).find( this->m_def );
				if ( it != skin_map( ).end( ) )
				{
					xui::slider_float( "wear", it->second.wear, 0.0f, 1.0f, "%.4f" );
				}

				c.inside_overlay = prev_inside;

				xui::pop_id( );
				c.windows.pop_back( );
				dl.pop_clip( );
				xui::draw::pop_layer( );
			}

		private:
			[[nodiscard]] xui::rect get_popup( ) const
			{
				return { this->m_anchor.x, this->m_anchor.y, 220.0f, 56.0f };
			}

			std::int16_t m_def{};
			float m_open_anim{};
		};

		class seed_sub_overlay : public xui::overlay
		{
		public:
			seed_sub_overlay( std::uintptr_t id, const xui::rect& anchor, std::int16_t def ) : overlay{ id, anchor }, m_def{ def }
			{
				const auto it = skin_map( ).find( def );
				if ( it != skin_map( ).end( ) )
				{
					this->m_buf = std::to_string( it->second.seed );
				}
			}

			[[nodiscard]] bool hit_test( float x, float y ) const override
			{
				return this->get_popup( ).contains( x, y );
			}

			bool process_input( const xui::input_state& input ) override
			{
				if ( this->m_closing )
				{
					return false;
				}

				const auto popup = this->get_popup( );
				if ( input.mouse_clicked && !popup.contains( input.mouse_x, input.mouse_y ) )
				{
					this->m_closing = true;
					return false;
				}

				return popup.contains( input.mouse_x, input.mouse_y );
			}

			void render( const xui::style& style, const xui::input_state& ) override
			{
				const auto dt = xdraw::delta_time( );
				const auto popup = this->get_popup( );

				const auto speed = this->m_closing ? 18.0f : 16.0f;
				const auto target = this->m_closing ? 0.0f : 1.0f;
				this->m_open_anim += ( target - this->m_open_anim ) * std::min( speed * dt, 1.0f );

				if ( this->m_open_anim < 0.01f && this->m_closing )
				{
					this->m_closed = true;
					return;
				}

				const auto et = xui::ease::out_cubic( this->m_open_anim );
				const auto alpha_mult = et;
				const auto animated_h = popup.h * et;
				const auto pr = style.popup_rounding;

				auto& dl = xdraw::get( xdraw::layer::top );

				auto bg = style.popup_bg;
				bg.a = static_cast< std::uint8_t >( bg.a * alpha_mult );
				auto border = xui::lighten( style.popup_border, 1.1f );
				border.a = static_cast< std::uint8_t >( border.a * alpha_mult );

				if ( !this->m_closing )
				{
					dl.rect_filled_blurred( popup.x, popup.y, popup.w, animated_h, xdraw::corner_radius{ pr } );
				}

				dl.rect_filled( popup.x, popup.y, popup.w, animated_h, bg, xdraw::corner_radius{ pr } );
				dl.rect( popup.x, popup.y, popup.w, animated_h, border, xdraw::corner_radius{ pr } );

				if ( et < 0.2f )
				{
					return;
				}

				xui::draw::push_layer( xdraw::layer::top );
				dl.push_clip( popup.x, popup.y, popup.w, animated_h );

				xui::window_state ws{};
				ws.title = "##seed_sub";
				ws.bounds = popup;
				ws.cursor_x = style.window_pad_x;
				ws.cursor_y = style.window_pad_y;
				ws.is_child = true;

				auto& c = xui::ctx( );
				c.windows.push_back( std::move( ws ) );
				xui::push_id( this->m_id );

				const auto prev_inside = c.inside_overlay;
				c.inside_overlay = this->m_id;

				if ( xui::text_input( "##seed_input", this->m_buf, 4, "0-1000" ) )
				{
					const auto it = skin_map( ).find( this->m_def );
					if ( it != skin_map( ).end( ) )
					{
						const auto v = std::stoi( this->m_buf );
						it->second.seed = std::clamp( v, 0, 1000 );
					}
				}

				c.inside_overlay = prev_inside;

				xui::pop_id( );
				c.windows.pop_back( );
				dl.pop_clip( );
				xui::draw::pop_layer( );
			}

		private:
			[[nodiscard]] xui::rect get_popup( ) const
			{
				return { this->m_anchor.x, this->m_anchor.y, 180.0f, 50.0f };
			}

			std::int16_t m_def{};
			std::string m_buf{};
			float m_open_anim{};
		};

		class skin_context_overlay : public xui::overlay
		{
		public:
			skin_context_overlay( std::uintptr_t id, const xui::rect& anchor, std::int16_t def, std::string weapon_name, std::string skin_name ) : overlay{ id, anchor }, m_def{ def }, m_weapon_name{ std::move( weapon_name ) }, m_skin_name{ std::move( skin_name ) }
			{
				this->m_hover_anims.fill( 0.0f );
				this->m_item_anims.fill( 0.0f );
			}

			[[nodiscard]] bool hit_test( float x, float y ) const override
			{
				return this->get_popup( ).contains( x, y );
			}

			bool process_input( const xui::input_state& input ) override
			{
				if ( this->m_closing )
				{
					return false;
				}

				if ( this->m_sub_id != xui::null_id )
				{
					if ( const auto sub = xui::overlays::find( this->m_sub_id ) )
					{
						if ( sub->hit_test( input.mouse_x, input.mouse_y ) )
						{
							return false;
						}
					}
					else
					{
						this->m_sub_id = xui::null_id;
					}
				}

				const auto popup = this->get_popup( );

				if ( ( input.mouse_clicked || input.rmb_clicked ) && !popup.contains( input.mouse_x, input.mouse_y ) )
				{
					this->m_closing = true;

					if ( this->m_sub_id != xui::null_id )
					{
						xui::overlays::close( this->m_sub_id );
					}

					return true;
				}

				if ( !input.mouse_clicked || !popup.contains( input.mouse_x, input.mouse_y ) )
				{
					return popup.contains( input.mouse_x, input.mouse_y );
				}

				for ( auto i = 1; i < k_item_count; ++i )
				{
					const auto ir = this->get_item_rect( popup, i );
					if ( !ir.contains( input.mouse_x, input.mouse_y ) )
					{
						continue;
					}

					const auto it = skin_map( ).find( this->m_def );
					if ( it == skin_map( ).end( ) )
					{
						return true;
					}

					if ( i == 1 )
					{
						it->second.stattrak = !it->second.stattrak;
					}
					else if ( i == 2 || i == 3 )
					{
						if ( this->m_sub_id != xui::null_id )
						{
							xui::overlays::close( this->m_sub_id );
						}

						const auto sub_anchor = xui::rect{ popup.right( ) + 4.0f, ir.y, 0.0f, 0.0f };
						this->m_sub_id = ( i == 2 ) ? ( this->m_id ^ 0x77711ull ) : ( this->m_id ^ 0x77722ull );

						if ( i == 2 )
						{
							xui::overlays::add( std::make_unique<wear_sub_overlay>( this->m_sub_id, sub_anchor, this->m_def ) );
						}
						else
						{
							xui::overlays::add( std::make_unique<seed_sub_overlay>( this->m_sub_id, sub_anchor, this->m_def ) );
						}
					}
					else if ( i == 4 )
					{
						it->second.variant = ( it->second.variant + 1 ) % 4;
					}
					else if ( i == 5 )
					{
						skin_map( ).erase( this->m_def );

						this->m_closing = true;

						if ( this->m_sub_id != xui::null_id )
						{
							xui::overlays::close( this->m_sub_id );
						}
					}

					return true;
				}

				return true;
			}

			void render( const xui::style& style, const xui::input_state& input ) override
			{
				if ( this->m_sub_id != xui::null_id )
				{
					xui::overlays::touch( this->m_sub_id );
				}

				const auto dt = xdraw::delta_time( );
				const auto popup = this->get_popup( );
				auto& dl = xdraw::get( xdraw::layer::top );

				const auto speed = this->m_closing ? 18.0f : 16.0f;
				const auto target = this->m_closing ? 0.0f : 1.0f;
				this->m_open_anim += ( target - this->m_open_anim ) * std::min( speed * dt, 1.0f );

				if ( this->m_open_anim < 0.01f && this->m_closing )
				{
					this->m_closed = true;
					return;
				}

				const auto ease_t = xui::ease::out_cubic( this->m_open_anim );
				const auto alpha_mult = ease_t;
				const auto animated_h = popup.h * ease_t;
				const auto pr = style.popup_rounding;

				auto bg = style.popup_bg;
				bg.a = static_cast< std::uint8_t >( bg.a * alpha_mult );
				auto border = xui::lighten( style.popup_border, 1.1f );
				border.a = static_cast< std::uint8_t >( border.a * alpha_mult );

				if ( !this->m_closing )
				{
					dl.rect_filled_blurred( popup.x, popup.y, popup.w, animated_h, xdraw::corner_radius{ pr } );
				}

				dl.rect_filled( popup.x, popup.y, popup.w, animated_h, bg, xdraw::corner_radius{ pr } );
				dl.rect( popup.x, popup.y, popup.w, animated_h, border, xdraw::corner_radius{ pr } );

				dl.push_clip( popup.x, popup.y, popup.w, animated_h );

				const auto it = skin_map( ).find( this->m_def );

				for ( auto i = 0; i < k_item_count; ++i )
				{
					const auto ir = this->get_item_rect( popup, i );
					const auto item_delay = i * 0.04f;
					const auto item_progress = std::clamp( ( this->m_open_anim - item_delay ) / ( 1.0f - std::min( item_delay, 0.3f ) ), 0.0f, 1.0f );
					auto& ia = this->m_item_anims[ i ];
					ia = std::min( ia + 20.0f * dt, item_progress );

					const auto item_ease = xui::ease::out_cubic( ia );
					const auto item_alpha = item_ease * alpha_mult;
					const auto slide = ( 1.0f - item_ease ) * 6.0f;

					if ( i == 0 )
					{
						char header[ 128 ]{};
						if ( !this->m_skin_name.empty( ) )
						{
							std::snprintf( header, sizeof( header ), "%s | %s", this->m_weapon_name.c_str( ), this->m_skin_name.c_str( ) );
						}
						else
						{
							std::snprintf( header, sizeof( header ), "%s", this->m_weapon_name.c_str( ) );
						}

						auto col = style.text;
						col.a = static_cast< std::uint8_t >( col.a * item_alpha );

						const auto trunc = xui::truncate( header, ir.w - 16.0f );
						const auto [tw, th] = xdraw::measure_text( trunc );
						dl.text( ir.x + 8.0f, ir.y + ( k_item_h - th ) * 0.5f + slide, trunc, col );
						continue;
					}

					if ( i == k_item_count - 1 )
					{
						auto sep = style.separator;
						sep.a = static_cast< std::uint8_t >( sep.a * item_alpha );
						dl.line( ir.x + 6.0f, ir.y + slide, ir.right( ) - 6.0f, ir.y + slide, sep, 1.0f );
					}

					const auto is_hovered = !this->m_closing && ir.contains( input.mouse_x, input.mouse_y );
					auto& ha = this->m_hover_anims[ i ];
					ha += ( ( is_hovered ? 1.0f : 0.0f ) - ha ) * std::min( 18.0f * dt, 1.0f );

					if ( ha > 0.01f )
					{
						auto hov = style.combo_popup_item_hovered;
						hov.a = static_cast< std::uint8_t >( hov.a * item_alpha * ha );
						const auto first = ( i == 1 );
						const auto last = ( i == k_item_count - 1 );
						dl.rect_filled( ir.x, ir.y + slide, ir.w, ir.h, hov, xdraw::corner_radius{ first ? pr : 0.0f, first ? pr : 0.0f, last ? pr : 0.0f, last ? pr : 0.0f } );
					}

					if ( i == k_item_count - 1 )
					{
						auto col = xdraw::color{ 235, 75, 75, 230 };
						col = xui::lerp( col, xdraw::color{ 255, 100, 100, 255 }, ha );
						col.a = static_cast< std::uint8_t >( col.a * item_alpha );

						const auto [tw, th] = xdraw::measure_text( "remove skin" );
						dl.text( ir.x + 8.0f, ir.y + ( k_item_h - th ) * 0.5f + slide, "remove skin", col );
						continue;
					}

					static constexpr const char* labels[ ]{ "", "stattrak", "wear", "seed", "variant" };

					std::string value;
					if ( it != skin_map( ).end( ) )
					{
						if ( i == 1 )
						{
							value = it->second.stattrak ? "on" : "off";
						}
						else if ( i == 2 )
						{
							value = format_wear( it->second.wear );
						}
						else if ( i == 3 )
						{
							value = std::to_string( it->second.seed );
						}
						else if ( i == 4 )
						{
							static constexpr const char* variant_names[]{ "normal", "holo", "foil", "glitter" };
							const auto var_idx = std::clamp( it->second.variant, 0, 3 );
							value = variant_names[ var_idx ];
						}
					}
					else
					{
						value = "-";
					}

					auto label_col = style.text_dim;
					label_col.a = static_cast< std::uint8_t >( label_col.a * item_alpha );

					auto val_col = style.text;
					val_col = xui::lerp( val_col, xui::lighten( val_col, 1.3f ), ha );
					val_col.a = static_cast< std::uint8_t >( val_col.a * item_alpha );

					const auto [lw, lh] = xdraw::measure_text( labels[ i ] );
					dl.text( ir.x + 8.0f, ir.y + ( k_item_h - lh ) * 0.5f + slide, labels[ i ], label_col );

					const auto [vw, vh] = xdraw::measure_text( value );
					dl.text( ir.right( ) - vw - 8.0f, ir.y + ( k_item_h - vh ) * 0.5f + slide, value, val_col );
				}

				dl.pop_clip( );
			}

		private:
			static constexpr auto k_item_count{ 6 };
			static constexpr auto k_item_h{ 24.0f };
			static constexpr auto k_pad{ 4.0f };
			static constexpr auto k_popup_w{ 200.0f };

			[[nodiscard]] xui::rect get_popup( ) const
			{
				const auto h = k_pad * 2.0f + k_item_h * static_cast< float >( k_item_count );
				return { this->m_anchor.x, this->m_anchor.y, k_popup_w, h };
			}

			[[nodiscard]] xui::rect get_item_rect( const xui::rect& popup, int index ) const
			{
				return { popup.x + k_pad, popup.y + k_pad + static_cast< float >( index ) * k_item_h, popup.w - k_pad * 2.0f, k_item_h };
			}

			std::int16_t m_def{};
			std::string m_weapon_name{};
			std::string m_skin_name{};
			std::uintptr_t m_sub_id{ xui::null_id };
			float m_open_anim{};
			std::array<float, 6> m_hover_anims{};
			std::array<float, 6> m_item_anims{};
		};

		static inline void draw_agent_team_card( const xui::rect& card, int team, float fade_alpha )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& dl = xui::draw::current( );
			const auto& input = xui::ctx( ).input;

			const auto& sel = settings::g_changer.agents;
			const auto selected_def = ( team == 3 ) ? sel.ct_def : sel.t_def;
			const auto def = ( selected_def != 0 ) ? econ.find_def( selected_def ) : nullptr;

			const features::changer::econ_item_system::item_def* default_agent{ nullptr };

			for ( const auto a : econ.agents( ) )
			{
				const auto agent_team = a->team( );
				if ( agent_team == team || agent_team == 0 )
				{
					default_agent = a;
					break;
				}
			}

			const auto image_h = std::floor( card.h * k_image_h_ratio );
			const auto hovered = !xui::ctx( ).overlay_blocking( ) && input.in_rect( card );
			const auto hover_anim = xui::anim::lerp( xui::fnv1a( "ateam" ) + static_cast< std::uintptr_t >( team ), hovered ? 1.0f : 0.0f, 14.0f );

			auto card_bg = tokens::col_card;
			card_bg = xui::lerp( card_bg, xui::lighten( card_bg, 1.4f ), hover_anim * 0.5f );
			card_bg.a = static_cast< std::uint8_t >( card_bg.a * fade_alpha );
			dl.rect_filled( card.x, card.y, card.w, card.h, card_bg, xdraw::corner_radius{ tokens::btn_rounding } );

			if ( def )
			{
				auto bcol = tokens::col_accent;
				bcol.a = static_cast< std::uint8_t >( bcol.a * fade_alpha );
				dl.rect( card.x, card.y, card.w, card.h, bcol, xdraw::corner_radius{ tokens::btn_rounding }, 1.0f );
			}

			const auto img_source = def ? def : default_agent;
			if ( img_source )
			{
				const auto img = econ.get_skin_image( img_source->image_inventory );
				if ( img )
				{
					const auto target_h = image_h - 12.0f;
					const auto aspect = static_cast< float >( img->width ) / static_cast< float >( img->height );
					auto iw = target_h * aspect;
					auto ih = target_h;

					if ( iw > card.w - 12.0f )
					{
						iw = card.w - 12.0f;
						ih = iw / aspect;
					}

					const auto ix = std::floor( card.x + ( card.w - iw ) * 0.5f );
					const auto iy = std::floor( card.y + ( image_h - ih ) * 0.5f );
					const auto alpha = def ? 255.0f : 100.0f;
					const auto tint = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( alpha * fade_alpha ) };

					dl.image( ix, iy, iw, ih, img->srv.Get( ), tint );
				}
			}

			const auto name_y = card.y + image_h + k_rarity_bar_h + 4.0f;
			const auto label = def ? def->localized_name : ( team == 3 ? "CT" : "T" );

			auto ncol = xui::lerp( tokens::col_text_dim, tokens::col_text, hover_anim );
			ncol.a = static_cast< std::uint8_t >( ncol.a * fade_alpha );

			const auto ntrunc = xui::truncate( label, card.w - 12.0f );
			const auto [nw, nh] = xdraw::measure_text( ntrunc );
			dl.text( std::floor( card.x + ( card.w - nw ) * 0.5f ), std::floor( name_y ), ntrunc, ncol );

			if ( def )
			{
				const auto team_label = ( team == 3 ) ? "CT" : "T";
				auto team_col = tokens::col_text_dim;
				team_col.a = static_cast< std::uint8_t >( 180.0f * fade_alpha );
				dl.text( card.x + 6.0f, card.y + 4.0f, team_label, team_col );
			}

			if ( hovered && input.mouse_clicked )
			{
				skins_ui.browsing_agent_team = team;
				request_page( skins_page::browser, 0 );
			}
		}

		static inline void draw_weapon_card( const xui::rect& card, const features::changer::econ_item_system::item_def* def, float fade_alpha )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& dl = xui::draw::current( );
			const auto& input = xui::ctx( ).input;

			const auto applied_it = skin_map( ).find( def->def_index );
			const auto is_skinned = ( applied_it != skin_map( ).end( ) );

			const auto pk = ( is_skinned && applied_it->second.paint_kit_id != 0 ) ? econ.find_paint_kit( applied_it->second.paint_kit_id ) : nullptr;
			const auto rarity = pk ? econ.combined_rarity( def->def_index, applied_it->second.paint_kit_id ) : 0;
			const auto rarity_col = k_rarity_colors[ std::clamp( rarity, 0, 7 ) ];

			const auto image_h = std::floor( card.h * k_image_h_ratio );

			const auto hovered = !xui::ctx( ).overlay_blocking( ) && input.in_rect( card );
			const auto hover_anim = xui::anim::lerp( xui::fnv1a( "wcard" ) + static_cast< std::uintptr_t >( def->def_index ), hovered ? 1.0f : 0.0f, 14.0f );

			auto card_bg = tokens::col_card;
			card_bg = xui::lerp( card_bg, xui::lighten( card_bg, 1.4f ), hover_anim * 0.5f );
			card_bg.a = static_cast< std::uint8_t >( card_bg.a * fade_alpha );
			dl.rect_filled( card.x, card.y, card.w, card.h, card_bg, xdraw::corner_radius{ tokens::btn_rounding } );

			if ( is_skinned )
			{
				if ( pk )
				{
					auto bcol = rarity_col;
					bcol.a = static_cast< std::uint8_t >( ( 100.0f + 80.0f * hover_anim ) * fade_alpha );
					dl.rect( card.x, card.y, card.w, card.h, bcol, xdraw::corner_radius{ tokens::btn_rounding }, 1.0f );
				}
				else
				{
					auto bcol = tokens::col_accent;
					bcol.a = static_cast< std::uint8_t >( bcol.a * fade_alpha );
					dl.rect( card.x, card.y, card.w, card.h, bcol, xdraw::corner_radius{ tokens::btn_rounding }, 1.0f );
				}
			}

			const auto img = ( is_skinned && pk ) ? econ.get_skin_image( def->def_index, applied_it->second.paint_kit_id ) : econ.get_skin_image( def->image_inventory );
			if ( img )
			{
				const auto target_h = image_h - 12.0f;
				const auto aspect = static_cast< float >( img->width ) / static_cast< float >( img->height );
				auto iw = target_h * aspect;
				auto ih = target_h;

				if ( iw > card.w - 12.0f )
				{
					iw = card.w - 12.0f;
					ih = iw / aspect;
				}

				const auto ix = std::floor( card.x + ( card.w - iw ) * 0.5f );
				const auto iy = std::floor( card.y + ( image_h - ih ) * 0.5f );
				const auto tint = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				dl.image( ix, iy, iw, ih, img->srv.Get( ), tint );
			}
			else if ( def->category == features::changer::econ_item_system::item_category::glove && !img )
			{
				for ( const auto& skin : econ.skins( ) )
				{
					if ( skin.def_index != def->def_index )
					{
						continue;
					}

					const auto fallback_img = econ.get_skin_image( def->def_index, skin.paint_kit_id );
					if ( fallback_img )
					{
						const auto target_h = image_h - 12.0f;
						const auto aspect = static_cast< float >( fallback_img->width ) / static_cast< float >( fallback_img->height );
						auto iw = target_h * aspect;
						auto ih = target_h;

						if ( iw > card.w - 12.0f )
						{
							iw = card.w - 12.0f;
							ih = iw / aspect;
						}

						const auto ix = std::floor( card.x + ( card.w - iw ) * 0.5f );
						const auto iy = std::floor( card.y + ( image_h - ih ) * 0.5f );
						const auto tint = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 150.0f * fade_alpha ) };

						dl.image( ix, iy, iw, ih, fallback_img->srv.Get( ), tint );
						break;
					}
				}
			}

			if ( pk )
			{
				auto bar = rarity_col;
				bar.a = static_cast< std::uint8_t >( bar.a * fade_alpha );
				dl.rect_filled( card.x + 6.0f, card.y + image_h, card.w - 12.0f, k_rarity_bar_h, bar );
			}

			const auto name_y = card.y + image_h + k_rarity_bar_h + 4.0f;

			if ( pk )
			{
				auto skin_col = rarity_col;
				skin_col.a = static_cast< std::uint8_t >( 200.0f * fade_alpha );

				const auto skin_trunc = xui::truncate( pk->localized_name, card.w - 12.0f );
				const auto [sw, sh] = xdraw::measure_text( skin_trunc );
				dl.text( std::floor( card.x + ( card.w - sw ) * 0.5f ), std::floor( name_y ), skin_trunc, skin_col );
			}
			else
			{
				auto ncol = xui::lerp( tokens::col_text_dim, tokens::col_text, hover_anim );
				ncol.a = static_cast< std::uint8_t >( ncol.a * fade_alpha );

				const auto ntrunc = xui::truncate( def->localized_name, card.w - 12.0f );
				const auto [nw2, nh2] = xdraw::measure_text( ntrunc );
				dl.text( std::floor( card.x + ( card.w - nw2 ) * 0.5f ), std::floor( name_y ), ntrunc, ncol );
			}

			if ( is_skinned && !pk )
			{
				constexpr auto badge{ 14.0f };
				const auto bx = card.right( ) - badge - 4.0f;
				const auto by = card.y + 4.0f;

				auto badge_bg = tokens::col_accent;
				badge_bg.a = static_cast< std::uint8_t >( badge_bg.a * fade_alpha );
				dl.rect_filled( bx, by, badge, badge, badge_bg, xdraw::corner_radius{ badge * 0.5f } );

				const auto cx = bx + badge * 0.5f;
				const auto cy = by + badge * 0.5f;
				const auto check = xdraw::color{ tokens::col_dark.r, tokens::col_dark.g, tokens::col_dark.b, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				const std::array<float, 6> pts
				{
					cx - badge * 0.20f, cy,
					cx - badge * 0.05f, cy + badge * 0.18f,
					cx + badge * 0.25f, cy - badge * 0.18f
				};

				dl.polyline( pts, check, false, 1.5f );
			}

			if ( !hovered )
			{
				return;
			}

			if ( input.mouse_clicked )
			{
				if ( def->category == features::changer::econ_item_system::item_category::agent ||
				     def->category == features::changer::econ_item_system::item_category::music_kit ||
				     def->category == features::changer::econ_item_system::item_category::medal )
				{
					if ( is_skinned )
					{
						skin_map( ).erase( def->def_index );
					}
					else
					{
						if ( def->category == features::changer::econ_item_system::item_category::agent )
						{
							for ( const auto* a : econ.agents( ) )
								skin_map( ).erase( a->def_index );
						}
						else if ( def->category == features::changer::econ_item_system::item_category::music_kit )
						{
							for ( const auto* m : econ.music_kits( ) )
								skin_map( ).erase( m->def_index );
						}
						else if ( def->category == features::changer::econ_item_system::item_category::medal )
						{
							for ( const auto* m : econ.medals( ) )
								skin_map( ).erase( m->def_index );
						}

						auto& a = skin_map( )[ def->def_index ];
						a.paint_kit_id = 0;
						a.wear = 0.0f;
						a.seed = 0;
						a.stattrak = false;
					}

					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}
				else
				{
					open_skin_popup( def->def_index, 0 );
				}

				return;
			}

			if ( input.rmb_clicked )
			{
				open_skin_popup( def->def_index, 1 );
				return;
			}
		}

		static inline void draw_agent_tile( const xui::rect& card, const features::changer::econ_item_system::item_def* def, bool is_equipped, float fade_alpha )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& dl = xui::draw::current( );
			const auto& input = xui::ctx( ).input;

			const auto image_h = std::floor( card.h * k_image_h_ratio );

			const auto hovered = !xui::ctx( ).overlay_blocking( ) && input.in_rect( card );
			const auto hover_anim = xui::anim::lerp( xui::fnv1a( "atile" ) + static_cast< std::uintptr_t >( def->def_index ), hovered ? 1.0f : 0.0f, 14.0f );

			auto card_bg = tokens::col_card;
			card_bg = xui::lerp( card_bg, xui::lighten( card_bg, 1.4f ), hover_anim * 0.5f );
			card_bg.a = static_cast< std::uint8_t >( card_bg.a * fade_alpha );
			dl.rect_filled( card.x, card.y, card.w, card.h, card_bg, xdraw::corner_radius{ tokens::btn_rounding } );

			if ( is_equipped )
			{
				auto bcol = tokens::col_accent;
				bcol.a = static_cast< std::uint8_t >( bcol.a * fade_alpha );
				dl.rect( card.x, card.y, card.w, card.h, bcol, xdraw::corner_radius{ tokens::btn_rounding }, 1.5f );
			}

			const auto img = econ.get_skin_image( def->image_inventory );
			if ( img )
			{
				const auto target_h = image_h - 12.0f;
				const auto aspect = static_cast< float >( img->width ) / static_cast< float >( img->height );
				auto iw = target_h * aspect;
				auto ih = target_h;

				if ( iw > card.w - 12.0f )
				{
					iw = card.w - 12.0f;
					ih = iw / aspect;
				}

				const auto ix = std::floor( card.x + ( card.w - iw ) * 0.5f );
				const auto iy = std::floor( card.y + ( image_h - ih ) * 0.5f );
				const auto tint = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				dl.image( ix, iy, iw, ih, img->srv.Get( ), tint );
			}

			const auto name_y = card.y + image_h + k_rarity_bar_h + 4.0f;

			auto ncol = xui::lerp( tokens::col_text_dim, tokens::col_text, hover_anim );
			ncol.a = static_cast< std::uint8_t >( ncol.a * fade_alpha );

			const auto ntrunc = xui::truncate( def->localized_name, card.w - 12.0f );
			const auto [nw, nh] = xdraw::measure_text( ntrunc );
			dl.text( std::floor( card.x + ( card.w - nw ) * 0.5f ), std::floor( name_y ), ntrunc, ncol );

			if ( is_equipped )
			{
				constexpr auto badge{ 14.0f };
				const auto bx = card.right( ) - badge - 4.0f;
				const auto by = card.y + 4.0f;

				auto badge_bg = tokens::col_accent;
				badge_bg.a = static_cast< std::uint8_t >( badge_bg.a * fade_alpha );
				dl.rect_filled( bx, by, badge, badge, badge_bg, xdraw::corner_radius{ badge * 0.5f } );

				const auto cx = bx + badge * 0.5f;
				const auto cy = by + badge * 0.5f;
				const auto check = xdraw::color{ tokens::col_dark.r, tokens::col_dark.g, tokens::col_dark.b, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				const std::array<float, 6> pts
				{
					cx - badge * 0.20f, cy,
					cx - badge * 0.05f, cy + badge * 0.18f,
					cx + badge * 0.25f, cy - badge * 0.18f
				};

				dl.polyline( pts, check, false, 1.5f );
			}

			if ( hovered && input.mouse_clicked )
			{
				auto& target = ( skins_ui.browsing_agent_team == 3 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def;

				if ( is_equipped )
				{
					target = 0;
				}
				else
				{
					target = def->def_index;
				}

				features::changer::inventory_changer::get( ).apply_or_request_update( );
				request_page( skins_page::grid );
			}
		}

		static inline void draw_skin_tile( const xui::rect& card, const features::changer::econ_item_system::paint_kit* pk, const features::changer::econ_item_system::item_def* weapon, int current_kit_id, float fade_alpha )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& dl = xui::draw::current( );
			const auto& input = xui::ctx( ).input;

			const auto rarity = weapon ? econ.combined_rarity( weapon->def_index, pk->id ) : pk->rarity;
			const auto rarity_col = k_rarity_colors[ std::clamp( rarity, 0, 7 ) ];

			const auto image_h = std::floor( card.h * k_image_h_ratio );

			const auto is_equipped = ( pk->id == current_kit_id );
			const auto hovered = !xui::ctx( ).overlay_blocking( ) && input.in_rect( card );
			const auto hover_anim = xui::anim::lerp( xui::fnv1a( "scard" ) + static_cast< std::uintptr_t >( pk->id ), hovered ? 1.0f : 0.0f, 14.0f );

			auto card_bg = tokens::col_card;
			card_bg = xui::lerp( card_bg, xui::lighten( card_bg, 1.4f ), hover_anim * 0.5f );
			card_bg.a = static_cast< std::uint8_t >( card_bg.a * fade_alpha );
			dl.rect_filled( card.x, card.y, card.w, card.h, card_bg, xdraw::corner_radius{ tokens::btn_rounding } );

			if ( is_equipped )
			{
				auto bcol = tokens::col_accent;
				bcol.a = static_cast< std::uint8_t >( bcol.a * fade_alpha );
				dl.rect( card.x, card.y, card.w, card.h, bcol, xdraw::corner_radius{ tokens::btn_rounding }, 1.5f );
			}

			const auto img = weapon ? econ.get_skin_image( weapon->def_index, pk->id ) : nullptr;
			if ( img )
			{
				const auto target_h = image_h - 12.0f;
				const auto aspect = static_cast< float >( img->width ) / static_cast< float >( img->height );
				auto iw = target_h * aspect;
				auto ih = target_h;

				if ( iw > card.w - 12.0f )
				{
					iw = card.w - 12.0f;
					ih = iw / aspect;
				}

				const auto ix = std::floor( card.x + ( card.w - iw ) * 0.5f );
				const auto iy = std::floor( card.y + ( image_h - ih ) * 0.5f );
				const auto tint = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				dl.image( ix, iy, iw, ih, img->srv.Get( ), tint );
			}
			else
			{
				auto ph_col = xui::darken( tokens::col_card, 0.7f );
				ph_col.a = static_cast< std::uint8_t >( 100.0f * fade_alpha );
				dl.rect_filled( card.x + 6.0f, card.y + 6.0f, card.w - 12.0f, image_h - 12.0f, ph_col, xdraw::corner_radius{ 4.0f } );
			}

			auto bar = rarity_col;
			bar.a = static_cast< std::uint8_t >( bar.a * fade_alpha );
			dl.rect_filled( card.x + 6.0f, card.y + image_h, card.w - 12.0f, k_rarity_bar_h, bar );

			auto name_col = xui::lerp( tokens::col_text_dim, tokens::col_text, hover_anim );
			name_col.a = static_cast< std::uint8_t >( name_col.a * fade_alpha );

			const auto name_trunc = xui::truncate( pk->localized_name, card.w - 12.0f );
			const auto [nw, nh] = xdraw::measure_text( name_trunc );
			const auto name_y = card.y + image_h + k_rarity_bar_h + 4.0f;
			dl.text( std::floor( card.x + ( card.w - nw ) * 0.5f ), std::floor( name_y ), name_trunc, name_col );

			if ( is_equipped )
			{
				constexpr auto badge{ 14.0f };
				const auto bx = card.right( ) - badge - 4.0f;
				const auto by = card.y + 4.0f;

				auto badge_bg = tokens::col_accent;
				badge_bg.a = static_cast< std::uint8_t >( badge_bg.a * fade_alpha );
				dl.rect_filled( bx, by, badge, badge, badge_bg, xdraw::corner_radius{ badge * 0.5f } );

				const auto cx = bx + badge * 0.5f;
				const auto cy = by + badge * 0.5f;
				const auto check = xdraw::color{ tokens::col_dark.r, tokens::col_dark.g, tokens::col_dark.b, static_cast< std::uint8_t >( 255.0f * fade_alpha ) };

				const std::array<float, 6> pts
				{
					cx - badge * 0.20f, cy,
					cx - badge * 0.05f, cy + badge * 0.18f,
					cx + badge * 0.25f, cy - badge * 0.18f
				};

				dl.polyline( pts, check, false, 1.5f );
			}

			if ( hovered && input.mouse_clicked )
			{
				if ( is_equipped )
				{
					const auto browsing_def = econ.find_def( skins_ui.browsing_def );
					if ( !browsing_def || browsing_def->category != features::changer::econ_item_system::item_category::agent )
					{
						return;
					}

					skin_map( ).erase( skins_ui.browsing_def );
					request_page( skins_page::grid );
					return;
				}
				else
				{
					const auto browsing_def = econ.find_def( skins_ui.browsing_def );
					if ( browsing_def )
					{
						if ( browsing_def->category == features::changer::econ_item_system::item_category::knife )
						{
							for ( const auto* k : econ.knives( ) )
							{
								skin_map( ).erase( k->def_index );
							}
						}
						else if ( browsing_def->category == features::changer::econ_item_system::item_category::glove )
						{
							for ( const auto* g : econ.gloves( ) )
							{
								skin_map( ).erase( g->def_index );
							}
						}
					}

					auto& a = skin_map( )[ skins_ui.browsing_def ];
					a.paint_kit_id = pk->id;
					a.wear = 0.01f;
					a.seed = 0;
					a.stattrak = false;

					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}

				request_page( skins_page::grid );
			}

			if ( hovered && input.rmb_clicked )
			{
				const auto browsing_def = econ.find_def( skins_ui.browsing_def );
				if ( browsing_def )
				{
					if ( browsing_def->category == features::changer::econ_item_system::item_category::knife )
					{
						for ( const auto* k : econ.knives( ) )
						{
							skin_map( ).erase( k->def_index );
						}
					}
					else if ( browsing_def->category == features::changer::econ_item_system::item_category::glove )
					{
						for ( const auto* g : econ.gloves( ) )
						{
							skin_map( ).erase( g->def_index );
						}
					}
				}

				auto& a = skin_map( )[ skins_ui.browsing_def ];
				a.paint_kit_id = pk->id;
				features::changer::inventory_changer::get( ).apply_or_request_update( );

				open_skin_popup( skins_ui.browsing_def, 1 );
				return;
			}
		}

						static inline void draw_skin_popup( float wx, float wy, float ww, float wh, float fade_alpha )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& dl = xui::draw::current( );
			const auto& s = xui::ctx( ).style;
			const auto& input = xui::ctx( ).input;

			const auto def = econ.find_def( g_skin_popup.def_index );
			if ( !def )
			{
				g_skin_popup.open = false;
				return;
			}

			auto& skin = skin_map( )[ g_skin_popup.def_index ];
			const auto pk = ( skin.paint_kit_id > 0 ) ? econ.find_paint_kit( skin.paint_kit_id ) : nullptr;

			auto draw_card_bg = [&]( const xui::rect& r ) {
				dl.rect_filled( r.x, r.y, r.w, r.h, xdraw::color{ 21, 20, 33, static_cast< std::uint8_t >( 245 * fade_alpha ) }, xdraw::corner_radius{ 6.0f } );
				dl.rect( r.x, r.y, r.w, r.h, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 20 * fade_alpha ) }, xdraw::corner_radius{ 6.0f } );
			};

			const float pop_x = wx;
			const float pop_y = wy;
			const float pop_w = ww;
			const float pop_h = wh;
			const float pop_rounding = tokens::card_rounding;
			const auto pop_rect = xui::rect{ pop_x, pop_y, pop_w, pop_h };

			if ( GetAsyncKeyState( VK_ESCAPE ) & 1 )
			{
				g_skin_popup.open = false;
				g_skin_popup.options_open = false;
				g_skin_popup.stickers_open = false;
				g_skin_popup.charms_open = false;
				return;
			}

			dl.rect_filled( pop_x, pop_y, pop_w, pop_h, xdraw::color{ 10, 10, 12, static_cast< std::uint8_t >( 255 * fade_alpha ) }, xdraw::corner_radius{ pop_rounding } );
			dl.rect( pop_x, pop_y, pop_w, pop_h, xdraw::color{ 24, 24, 28, static_cast< std::uint8_t >( 255 * fade_alpha ) }, xdraw::corner_radius{ pop_rounding } );

			const float header_y = pop_y + 12.0f;
			const bool is_knife = ( def->category == features::changer::econ_item_system::item_category::knife );
			const bool is_glove = ( def->category == features::changer::econ_item_system::item_category::glove );
			const bool is_agent = ( def->category == features::changer::econ_item_system::item_category::agent );
			const bool is_music = ( def->category == features::changer::econ_item_system::item_category::music_kit );
			const bool is_medal = ( def->category == features::changer::econ_item_system::item_category::medal );
			const bool is_item_list = is_agent || is_music || is_medal;

			std::string full_title{};
			if ( is_knife ) full_title = "★ ";
			full_title += def->localized_name;
			if ( pk )
			{
				full_title += " | ";
				full_title += pk->localized_name;
			}

			std::string collection_str{};
			if ( pk )
			{
				const auto real_col = skin_collections::get_collection_name( pk->id );
				if ( real_col ) collection_str = real_col;
			}
			if ( collection_str.empty( ) )
			{
				if ( is_glove ) collection_str = "The Glove Collection";
				else if ( is_knife ) collection_str = "Standard Equipment";
				else if ( is_agent ) collection_str = "Custom Agents";
				else if ( is_music ) collection_str = "Music Kits";
				else if ( is_medal ) collection_str = "Collectibles & Medals";
				else collection_str = "Standard Issue";
			}

			const auto [tw, th] = xdraw::measure_text( full_title );
			const float text_x = ( is_item_list && is_agent )
				? pop_x + 16.0f
				: pop_x + ( pop_w - tw ) * 0.5f;
			dl.text( text_x, header_y + 4.0f, full_title, xdraw::color{ 244, 245, 249, static_cast< std::uint8_t >( 255 * fade_alpha ) } );

			const auto trash_rect = xui::rect{ pop_x + pop_w - 62.0f, pop_y + 16.0f, 22.0f, 22.0f };
			const bool trash_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( trash_rect );
			if ( trash_hov && input.mouse_clicked )
			{
				skin.paint_kit_id = 0;
				skin.wear = 0.01f;
				skin.seed = 0;
				skin.stattrak = false;
				skin.stattrak_value = 0;
				skin.nametag_enabled = false;
				skin.nametag.clear( );
				for ( auto& stk : skin.stickers ) stk = {};
				skin.keychain = {};
				features::changer::inventory_changer::get( ).apply_or_request_update( );
			}
			const auto t_col = trash_hov ? xdraw::color{ 255, 75, 75, 255 } : xdraw::color{ 180, 50, 50, 220 };
			const float tcx = trash_rect.x + trash_rect.w * 0.5f;
			const float tcy = trash_rect.y + trash_rect.h * 0.5f;
			dl.rect( tcx - 4.5f, tcy - 3.0f, 9.0f, 9.0f, t_col, xdraw::corner_radius{ 1.0f } );
			dl.line( tcx - 6.5f, tcy - 4.0f, tcx + 6.5f, tcy - 4.0f, t_col, 1.3f );
			dl.line( tcx - 2.5f, tcy - 5.5f, tcx + 2.5f, tcy - 5.5f, t_col, 1.3f );

			const auto close_rect = xui::rect{ pop_x + pop_w - 32.0f, pop_y + 16.0f, 22.0f, 22.0f };
			const bool close_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( close_rect );
			if ( close_hov && input.mouse_clicked )
			{
				g_skin_popup.open = false;
				g_skin_popup.options_open = false;
				g_skin_popup.stickers_open = false;
				g_skin_popup.charms_open = false;
				xui::ctx( ).input.mouse_clicked = false;
				xui::ctx( ).input.mouse_down = false;
				return;
			}
			const auto close_col = close_hov ? xdraw::color{ 244, 245, 249, 255 } : xdraw::color{ 140, 145, 160, 220 };
			const float ccx = close_rect.x + close_rect.w * 0.5f;
			const float ccy = close_rect.y + close_rect.h * 0.5f;
			dl.line( ccx - 4.5f, ccy - 4.5f, ccx + 4.5f, ccy + 4.5f, close_col, 1.4f );
			dl.line( ccx - 4.5f, ccy + 4.5f, ccx + 4.5f, ccy - 4.5f, close_col, 1.4f );

			const auto cur_rar = pk ? std::clamp( static_cast< int >( pk->rarity ), 0, 7 ) : ( def ? std::clamp( static_cast< int >( def->rarity ), 0, 7 ) : 0 );
			const auto rar_bar_col = k_rarity_colors[ cur_rar ];
			constexpr float agent_preview_w = 236.0f;
			const float rar_bar_w = ( is_item_list && is_agent ) ? agent_preview_w : 260.0f;
			const float rar_bar_x = ( is_item_list && is_agent ) ? ( pop_x + 16.0f ) : ( pop_x + ( pop_w - rar_bar_w ) * 0.5f );
			const float rar_bar_y = header_y + 28.0f;
			dl.rect_filled( rar_bar_x, rar_bar_y, rar_bar_w, 2.5f, rar_bar_col, xdraw::corner_radius{ 1.0f } );
			xdraw::get_glow( ).rect( rar_bar_x, rar_bar_y, rar_bar_w, 2.5f, rar_bar_col.alpha( static_cast< std::uint8_t >( 80.0f * fade_alpha ) ), xdraw::corner_radius{ 1.0f }, 2.0f );

			const float preview_y = rar_bar_y + 7.0f;
			const float preview_h = 154.0f;
			const auto prev_rect = xui::rect{ pop_x + 16.0f, preview_y, pop_w - 32.0f, preview_h };

			const bool agent_side_layout = is_item_list && is_agent;
			const auto agent_prev_rect = agent_side_layout
				? xui::rect{ pop_x + 16.0f, preview_y, agent_preview_w, pop_y + pop_h - preview_y - 12.0f }
				: prev_rect;

			static float s_weapon_pitch = 0.0f;
			static float s_weapon_yaw = 0.0f;
			static bool s_moving_toggle = true;
			static float s_idle_anim_t = 0.0f;

			static bool s_is_dragging_weapon = false;
			const bool prev_hov = input.in_rect( prev_rect );
			if ( prev_hov && input.mouse_clicked )
			{
				s_is_dragging_weapon = true;
			}
			if ( !input.mouse_down )
			{
				s_is_dragging_weapon = false;
			}
			if ( s_is_dragging_weapon )
			{
				s_weapon_yaw += input.mouse_delta_x( ) * 0.6f;
				s_weapon_pitch += input.mouse_delta_y( ) * 0.6f;
				systems::g_weapon_preview.set_rotation( s_weapon_pitch, s_weapon_yaw );
			}
			if ( s_moving_toggle )
			{
				s_idle_anim_t += xdraw::delta_time( ) * 1.8f;
				if ( s_idle_anim_t > 6.28318f ) s_idle_anim_t -= 6.28318f;
			}

			if ( !is_agent && !is_item_list )
			{
				std::vector<int> stk_kits;
				int ch_kit = 0;
				if ( const auto applied_it = skin_map( ).find( def->def_index ); applied_it != skin_map( ).end( ) )
				{
					for ( const auto& st : applied_it->second.stickers )
					{
						stk_kits.push_back( ( st.enabled && st.kit > 0 ) ? st.kit : 0 );
					}
					if ( applied_it->second.keychain.enabled )
					{
						ch_kit = applied_it->second.keychain.id;
					}
				}
				systems::g_weapon_preview.inspect_weapon( def->def_index, pk ? pk->id : 0, stk_kits, ch_kit );
			}

			bool drew_preview = false;
			if ( is_agent )
			{
				auto* p_tex = systems::g_agent_preview.get_texture( );
				if ( !p_tex )
					p_tex = systems::g_model_preview.get_texture( );
				if ( p_tex )
				{
					const float render_sz = agent_prev_rect.h - 12.0f;
					const float card_aspect = 0.60f;
					const float u_span = card_aspect;
					const float u0 = 0.5f - u_span * 0.5f;
					const float u1 = 0.5f + u_span * 0.5f;
					const float rx = agent_prev_rect.x + ( agent_prev_rect.w - render_sz * card_aspect ) * 0.5f;
					const float ry = agent_prev_rect.y + 6.0f;
					dl.image_uv( rx, ry, render_sz * card_aspect, render_sz, p_tex, u0, 0.0f, u1, 1.0f, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
					drew_preview = true;
				}
			}
			else if ( !is_agent && !is_item_list && systems::g_weapon_preview.has_texture( ) )
			{
				auto* w_tex = systems::g_weapon_preview.get_texture( );
				if ( w_tex )
				{
					const float idle_offset_y = s_moving_toggle ? ( std::sin( s_idle_anim_t ) * 3.5f ) : 0.0f;
					const float u0 = 0.02f, u1 = 0.98f;
					const float v0 = 0.22f, v1 = 0.78f;
					const float uv_aspect = ( u1 - u0 ) / ( v1 - v0 );
					const float draw_h = prev_rect.h - 16.0f;
					const float draw_w = draw_h * uv_aspect;
					const float draw_x = prev_rect.x + ( prev_rect.w - draw_w ) * 0.5f;
					const float draw_y = prev_rect.y + 8.0f + idle_offset_y;
					dl.image_uv( draw_x, draw_y, draw_w, draw_h, w_tex, u0, v0, u1, v1, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
					drew_preview = true;
				}
			}

			if ( !drew_preview )
			{
				const auto& draw_rect = is_agent ? agent_prev_rect : prev_rect;
				const auto* skin_img = pk ? econ.get_skin_image( def->def_index, pk->id ) : econ.get_skin_image( def->def_index, 0 );
				if ( !skin_img || !skin_img->srv )
				{
					skin_img = econ.get_skin_image( def->image_inventory );
				}
				if ( !skin_img || !skin_img->srv )
				{
					if ( is_glove )
					{
						for ( const auto& s : econ.skins( ) )
						{
							if ( s.def_index == def->def_index )
							{
								skin_img = econ.get_skin_image( def->def_index, s.paint_kit_id );
								if ( skin_img && skin_img->srv )
									break;
							}
						}
					}
					else if ( !is_item_list && !econ.paint_kits( ).empty( ) )
					{
						skin_img = econ.get_skin_image( def->def_index, econ.paint_kits( )[ 0 ].id );
					}
				}
				if ( skin_img && skin_img->srv )
				{
					const float target_h = ( is_agent ? draw_rect.h : preview_h ) - 20.0f;
					const float target_w = target_h * ( static_cast< float >( skin_img->width ) / std::max( 1.0f, static_cast< float >( skin_img->height ) ) );
					const float img_w = std::min( target_w, draw_rect.w - 40.0f );
					const float img_h = img_w * ( static_cast< float >( skin_img->height ) / std::max( 1.0f, static_cast< float >( skin_img->width ) ) );

					const float idle_offset_y = s_moving_toggle ? ( std::sin( s_idle_anim_t ) * 3.5f ) : 0.0f;
					const float img_x = std::floor( draw_rect.x + ( draw_rect.w - img_w ) * 0.5f + s_weapon_yaw * 0.2f );
					const float img_y = std::floor( draw_rect.y + ( draw_rect.h - img_h ) * 0.5f + idle_offset_y + s_weapon_pitch * 0.2f );

					dl.image( img_x, img_y, img_w, img_h, skin_img->srv.Get( ), xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
				}
			}

			const bool agent_tool_shift = is_item_list && is_agent;
			const float tool_y = agent_tool_shift ? ( header_y + 4.0f ) : ( preview_y + preview_h - 16.0f );

			const auto chk_tool_r = agent_tool_shift
				? xui::rect{ trash_rect.x - 30.0f, tool_y, 22.0f, 22.0f }
				: xui::rect{ pop_x + 16.0f + 56.0f, tool_y - 8.0f, 22.0f, 22.0f };
			const auto tune_r = agent_tool_shift
				? xui::rect{ chk_tool_r.x - 28.0f, tool_y, 22.0f, 22.0f }
				: xui::rect{ pop_x + 16.0f + 28.0f, tool_y - 8.0f, 22.0f, 22.0f };
			const auto gear_tool_r = agent_tool_shift
				? xui::rect{ tune_r.x - 28.0f, tool_y, 22.0f, 22.0f }
				: xui::rect{ pop_x + 16.0f, tool_y - 8.0f, 22.0f, 22.0f };

			const bool gear_tool_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( gear_tool_r );
			if ( gear_tool_hov && input.mouse_clicked )
			{
				g_skin_popup.options_open = !g_skin_popup.options_open;
			}
			auto* s_opt_icon = skin_assets::get_settings_icon_texture( );
			if ( s_opt_icon )
			{
				dl.image( gear_tool_r.x, gear_tool_r.y, gear_tool_r.w, gear_tool_r.h, s_opt_icon, gear_tool_hov ? xdraw::color{ 220, 225, 255, 255 } : ( g_skin_popup.options_open ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 170, 175, 210, 220 } ) );
			}
			else
			{
				const auto gear_tool_col = g_skin_popup.options_open ? tokens::col_accent : ( gear_tool_hov ? xdraw::color{ 244, 245, 249, 255 } : xdraw::color{ 130, 134, 145, 220 } );
				const float gcx = gear_tool_r.x + 11.0f, gcy = gear_tool_r.y + 11.0f;
				dl.circle( gcx, gcy, 6.0f, gear_tool_col, 1.4f );
				dl.circle_filled( gcx, gcy, 2.5f, gear_tool_col );
			}

			auto* f_opt_icon = skin_assets::get_folder_icon_texture( );
			if ( f_opt_icon )
			{
				dl.image( tune_r.x, tune_r.y, tune_r.w, tune_r.h, f_opt_icon, input.in_rect( tune_r ) ? xdraw::color{ 220, 225, 255, 255 } : xdraw::color{ 170, 175, 210, 220 } );
			}

			const bool chk_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( chk_tool_r );
			if ( chk_hov && input.mouse_clicked )
			{
				features::changer::inventory_changer::get( ).apply_or_request_update( );
			}
			const auto chk_col = chk_hov ? tokens::col_accent : xdraw::color{ 130, 134, 145, 220 };
			const float chk_cx = chk_tool_r.x + chk_tool_r.w * 0.5f, chk_cy = chk_tool_r.y + chk_tool_r.h * 0.5f;
			dl.line( chk_cx - 4.5f, chk_cy, chk_cx - 1.0f, chk_cy + 3.5f, chk_col, 1.5f );
			dl.line( chk_cx - 1.0f, chk_cy + 3.5f, chk_cx + 4.5f, chk_cy - 3.5f, chk_col, 1.5f );

			if ( !is_agent && !is_knife && !is_glove )
			{
				constexpr float stk_circle_r = 10.0f;
				constexpr float stk_step = 24.0f;
				const float stk_start_x = pop_x + pop_w - 18.0f - 5 * stk_step;

				const float plus_cx = stk_start_x - 14.0f;
				const float plus_cy = tool_y + 3.0f;
				const auto plus_rect = xui::rect{ plus_cx - stk_circle_r, plus_cy - stk_circle_r, stk_circle_r * 2.0f, stk_circle_r * 2.0f };
				const bool plus_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( plus_rect );
				if ( plus_hov && input.mouse_clicked )
				{
					g_skin_popup.stickers_open = !g_skin_popup.stickers_open;
					g_skin_popup.charms_open = false;
				}
				dl.circle_filled( plus_cx, plus_cy, stk_circle_r, plus_hov ? xdraw::color{ 36, 40, 52, 255 } : xdraw::color{ 22, 24, 30, 255 } );
				dl.circle( plus_cx, plus_cy, stk_circle_r, xdraw::color{ 48, 52, 66, 180 }, 1.0f );
				dl.line( plus_cx - 4.0f, plus_cy, plus_cx + 4.0f, plus_cy, xdraw::color{ 175, 180, 195, 255 }, 1.3f );
				dl.line( plus_cx, plus_cy - 4.0f, plus_cx, plus_cy + 4.0f, xdraw::color{ 175, 180, 195, 255 }, 1.3f );

				for ( int sl = 0; sl < 5; ++sl )
				{
					const float scx = stk_start_x + sl * stk_step + stk_circle_r;
					const float scy = plus_cy;
					const auto sl_rect = xui::rect{ scx - stk_circle_r, scy - stk_circle_r, stk_circle_r * 2.0f, stk_circle_r * 2.0f };
					const bool sl_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( sl_rect );
					if ( sl_hov && input.mouse_clicked )
					{
						g_skin_popup.sticker_slot = sl;
						g_skin_popup.stickers_open = true;
						g_skin_popup.charms_open = false;
					}
					if ( sl_hov && input.rmb_clicked )
					{
						skin.stickers[ sl ] = {};
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.rmb_clicked = false;
					}

					const bool has_real_sticker = ( sl < 5 && skin.stickers[ sl ].enabled && skin.stickers[ sl ].kit > 0 );
					if ( has_real_sticker )
					{
						dl.circle_filled( scx, scy, stk_circle_r, xdraw::color{ 28, 30, 42, 255 } );
						dl.circle( scx, scy, stk_circle_r, tokens::col_accent, 1.2f );

						const auto* st_kit = econ.find_sticker_kit( skin.stickers[ sl ].kit );
						std::string stk_path = ( st_kit && !st_kit->material.empty( ) ) ? st_kit->material : "";
						if ( !stk_path.empty( ) && !stk_path.starts_with( "econ/" ) )
						{
							if ( stk_path.starts_with( "stickers/" ) ) stk_path = "econ/" + stk_path;
							else stk_path = "econ/stickers/" + stk_path;
						}
						const auto simg = !stk_path.empty( ) ? econ.get_skin_image( stk_path ) : nullptr;
						ID3D11ShaderResourceView* stk_srv = ( simg && simg->srv ) ? simg->srv.Get( ) : nullptr;
						if ( stk_srv )
						{
							dl.image( scx - stk_circle_r + 2.0f, scy - stk_circle_r + 2.0f, ( stk_circle_r - 2.0f ) * 2.0f, ( stk_circle_r - 2.0f ) * 2.0f, stk_srv, xdraw::color{ 255, 255, 255, 255 } );
						}
					}
					else
					{
						dl.circle_filled( scx, scy, stk_circle_r, sl_hov ? xdraw::color{ 34, 38, 50, 255 } : xdraw::color{ 20, 22, 28, 255 } );
						dl.circle( scx, scy, stk_circle_r, xdraw::color{ 42, 45, 58, 180 }, 1.0f );
					}
				}
			}

			const float body_y = preview_y + preview_h + 8.0f;
			const float body_h = pop_y + pop_h - body_y - 10.0f;

			const float bar_x = ( is_item_list && is_agent ) ? ( pop_x + agent_preview_w + 28.0f ) : ( pop_x + 16.0f );
			const float bar_y = ( is_item_list && is_agent ) ? ( pop_y + 46.0f ) : body_y;
			const float bar_h = 26.0f;

			const float wep_btn_w = is_item_list ? 120.0f : 96.0f;
			const auto wep_rect = xui::rect{ bar_x, bar_y, wep_btn_w, bar_h };
			const bool wep_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( wep_rect );
			if ( wep_hov && input.mouse_clicked )
			{
				g_skin_popup.weapon_dropdown = !g_skin_popup.weapon_dropdown;
				g_skin_popup.rarity_dropdown = false;
				g_skin_popup.collection_dropdown = false;
			}
			auto wep_bg = wep_hov ? xdraw::color{ 24, 24, 28, 255 } : xdraw::color{ 16, 16, 18, 255 };
			wep_bg.a = static_cast< std::uint8_t >( wep_bg.a * fade_alpha );
			dl.rect_filled( wep_rect.x, wep_rect.y, wep_rect.w, wep_rect.h, wep_bg, xdraw::corner_radius{ 4.0f } );
			dl.rect( wep_rect.x, wep_rect.y, wep_rect.w, wep_rect.h, xdraw::color{ 34, 34, 40, static_cast< std::uint8_t >( 220 * fade_alpha ) }, xdraw::corner_radius{ 4.0f } );

			std::string wep_disp = def->localized_name;
			if ( wep_disp.length( ) > 14 ) wep_disp = wep_disp.substr( 0, 13 ) + "..";
			wep_disp += " ⌵";
			const auto [wep_w, wep_h] = xdraw::measure_text( wep_disp );
			dl.text( wep_rect.x + ( wep_rect.w - wep_w ) * 0.5f, wep_rect.y + ( wep_rect.h - wep_h ) * 0.5f, wep_disp, xdraw::color{ 200, 205, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );

			float col_btn_w = 0.0f;
			float col_x = wep_rect.right( );
			bool col_hov = false;
			if ( !is_item_list )
			{
				col_btn_w = 110.0f;
				col_x = wep_rect.right( ) + 8.0f;
				const auto col_rect = xui::rect{ col_x, bar_y, col_btn_w, bar_h };
				col_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( col_rect );
				if ( col_hov && input.mouse_clicked )
				{
					g_skin_popup.collection_dropdown = !g_skin_popup.collection_dropdown;
					g_skin_popup.weapon_dropdown = false;
					g_skin_popup.rarity_dropdown = false;
				}
				auto col_bg = col_hov ? xdraw::color{ 24, 24, 28, 255 } : xdraw::color{ 16, 16, 18, 255 };
				col_bg.a = static_cast< std::uint8_t >( col_bg.a * fade_alpha );
				dl.rect_filled( col_rect.x, col_rect.y, col_rect.w, col_rect.h, col_bg, xdraw::corner_radius{ 4.0f } );
				dl.rect( col_rect.x, col_rect.y, col_rect.w, col_rect.h, xdraw::color{ 34, 34, 40, static_cast< std::uint8_t >( 220 * fade_alpha ) }, xdraw::corner_radius{ 4.0f } );

				std::string col_disp = g_skin_popup.collection_filter_name.empty( ) ? "Collection" : g_skin_popup.collection_filter_name;
				if ( col_disp.length( ) > 14 ) col_disp = col_disp.substr( 0, 13 ) + "..";
				col_disp += " ⌵";
				const auto [cw, ch] = xdraw::measure_text( col_disp );
				dl.text( col_rect.x + ( col_rect.w - cw ) * 0.5f, col_rect.y + ( col_rect.h - ch ) * 0.5f, col_disp, xdraw::color{ 200, 205, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );
			}

			const float rarity_btn_w = 80.0f;
			const float rar_x = ( !is_item_list ? ( col_x + col_btn_w ) : wep_rect.right( ) ) + 8.0f;
			const char* rarity_names[ 8 ] = { "Rarity ⌵", "Common", "Industrial", "Mil-Spec", "Restricted", "Classified", "Covert", "Special" };
			const char* cur_rarity_str = rarity_names[ std::clamp( g_skin_popup.rarity_filter, 0, 7 ) ];

			const auto rar_rect = xui::rect{ rar_x, bar_y, rarity_btn_w, bar_h };
			const bool rar_hov = !xui::ctx( ).overlay_blocking( ) && input.in_rect( rar_rect );
			if ( rar_hov && input.mouse_clicked )
			{
				g_skin_popup.rarity_dropdown = !g_skin_popup.rarity_dropdown;
				g_skin_popup.weapon_dropdown = false;
				g_skin_popup.collection_dropdown = false;
			}

			auto rar_bg = rar_hov ? xdraw::color{ 24, 24, 28, 255 } : xdraw::color{ 16, 16, 18, 255 };
			rar_bg.a = static_cast< std::uint8_t >( rar_bg.a * fade_alpha );
			dl.rect_filled( rar_rect.x, rar_rect.y, rar_rect.w, rar_rect.h, rar_bg, xdraw::corner_radius{ 4.0f } );
			dl.rect( rar_rect.x, rar_rect.y, rar_rect.w, rar_rect.h, xdraw::color{ 34, 34, 40, static_cast< std::uint8_t >( 220 * fade_alpha ) }, xdraw::corner_radius{ 4.0f } );

			const auto [rw, rh] = xdraw::measure_text( cur_rarity_str );
			dl.text( rar_rect.x + ( rar_rect.w - rw ) * 0.5f, rar_rect.y + ( rar_rect.h - rh ) * 0.5f, cur_rarity_str, xdraw::color{ 200, 205, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );

			const float search_x = rar_rect.right( ) + 8.0f;
			const float search_w = pop_x + pop_w - 16.0f - search_x;
			xui::layout::set_cursor( search_x - wx, bar_y - wy );
			xui::text_input( "##popup_skin_search", g_skin_popup.search_buf, 64, "Search...", search_w );

			const float grid_y = bar_y + bar_h + 8.0f;
			const float grid_h = pop_y + pop_h - grid_y - 8.0f;
			auto grid_rect = xui::rect{ pop_x + 14.0f, grid_y, pop_w - 28.0f, grid_h };
			if ( agent_side_layout )
			{
				grid_rect.x = bar_x;
				grid_rect.w = pop_x + pop_w - 16.0f - bar_x;
			}

			std::vector<const features::changer::econ_item_system::item_def*> custom_defs;
			std::vector<const features::changer::econ_item_system::paint_kit*> kits;

			std::string search_lower = g_skin_popup.search_buf;
			for ( auto& c : search_lower ) c = static_cast< char >( std::tolower( c ) );

			std::unordered_set<int> valid_kits;
			if ( !is_item_list )
			{
				for ( const auto& s_entry : econ.skins( ) )
				{
					if ( s_entry.def_index == g_skin_popup.def_index )
					{
						valid_kits.insert( s_entry.paint_kit_id );
					}
				}
			}
			const bool filter_by_valid = !valid_kits.empty( );

			if ( is_item_list )
			{
				const auto& source_list = is_agent ? econ.agents( ) : ( is_music ? econ.music_kits( ) : econ.medals( ) );
				custom_defs.reserve( source_list.size( ) );

				std::unordered_set<std::string> seen_models;

				for ( const auto* item : source_list )
				{
					if ( g_skin_popup.rarity_filter > 0 && item->rarity != g_skin_popup.rarity_filter )
						continue;

					if ( is_agent )
					{
						if ( item->rarity < 3 || item->def_index < 4600 || item->def_index == 5036 || item->def_index == 5038 )
							continue;
						if ( item->model_player.empty( ) ||
						     item->name.find( "_map_based" ) != std::string::npos ||
						     item->name == "customplayer_ct" || item->name == "customplayer_t" ||
						     item->name.starts_with( "customplayer_ct_" ) || item->name.starts_with( "customplayer_t_" ) ||
						     item->localized_name.empty( ) || item->localized_name.starts_with( "#" ) )
						{
							continue;
						}

						std::string loc_low = item->localized_name;
						for ( auto& c : loc_low ) c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
						if ( loc_low.find( "стандартн" ) != std::string::npos || loc_low.find( "default" ) != std::string::npos )
							continue;

						const bool is_ct_model = ( item->model_player.find( "ctm_" ) != std::string::npos ) ||
						                         ( item->model_player.find( "ctf_" ) != std::string::npos ) ||
						                         ( item->name.find( "_ct_" ) != std::string::npos ) ||
						                         ( item->name.starts_with( "customplayer_ct" ) );

						if ( current_side == 0 && !is_ct_model )
							continue;
						if ( current_side == 1 && is_ct_model )
							continue;

						if ( !seen_models.insert( item->name ).second )
							continue;
					}

					if ( !search_lower.empty( ) )
					{
						std::string n = item->localized_name;
						for ( auto& c : n ) c = static_cast< char >( std::tolower( c ) );
						if ( n.find( search_lower ) == std::string::npos )
							continue;
					}

					custom_defs.push_back( item );
				}
			}
			else
			{
				kits.reserve( filter_by_valid ? valid_kits.size( ) : econ.paint_kits( ).size( ) );

				for ( const auto& p : econ.paint_kits( ) )
				{
					if ( filter_by_valid && valid_kits.find( p.id ) == valid_kits.end( ) )
						continue;

					if ( g_skin_popup.rarity_filter > 0 && p.rarity != g_skin_popup.rarity_filter )
						continue;

					if ( !g_skin_popup.collection_filter_name.empty( ) )
					{
						const auto* kit_col = skin_collections::get_collection_name( p.id );
						if ( !kit_col || g_skin_popup.collection_filter_name != kit_col )
							continue;
					}

					if ( !search_lower.empty( ) )
					{
						std::string n = p.localized_name;
						for ( auto& c : n ) c = static_cast< char >( std::tolower( c ) );
						if ( n.find( search_lower ) == std::string::npos )
							continue;
					}

					kits.push_back( &p );
				}
			}

			const int grid_cols = agent_side_layout ? 4 : 5;
			constexpr float card_gap = 6.0f;
			const float card_w = std::floor( ( grid_rect.w - ( grid_cols - 1 ) * card_gap ) / static_cast< float >( grid_cols ) );
			const float card_h = 77.0f;
			constexpr float k_grid_pitch = 101.0f;

			const int total_cards = is_item_list ? static_cast< int >( custom_defs.size( ) ) : ( 1 + static_cast< int >( kits.size( ) ) );
			const int rows = ( total_cards + grid_cols - 1 ) / grid_cols;
			const float total_content_h = rows * k_grid_pitch;
			const float max_scroll = std::max( 0.0f, total_content_h - grid_h );

			if ( grid_rect.contains( input.mouse_x, input.mouse_y ) && input.scroll_delta != 0.0f )
			{
				g_skin_popup.scroll_target -= input.scroll_delta * 50.0f;
				g_skin_popup.scroll_target = std::clamp( g_skin_popup.scroll_target, 0.0f, max_scroll );
			}
			g_skin_popup.scroll_y = xui::anim::lerp( xui::fnv1a( "popup_skin_scroll" ), g_skin_popup.scroll_target, 16.0f );

			const features::changer::econ_item_system::paint_kit* hovered_kit = nullptr;
			xui::rect hovered_card_box{};

			const auto opt_drawer_rect = xui::rect{ pop_x + 14.0f, pop_y + 90.0f, 224.0f, 368.0f };
			const auto stk_drawer_rect = xui::rect{ pop_x + pop_w - 310.0f - 14.0f, grid_rect.y, 310.0f, grid_rect.h };
			const bool drawer_blocking =
				( g_skin_popup.options_open && opt_drawer_rect.contains( input.mouse_x, input.mouse_y ) ) ||
				( ( g_skin_popup.stickers_open || g_skin_popup.charms_open ) && stk_drawer_rect.contains( input.mouse_x, input.mouse_y ) ) ||
				g_skin_popup.weapon_dropdown ||
				g_skin_popup.rarity_dropdown ||
				g_skin_popup.collection_dropdown;

			dl.push_clip( grid_rect.x, grid_rect.y, grid_rect.w, grid_rect.h );

			for ( int i = 0; i < total_cards; ++i )
			{
				const int col = i % grid_cols;
				const int row = i / grid_cols;
				const float cx = std::floor( grid_rect.x + col * ( card_w + card_gap ) );
				const float cy = std::floor( grid_rect.y + row * k_grid_pitch - g_skin_popup.scroll_y );

				if ( cy + k_grid_pitch < grid_rect.y || cy > grid_rect.bottom( ) )
					continue;

				const auto card = xui::rect{ cx, cy, card_w, card_h };
				const bool card_hov = !drawer_blocking && !xui::ctx( ).overlay_blocking( ) && input.in_rect( card ) && grid_rect.contains( input.mouse_x, input.mouse_y );

				if ( is_item_list )
				{
					const auto* item_ptr = custom_defs[ i ];
					bool is_active = false;
					if ( is_agent )
					{
						const auto equipped_ag = ( current_side == 0 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def;
						is_active = ( equipped_ag == item_ptr->def_index );
					}
					else if ( is_music )
					{
						is_active = ( cur_music_def == item_ptr->def_index );
					}
					else if ( is_medal )
					{
						is_active = ( cur_medal_def == item_ptr->def_index );
					}

					if ( card_hov && input.mouse_clicked )
					{
						if ( is_agent )
						{
							for ( const auto* a : econ.agents( ) )
								skin_map( ).erase( a->def_index );
							if ( current_side == 0 )
								settings::g_changer.agents.ct_def = item_ptr->def_index;
							else
								settings::g_changer.agents.t_def = item_ptr->def_index;
							skin_map( )[ item_ptr->def_index ] = {};
							sync_agent_preview_gear( current_side, item_ptr->model_player, item_ptr->def_index );
						}
						else if ( is_music )
						{
							for ( const auto* m : econ.music_kits( ) )
								skin_map( ).erase( m->def_index );
							cur_music_def = item_ptr->def_index;
							skin_map( )[ item_ptr->def_index ] = {};
						}
						else if ( is_medal )
						{
							for ( const auto* m : econ.medals( ) )
								skin_map( ).erase( m->def_index );
							cur_medal_def = item_ptr->def_index;
							skin_map( )[ item_ptr->def_index ] = {};
						}
						g_skin_popup.def_index = item_ptr->def_index;
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.mouse_clicked = false;
					}

					auto bg_col = is_active ? xdraw::color{ 26, 26, 30, 255 } : ( card_hov ? xdraw::color{ 20, 20, 22, 255 } : xdraw::color{ 14, 14, 16, 255 } );
					bg_col.a = static_cast< std::uint8_t >( bg_col.a * fade_alpha );
					dl.rect_filled( card.x, card.y, card.w, card.h, bg_col, xdraw::corner_radius{ 10.0f } );
					if ( card_hov )
						dl.rect( card.x, card.y, card.w, card.h, xdraw::color{ 34, 34, 40, 220 }, xdraw::corner_radius{ 10.0f } );

					const auto v_img = econ.get_skin_image( item_ptr->image_inventory );
					if ( v_img && v_img->srv )
					{
						const float th = card.h - 18.0f;
						const float tw = th * ( static_cast< float >( v_img->width ) / std::max( 1.0f, static_cast< float >( v_img->height ) ) );
						const float iw = std::min( tw, card.w - 10.0f );
						const float ih = iw * ( static_cast< float >( v_img->height ) / std::max( 1.0f, static_cast< float >( v_img->width ) ) );
						dl.image( card.x + ( card.w - iw ) * 0.5f, card.y + ( card.h - ih ) * 0.5f - 4.0f, iw, ih, v_img->srv.Get( ), xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
					}

					const auto rar_idx = std::clamp( static_cast< int >( item_ptr->rarity ), 0, 7 );
					auto rar_color = k_rarity_colors[ rar_idx ];
					rar_color.a = static_cast< std::uint8_t >( rar_color.a * fade_alpha );
					dl.rect_filled( card.x + 2.0f, card.bottom( ) - 5.0f, card.w - 4.0f, 5.0f, rar_color, xdraw::corner_radius{ 2.0f } );

					const auto [nw, nh] = xdraw::measure_text( item_ptr->localized_name );
					dl.push_clip( card.x - 2.0f, card.bottom( ) + 2.0f, card.w + 4.0f, 18.0f );
					dl.text( card.x + std::max( 0.0f, ( card.w - nw ) * 0.5f ), card.bottom( ) + 4.0f, item_ptr->localized_name, xdraw::color{ 208, 210, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );
					dl.pop_clip( );

					if ( is_active )
					{
						const float ck_x = card.right( ) - 10.0f;
						const float ck_y = card.y + 10.0f;
						dl.circle( ck_x, ck_y, 4.6f, xdraw::color{ 118, 148, 255, 255 }, 1.2f );
						dl.circle_filled( ck_x, ck_y, 2.3f, xdraw::color{ 118, 148, 255, 255 } );
					}
				}
				else if ( i == 0 )
				{

					const bool is_active = ( skin.paint_kit_id == 0 );
					if ( card_hov && input.mouse_clicked )
					{
						skin.paint_kit_id = 0;
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.mouse_clicked = false;
					}

					auto bg_col = is_active ? xdraw::color{ 26, 26, 30, 255 } : ( card_hov ? xdraw::color{ 20, 20, 22, 255 } : xdraw::color{ 14, 14, 16, 255 } );
					bg_col.a = static_cast< std::uint8_t >( bg_col.a * fade_alpha );
					dl.rect_filled( card.x, card.y, card.w, card.h, bg_col, xdraw::corner_radius{ 10.0f } );
					if ( card_hov )
						dl.rect( card.x, card.y, card.w, card.h, xdraw::color{ 34, 34, 40, 220 }, xdraw::corner_radius{ 10.0f } );

					auto* v_img = econ.get_skin_image( def->image_inventory );
					if ( !v_img && is_glove )
					{
						if ( !kits.empty( ) )
							v_img = econ.get_skin_image( def->def_index, kits[ 0 ]->id );
						if ( !v_img || !v_img->srv )
						{
							int fallback_pk = 0;
							switch ( def->def_index )
							{
							case 4725: fallback_pk = 10085; break;
							case 5027: fallback_pk = 10006; break;
							case 5030: fallback_pk = 10018; break;
							case 5031: fallback_pk = 10013; break;
							case 5032: fallback_pk = 10021; break;
							case 5033: fallback_pk = 10026; break;
							case 5034: fallback_pk = 10033; break;
							case 5035: fallback_pk = 10057; break;
							default: break;
							}
							if ( fallback_pk > 0 )
								v_img = econ.get_skin_image( def->def_index, fallback_pk );
						}
					}
					if ( v_img && v_img->srv )
					{
						const float th = card.h - 18.0f;
						const float tw = th * ( static_cast< float >( v_img->width ) / std::max( 1.0f, static_cast< float >( v_img->height ) ) );
						const float iw = std::min( tw, card.w - 10.0f );
						const float ih = iw * ( static_cast< float >( v_img->height ) / std::max( 1.0f, static_cast< float >( v_img->width ) ) );
						dl.image( card.x + ( card.w - iw ) * 0.5f, card.y + ( card.h - ih ) * 0.5f - 4.0f, iw, ih, v_img->srv.Get( ), xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
					}

					dl.rect_filled( card.x + 2.0f, card.bottom( ) - 5.0f, card.w - 4.0f, 5.0f, xdraw::color{ 120, 125, 135, static_cast< std::uint8_t >( 220 * fade_alpha ) }, xdraw::corner_radius{ 2.0f } );

					const auto [nw, nh] = xdraw::measure_text( "No Skin" );
					dl.text( card.x + ( card.w - nw ) * 0.5f, card.bottom( ) + 4.0f, "No Skin", xdraw::color{ 208, 210, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );

					if ( is_active )
					{
						const float ck_x = card.right( ) - 10.0f;
						const float ck_y = card.y + 10.0f;
						dl.circle( ck_x, ck_y, 4.6f, xdraw::color{ 118, 148, 255, 255 }, 1.2f );
						dl.circle_filled( ck_x, ck_y, 2.3f, xdraw::color{ 118, 148, 255, 255 } );
					}
				}
				else
				{

					const auto kit_ptr = kits[ i - 1 ];
					const bool is_active = ( skin.paint_kit_id == kit_ptr->id );

					if ( card_hov )
					{
						hovered_kit = kit_ptr;
						hovered_card_box = card;
					}

					if ( card_hov && input.mouse_clicked )
					{
						skin.paint_kit_id = kit_ptr->id;
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.mouse_clicked = false;
					}

					auto bg_col = is_active ? xdraw::color{ 26, 26, 30, 255 } : ( card_hov ? xdraw::color{ 20, 20, 22, 255 } : xdraw::color{ 14, 14, 16, 255 } );
					bg_col.a = static_cast< std::uint8_t >( bg_col.a * fade_alpha );
					dl.rect_filled( card.x, card.y, card.w, card.h, bg_col, xdraw::corner_radius{ 10.0f } );
					if ( card_hov )
						dl.rect( card.x, card.y, card.w, card.h, xdraw::color{ 34, 34, 40, 220 }, xdraw::corner_radius{ 10.0f } );

					const auto k_img = econ.get_skin_image( def->def_index, kit_ptr->id );
					if ( k_img && k_img->srv )
					{
						const float th = card.h - 18.0f;
						const float tw = th * ( static_cast< float >( k_img->width ) / std::max( 1.0f, static_cast< float >( k_img->height ) ) );
						const float iw = std::min( tw, card.w - 10.0f );
						const float ih = iw * ( static_cast< float >( k_img->height ) / std::max( 1.0f, static_cast< float >( k_img->width ) ) );
						dl.image( card.x + ( card.w - iw ) * 0.5f, card.y + ( card.h - ih ) * 0.5f - 4.0f, iw, ih, k_img->srv.Get( ), xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
					}

					const auto rar_idx = std::clamp( static_cast< int >( kit_ptr->rarity ), 0, 7 );
					auto rar_color = k_rarity_colors[ rar_idx ];
					rar_color.a = static_cast< std::uint8_t >( rar_color.a * fade_alpha );
					dl.rect_filled( card.x + 2.0f, card.bottom( ) - 5.0f, card.w - 4.0f, 5.0f, rar_color, xdraw::corner_radius{ 2.0f } );

					const auto [kw, kh] = xdraw::measure_text( kit_ptr->localized_name );
					dl.push_clip( card.x - 2.0f, card.bottom( ) + 2.0f, card.w + 4.0f, 18.0f );
					dl.text( card.x + std::max( 0.0f, ( card.w - kw ) * 0.5f ), card.bottom( ) + 4.0f, kit_ptr->localized_name, xdraw::color{ 208, 210, 218, static_cast< std::uint8_t >( 240 * fade_alpha ) } );
					dl.pop_clip( );

					if ( is_active )
					{
						const float ck_x = card.right( ) - 10.0f;
						const float ck_y = card.y + 10.0f;
						dl.circle( ck_x, ck_y, 4.6f, xdraw::color{ 118, 148, 255, 255 }, 1.2f );
						dl.circle_filled( ck_x, ck_y, 2.3f, xdraw::color{ 118, 148, 255, 255 } );
					}
				}
			}

			dl.pop_clip( );

			if ( g_skin_popup.options_open )
			{
				const float opt_x = pop_x + 14.0f;
				const float opt_y = pop_y + 90.0f;
				const float opt_w = 224.0f;
				const float opt_h = 368.0f;
				const auto opt_box = xui::rect{ opt_x, opt_y, opt_w, opt_h };

				dl.rect_filled( opt_box.x, opt_box.y, opt_box.w, opt_box.h, xdraw::color{ 16, 17, 24, 252 }, xdraw::corner_radius{ 8.0f } );
				dl.rect( opt_box.x, opt_box.y, opt_box.w, opt_box.h, xdraw::color{ 45, 48, 62, 220 }, xdraw::corner_radius{ 8.0f } );

				dl.text( opt_box.x + 12.0f, opt_box.y + 10.0f, "Options", xdraw::color{ 242, 243, 247, 255 } );
				const auto opt_close = xui::rect{ opt_box.x + opt_box.w - 24.0f, opt_box.y + 8.0f, 16.0f, 16.0f };
				const bool opt_c_hov = input.in_rect( opt_close );
				if ( opt_c_hov && input.mouse_clicked )
				{
					g_skin_popup.options_open = false;
					xui::ctx( ).input.mouse_clicked = false;
				}
				const auto c_col = opt_c_hov ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 140, 145, 160, 200 };
				dl.line( opt_close.x + 3.0f, opt_close.y + 3.0f, opt_close.right( ) - 3.0f, opt_close.bottom( ) - 3.0f, c_col, 1.3f );
				dl.line( opt_close.right( ) - 3.0f, opt_close.y + 3.0f, opt_close.x + 3.0f, opt_close.bottom( ) - 3.0f, c_col, 1.3f );

				float cur_oy = opt_box.y + 32.0f;

				const float g1_h = 92.0f;
				dl.rect_filled( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g1_h, xdraw::color{ 255, 255, 255, 5 }, xdraw::corner_radius{ 6.0f } );
				dl.rect( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g1_h, xdraw::color{ 255, 255, 255, 10 }, xdraw::corner_radius{ 6.0f } );

				dl.text( opt_box.x + 16.0f, cur_oy + 7.0f, "Name", xdraw::color{ 200, 202, 212, 255 } );
				const auto saved_c1 = xui::layout::get_cursor( );
				xui::layout::set_cursor( opt_box.x + opt_box.w - 74.0f - wx, cur_oy + 3.0f - wy );
				xui::text_input( "##opt_nametag", skin.nametag, 24, "", 64.0f );
				xui::layout::set_cursor( saved_c1.first, saved_c1.second );
				skin.nametag_enabled = !skin.nametag.empty( );

				dl.text( opt_box.x + 16.0f, cur_oy + 36.0f, "Seed", xdraw::color{ 200, 202, 212, 255 } );
				static std::string seed_str = std::to_string( skin.seed );
				const auto saved_c2 = xui::layout::get_cursor( );
				xui::layout::set_cursor( opt_box.x + opt_box.w - 74.0f - wx, cur_oy + 32.0f - wy );
				if ( xui::text_input( "##opt_seed", seed_str, 8, "0", 64.0f ) )
				{
					skin.seed = std::atoi( seed_str.c_str( ) );
					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}
				xui::layout::set_cursor( saved_c2.first, saved_c2.second );

				dl.text( opt_box.x + 16.0f, cur_oy + 65.0f, "Colors", xdraw::color{ 200, 202, 212, 255 } );
				const xdraw::color swatches[ 4 ] = {
					xdraw::color{ 235, 238, 245, 255 },
					xdraw::color{ 145, 65, 235, 255 },
					xdraw::color{ 175, 190, 255, 255 },
					xdraw::color{ 110, 140, 245, 255 }
				};
				static int active_swatch = 1;
				for ( int sw = 0; sw < 4; ++sw )
				{
					const auto sw_r = xui::rect{ opt_box.x + opt_box.w - 68.0f + sw * 14.0f, cur_oy + 65.0f, 11.0f, 11.0f };
					const bool sw_hov = input.in_rect( sw_r );
					if ( sw_hov && input.mouse_clicked )
					{
						active_swatch = sw;
						xui::ctx( ).input.mouse_clicked = false;
					}
					dl.rect_filled( sw_r.x, sw_r.y, sw_r.w, sw_r.h, swatches[ sw ], xdraw::corner_radius{ 2.5f } );
					if ( active_swatch == sw )
						dl.rect( sw_r.x - 1.0f, sw_r.y - 1.0f, sw_r.w + 2.0f, sw_r.h + 2.0f, xdraw::color{ 255, 255, 255, 220 }, xdraw::corner_radius{ 3.5f }, 1.0f );
				}

				cur_oy += g1_h + 8.0f;

				const float g2_h = 56.0f;
				dl.rect_filled( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g2_h, xdraw::color{ 255, 255, 255, 5 }, xdraw::corner_radius{ 6.0f } );
				dl.rect( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g2_h, xdraw::color{ 255, 255, 255, 10 }, xdraw::corner_radius{ 6.0f } );

				dl.text( opt_box.x + 16.0f, cur_oy + 6.0f, "Wear", xdraw::color{ 200, 202, 212, 255 } );

				const char* cond_names[ 5 ] = { "New >", "Minimal >", "Field-Tested >", "Well-Worn >", "Battle >" };
				int cur_cond_idx = 0;
				if ( skin.wear < 0.07f ) cur_cond_idx = 0;
				else if ( skin.wear < 0.15f ) cur_cond_idx = 1;
				else if ( skin.wear < 0.38f ) cur_cond_idx = 2;
				else if ( skin.wear < 0.45f ) cur_cond_idx = 3;
				else cur_cond_idx = 4;

				const auto [cw, ch] = xdraw::measure_text( cond_names[ cur_cond_idx ] );
				const auto cond_rect = xui::rect{ opt_box.x + opt_box.w - 16.0f - cw, cur_oy + 6.0f, cw, ch };
				const bool cond_hov = input.in_rect( cond_rect );
				if ( cond_hov && input.mouse_clicked )
				{
					cur_cond_idx = ( cur_cond_idx + 1 ) % 5;
					constexpr float cond_floats[ 5 ] = { 0.01f, 0.08f, 0.20f, 0.40f, 0.65f };
					skin.wear = cond_floats[ cur_cond_idx ];
					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}
				dl.text( cond_rect.x, cond_rect.y, cond_names[ cur_cond_idx ], cond_hov ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 170, 175, 190, 240 } );

				const float bar_x0 = opt_box.x + 16.0f;
				const float bar_x1 = opt_box.x + opt_box.w - 16.0f;
				const float bar_w = bar_x1 - bar_x0;
				const float bar_y_pos = cur_oy + 34.0f;
				const float bar_h_val = 4.0f;

				struct wear_band_t { float end; xdraw::color col; };
				static constexpr wear_band_t k_bands[ 5 ] = {
					{ 0.07f, xdraw::color{ 64, 196, 160, 255 } },
					{ 0.15f, xdraw::color{ 126, 200, 74, 255 } },
					{ 0.38f, xdraw::color{ 226, 200, 64, 255 } },
					{ 0.45f, xdraw::color{ 232, 140, 60, 255 } },
					{ 1.00f, xdraw::color{ 226, 78, 78, 255 } }
				};

				float prev_end = 0.0f;
				for ( const auto& b : k_bands )
				{
					const float bx0 = bar_x0 + prev_end * bar_w;
					const float bx1 = bar_x0 + b.end * bar_w;
					dl.rect_filled( bx0, bar_y_pos, bx1 - bx0, bar_h_val, b.col, xdraw::corner_radius{ 1.0f } );
					prev_end = b.end;
				}

				const float marker_x = std::clamp( bar_x0 + skin.wear * bar_w, bar_x0, bar_x1 );
				const float tri_sz = 3.6f;
				const float tri_y = bar_y_pos - 2.5f;
				dl.triangle_filled( marker_x - tri_sz, tri_y - tri_sz * 1.25f, marker_x + tri_sz, tri_y - tri_sz * 1.25f, marker_x, tri_y, xdraw::color{ 240, 241, 245, 255 } );

				const auto wear_hit = xui::rect{ bar_x0 - 4.0f, bar_y_pos - 8.0f, bar_w + 8.0f, 18.0f };
				if ( input.in_rect( wear_hit ) )
				{
					if ( input.mouse_down )
					{
						skin.wear = std::clamp( ( input.mouse_x - bar_x0 ) / bar_w, 0.0001f, 1.0f );
						features::changer::inventory_changer::get( ).apply_or_request_update( );
					}
					char flt_buf[ 16 ];
					std::snprintf( flt_buf, sizeof( flt_buf ), "%.4f", skin.wear );
					const auto [fw, fh] = xdraw::measure_text( flt_buf );
					dl.rect_filled( input.mouse_x + 10.0f, input.mouse_y - 20.0f, fw + 10.0f, fh + 4.0f, xdraw::color{ 14, 14, 20, 240 }, xdraw::corner_radius{ 4.0f } );
					dl.text( input.mouse_x + 15.0f, input.mouse_y - 18.0f, flt_buf, xdraw::color{ 255, 255, 255, 255 } );
				}

				cur_oy += g2_h + 8.0f;

				const float g3_h = 60.0f;
				dl.rect_filled( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g3_h, xdraw::color{ 255, 255, 255, 5 }, xdraw::corner_radius{ 6.0f } );
				dl.rect( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g3_h, xdraw::color{ 255, 255, 255, 10 }, xdraw::corner_radius{ 6.0f } );

				dl.text( opt_box.x + 16.0f, cur_oy + 6.0f, "StarTrack", xdraw::color{ 200, 202, 212, 255 } );
				const char* st_mode_str = skin.stattrak ? "Real" : "None";
				const auto [st_w, st_h] = xdraw::measure_text( st_mode_str );
				const auto st_rect = xui::rect{ opt_box.x + opt_box.w - 16.0f - st_w, cur_oy + 6.0f, st_w, st_h };
				const bool st_hov = input.in_rect( st_rect );
				if ( st_hov && input.mouse_clicked )
				{
					skin.stattrak = !skin.stattrak;
					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}
				dl.text( st_rect.x, st_rect.y, st_mode_str, st_hov ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 170, 175, 190, 240 } );

				dl.text( opt_box.x + 16.0f, cur_oy + 34.0f, "Value", xdraw::color{ 200, 202, 212, 255 } );
				static std::string st_val_str = std::to_string( skin.stattrak_value );
				const auto saved_c3 = xui::layout::get_cursor( );
				xui::layout::set_cursor( opt_box.x + opt_box.w - 74.0f - wx, cur_oy + 30.0f - wy );
				if ( xui::text_input( "##opt_st_val", st_val_str, 8, "0", 64.0f ) )
				{
					skin.stattrak_value = std::atoi( st_val_str.c_str( ) );
					features::changer::inventory_changer::get( ).apply_or_request_update( );
				}
				xui::layout::set_cursor( saved_c3.first, saved_c3.second );

				cur_oy += g3_h + 8.0f;

				const float g4_h = 96.0f;
				dl.rect_filled( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g4_h, xdraw::color{ 255, 255, 255, 5 }, xdraw::corner_radius{ 6.0f } );
				dl.rect( opt_box.x + 8.0f, cur_oy, opt_box.w - 16.0f, g4_h, xdraw::color{ 255, 255, 255, 10 }, xdraw::corner_radius{ 6.0f } );

				static bool opt_st_col = true;
				static bool opt_glow = true;
				static bool opt_cloth = true;
				static bool opt_sleeves = true;

				auto draw_opt_chk = [&]( const char* lbl, bool& val, float sy ) {
					dl.text( opt_box.x + 16.0f, sy + 1.0f, lbl, xdraw::color{ 200, 202, 212, 255 } );
					const auto chk_r = xui::rect{ opt_box.x + opt_box.w - 28.0f, sy + 1.0f, 13.0f, 13.0f };
					const bool chk_hov = input.in_rect( chk_r );
					if ( chk_hov && input.mouse_clicked )
					{
						val = !val;
						xui::ctx( ).input.mouse_clicked = false;
					}
					const auto chk_bg = val ? xdraw::color{ 154, 163, 255, 255 } : ( chk_hov ? xdraw::color{ 34, 38, 50, 255 } : xdraw::color{ 22, 24, 32, 255 } );
					dl.rect_filled( chk_r.x, chk_r.y, chk_r.w, chk_r.h, chk_bg, xdraw::corner_radius{ 3.0f } );
					dl.rect( chk_r.x, chk_r.y, chk_r.w, chk_r.h, val ? xdraw::color{ 175, 185, 255, 255 } : xdraw::color{ 45, 48, 62, 200 }, xdraw::corner_radius{ 3.0f } );
					if ( val )
					{
						const float cc_x = chk_r.x + chk_r.w * 0.5f;
						const float cc_y = chk_r.y + chk_r.h * 0.5f;
						dl.line( cc_x - 3.0f, cc_y, cc_x - 1.0f, cc_y + 2.0f, xdraw::color{ 18, 19, 28, 255 }, 1.5f );
						dl.line( cc_x - 1.0f, cc_y + 2.0f, cc_x + 3.0f, cc_y - 2.0f, xdraw::color{ 18, 19, 28, 255 }, 1.5f );
					}
				};

				draw_opt_chk( "Colorize StarTrack", opt_st_col, cur_oy + 6.0f );
				draw_opt_chk( "Glow", opt_glow, cur_oy + 28.0f );
				draw_opt_chk( "Cloth Physics", opt_cloth, cur_oy + 50.0f );
				draw_opt_chk( "Remove Sleeves", opt_sleeves, cur_oy + 72.0f );
			}

			if ( g_skin_popup.stickers_open )
			{
				const float stk_w = 310.0f;
				const float stk_h = grid_rect.h;
				const float stk_x = pop_x + pop_w - stk_w - 14.0f;
				const float stk_y = grid_rect.y;
				const auto stk_box = xui::rect{ stk_x, stk_y, stk_w, stk_h };

				dl.rect_filled( stk_box.x, stk_box.y, stk_box.w, stk_box.h, xdraw::color{ 16, 17, 24, 252 }, xdraw::corner_radius{ 8.0f } );
				dl.rect( stk_box.x, stk_box.y, stk_box.w, stk_box.h, xdraw::color{ 45, 48, 62, 220 }, xdraw::corner_radius{ 8.0f } );

				const auto stk_close = xui::rect{ stk_box.x + stk_box.w - 24.0f, stk_box.y + 8.0f, 16.0f, 16.0f };
				const bool stk_c_hov = input.in_rect( stk_close );
				if ( stk_c_hov && input.mouse_clicked )
				{
					g_skin_popup.stickers_open = false;
					xui::ctx( ).input.mouse_clicked = false;
				}
				const auto sc_col = stk_c_hov ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 140, 145, 160, 200 };
				dl.line( stk_close.x + 3.0f, stk_close.y + 3.0f, stk_close.right( ) - 3.0f, stk_close.bottom( ) - 3.0f, sc_col, 1.3f );
				dl.line( stk_close.right( ) - 3.0f, stk_close.y + 3.0f, stk_close.x + 3.0f, stk_close.bottom( ) - 3.0f, sc_col, 1.3f );

				const float stk_cat_w = 70.0f;
				const auto cat_rect = xui::rect{ stk_box.x + 8.0f, stk_box.y + 8.0f, stk_cat_w, 22.0f };
				dl.rect_filled( cat_rect.x, cat_rect.y, cat_rect.w, cat_rect.h, xdraw::color{ 28, 30, 38, 255 }, xdraw::corner_radius{ 4.0f } );
				dl.text( cat_rect.x + 8.0f, cat_rect.y + 4.0f, "All ⌵", xdraw::color{ 200, 205, 215, 255 } );

				const auto saved_stk_c = xui::layout::get_cursor( );
				xui::layout::set_cursor( cat_rect.right( ) + 6.0f - wx, stk_box.y + 8.0f - wy );
				xui::text_input( "##stk_search", g_skin_popup.sticker_search, 32, "Search...", stk_box.w - stk_cat_w - 48.0f );
				xui::layout::set_cursor( saved_stk_c.first, saved_stk_c.second );

				const auto stk_grid = xui::rect{ stk_box.x + 8.0f, stk_box.y + 36.0f, stk_box.w - 16.0f, stk_box.h - 44.0f };
				std::string stk_q = g_skin_popup.sticker_search;
				for ( auto& c : stk_q ) c = static_cast< char >( std::tolower( c ) );

				std::vector<const features::changer::econ_item_system::sticker_kit*> filtered_stks;
				for ( const auto& s_kit : econ.sticker_kits( ) )
				{
					if ( !stk_q.empty( ) )
					{
						std::string n = s_kit.localized_name;
						for ( auto& c : n ) c = static_cast< char >( std::tolower( c ) );
						if ( n.find( stk_q ) == std::string::npos )
							continue;
					}
					filtered_stks.push_back( &s_kit );
				}

				std::sort( filtered_stks.begin( ), filtered_stks.end( ), []( const auto* a, const auto* b ) {
					if ( a->rarity != b->rarity )
						return a->rarity > b->rarity;
					return a->localized_name < b->localized_name;
				} );

				constexpr int stk_cols = 4;
				constexpr float stk_gap = 5.0f;
				const float stk_cw = std::floor( ( stk_grid.w - ( stk_cols - 1 ) * stk_gap ) / static_cast< float >( stk_cols ) );
				const float stk_ch = 58.0f;

				const int total_stks = static_cast< int >( filtered_stks.size( ) );
				const int stk_rows = ( total_stks + stk_cols - 1 ) / stk_cols;
				const float total_stk_h = stk_rows * ( stk_ch + stk_gap );
				const float max_stk_scroll = std::max( 0.0f, total_stk_h - stk_grid.h );

				if ( stk_grid.contains( input.mouse_x, input.mouse_y ) && input.scroll_delta != 0.0f )
				{
					g_skin_popup.sticker_scroll_target -= input.scroll_delta * 40.0f;
					g_skin_popup.sticker_scroll_target = std::clamp( g_skin_popup.sticker_scroll_target, 0.0f, max_stk_scroll );
				}
				g_skin_popup.sticker_scroll_y = xui::anim::lerp( xui::fnv1a( "popup_stk_scroll" ), g_skin_popup.sticker_scroll_target, 16.0f );

				dl.push_clip( stk_grid.x, stk_grid.y, stk_grid.w, stk_grid.h );

				for ( int i = 0; i < total_stks; ++i )
				{
					const int col = i % stk_cols;
					const int row = i / stk_cols;
					const float cx = std::floor( stk_grid.x + col * ( stk_cw + stk_gap ) );
					const float cy = std::floor( stk_grid.y + row * ( stk_ch + stk_gap ) - g_skin_popup.sticker_scroll_y );

					if ( cy + stk_ch < stk_grid.y || cy > stk_grid.bottom( ) )
						continue;

					const auto scard = xui::rect{ cx, cy, stk_cw, stk_ch };
					const bool scard_hov = input.in_rect( scard ) && stk_grid.contains( input.mouse_x, input.mouse_y );
					const auto s_ptr = filtered_stks[ i ];
					const bool is_cur = skin.stickers[ g_skin_popup.sticker_slot ].enabled && ( skin.stickers[ g_skin_popup.sticker_slot ].kit == s_ptr->id );

					if ( scard_hov && input.mouse_clicked )
					{
						skin.stickers[ g_skin_popup.sticker_slot ].enabled = true;
						skin.stickers[ g_skin_popup.sticker_slot ].kit = s_ptr->id;
						skin.stickers[ g_skin_popup.sticker_slot ].wear = 0.0f;
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.mouse_clicked = false;
					}
					if ( scard_hov && input.rmb_clicked )
					{
						skin.stickers[ g_skin_popup.sticker_slot ] = {};
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.rmb_clicked = false;
					}

					dl.rect_filled( scard.x, scard.y, scard.w, scard.h, is_cur ? xdraw::color{ 34, 38, 48, 255 } : ( scard_hov ? xdraw::color{ 26, 28, 36, 255 } : xdraw::color{ 20, 21, 28, 255 } ), xdraw::corner_radius{ 4.0f } );
					if ( scard_hov || is_cur )
						dl.rect( scard.x, scard.y, scard.w, scard.h, is_cur ? xdraw::color{ 118, 148, 255, 240 } : xdraw::color{ 45, 48, 60, 200 }, xdraw::corner_radius{ 4.0f } );

					const auto s_rar = std::clamp( static_cast< int >( s_ptr->rarity ), 0, 7 );
					dl.rect_filled( scard.x, scard.bottom( ) - 2.0f, scard.w, 2.0f, k_rarity_colors[ s_rar ], xdraw::corner_radius{ 1.0f } );

					std::string stk_path = s_ptr->material;
					if ( !stk_path.empty( ) && !stk_path.starts_with( "econ/" ) )
					{
						if ( stk_path.starts_with( "stickers/" ) )
							stk_path = "econ/" + stk_path;
						else
							stk_path = "econ/stickers/" + stk_path;
					}
					const auto simg = !stk_path.empty( ) ? econ.get_skin_image( stk_path ) : nullptr;
					if ( simg && simg->srv )
					{
						dl.image( scard.x + ( scard.w - 30.0f ) * 0.5f, scard.y + 4.0f, 30.0f, 30.0f, simg->srv.Get( ), xdraw::color{ 255, 255, 255, 255 } );
					}

					dl.push_clip( scard.x + 2.0f, scard.y + 38.0f, scard.w - 4.0f, 15.0f );
					dl.text( scard.x + 2.0f, scard.y + 38.0f, s_ptr->localized_name, xdraw::color{ 180, 185, 195, 240 } );
					dl.pop_clip( );

					if ( is_cur )
					{
						dl.circle_filled( scard.right( ) - 6.0f, scard.y + 6.0f, 3.0f, xdraw::color{ 118, 148, 255, 255 } );
					}
				}

				dl.pop_clip( );
			}

			if ( g_skin_popup.charms_open )
			{
				const float chm_w = 310.0f;
				const float chm_h = grid_rect.h;
				const float chm_x = pop_x + pop_w - chm_w - 14.0f;
				const float chm_y = grid_rect.y;
				const auto chm_box = xui::rect{ chm_x, chm_y, chm_w, chm_h };

				dl.rect_filled( chm_box.x, chm_box.y, chm_box.w, chm_box.h, xdraw::color{ 16, 17, 24, 252 }, xdraw::corner_radius{ 8.0f } );
				dl.rect( chm_box.x, chm_box.y, chm_box.w, chm_box.h, xdraw::color{ 45, 48, 62, 220 }, xdraw::corner_radius{ 8.0f } );

				const auto chm_close = xui::rect{ chm_box.x + chm_box.w - 24.0f, chm_box.y + 8.0f, 16.0f, 16.0f };
				const bool chm_c_hov = input.in_rect( chm_close );
				if ( chm_c_hov && input.mouse_clicked )
				{
					g_skin_popup.charms_open = false;
					xui::ctx( ).input.mouse_clicked = false;
				}
				const auto cc_col = chm_c_hov ? xdraw::color{ 255, 255, 255, 255 } : xdraw::color{ 140, 145, 160, 200 };
				dl.line( chm_close.x + 3.0f, chm_close.y + 3.0f, chm_close.right( ) - 3.0f, chm_close.bottom( ) - 3.0f, cc_col, 1.3f );
				dl.line( chm_close.right( ) - 3.0f, chm_close.y + 3.0f, chm_close.x + 3.0f, chm_close.bottom( ) - 3.0f, cc_col, 1.3f );

				const auto saved_chm_c = xui::layout::get_cursor( );
				xui::layout::set_cursor( chm_box.x + 8.0f - wx, chm_box.y + 8.0f - wy );
				xui::text_input( "##chm_search", g_skin_popup.charm_search, 32, "Search...", chm_box.w - 44.0f );
				xui::layout::set_cursor( saved_chm_c.first, saved_chm_c.second );

				const auto chm_grid = xui::rect{ chm_box.x + 8.0f, chm_box.y + 36.0f, chm_box.w - 16.0f, chm_box.h - 44.0f };
				std::string chm_q = g_skin_popup.charm_search;
				for ( auto& c : chm_q ) c = static_cast< char >( std::tolower( c ) );

				std::vector<const features::changer::econ_item_system::keychain_def*> filtered_chms;
				for ( const auto& c_item : econ.keychains( ) )
				{
					if ( !chm_q.empty( ) )
					{
						std::string n = c_item.localized_name;
						for ( auto& c : n ) c = static_cast< char >( std::tolower( c ) );
						if ( n.find( chm_q ) == std::string::npos )
							continue;
					}
					filtered_chms.push_back( &c_item );
				}

				std::sort( filtered_chms.begin( ), filtered_chms.end( ), []( const auto* a, const auto* b ) {
					if ( a->rarity != b->rarity )
						return a->rarity > b->rarity;
					return a->localized_name < b->localized_name;
				} );

				constexpr int chm_cols = 4;
				constexpr float chm_gap = 4.0f;
				const float chm_cw = std::floor( ( chm_grid.w - ( chm_cols - 1 ) * chm_gap ) / static_cast< float >( chm_cols ) );
				const float chm_ch = 52.0f;

				const int total_chms = static_cast< int >( filtered_chms.size( ) );
				const int chm_rows = ( total_chms + chm_cols - 1 ) / chm_cols;
				const float total_chm_h = chm_rows * ( chm_ch + chm_gap );
				const float max_chm_scroll = std::max( 0.0f, total_chm_h - chm_grid.h );

				if ( chm_grid.contains( input.mouse_x, input.mouse_y ) && input.scroll_delta != 0.0f )
				{
					g_skin_popup.charm_scroll_target -= input.scroll_delta * 40.0f;
					g_skin_popup.charm_scroll_target = std::clamp( g_skin_popup.charm_scroll_target, 0.0f, max_chm_scroll );
				}
				g_skin_popup.charm_scroll_y = xui::anim::lerp( xui::fnv1a( "popup_chm_scroll" ), g_skin_popup.charm_scroll_target, 16.0f );

				dl.push_clip( chm_grid.x, chm_grid.y, chm_grid.w, chm_grid.h );

				for ( int i = 0; i < total_chms; ++i )
				{
					const int col = i % chm_cols;
					const int row = i / chm_cols;
					const float cx = std::floor( chm_grid.x + col * ( chm_cw + chm_gap ) );
					const float cy = std::floor( chm_grid.y + row * ( chm_ch + chm_gap ) - g_skin_popup.charm_scroll_y );

					if ( cy + chm_ch < chm_grid.y || cy > chm_grid.bottom( ) )
						continue;

					const auto ccard = xui::rect{ cx, cy, chm_cw, chm_ch };
					const bool ccard_hov = input.in_rect( ccard ) && chm_grid.contains( input.mouse_x, input.mouse_y );
					const auto c_ptr = filtered_chms[ i ];
					const bool is_cur = skin.keychain.enabled && ( skin.keychain.id == c_ptr->id );

					if ( ccard_hov && input.mouse_clicked )
					{
						skin.keychain.enabled = true;
						skin.keychain.id = c_ptr->id;
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.mouse_clicked = false;
					}
					if ( ccard_hov && input.rmb_clicked )
					{
						skin.keychain = {};
						features::changer::inventory_changer::get( ).apply_or_request_update( );
						xui::ctx( ).input.rmb_clicked = false;
					}

					dl.rect_filled( ccard.x, ccard.y, ccard.w, ccard.h, is_cur ? xdraw::color{ 34, 38, 48, 255 } : ( ccard_hov ? xdraw::color{ 26, 28, 36, 255 } : xdraw::color{ 20, 21, 28, 255 } ), xdraw::corner_radius{ 4.0f } );
					if ( ccard_hov || is_cur )
						dl.rect( ccard.x, ccard.y, ccard.w, ccard.h, is_cur ? xdraw::color{ 212, 175, 55, 240 } : xdraw::color{ 45, 48, 60, 200 }, xdraw::corner_radius{ 4.0f } );

					const auto c_rar = std::clamp( static_cast< int >( c_ptr->rarity ), 0, 7 );
					dl.rect_filled( ccard.x, ccard.bottom( ) - 2.0f, ccard.w, 2.0f, k_rarity_colors[ c_rar ], xdraw::corner_radius{ 1.0f } );

					std::string chm_path = c_ptr->image_inventory;
					if ( !chm_path.empty( ) && !chm_path.starts_with( "econ/" ) )
					{
						if ( chm_path.starts_with( "keychains/" ) )
							chm_path = "econ/" + chm_path;
						else
							chm_path = "econ/keychains/" + chm_path;
					}
					const auto cimg = !chm_path.empty( ) ? econ.get_skin_image( chm_path ) : nullptr;
					if ( cimg && cimg->srv )
					{
						dl.image( ccard.x + ( ccard.w - 30.0f ) * 0.5f, ccard.y + 4.0f, 30.0f, 30.0f, cimg->srv.Get( ), xdraw::color{ 255, 255, 255, 255 } );
					}

					dl.push_clip( ccard.x + 2.0f, ccard.y + 36.0f, ccard.w - 4.0f, 14.0f );
					dl.text( ccard.x + 2.0f, ccard.y + 36.0f, c_ptr->localized_name, xdraw::color{ 180, 185, 195, 240 } );
					dl.pop_clip( );

					if ( is_cur )
					{
						dl.circle_filled( ccard.right( ) - 6.0f, ccard.y + 6.0f, 3.0f, xdraw::color{ 212, 175, 55, 255 } );
					}
				}

				dl.pop_clip( );
			}

			if ( hovered_kit && !g_skin_popup.options_open && !g_skin_popup.stickers_open && !g_skin_popup.charms_open )
			{
				const auto* col_name = skin_collections::get_collection_name( hovered_kit->id );
				const auto [nw, nh] = xdraw::measure_text( hovered_kit->localized_name );
				const auto [cw, ch] = col_name ? xdraw::measure_text( col_name ) : std::pair{ 0.0f, 0.0f };
				const float max_tw = std::max( nw, cw );
				const float tip_w = std::clamp( max_tw + 44.0f, 140.0f, 240.0f );
				const float tip_h = 42.0f;
				float tip_x = hovered_card_box.right( ) + 8.0f;
				float tip_y = hovered_card_box.y;
				if ( tip_x + tip_w > pop_rect.right( ) - 10.0f )
					tip_x = hovered_card_box.x - tip_w - 8.0f;
				if ( tip_x < pop_rect.x + 10.0f )
					tip_x = pop_rect.x + 10.0f;
				if ( tip_y + tip_h > pop_rect.bottom( ) - 10.0f )
					tip_y = pop_rect.bottom( ) - tip_h - 10.0f;
				if ( tip_y < pop_rect.y + 10.0f )
					tip_y = pop_rect.y + 10.0f;

				const auto tip_r = xui::rect{ tip_x, tip_y, tip_w, tip_h };
				dl.rect_filled( tip_r.x, tip_r.y, tip_r.w, tip_r.h, xdraw::color{ 14, 14, 20, 246 }, xdraw::corner_radius{ 6.0f } );
				dl.rect( tip_r.x, tip_r.y, tip_r.w, tip_r.h, xdraw::color{ 45, 48, 62, 220 }, xdraw::corner_radius{ 6.0f } );

				const float db_sz = 24.0f;
				const float db_x = tip_r.x + 8.0f;
				const float db_y = tip_r.y + 9.0f;

				int h_col_icon = col_name ? skin_collections::get_collection_icon_id( col_name ) : -1;
				auto* h_col_tex = ( h_col_icon >= 0 ) ? skin_assets::get_collection_texture( h_col_icon ) : nullptr;
				if ( h_col_tex )
				{
					dl.image( db_x, db_y, db_sz, db_sz, h_col_tex, xdraw::color{ 255, 255, 255, 255 } );
				}
				else
				{
					const float db_cx = db_x + db_sz * 0.5f;
					const float db_cy = db_y + db_sz * 0.5f;
					const auto db_bg = xdraw::color{ 18, 20, 28, 255 };
					dl.triangle_filled( db_cx, db_y, db_x + db_sz, db_cy, db_x, db_cy, db_bg );
					dl.triangle_filled( db_x, db_cy, db_x + db_sz, db_cy, db_cx, db_y + db_sz, db_bg );
					const auto db_edge = detail::k_rarity_colors[ std::clamp( static_cast< int >( hovered_kit->rarity ), 0, 7 ) ];
					dl.line( db_cx, db_y, db_x + db_sz, db_cy, db_edge, 1.4f );
					dl.line( db_x + db_sz, db_cy, db_cx, db_y + db_sz, db_edge, 1.4f );
					dl.line( db_cx, db_y + db_sz, db_x, db_cy, db_edge, 1.4f );
					dl.line( db_x, db_cy, db_cx, db_y, db_edge, 1.4f );
				}

				dl.push_clip( tip_r.x + 2.0f, tip_r.y + 2.0f, tip_r.w - 4.0f, tip_r.h - 4.0f );

				const auto r_col = detail::k_rarity_colors[ std::clamp( static_cast< int >( hovered_kit->rarity ), 0, 7 ) ];
				dl.text( db_x + db_sz + 8.0f, db_y - 1.0f, hovered_kit->localized_name, r_col );

				if ( col_name )
				{
					dl.text( db_x + db_sz + 8.0f, db_y + 13.0f, col_name, xdraw::color{ 160, 164, 178, 220 } );
				}

				dl.pop_clip( );
			}

			if ( g_skin_popup.weapon_dropdown )
			{
				const float dd_w = 140.0f;
				const float dd_x = bar_x;
				const float dd_y = bar_y + bar_h + 2.0f;

				std::vector<const features::changer::econ_item_system::item_def*> cur_choices;
				if ( is_knife )
				{
					for ( const auto* k : econ.knives( ) ) cur_choices.push_back( k );
				}
				else if ( is_glove )
				{
					for ( const auto* g : econ.gloves( ) ) cur_choices.push_back( g );
				}
				else
				{
					for ( const auto* w : econ.guns( ) ) cur_choices.push_back( w );
				}

				const int max_show = std::min( 8, static_cast< int >( cur_choices.size( ) ) );
				const float dd_h = max_show * 22.0f;

				dl.rect_filled( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 24, 26, 32, 252 }, xdraw::corner_radius{ 4.0f } );
				dl.rect( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 55, 60, 72, 255 }, xdraw::corner_radius{ 4.0f } );

				for ( int c_i = 0; c_i < max_show; ++c_i )
				{
					const auto w_item = cur_choices[ c_i ];
					const auto w_r = xui::rect{ dd_x, dd_y + c_i * 22.0f, dd_w, 22.0f };
					const bool w_hover = input.in_rect( w_r );
					if ( w_hover && input.mouse_clicked )
					{
						g_skin_popup.def_index = w_item->def_index;
						systems::g_model_preview.equip_weapon( w_item->def_index );
						g_skin_popup.weapon_dropdown = false;
					}
					if ( w_hover || w_item->def_index == g_skin_popup.def_index )
					{
						dl.rect_filled( w_r.x, w_r.y, w_r.w, w_r.h, xdraw::color{ 45, 50, 65, 200 } );
					}
					dl.text( w_r.x + 8.0f, w_r.y + 3.0f, w_item->localized_name, xdraw::color{ 210, 215, 225, 255 } );
				}

				if ( input.mouse_clicked && !input.in_rect( xui::rect{ dd_x, dd_y, dd_w, dd_h } ) && !wep_hov )
				{
					g_skin_popup.weapon_dropdown = false;
				}
			}

			if ( g_skin_popup.rarity_dropdown )
			{
				const float dd_w = rarity_btn_w;
				const float dd_h = 8 * 22.0f;
				const float dd_x = rar_x;
				const float dd_y = bar_y + bar_h + 2.0f;

				dl.rect_filled( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 24, 26, 32, 252 }, xdraw::corner_radius{ 4.0f } );
				dl.rect( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 55, 60, 72, 255 }, xdraw::corner_radius{ 4.0f } );

				for ( int r = 0; r < 8; ++r )
				{
					const auto r_item = xui::rect{ dd_x, dd_y + r * 22.0f, dd_w, 22.0f };
					const bool r_hov = input.in_rect( r_item );
					if ( r_hov && input.mouse_clicked )
					{
						g_skin_popup.rarity_filter = r;
						g_skin_popup.rarity_dropdown = false;
					}

					if ( r_hov || g_skin_popup.rarity_filter == r )
					{
						dl.rect_filled( r_item.x, r_item.y, r_item.w, r_item.h, xdraw::color{ 45, 50, 65, 200 } );
					}

					const auto [rnw, rnh] = xdraw::measure_text( rarity_names[ r ] );
					dl.text( r_item.x + 8.0f, r_item.y + ( r_item.h - rnh ) * 0.5f, rarity_names[ r ], xdraw::color{ 210, 215, 225, 255 } );
				}

				if ( input.mouse_clicked && !input.in_rect( xui::rect{ dd_x, dd_y, dd_w, dd_h } ) && !rar_hov )
				{
					g_skin_popup.rarity_dropdown = false;
				}
			}

			if ( g_skin_popup.collection_dropdown && !is_item_list )
			{
				struct col_entry {
					std::string name;
					int icon_id;
				};
				std::vector<col_entry> avail_cols;
				avail_cols.push_back( { "All Collections", 0 } );

				std::unordered_set<std::string> seen_cols;
				for ( const auto& p : econ.paint_kits( ) )
				{
					if ( filter_by_valid && valid_kits.find( p.id ) == valid_kits.end( ) )
						continue;
					const auto* c_name = skin_collections::get_collection_name( p.id );
					if ( c_name && seen_cols.insert( c_name ).second )
					{
						const int c_icon = skin_collections::get_collection_icon_id( c_name );
						avail_cols.push_back( { c_name, c_icon } );
					}
				}

				const float dd_w = 170.0f;
				const float row_h = 24.0f;
				const float dd_h = std::min( 240.0f, static_cast< float >( avail_cols.size( ) ) * row_h );
				const float dd_x = col_x;
				const float dd_y = bar_y + bar_h + 2.0f;

				dl.rect_filled( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 24, 26, 32, 252 }, xdraw::corner_radius{ 4.0f } );
				dl.rect( dd_x, dd_y, dd_w, dd_h, xdraw::color{ 55, 60, 72, 255 }, xdraw::corner_radius{ 4.0f } );

				dl.push_clip( dd_x, dd_y, dd_w, dd_h );
				for ( size_t ci = 0; ci < avail_cols.size( ); ++ci )
				{
					const auto& col_item = avail_cols[ ci ];
					const auto c_r = xui::rect{ dd_x, dd_y + ci * row_h, dd_w, row_h };
					const bool c_hov = input.in_rect( c_r );
					const bool c_sel = ( ci == 0 && g_skin_popup.collection_filter_name.empty( ) ) ||
					                   ( ci > 0 && g_skin_popup.collection_filter_name == col_item.name );

					if ( c_hov && input.mouse_clicked )
					{
						if ( ci == 0 )
							g_skin_popup.collection_filter_name.clear( );
						else
							g_skin_popup.collection_filter_name = col_item.name;
						g_skin_popup.collection_dropdown = false;
					}

					if ( c_hov || c_sel )
					{
						dl.rect_filled( c_r.x, c_r.y, c_r.w, c_r.h, xdraw::color{ 45, 50, 65, 200 } );
					}

					if ( col_item.icon_id > 0 )
					{
						auto* c_tex = skin_assets::get_collection_texture( col_item.icon_id );
						if ( c_tex )
						{
							dl.image( c_r.x + 6.0f, c_r.y + 4.0f, 16.0f, 16.0f, c_tex, xdraw::color{ 255, 255, 255, 255 } );
						}
					}

					const float tx = ( col_item.icon_id > 0 ) ? ( c_r.x + 28.0f ) : ( c_r.x + 8.0f );
					const auto trunc_name = xui::truncate( col_item.name, dd_w - ( tx - dd_x ) - 6.0f );
					dl.text( tx, c_r.y + 4.0f, trunc_name, xdraw::color{ 210, 215, 225, 255 } );
				}
				dl.pop_clip( );

				if ( input.mouse_clicked && !input.in_rect( xui::rect{ dd_x, dd_y, dd_w, dd_h } ) && !col_hov )
				{
					g_skin_popup.collection_dropdown = false;
				}
			}

			if ( input.in_rect( pop_rect ) )
			{
				xui::ctx( ).input.mouse_clicked = false;
				xui::ctx( ).input.rmb_clicked = false;
				xui::ctx( ).input.mouse_down = false;
			}
		}

	}

	void menu::draw_skins( float group_w ) const
	{
		auto& econ = features::changer::g_econ_item_system;
		auto& dl = xui::draw::current( );
		const auto& s = xui::ctx( ).style;
		const auto& input = xui::ctx( ).input;

		const auto wx = this->m_x;
		const auto wy = this->m_y;
		const float fade_alpha = 1.0f;
		const bool block_loadout_input = detail::g_skin_popup.open;

		int& current_side = detail::current_side;

		std::int16_t cur_knife_def = 507;
		std::int16_t cur_glove_def = 5030;
		for ( const auto& [ def_id, _ ] : detail::skin_map( ) )
		{
			const auto* itm = econ.find_def( def_id );
			if ( !itm ) continue;
			if ( itm->category == features::changer::econ_item_system::item_category::knife )
				cur_knife_def = def_id;
			else if ( itm->category == features::changer::econ_item_system::item_category::glove )
				cur_glove_def = def_id;
		}

		auto sync_agent = [ & ]( int side )
		{
			const auto ag = ( side == 0 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def;
			const auto* ag_def = ( ag > 0 ) ? econ.find_def( ag ) : nullptr;

			int w_def = cur_knife_def;
			int w_paint = 0;
			if ( auto it = detail::skin_map( ).find( w_def ); it != detail::skin_map( ).end( ) )
			{
				w_paint = it->second.paint_kit_id;
			}
			else
			{
				for ( const auto& [d, sk] : detail::skin_map( ) )
				{
					const auto* itm = econ.find_def( d );
					if ( itm && itm->category == features::changer::econ_item_system::item_category::knife )
					{
						w_def = d;
						w_paint = sk.paint_kit_id;
						break;
					}
				}
			}

			int g_def = cur_glove_def;
			int g_paint = 0;
			if ( auto it = detail::skin_map( ).find( g_def ); it != detail::skin_map( ).end( ) )
			{
				g_paint = it->second.paint_kit_id;
			}
			else
			{
				for ( const auto& [d, sk] : detail::skin_map( ) )
				{
					if ( d >= 5027 && d <= 5035 )
					{
						g_def = d;
						g_paint = sk.paint_kit_id;
						break;
					}
				}
			}

			detail::sync_agent_preview_gear( side );
		};

		static int s_synced_team = -1;
		static std::int16_t s_synced_ag = -1;
		static std::int16_t s_synced_knife = -1;
		static std::int16_t s_synced_glove = -1;
		static std::size_t s_synced_skins = 0;
		const auto cur_equipped_ag = ( current_side == 0 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def;
		if ( s_synced_team != current_side || s_synced_ag != cur_equipped_ag ||
		     s_synced_knife != cur_knife_def || s_synced_glove != cur_glove_def ||
		     s_synced_skins != detail::skin_map( ).size( ) )
		{
			s_synced_team = current_side;
			s_synced_ag = cur_equipped_ag;
			s_synced_knife = cur_knife_def;
			s_synced_glove = cur_glove_def;
			s_synced_skins = detail::skin_map( ).size( );
			sync_agent( current_side );
		}

		constexpr float card_corner_r = 10.0f;
		constexpr float grid_y0 = 95.0f;
		constexpr float row_pitch = 81.0f;
		constexpr float card_h = 70.0f;

		constexpr float left_card_x = 25.0f;
		constexpr float left_card_w = 70.0f;

		auto& cur_medal_def = detail::cur_medal_def;
		auto& cur_music_def = detail::cur_music_def;

		if ( !econ.medals( ).empty( ) && !econ.find_def( cur_medal_def ) )
			cur_medal_def = econ.medals( )[ 0 ]->def_index;
		if ( !econ.music_kits( ).empty( ) && !econ.find_def( cur_music_def ) )
			cur_music_def = econ.music_kits( )[ 0 ]->def_index;

		for ( const auto& [def_id, skin_info] : detail::skin_map( ) )
		{
			const auto* itm = econ.find_def( def_id );
			if ( !itm ) continue;
			if ( itm->category == features::changer::econ_item_system::item_category::knife )
				cur_knife_def = def_id;
			else if ( itm->category == features::changer::econ_item_system::item_category::glove )
				cur_glove_def = def_id;
			else if ( itm->category == features::changer::econ_item_system::item_category::medal )
				cur_medal_def = def_id;
			else if ( itm->category == features::changer::econ_item_system::item_category::music_kit )
				cur_music_def = def_id;
		}

		const auto equipped_ag = ( current_side == 0 ) ? settings::g_changer.agents.ct_def : settings::g_changer.agents.t_def;
		const std::int16_t equip_slots[ 5 ] = {
			static_cast< std::int16_t >( equipped_ag > 0 ? equipped_ag : ( current_side == 0 ? 5036 : 5038 ) ),
			cur_glove_def,
			cur_knife_def,
			cur_music_def,
			cur_medal_def
		};

		for ( int i = 0; i < 5; ++i )
		{
			const float cy = wy + grid_y0 + i * row_pitch;
			const auto slot_rect = xui::rect{ wx + left_card_x, cy, left_card_w, card_h };
			const bool s_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( slot_rect );
			const auto s_def = equip_slots[ i ];
			const auto* item_p = econ.find_def( s_def );

			if ( s_hov && input.mouse_clicked )
			{
				detail::open_skin_popup( s_def );
			}

			const auto s_hov_t = xui::anim::lerp( xui::fnv1a( "ld_slot_hov_" ) + i, s_hov ? 1.0f : 0.0f, 14.0f );
			const auto s_bg_col = xui::lerp( xdraw::color{ 14, 14, 14, 255 }, xdraw::color{ 20, 20, 20, 255 }, s_hov_t );
			const auto s_border_col = xui::lerp( xdraw::color{ 28, 28, 28, 255 }, xdraw::color{ 54, 54, 54, 255 }, s_hov_t );
			dl.rect_filled( slot_rect.x, slot_rect.y, slot_rect.w, slot_rect.h, s_bg_col, xdraw::corner_radius{ card_corner_r } );
			dl.rect( slot_rect.x, slot_rect.y, slot_rect.w, slot_rect.h, s_border_col, xdraw::corner_radius{ card_corner_r } );

			const auto applied_it = detail::skin_map( ).find( s_def );
			const bool has_skin = ( applied_it != detail::skin_map( ).end( ) && applied_it->second.paint_kit_id > 0 );
			const features::changer::econ_item_system::skin_image* s_img = nullptr;
			if ( has_skin && item_p )
			{
				s_img = econ.get_skin_image( item_p->def_index, applied_it->second.paint_kit_id );
			}
			if ( ( !s_img || !s_img->srv ) && item_p )
			{
				s_img = econ.get_skin_image( item_p->image_inventory );
			}
			if ( ( !s_img || !s_img->srv ) && item_p )
			{
				s_img = econ.get_skin_image( item_p->def_index, 0 );
			}

			if ( !s_img && i == 1 )
			{
				for ( const auto& skin : econ.skins( ) )
				{
					if ( skin.def_index == s_def )
					{
						s_img = econ.get_skin_image( s_def, skin.paint_kit_id );
						break;
					}
				}
			}
			if ( !s_img && i == 3 )
			{
				s_img = econ.get_skin_image( "econ/music_kits/awolnation_01" );
			}
			if ( !s_img && i == 4 )
			{
				s_img = econ.get_skin_image( "econ/status_icons/5yearcoin" );
			}

			ID3D11ShaderResourceView* slot_srv = ( s_img && s_img->srv ) ? s_img->srv.Get( ) : nullptr;
			if ( !slot_srv && i == 0 )
			{
				slot_srv = ( current_side == 0 ) ? skin_assets::get_agent_ct_texture( ) : skin_assets::get_agent_t_texture( );
			}

			if ( slot_srv )
			{
				const float th = slot_rect.h - 18.0f;
				const float aspect = ( s_img && s_img->width > 0 && s_img->height > 0 ) ? ( static_cast< float >( s_img->width ) / static_cast< float >( s_img->height ) ) : 1.0f;
				const float tw = th * aspect;
				const float iw = std::min( tw, slot_rect.w - 14.0f );
				const float ih = iw / aspect;
				dl.image( slot_rect.x + ( slot_rect.w - iw ) * 0.5f, slot_rect.y + ( slot_rect.h - ih ) * 0.5f - 2.0f, iw, ih, slot_srv, xdraw::color{ 255, 255, 255, 255 } );
			}

			xdraw::color r_col = xdraw::color{ 120, 125, 135, 220 };
			if ( has_skin )
			{
				const auto* pk_info = econ.find_paint_kit( applied_it->second.paint_kit_id );
				if ( pk_info ) r_col = detail::k_rarity_colors[ std::clamp( static_cast< int >( pk_info->rarity ), 0, 7 ) ];
			}
			else if ( i == 2 ) r_col = detail::k_rarity_colors[ 6 ];
			else if ( i == 1 ) r_col = detail::k_rarity_colors[ 5 ];
			else if ( i == 4 ) r_col = xdraw::color{ 212, 175, 55, 255 };

			dl.rect_filled( slot_rect.x + 2.0f, slot_rect.bottom( ) - 5.0f, slot_rect.w - 4.0f, 5.0f, r_col, xdraw::corner_radius{ 2.0f } );
		}

		static float s_t_expand = ( current_side == 1 ) ? 1.0f : 0.0f;
		static float s_ct_expand = ( current_side == 0 ) ? 1.0f : 0.0f;
		const float target_t = ( current_side == 1 ) ? 1.0f : 0.0f;
		const float target_ct = ( current_side == 0 ) ? 1.0f : 0.0f;
		const float dt_step = std::clamp( xdraw::delta_time( ) * 14.0f, 0.0f, 1.0f );
		s_t_expand += ( target_t - s_t_expand ) * dt_step;
		s_ct_expand += ( target_ct - s_ct_expand ) * dt_step;

		const float pill_h = 28.0f;
		const float t_w = 28.0f + 76.0f * s_t_expand;
		const float ct_w = 28.0f + 118.0f * s_ct_expand;
		const float start_pills_x = wx + 130.0f;
		const float pill_y = wy + 58.0f;

		const auto t_rect = xui::rect{ start_pills_x, pill_y, t_w, pill_h };
		const auto ct_rect = xui::rect{ start_pills_x + t_w + 6.0f, pill_y, ct_w, pill_h };

		const bool t_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( t_rect );
		const bool ct_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( ct_rect );

		if ( t_hov && input.mouse_clicked && current_side != 1 )
		{
			current_side = 1;
			sync_agent( 1 );
		}
		if ( ct_hov && input.mouse_clicked && current_side != 0 )
		{
			current_side = 0;
			sync_agent( 0 );
		}

		const auto t_bg = ( current_side == 1 )
			? ( t_hov ? xdraw::color{ 232, 186, 86, 255 } : xdraw::color{ 218, 168, 74, 255 } )
			: ( t_hov ? xdraw::color{ 36, 38, 48, 255 } : xdraw::color{ 26, 28, 36, 255 } );
		dl.rect_filled( t_rect.x, t_rect.y, t_rect.w, t_rect.h, t_bg, xdraw::corner_radius{ 14.0f } );
		if ( current_side != 1 )
		{
			dl.rect( t_rect.x, t_rect.y, t_rect.w, t_rect.h, xdraw::color{ 55, 60, 75, 200 }, xdraw::corner_radius{ 14.0f }, 1.0f );
		}

		auto* t_icon = skin_assets::get_t_icon_texture( );
		if ( t_icon )
		{
			const auto t_ic_col = ( current_side == 1 ) ? xdraw::color{ 26, 19, 8, 255 } : xdraw::color{ 218, 168, 74, 255 };
			dl.image( t_rect.x + 4.0f, t_rect.y + 4.0f, 20.0f, 20.0f, t_icon, t_ic_col );
		}
		else
		{
			const auto ic_col = ( current_side == 1 ) ? xdraw::color{ 26, 19, 8, 255 } : xdraw::color{ 218, 168, 74, 255 };
			const float icx = t_rect.x + 14.0f, icy = t_rect.y + 14.0f;
			dl.line( icx, icy - 5.5f, icx, icy + 5.5f, ic_col, 1.5f );
			dl.line( icx - 3.5f, icy + 2.0f, icx + 3.5f, icy + 2.0f, ic_col, 1.4f );
		}
		if ( s_t_expand > 0.15f )
		{
			const float alpha_f = ( s_t_expand - 0.15f ) / 0.85f;
			const auto t_text_col = ( current_side == 1 )
				? xdraw::color{ 26, 19, 8, static_cast< std::uint8_t >( 255 * alpha_f * fade_alpha ) }
				: xdraw::color{ 218, 168, 74, static_cast< std::uint8_t >( 255 * alpha_f * fade_alpha ) };
			dl.text( t_rect.x + 27.0f, t_rect.y + 6.0f, "Terrorists", t_text_col );
		}

		const auto ct_bg = ( current_side == 0 )
			? ( ct_hov ? xdraw::color{ 176, 186, 255, 255 } : xdraw::color{ 154, 163, 255, 255 } )
			: ( ct_hov ? xdraw::color{ 36, 38, 48, 255 } : xdraw::color{ 26, 28, 36, 255 } );
		dl.rect_filled( ct_rect.x, ct_rect.y, ct_rect.w, ct_rect.h, ct_bg, xdraw::corner_radius{ 14.0f } );
		if ( current_side != 0 )
		{
			dl.rect( ct_rect.x, ct_rect.y, ct_rect.w, ct_rect.h, xdraw::color{ 55, 60, 75, 200 }, xdraw::corner_radius{ 14.0f }, 1.0f );
		}

		auto* ct_icon = skin_assets::get_ct_icon_texture( );
		if ( ct_icon )
		{
			const auto ct_ic_col = ( current_side == 0 ) ? xdraw::color{ 16, 18, 30, 255 } : xdraw::color{ 154, 163, 255, 255 };
			dl.image( ct_rect.x + 4.0f, ct_rect.y + 4.0f, 20.0f, 20.0f, ct_icon, ct_ic_col );
		}
		else
		{
			const auto ic_col = ( current_side == 0 ) ? xdraw::color{ 16, 18, 30, 255 } : xdraw::color{ 154, 163, 255, 255 };
			const float icx = ct_rect.x + 14.0f, icy = ct_rect.y + 14.0f;
			dl.line( icx - 4.5f, icy - 5.0f, icx + 4.5f, icy - 5.0f, ic_col, 1.4f );
			dl.line( icx - 4.5f, icy - 5.0f, icx - 4.5f, icy + 1.0f, ic_col, 1.4f );
			dl.line( icx + 4.5f, icy - 5.0f, icx + 4.5f, icy + 1.0f, ic_col, 1.4f );
			dl.line( icx - 4.5f, icy + 1.0f, icx, icy + 5.5f, ic_col, 1.4f );
			dl.line( icx + 4.5f, icy + 1.0f, icx, icy + 5.5f, ic_col, 1.4f );
		}
		if ( s_ct_expand > 0.15f )
		{
			const float alpha_f = ( s_ct_expand - 0.15f ) / 0.85f;
			const auto ct_text_col = ( current_side == 0 )
				? xdraw::color{ 16, 18, 30, static_cast< std::uint8_t >( 255 * alpha_f * fade_alpha ) }
				: xdraw::color{ 154, 163, 255, static_cast< std::uint8_t >( 255 * alpha_f * fade_alpha ) };
			dl.text( ct_rect.x + 27.0f, ct_rect.y + 6.0f, "Counter-Terrorists", ct_text_col );
		}

		const float preview_box_x = wx + 100.0f;
		const float preview_box_y = wy + 65.0f;
		const float preview_box_w = 214.0f;
		const float preview_box_h = 455.0f;

		auto* preview_tex = systems::g_agent_preview.get_texture( );
		if ( !preview_tex )
			preview_tex = systems::g_model_preview.get_texture( );
		if ( preview_tex )
		{
			dl.push_clip( preview_box_x, preview_box_y, preview_box_w, preview_box_h );
			const auto render_size = std::min( preview_box_w * 2.05f, preview_box_h );
			const auto render_x = preview_box_x + ( preview_box_w - render_size ) * 0.5f;
			const auto render_y = preview_box_y + ( preview_box_h - render_size ) * 0.5f;
			dl.image( render_x, render_y, render_size, render_size, preview_tex );
			dl.pop_clip( );
		}
		else
		{
			ID3D11ShaderResourceView* agent_body = ( current_side == 0 ) ? skin_assets::get_agent_ct_texture( ) : skin_assets::get_agent_t_texture( );
			if ( agent_body )
			{
				const float aspect = ( current_side == 0 ) ? ( 217.0f / 606.0f ) : ( 175.0f / 440.0f );
				const float img_h = 430.0f;
				const float img_w = img_h * aspect;
				const float img_x = preview_box_x + ( preview_box_w - img_w ) * 0.5f;
				const float img_y = preview_box_y + 10.0f;
				dl.image( img_x, img_y, img_w, img_h, agent_body, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255 * fade_alpha ) } );
			}
		}

		constexpr float right_col_x[ 3 ] = { 318.0f, 438.0f, 558.0f };
		constexpr float right_card_w = 110.0f;

		const std::int16_t loadout_weapons[ 3 ][ 5 ] = {

			{
				static_cast< std::int16_t >( current_side == 0 ? 61 : 4 ),
				static_cast< std::int16_t >( 2 ),
				static_cast< std::int16_t >( 64 ),
				static_cast< std::int16_t >( current_side == 0 ? 3 : 30 ),
				static_cast< std::int16_t >( 1 )
			},

			{
				static_cast< std::int16_t >( 35 ),
				static_cast< std::int16_t >( 25 ),
				static_cast< std::int16_t >( 23 ),
				static_cast< std::int16_t >( 19 ),
				static_cast< std::int16_t >( current_side == 0 ? 34 : 17 )
			},

			{
				static_cast< std::int16_t >( current_side == 0 ? 10 : 13 ),
				static_cast< std::int16_t >( current_side == 0 ? 16 : 7 ),
				static_cast< std::int16_t >( 40 ),
				static_cast< std::int16_t >( current_side == 0 ? 8 : 39 ),
				static_cast< std::int16_t >( 9 )
			}
		};

		for ( int c_i = 0; c_i < 3; ++c_i )
		{
			const float col_x = wx + right_col_x[ c_i ];

			for ( int r_i = 0; r_i < 5; ++r_i )
			{
				const float cy = wy + grid_y0 + r_i * row_pitch;
				const auto card_r = xui::rect{ col_x, cy, right_card_w, card_h };
				const bool c_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( card_r );

				const auto w_def = loadout_weapons[ c_i ][ r_i ];
				const auto* item_p = econ.find_def( w_def );

				if ( c_hov && input.mouse_clicked )
				{
					detail::open_skin_popup( w_def );
				}

				const auto hov_t = xui::anim::lerp( xui::fnv1a( "ld_card_hov_" ) + w_def, c_hov ? 1.0f : 0.0f, 14.0f );
				const auto bg_col = xui::lerp( xdraw::color{ 14, 14, 14, 255 }, xdraw::color{ 20, 20, 20, 255 }, hov_t );
				const auto border_col = xui::lerp( xdraw::color{ 28, 28, 28, 255 }, xdraw::color{ 54, 54, 54, 255 }, hov_t );
				dl.rect_filled( card_r.x, card_r.y, card_r.w, card_r.h, bg_col, xdraw::corner_radius{ card_corner_r } );
				dl.rect( card_r.x, card_r.y, card_r.w, card_r.h, border_col, xdraw::corner_radius{ card_corner_r } );

				const auto applied_it = detail::skin_map( ).find( w_def );
				const bool has_skin = ( applied_it != detail::skin_map( ).end( ) && applied_it->second.paint_kit_id > 0 );
				const features::changer::econ_item_system::skin_image* w_img = nullptr;
				if ( has_skin && item_p )
				{
					w_img = econ.get_skin_image( item_p->def_index, applied_it->second.paint_kit_id );
				}
				if ( ( !w_img || !w_img->srv ) && item_p )
				{
					w_img = econ.get_skin_image( item_p->image_inventory );
				}
				if ( ( !w_img || !w_img->srv ) && item_p )
				{
					w_img = econ.get_skin_image( item_p->def_index, 0 );
				}
				if ( ( !w_img || !w_img->srv ) && item_p )
				{
					std::string stem = item_p->name;
					if ( stem.starts_with( "weapon_" ) )
					{
						w_img = econ.get_skin_image( "econ/default_generated/" + stem + "_light" );
						if ( !w_img || !w_img->srv )
							w_img = econ.get_skin_image( "econ/weapons/base_weapons/" + stem );
						if ( !w_img || !w_img->srv )
							w_img = econ.get_skin_image( "weapons/" + stem );
					}
				}

				if ( w_img && w_img->srv )
				{
					const float th = card_r.h - 18.0f;
					const float tw = th * ( static_cast< float >( w_img->width ) / std::max( 1.0f, static_cast< float >( w_img->height ) ) );
					const float iw = std::min( tw, card_r.w - 14.0f );
					const float ih = iw * ( static_cast< float >( w_img->height ) / std::max( 1.0f, static_cast< float >( w_img->width ) ) );
					dl.image( card_r.x + ( card_r.w - iw ) * 0.5f, card_r.y + ( card_r.h - ih ) * 0.5f - 2.0f, iw, ih, w_img->srv.Get( ), xdraw::color{ 255, 255, 255, 255 } );
				}

				xdraw::color r_col = xdraw::color{ 120, 125, 135, 220 };
				if ( has_skin )
				{
					const auto* pk_info = econ.find_paint_kit( applied_it->second.paint_kit_id );
					if ( pk_info ) r_col = detail::k_rarity_colors[ std::clamp( static_cast< int >( pk_info->rarity ), 0, 7 ) ];
				}
				dl.rect_filled( card_r.x + 2.0f, card_r.bottom( ) - 5.0f, card_r.w - 4.0f, 5.0f, r_col, xdraw::corner_radius{ 2.0f } );
			}
		}

		const auto gear_icon_r = xui::rect{ wx + 20.0f, wy + 546.0f, 26.0f, 26.0f };
		const bool gear_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( gear_icon_r );

		auto* s_tex = skin_assets::get_settings_icon_texture( );
		if ( s_tex )
		{
			dl.image( gear_icon_r.x, gear_icon_r.y, gear_icon_r.w, gear_icon_r.h, s_tex, gear_hov ? xdraw::color{ 220, 225, 255, 255 } : xdraw::color{ 255, 255, 255, 255 } );
		}
		else
		{
			const auto gear_col = gear_hov ? xdraw::color{ 184, 192, 255, 255 } : xdraw::color{ 154, 163, 255, 255 };
			const float gcx = gear_icon_r.x + 13.0f, gcy = gear_icon_r.y + 13.0f;
			dl.circle( gcx, gcy, 7.0f, gear_col, 1.5f );
			dl.circle_filled( gcx, gcy, 3.0f, gear_col );
		}

		const auto folder_icon_r = xui::rect{ wx + 52.0f, wy + 547.0f, 27.0f, 24.0f };
		const bool folder_hov = !block_loadout_input && !xui::ctx( ).overlay_blocking( ) && input.in_rect( folder_icon_r );

		auto* f_tex = skin_assets::get_folder_icon_texture( );
		if ( f_tex )
		{
			dl.image( folder_icon_r.x, folder_icon_r.y, folder_icon_r.w, folder_icon_r.h, f_tex, folder_hov ? xdraw::color{ 220, 225, 255, 255 } : xdraw::color{ 255, 255, 255, 255 } );
		}
		else
		{
			const auto folder_col = folder_hov ? xdraw::color{ 184, 192, 255, 255 } : xdraw::color{ 154, 163, 255, 255 };
			const float fx = folder_icon_r.x + 2.0f;
			const float fy = folder_icon_r.y + 3.0f;
			dl.rect_filled( fx, fy, 8.0f, 4.0f, folder_col, xdraw::corner_radius{ 1.0f } );
			dl.rect_filled( fx, fy + 3.0f, 20.0f, 13.0f, folder_col, xdraw::corner_radius{ 2.0f } );
		}

		if ( detail::g_skin_popup.open )
		{
			detail::draw_skin_popup( wx, wy, this->m_w, this->m_h, fade_alpha );
		}
	}

	bool menu::is_skin_popup_open( ) const
	{
		return detail::g_skin_popup.open;
	}

}
