#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/settings.hpp>
#include <game/systems.hpp>
#include <game/steam.hpp>

#include <ui/render_mgr.hpp>

namespace rendering {

	namespace detail {

		constexpr const char* k_visible_material_names[ ]{
			"liquid", "metallic", "matte", "flat", "bloom", "outlines", "glow", "electric", "distortion", "hologram", "pearl", "lava", "glow 2", "wireframe",
			"pulsed electric", "water shimmer", "crystal", "fire", "halo", "flow", "dark matter", "data", "pbr", "plasma"
		};
		constexpr auto k_visible_material_count = static_cast< int >( std::size( k_visible_material_names ) );

		constexpr const char* k_occluded_material_names[ ]{
			"liquid (iz)", "matte (iz)", "flat (iz)", "bloom (iz)", "outlines (iz)", "glow (iz)", "electric (iz)", "distortion (iz)", "hologram (iz)", "lava (iz)", "glow 2 (iz)", "wireframe (iz)",
			"metallic (iz)", "pulsed electric (iz)", "water shimmer (iz)", "crystal (iz)", "fire (iz)", "halo (iz)", "flow (iz)", "dark matter (iz)", "data (iz)", "pbr (iz)", "plasma (iz)"
		};
		constexpr auto k_occluded_material_count = static_cast< int >( std::size( k_occluded_material_names ) );

		inline static void draw_chams_layer_visible( const char* label, const char* popup_id, settings::esp::chams_layer& layer )
		{
			xui::checkbox( label, layer.enabled );
			if ( xui::begin_popup( popup_id, 220.0f ) )
			{
				static std::unordered_map<std::string, int> mat_indices{};
				auto& current_mat = mat_indices[ popup_id ];

				const auto id = xui::make_id( std::string( "material" ) + popup_id );
				if ( !xui::overlays::find( id ) )
				{
					current_mat = static_cast< int >( layer.material.value );
					if ( current_mat < 0 || current_mat >= k_visible_material_count )
						current_mat = 0;
				}

				const auto combo_label = std::string( "material" ) + popup_id;
				if ( xui::combo( combo_label, current_mat, k_visible_material_names, k_visible_material_count ) )
				{
					layer.material.value = static_cast< settings::esp::cham_ids >( current_mat );
				}
				layer.material.value = static_cast< settings::esp::cham_ids >( current_mat );

				xui::color_picker( "color", layer.color );
				xui::end_popup( );
			}
		}

		inline static void draw_chams_layer_occluded( const char* label, const char* popup_id, settings::esp::chams_layer& layer )
		{
			xui::checkbox( label, layer.enabled );
			if ( xui::begin_popup( popup_id, 220.0f ) )
			{
				static std::unordered_map<std::string, int> mat_indices{};
				auto& current_mat = mat_indices[ popup_id ];

				const auto id = xui::make_id( std::string( "material" ) + popup_id );
				if ( !xui::overlays::find( id ) )
				{
					current_mat = static_cast< int >( layer.material.value ) - static_cast< int >( settings::esp::cham_ids::liquid_ignorez );
					if ( current_mat < 0 || current_mat >= k_occluded_material_count )
						current_mat = 0;
				}

				const auto combo_label = std::string( "material" ) + popup_id;
				if ( xui::combo( combo_label, current_mat, k_occluded_material_names, k_occluded_material_count ) )
				{
					layer.material.value = static_cast< settings::esp::cham_ids >( current_mat + static_cast< int >( settings::esp::cham_ids::liquid_ignorez ) );
				}
				layer.material.value = static_cast< settings::esp::cham_ids >( current_mat + static_cast< int >( settings::esp::cham_ids::liquid_ignorez ) );

				xui::color_picker( "color", layer.color );
				xui::end_popup( );
			}
		}

		inline static void draw_chams_layer_overlay( const char* label, const char* popup_id, settings::esp::chams_layer& layer )
		{
			xui::checkbox( label, layer.enabled );
			if ( xui::begin_popup( popup_id, 220.0f ) )
			{
				static std::unordered_map<std::string, int> mat_indices{};
				auto& current_mat = mat_indices[ popup_id ];

				const auto id = xui::make_id( std::string( "material" ) + popup_id );
				if ( !xui::overlays::find( id ) )
				{
					current_mat = static_cast< int >( layer.material.value );
					if ( current_mat < 0 || current_mat >= k_visible_material_count )
						current_mat = 0;
				}

				const auto combo_label = std::string( "material" ) + popup_id;
				if ( xui::combo( combo_label, current_mat, k_visible_material_names, k_visible_material_count ) )
				{
					layer.material.value = static_cast< settings::esp::cham_ids >( current_mat );
				}
				layer.material.value = static_cast< settings::esp::cham_ids >( current_mat );

				xui::color_picker( "color", layer.color );
				xui::end_popup( );
			}
		}

		inline static void draw_chams_config( const char* label, const char* id_suffix, settings::esp::chams_config& cfg, bool show_overlay = true )
		{
			xui::checkbox( label, cfg.enabled );

			char label_buf[ 64 ]{};
			char popup_id[ 64 ]{};

			std::snprintf( label_buf, sizeof( label_buf ), "visible##%s", id_suffix );
			std::snprintf( popup_id, sizeof( popup_id ), "##vis_%s", id_suffix );
			draw_chams_layer_visible( label_buf, popup_id, cfg.primary );

			std::snprintf( label_buf, sizeof( label_buf ), "occluded##%s", id_suffix );
			std::snprintf( popup_id, sizeof( popup_id ), "##occ_%s", id_suffix );
			draw_chams_layer_occluded( label_buf, popup_id, cfg.secondary );

			if ( show_overlay )
			{
				std::snprintf( label_buf, sizeof( label_buf ), "overlay##%s", id_suffix );
				std::snprintf( popup_id, sizeof( popup_id ), "##ovr_%s", id_suffix );
				draw_chams_layer_overlay( label_buf, popup_id, cfg.overlay );
			}
		}

	}

	void menu::draw_player( float group_w ) const
	{
		auto& esp = settings::g_esp;
		auto& p = esp.m_player;
		auto& dl = xui::draw::current( );
		const auto& input = xui::ctx( ).input;

		const auto subtab = this->m_subtab;
		const auto has_overlay = ( subtab <= 1 );

		auto& glow = ( subtab == 0 ) ? p.m_glow.enemy : p.m_glow.team;
		auto& glow_ragdoll = ( subtab == 0 ) ? p.m_glow.enemy_ragdoll : p.m_glow.team_ragdoll;

		const auto visuals_subtab_h = 32.0f;
		const auto row_y = this->m_y + tokens::top_bar_h + visuals_subtab_h;
		const auto row_h = std::max( 120.0f, this->m_h - tokens::top_bar_h - visuals_subtab_h - 14.0f );

		const auto strip_x = this->m_x + 14.0f;
		const auto strip_y = row_y + 8.0f;

		for ( int i = 0; i < 3; ++i )
		{
			const auto btn_x = strip_x;
			const auto btn_y = strip_y + static_cast< float >( i ) * 34.0f;
			const auto btn_w = 26.0f;
			const auto btn_h = 26.0f;

			const bool hovered = input.mouse_x >= btn_x && input.mouse_x <= btn_x + btn_w &&
			                     input.mouse_y >= btn_y && input.mouse_y <= btn_y + btn_h;
			if ( hovered && input.mouse_clicked && !xui::ctx( ).overlay_blocking( ) )
			{
				const_cast< menu* >( this )->m_subtab = i;
			}

			const bool active = ( this->m_subtab == i );
			if ( active )
			{
				dl.rect_filled( btn_x, btn_y, btn_w, btn_h, tokens::col_accent, xdraw::corner_radius{ 6.0f } );
			}
			else
			{
				dl.rect_filled( btn_x, btn_y, btn_w, btn_h, hovered ? tokens::col_elevated : xdraw::color{ 20, 21, 28, 200 }, xdraw::corner_radius{ 6.0f } );
			}

			ID3D11ShaderResourceView* tex{ nullptr };
			if ( i == 0 )
				tex = active ? this->m_textures.visuals_enemy_on.resource.Get( ) : this->m_textures.visuals_enemy_off.resource.Get( );
			else if ( i == 1 )
				tex = active ? this->m_textures.visuals_team_on.resource.Get( ) : this->m_textures.visuals_team_off.resource.Get( );
			else
				tex = active ? this->m_textures.visuals_local_on.resource.Get( ) : this->m_textures.visuals_local_off.resource.Get( );

			if ( tex )
			{
				const auto icon_col = active ? xdraw::color{ 16, 16, 22, 255 } : xdraw::color{ 90, 95, 115, 255 };
				dl.image( btn_x + 4.5f, btn_y + 4.5f, 17.0f, 17.0f, tex, icon_col );
			}
		}

		const auto util_y = this->m_y + this->m_h - 38.0f;
		const auto gear_x = this->m_x + 14.0f;
		const auto folder_x = this->m_x + 40.0f;
		constexpr auto util_sz{ 20.0f };

		const auto gear_btn = xui::rect{ gear_x, util_y, util_sz, util_sz };
		const auto folder_btn = xui::rect{ folder_x, util_y, util_sz, util_sz };
		const auto gear_hovered = input.in_rect( gear_btn ) && !xui::ctx( ).overlay_blocking( );
		const auto folder_hovered = input.in_rect( folder_btn ) && !xui::ctx( ).overlay_blocking( );

		const auto gear_cx = gear_x + util_sz * 0.5f;
		const auto folder_cx = folder_x + util_sz * 0.5f;
		const auto util_cy = util_y + util_sz * 0.5f;

		const auto menu_reveal = xui::ease::out_cubic( this->m_open_anim );
		const auto gear_act = gear_hovered || this->m_font_settings_open;
		const auto gear_glow_t = xui::anim::lerp( xui::fnv1a( "gear_glow_act" ), gear_act ? 1.0f : 0.0f, 16.0f );
		const auto folder_glow_t = xui::anim::lerp( xui::fnv1a( "folder_glow_act" ), folder_hovered ? 1.0f : 0.0f, 16.0f );

		if ( gear_glow_t > 0.01f )
		{
			xdraw::get_glow( ).circle_filled( gear_cx, util_cy, 12.0f, tokens::col_accent.alpha( static_cast< std::uint8_t >( 90.0f * gear_glow_t * menu_reveal ) ) );
			if ( this->m_textures.settings.resource )
			{
				xdraw::get_glow( ).image( gear_x, util_y, util_sz, util_sz, this->m_textures.settings.resource.Get( ), tokens::col_accent.alpha( static_cast< std::uint8_t >( 200.0f * gear_glow_t * menu_reveal ) ) );
			}
		}

		if ( folder_glow_t > 0.01f )
		{
			xdraw::get_glow( ).circle_filled( folder_cx, util_cy, 12.0f, tokens::col_accent.alpha( static_cast< std::uint8_t >( 90.0f * folder_glow_t * menu_reveal ) ) );
			if ( this->m_textures.cfg_folder_on.resource )
			{
				xdraw::get_glow( ).image( folder_x, util_y, util_sz, util_sz, this->m_textures.cfg_folder_on.resource.Get( ), tokens::col_accent.alpha( static_cast< std::uint8_t >( 200.0f * folder_glow_t * menu_reveal ) ) );
			}
		}

		if ( this->m_textures.settings.resource )
		{
			const auto gear_col = xui::lerp( tokens::col_accent, xdraw::color{ 230, 235, 255, 255 }, gear_glow_t );
			dl.image( gear_x, util_y, util_sz, util_sz, this->m_textures.settings.resource.Get( ), gear_col );
		}
		if ( this->m_textures.cfg_folder_on.resource )
		{
			const auto folder_col = xui::lerp( tokens::col_accent, xdraw::color{ 230, 235, 255, 255 }, folder_glow_t );
			dl.image( folder_x, util_y, util_sz, util_sz, this->m_textures.cfg_folder_on.resource.Get( ), folder_col );
		}

		if ( gear_hovered && input.mouse_clicked )
		{
			this->m_font_settings_open = !this->m_font_settings_open;
		}
		if ( folder_hovered && input.mouse_clicked )
		{
			const_cast< menu* >( this )->m_tab = 4;
		}

		const auto card_w = 238.0f;
		const auto card_x = ( this->m_x + this->m_w ) - card_w - 14.0f;
		const auto card_y = row_y + 8.0f;
		const auto card_h = row_h - 6.0f;

		dl.rect_filled_blurred( card_x, card_y, card_w, card_h, xdraw::corner_radius{ 14.0f } );
		dl.rect_filled( card_x, card_y, card_w, card_h, tokens::col_card, xdraw::corner_radius{ 14.0f } );
		dl.rect( card_x, card_y, card_w, card_h, xdraw::color{ 30, 32, 42, 140 }, xdraw::corner_radius{ 14.0f }, 1.0f );

		const auto preview_x = strip_x + 26.0f + 6.0f;
		const auto preview_y = row_y + 8.0f;
		const auto preview_w = std::max( 100.0f, card_x - preview_x - 6.0f );
		const auto preview_h = card_h;

		this->draw_esp_preview( preview_x, preview_y, preview_w, preview_h, this->m_subtab );

		xui::layout::set_cursor( card_x - this->m_x, card_y - this->m_y );

		const auto prev_child_bg = xui::ctx( ).style.child_bg;
		xui::ctx( ).style.child_bg = xdraw::color( 0, 0, 0, 0 );
		const bool child_open = xui::begin_child( "##visuals_settings", card_w, card_h, true );
		xui::ctx( ).style.child_bg = prev_child_bg;

		if ( child_open )
		{
			if ( has_overlay )
			{
				auto& ov = p.m_overlay[ subtab ];

				xui::checkbox( "enabled", ov.enabled );
				xui::checkbox( "bounding box", ov.m_box.enabled );
				if ( xui::begin_popup( "##box_popup", 220.0f ) )
				{
					constexpr const char* box_styles[ ]{ "full", "cornered" };
					xui::combo( "style##box", ov.m_box.style.value, box_styles, 2 );

					xui::checkbox( "fill", ov.m_box.fill );
					xui::checkbox( "outline", ov.m_box.outline );
					xui::slider_float( "corner length", ov.m_box.corner_length, 2.0f, 20.0f, "%.0f" );
					xui::color_picker( "visible color##box", ov.m_box.visible_color );
					xui::color_picker( "occluded color##box", ov.m_box.occluded_color );
					xui::end_popup( );
				}

				xui::checkbox( "skeleton", ov.m_skeleton.enabled );
				if ( xui::begin_popup( "##skeleton_popup", 220.0f ) )
				{
					constexpr const char* skel_modes[ ]{ "normal", "backtrack" };
					xui::combo( "mode##skel", ov.m_skeleton.type.value, skel_modes, 2 );

					xui::slider_float( "thickness##skel", ov.m_skeleton.thickness, 0.5f, 4.0f, "%.1f" );
					xui::color_picker( "visible color##skel", ov.m_skeleton.visible_color );
					xui::color_picker( "occluded color##skel", ov.m_skeleton.occluded_color );
					xui::end_popup( );
				}

				xui::checkbox( "health bar", ov.m_health_bar.enabled );
				if ( xui::begin_popup( "##health_popup", 220.0f ) )
				{
					xui::checkbox( "outline##hp", ov.m_health_bar.outline_setting );
					xui::checkbox( "gradient##hp", ov.m_health_bar.gradient );
					xui::checkbox( "show value##hp", ov.m_health_bar.show_value );
					xui::checkbox( "glow##hp", ov.m_health_bar.glow );
					xui::color_picker( "background##hp", ov.m_health_bar.background_color );
					xui::color_picker( "outline color##hp", ov.m_health_bar.outline_color );
					xui::color_picker( "text color##hp", ov.m_health_bar.text_color );
					xui::color_picker( "glow color##hp", ov.m_health_bar.glow_color );
					xui::slider_float( "glow strength##hp", ov.m_health_bar.glow_strength, 0.1f, 1.0f, "%.2f" );
					xui::end_popup( );
				}

				constexpr const char* bar_positions[ ]{ "left", "top", "bottom" };
				xui::combo( "hp position", ov.m_health_bar.position.value, bar_positions, 3 );
				xui::slider_float( "hp offset", ov.m_health_bar.offset, 0.0f, 30.0f, "%.1f" );

				xui::color_picker( "full hp color", ov.m_health_bar.full_color );
				xui::color_picker( "low hp color", ov.m_health_bar.low_color );

				xui::layout::separator( );

				xui::checkbox( "ammo bar", ov.m_ammo_bar.enabled );
				if ( xui::begin_popup( "##ammo_popup", 220.0f ) )
				{
					constexpr const char* ammo_positions[ ]{ "left", "top", "bottom" };
					xui::combo( "position##ammo", ov.m_ammo_bar.position.value, ammo_positions, 3 );

					xui::checkbox( "outline##ammo", ov.m_ammo_bar.outline_setting );
					xui::checkbox( "gradient##ammo", ov.m_ammo_bar.gradient );
					xui::checkbox( "show value##ammo", ov.m_ammo_bar.show_value );
					xui::color_picker( "full color##ammo", ov.m_ammo_bar.full_color );
					xui::color_picker( "low color##ammo", ov.m_ammo_bar.low_color );
					xui::color_picker( "background##ammo", ov.m_ammo_bar.background_color );
					xui::color_picker( "outline color##ammo", ov.m_ammo_bar.outline_color );
					xui::color_picker( "text color##ammo", ov.m_ammo_bar.text_color );
					xui::end_popup( );
				}

				xui::checkbox( "name", ov.m_name.enabled );
				constexpr const char* esp_fonts[ ]{ "pixel7", "inter", "inter bold", "nunito", "bricolage", "cutive mono", "indie flower", "press start 2p", "rubik spray paint" };
				xui::combo( "esp font", p.font.value, esp_fonts, 9 );
				xui::slider_float( "render distance", p.render_distance, 0.0f, 500.0f, "%.0f m" );
				if ( xui::begin_popup( "##name_popup", 220.0f ) )
				{
					xui::checkbox( "gradient##name", ov.m_name.gradient );
					xui::color_picker( "color##name", ov.m_name.color );
					xui::color_picker( "gradient color##name", ov.m_name.gradient_color );
					xui::end_popup( );
				}

				xui::checkbox( "weapon", ov.m_weapon.enabled );
				if ( xui::begin_popup( "##weapon_popup", 220.0f ) )
				{
					constexpr const char* display_types[ ]{ "text", "icon", "text + icon" };
					xui::combo( "display##wep", ov.m_weapon.display.value, display_types, 3 );

					xui::color_picker( "text color##wep", ov.m_weapon.text_color );
					xui::color_picker( "icon color##wep", ov.m_weapon.icon_color );
					xui::end_popup( );
				}

				xui::checkbox( "flags", ov.m_info_flags.enabled );
				if ( xui::begin_popup( "##flags_popup", 220.0f ) )
				{
					constexpr const char* flag_names[ ]{ "money", "armor", "kit", "scoped", "defusing", "flashed", "ping", "distance" };
					xui::multicombo( "flags##mc", ov.m_info_flags.flags, flag_names, settings::esp::player::overlay::info_flags::count );

					xui::color_picker( "money##flags", ov.m_info_flags.money_color );
					xui::color_picker( "armor##flags", ov.m_info_flags.armor_color );
					xui::color_picker( "kit##flags", ov.m_info_flags.kit_color );
					xui::color_picker( "scoped##flags", ov.m_info_flags.scoped_color );
					xui::color_picker( "defusing##flags", ov.m_info_flags.defusing_color );
					xui::color_picker( "flashed##flags", ov.m_info_flags.flashed_color );
					xui::color_picker( "distance##flags", ov.m_info_flags.distance_color );
					xui::end_popup( );
				}

				xui::checkbox( "oof arrows", ov.m_oof_arrow.enabled );
				if ( xui::begin_popup( "##oof_popup", 220.0f ) )
				{
					xui::checkbox( "glow##oof", ov.m_oof_arrow.glow );
					xui::slider_float( "width##oof", ov.m_oof_arrow.width, 4.0f, 40.0f, "%.0f" );
					xui::slider_float( "height##oof", ov.m_oof_arrow.height, 4.0f, 40.0f, "%.0f" );
					xui::slider_float( "radius x##oof", ov.m_oof_arrow.radius_x, 20.0f, 400.0f, "%.0f" );
					xui::slider_float( "radius y##oof", ov.m_oof_arrow.radius_y, 20.0f, 400.0f, "%.0f" );
					xui::color_picker( "visible color##oof", ov.m_oof_arrow.visible_color );
					xui::color_picker( "occluded color##oof", ov.m_oof_arrow.occluded_color );
					xui::end_popup( );
				}

				xui::checkbox( "glow", glow.enabled );
				if ( xui::begin_popup( "##glow_popup", 220.0f ) )
				{
					xui::color_picker( "color##glow", glow.color );
					xui::end_popup( );
				}

				xui::layout::separator( );

				auto& chams = ( subtab == 0 ) ? p.m_chams.enemy : p.m_chams.team;
				auto& chams_ragdoll = ( subtab == 0 ) ? p.m_chams.enemy_ragdoll : p.m_chams.team_ragdoll;

				detail::draw_chams_config( "chams", "main", chams );
				xui::layout::separator( );
				detail::draw_chams_config( "ragdoll chams", "ragdoll", chams_ragdoll, false );

				if ( subtab == 0 )
				{
					xui::layout::separator( );
					detail::draw_chams_config( "backtrack chams", "bt", p.m_chams.backtrack, false );
					detail::draw_chams_config( "onshot chams", "os", p.m_chams.onshot, false );
					xui::slider_float( "fade##ft", p.m_chams.onshot_fade_time, 0.1f, 5.0f, "%.0f" );
					xui::layout::separator( );
					xui::checkbox( "hit flash", p.m_chams.damage.enabled );
					if ( xui::begin_popup( "##dmg_flash_popup", 220.0f ) )
					{
						xui::color_picker( "color##dmg_flash", p.m_chams.damage.color );
						xui::slider_float( "duration##dmg_flash", p.m_chams.damage.duration, 0.1f, 1.0f, "%.2fs" );
						xui::end_popup( );
					}
				}
			}
			else
			{
				detail::draw_chams_config( "local chams", "local", p.m_chams.local );
				xui::layout::separator( );
				detail::draw_chams_config( "ragdoll chams", "local_ragdoll", p.m_chams.local_ragdoll, false );
				xui::layout::separator( );
				detail::draw_chams_config( "weapon chams", "vm_weapon", esp.m_viewmodel.weapon );
				xui::layout::separator( );
				detail::draw_chams_config( "arms chams", "vm_arms", esp.m_viewmodel.arms );
				xui::layout::separator( );
				xui::checkbox( "glow", p.m_glow.local.enabled );
				if ( xui::begin_popup( "##local_glow_popup", 220.0f ) )
				{
					xui::color_picker( "color##local_glow", p.m_glow.local.color );
					xui::end_popup( );
				}
			}

			xui::end_child( );
		}

		const auto popup_w = 200.0f;
		const auto popup_h = 298.0f;
		const auto popup_x = gear_x;
		const auto popup_y = util_y - popup_h - 6.0f;
		const auto popup_rect = xui::rect{ popup_x, popup_y, popup_w, popup_h };

		const auto id_custom_accent = xui::make_id( "custom color##gear_accent" );
		const auto accent_picker_open = xui::overlays::is_open( id_custom_accent ) || xui::overlays::is_open( id_custom_accent + 100 );

		if ( this->m_font_settings_open && input.mouse_clicked && !xui::ctx( ).overlay_blocking( ) && !accent_picker_open )
		{
			if ( !popup_rect.contains( input.mouse_x, input.mouse_y ) && !gear_btn.contains( input.mouse_x, input.mouse_y ) )
			{
				this->m_font_settings_open = false;
			}
		}

		if ( !this->m_font_settings_open && accent_picker_open )
		{
			xui::overlays::close( id_custom_accent );
			xui::overlays::close( id_custom_accent + 100 );
		}

		const auto popup_anim = xui::anim::lerp( xui::fnv1a( "player_gear_popup" ), this->m_font_settings_open ? 1.0f : 0.0f, 16.0f );
		if ( popup_anim > 0.005f )
		{
			const auto ease_t = xui::ease::out_cubic( popup_anim );
			const auto alpha_u8 = static_cast< std::uint8_t >( 255.0f * ease_t );
			const auto slide_y = ( 1.0f - ease_t ) * 12.0f;
			const auto anim_popup_y = popup_y + slide_y;

			xdraw::get_glow( ).rect_filled( popup_x + 2.0f, anim_popup_y + 2.0f, popup_w - 4.0f, popup_h - 4.0f, tokens::col_accent.alpha( static_cast< std::uint8_t >( 24.0f * ease_t ) ), xdraw::corner_radius{ 8.0f } );

			dl.rect_filled_blurred( popup_x, anim_popup_y, popup_w, popup_h, xdraw::corner_radius{ 8.0f }, xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 210.0f * ease_t ) } );
			dl.rect_filled( popup_x, anim_popup_y, popup_w, popup_h, tokens::col_card.alpha( static_cast< std::uint8_t >( 240.0f * ease_t ) ), xdraw::corner_radius{ 8.0f } );
			dl.rect( popup_x, anim_popup_y, popup_w, popup_h, tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 60.0f * ease_t ) ), xdraw::corner_radius{ 8.0f }, 1.0f );

			xdraw::push_font( rendering::g_fonts.gui_font[ rendering::fonts::size::petite ] );
			dl.text( popup_x + 10.0f, anim_popup_y + 8.0f, "ACCENT COLOR", tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 170.0f * ease_t ) ) );
			xdraw::pop_font( );

			static constexpr xdraw::color theme_colors[ 5 ]{
				{ 167, 139, 250, 255 },
				{ 190, 164, 255, 255 },
				{ 122, 224, 181, 255 },
				{ 255, 171, 112, 255 },
				{ 210, 214, 224, 255 }
			};
			constexpr auto dot_radius{ 6.0f };
			constexpr auto dot_spacing{ 28.0f };
			const auto dots_start_x = popup_x + 22.0f;
			const auto dots_y = anim_popup_y + 27.0f;

			for ( int i = 0; i < 5; ++i )
			{
				const auto cx = dots_start_x + static_cast< float >( i ) * dot_spacing;
				const auto dot_rect = xui::rect{ cx - 10.0f, dots_y - 10.0f, 20.0f, 20.0f };
				const auto dot_hovered = this->m_font_settings_open && input.in_rect( dot_rect );
				const auto is_selected = ( this->m_theme_preset == i );

				if ( is_selected )
				{
					xdraw::get_glow( ).circle_filled( cx, dots_y, 8.0f, theme_colors[ i ].alpha( static_cast< std::uint8_t >( 160.0f * ease_t ) ) );
					dl.circle( cx, dots_y, 8.0f, theme_colors[ i ].alpha( alpha_u8 ), 1.5f );
				}
				else if ( dot_hovered )
				{
					dl.circle( cx, dots_y, 8.0f, tokens::col_text.alpha( static_cast< std::uint8_t >( 140.0f * ease_t ) ), 1.0f );
				}

				dl.circle_filled( cx, dots_y, dot_radius, theme_colors[ i ].alpha( alpha_u8 ) );

				if ( this->m_font_settings_open && dot_hovered && input.mouse_clicked )
				{
					const_cast< menu* >( this )->apply_theme_preset( i );
				}
			}

			if ( auto win = xui::layout::current_window( ) )
			{
				const auto prev_cx = win->cursor_x;
				const auto prev_cy = win->cursor_y;
				const auto prev_lh = win->line_h;

				win->cursor_x = ( popup_x + 10.0f ) - win->bounds.x;
				win->cursor_y = ( anim_popup_y + 44.0f ) - win->bounds.y;
				win->line_h = 0.0f;

				xdraw::push_font( rendering::g_fonts.gui_font[ rendering::fonts::size::normal ] );
				if ( xui::color_picker( "custom color##gear_accent", settings::g_misc.m_hud_accent.color.value, popup_w - 20.0f, false ) )
				{
					const_cast< menu* >( this )->m_theme_preset = -1;
					tokens::col_accent = settings::g_misc.m_hud_accent.color.value;
					xui::ctx( ).style.accent = tokens::col_accent;
				}
				xdraw::pop_font( );

				win->cursor_x = prev_cx;
				win->cursor_y = prev_cy;
				win->line_h = prev_lh;
			}

			dl.line( popup_x + 8.0f, anim_popup_y + 70.0f, popup_x + popup_w - 8.0f, anim_popup_y + 70.0f, tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 45.0f * ease_t ) ), 1.0f );

			xdraw::push_font( rendering::g_fonts.gui_font[ rendering::fonts::size::petite ] );
			dl.text( popup_x + 10.0f, anim_popup_y + 75.0f, "GUI FONT", tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 170.0f * ease_t ) ) );
			xdraw::pop_font( );

			static constexpr const char* font_names[ 7 ]{
				"Comfortaa",
				"Inter",
				"Geist Mono",
				"JetBrains Mono",
				"Merriweather Sans",
				"Nunito",
				"Quicksand"
			};

			xdraw::push_font( rendering::g_fonts.gui_font[ rendering::fonts::size::normal ] );
			for ( int i = 0; i < 7; ++i )
			{
				const auto row_y = anim_popup_y + 92.0f + static_cast< float >( i ) * 23.0f;
				const auto row_rect = xui::rect{ popup_x + 6.0f, row_y, popup_w - 12.0f, 21.0f };
				const auto is_active = ( this->m_selected_font_index == i );
				const auto row_hovered = this->m_font_settings_open && input.in_rect( row_rect );
				const auto hover_t = xui::anim::lerp( xui::fnv1a( "p_fpop_row_h_" ) + i, row_hovered ? 1.0f : 0.0f, 15.0f );

				if ( is_active )
				{
					dl.rect_filled( row_rect.x, row_rect.y, row_rect.w, row_rect.h, tokens::col_accent.alpha( static_cast< std::uint8_t >( 45.0f * ease_t ) ), xdraw::corner_radius{ 4.0f } );
					dl.rect( row_rect.x, row_rect.y, row_rect.w, row_rect.h, tokens::col_accent.alpha( static_cast< std::uint8_t >( 120.0f * ease_t ) ), xdraw::corner_radius{ 4.0f }, 1.0f );

					xdraw::get_glow( ).circle_filled( row_rect.x + 10.0f, row_rect.y + 10.5f, 4.0f, tokens::col_accent.alpha( static_cast< std::uint8_t >( 150.0f * ease_t ) ) );
					dl.circle_filled( row_rect.x + 10.0f, row_rect.y + 10.5f, 3.0f, tokens::col_accent.alpha( alpha_u8 ) );
				}
				else
				{
					if ( hover_t > 0.01f )
					{
						dl.rect_filled( row_rect.x, row_rect.y, row_rect.w, row_rect.h, tokens::col_elevated.alpha( static_cast< std::uint8_t >( 140.0f * hover_t * ease_t ) ), xdraw::corner_radius{ 4.0f } );
					}
					dl.circle( row_rect.x + 10.0f, row_rect.y + 10.5f, 3.0f, tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 80.0f * ease_t ) ), 1.0f );
				}

				const auto base_col = is_active ? tokens::col_accent : xui::lerp( tokens::col_text_dim, tokens::col_text, hover_t );
				dl.text( row_rect.x + 22.0f, row_rect.y + 2.0f, font_names[ i ], base_col.alpha( alpha_u8 ) );

				if ( this->m_font_settings_open && row_hovered && input.mouse_clicked )
				{
					this->m_selected_font_index = i;
					rendering::g_fonts.set_gui_font( i );
				}
			}

			dl.line( popup_x + 8.0f, anim_popup_y + 258.0f, popup_x + popup_w - 8.0f, anim_popup_y + 258.0f, tokens::col_text_dim.alpha( static_cast< std::uint8_t >( 45.0f * ease_t ) ), 1.0f );

			const auto misc_row = xui::rect{ popup_x + 6.0f, anim_popup_y + 264.0f, popup_w - 12.0f, 24.0f };
			const auto misc_hovered = this->m_font_settings_open && input.in_rect( misc_row );
			const auto misc_h_t = xui::anim::lerp( xui::fnv1a( "p_fpop_misc_h" ), misc_hovered ? 1.0f : 0.0f, 15.0f );

			if ( misc_h_t > 0.01f )
			{
				dl.rect_filled( misc_row.x, misc_row.y, misc_row.w, misc_row.h, tokens::col_elevated.alpha( static_cast< std::uint8_t >( 140.0f * misc_h_t * ease_t ) ), xdraw::corner_radius{ 4.0f } );
			}
			xdraw::push_font( rendering::g_fonts.gui_font[ rendering::fonts::size::petite ] );
			const auto misc_text_col = xui::lerp( tokens::col_text_dim, tokens::col_accent, misc_h_t );
			dl.text( misc_row.x + 10.0f, misc_row.y + 6.0f, "Go to Misc settings ->", misc_text_col.alpha( alpha_u8 ) );
			xdraw::pop_font( );

			if ( this->m_font_settings_open && misc_hovered && input.mouse_clicked )
			{
				const_cast< menu* >( this )->m_tab = 3;
				this->m_font_settings_open = false;
			}

			xdraw::pop_font( );
		}

	}

	void menu::draw_esp_preview( float x, float y, float w, float h, int subtab ) const
	{
		auto& dl = xui::draw::current( );
		const auto& esp = settings::g_esp;
		const auto& p = esp.m_player;

		const auto is_enemy = ( subtab == 0 );
		const auto is_team = ( subtab == 1 );

		static int s_last_esp_sync_subtab = -1;
		if ( s_last_esp_sync_subtab != subtab )
		{
			s_last_esp_sync_subtab = subtab;
			const int sync_side = ( subtab == 0 ) ? 1 : 0;
			detail::sync_agent_preview_gear( sync_side );
		}

		const auto& ov = is_enemy ? p.m_overlay[ 0 ] : is_team ? p.m_overlay[ 1 ] : p.m_overlay[ 0 ];
		const auto& chams = is_enemy ? p.m_chams.enemy : is_team ? p.m_chams.team : p.m_chams.local;
		const auto& glow = is_enemy ? p.m_glow.enemy : is_team ? p.m_glow.team : p.m_glow.local;
		auto* preview_esp_font = rendering::g_fonts.get_esp_font( static_cast<int>( p.font.value ) );
		dl.push_clip( x, y, w, h );

		const auto render_size = std::min( w * 1.85f, h * 0.98f );
		const auto render_x = x + ( w - render_size ) * 0.5f;
		const auto render_y = y + ( h - render_size ) * 0.5f - 2.0f;

		auto* preview_tex = systems::g_model_preview.get_texture( );
		if ( !preview_tex )
		{

			const auto spin_cx = std::floorf( x + w * 0.5f );
			const auto spin_cy = std::floorf( y + h * 0.5f );
			const auto time = static_cast< float >( GetTickCount64( ) % 3600000 ) * 0.001f;
			const auto base_angle = time * 4.5f;

			constexpr int segments = 28;
			constexpr float arc_span = 4.8f;
			constexpr float radius = 15.0f;
			constexpr float thickness = 2.5f;

			for ( int i = 0; i < segments; ++i )
			{
				const float t0 = static_cast< float >( i ) / static_cast< float >( segments );
				const float t1 = static_cast< float >( i + 1 ) / static_cast< float >( segments );

				const float a0 = base_angle + t0 * arc_span;
				const float a1 = base_angle + t1 * arc_span;

				const float p0_x = spin_cx + std::cos( a0 ) * radius;
				const float p0_y = spin_cy + std::sin( a0 ) * radius;
				const float p1_x = spin_cx + std::cos( a1 ) * radius;
				const float p1_y = spin_cy + std::sin( a1 ) * radius;

				const auto alpha = static_cast< std::uint8_t >( 245.0f * ( t1 * t1 ) );
				if ( alpha > 4 )
				{
					dl.line( p0_x, p0_y, p1_x, p1_y, xdraw::color{ 255, 255, 255, alpha }, thickness );
				}
			}

			dl.pop_clip( );
			return;
		}

		const auto preview_pawn = systems::g_model_preview.preview_pawn( );
		float bx{}, by{}, bw{}, bh{};
		bool has_3d_bounds = false;

		dl.image( render_x, render_y, render_size, render_size, preview_tex );

		if ( preview_tex && preview_pawn && systems::g_model_preview.is_matrix_valid( ) )
		{
			const auto skel = systems::g_bones.get_skeleton( preview_pawn );
			float min_x = 1e9f, max_x = -1e9f;
			float min_y = 1e9f, max_y = -1e9f;
			int valid_pts = 0;

			for ( std::size_t i = 0; i < skel.size( ); ++i )
			{
				if ( skel[ i ].position.length_sqr( ) < 1.0f )
					continue;

				float u{}, v{};
				if ( systems::g_model_preview.world_to_uv( skel[ i ].position, u, v ) )
				{
					const auto p = systems::g_model_preview.uv_to_screen( u, v, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
					min_x = std::min( min_x, p.x );
					max_x = std::max( max_x, p.x );
					min_y = std::min( min_y, p.y );
					max_y = std::max( max_y, p.y );
					++valid_pts;
				}
			}

			const auto game_scene_node = memory::safe_read<std::uintptr_t>(
				preview_pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) ).value_or( 0 );
			if ( game_scene_node )
			{
				const auto pawn_origin = memory::safe_read<math::vector3>(
					game_scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) ).value_or( math::vector3{} );
				float ou{}, ov{};
				if ( pawn_origin.length_sqr( ) > 1.0f && systems::g_model_preview.world_to_uv( pawn_origin, ou, ov ) )
				{
					const auto op = systems::g_model_preview.uv_to_screen( ou, ov, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
					max_y = std::max( max_y, op.y + 4.0f );
					++valid_pts;
				}
			}

			if ( valid_pts >= 6 )
			{
				float hu{}, hv{};
				if ( systems::g_model_preview.world_to_uv( skel[ cstypes::bone_ids::head ].position, hu, hv ) )
				{
					const auto hp = systems::g_model_preview.uv_to_screen( hu, hv, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
					min_y = std::min( min_y, hp.y - 18.0f );
				}
				float fu1{}, fv1{}, fu2{}, fv2{};
				if ( systems::g_model_preview.world_to_uv( skel[ cstypes::bone_ids::left_foot ].position, fu1, fv1 ) )
				{
					const auto fp1 = systems::g_model_preview.uv_to_screen( fu1, fv1, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
					max_y = std::max( max_y, fp1.y + 24.0f );
				}
				if ( systems::g_model_preview.world_to_uv( skel[ cstypes::bone_ids::right_foot ].position, fu2, fv2 ) )
				{
					const auto fp2 = systems::g_model_preview.uv_to_screen( fu2, fv2, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
					max_y = std::max( max_y, fp2.y + 24.0f );
				}

				constexpr float pad_x = 18.0f;
				bx = std::floorf( min_x - pad_x );
				by = std::floorf( min_y - 4.0f );
				bw = std::floorf( ( max_x - min_x ) + pad_x * 2.0f );
				bh = std::floorf( max_y - min_y + 8.0f );

				const float min_model_top = render_y + render_size * 0.08f;
				const float min_model_bottom = render_y + render_size * 0.94f;
				const float desired_h = min_model_bottom - min_model_top;
				if ( bh < desired_h * 0.92f )
				{
					by = min_model_top;
					bh = desired_h;
				}
				if ( bw < bh * 0.40f )
				{
					const float new_w = bh * 0.40f;
					bx = bx + ( bw - new_w ) * 0.5f;
					bw = new_w;
				}

				has_3d_bounds = true;
			}
		}

		if ( !has_3d_bounds )
		{

			const float model_top = render_y + render_size * 0.08f;
			const float model_bottom = render_y + render_size * 0.94f;
			const float model_h = model_bottom - model_top;
			const float model_w = std::floorf( model_h * 0.56f );
			const float model_cx = render_x + render_size * 0.50f;

			bx = std::floorf( model_cx - model_w * 0.5f );
			by = std::floorf( model_top );
			bw = model_w;
			bh = std::floorf( model_h );
			has_3d_bounds = true;
		}

		if ( glow.enabled.value )
		{
			const auto g_col = glow.color.value;
			auto projected_glow = false;

			if ( preview_tex && preview_pawn && systems::g_model_preview.is_matrix_valid( ) )
			{
				const auto skel = systems::g_bones.get_skeleton( preview_pawn );
				constexpr auto none{ ~0u };
				constexpr std::array glow_chains
				{
					std::array{ cstypes::bone_ids::head, cstypes::bone_ids::neck, cstypes::bone_ids::spine_4, cstypes::bone_ids::spine_3, cstypes::bone_ids::spine_2, cstypes::bone_ids::spine_1, cstypes::bone_ids::pelvis },
					std::array{ cstypes::bone_ids::left_hand, cstypes::bone_ids::left_elbow, cstypes::bone_ids::left_shoulder, cstypes::bone_ids::left_clavicle, cstypes::bone_ids::spine_4, none, none },
					std::array{ cstypes::bone_ids::right_hand, cstypes::bone_ids::right_elbow, cstypes::bone_ids::right_shoulder, cstypes::bone_ids::right_clavicle, cstypes::bone_ids::spine_4, none, none },
					std::array{ cstypes::bone_ids::left_foot, cstypes::bone_ids::left_knee, cstypes::bone_ids::left_hip, cstypes::bone_ids::pelvis, none, none, none },
					std::array{ cstypes::bone_ids::right_foot, cstypes::bone_ids::right_knee, cstypes::bone_ids::right_hip, cstypes::bone_ids::pelvis, none, none, none },
				};

				int glow_pts = 0;
				for ( const auto& chain : glow_chains )
				{
					for ( std::size_t i = 0; i + 1 < chain.size( ); ++i )
					{
						const auto a = chain[ i ];
						const auto b = chain[ i + 1 ];
						if ( a == none || b == none || a >= 32 || b >= 32 )
							break;

						float ua{}, va{}, ub{}, vb{};
						if ( !systems::g_model_preview.world_to_uv( skel[ a ].position, ua, va ) ||
						     !systems::g_model_preview.world_to_uv( skel[ b ].position, ub, vb ) )
						{
							continue;
						}

						const auto p1 = systems::g_model_preview.uv_to_screen( ua, va, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
						const auto p2 = systems::g_model_preview.uv_to_screen( ub, vb, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
						const auto radius = ( a == cstypes::bone_ids::head ) ? 10.0f : 7.0f;

						constexpr int steps = 6;
						for ( int s = 0; s <= steps; ++s )
						{
							const float t = static_cast< float >( s ) / steps;
							xdraw::get_glow( ).circle_filled(
								std::lerp( p1.x, p2.x, t ),
								std::lerp( p1.y, p2.y, t ),
								radius,
								g_col.alpha( static_cast< std::uint8_t >( std::min( 90.0f, g_col.a * 0.45f ) ) ) );
						}
						++glow_pts;
					}
				}

				projected_glow = ( glow_pts > 5 );
			}

			if ( !projected_glow )
			{
				for ( int gi = 4; gi >= 1; --gi )
				{
					const auto g_alpha = static_cast< std::uint8_t >( ( g_col.a / 4.0f ) * ( 1.0f / gi ) );
					dl.rect_filled( bx - gi * 2.0f, by - gi * 2.0f, bw + gi * 4.0f, bh + gi * 4.0f, g_col.alpha( g_alpha ), xdraw::corner_radius{ 8.0f } );
				}
			}
		}

		if ( ov.enabled.value )
		{

			if ( ov.m_skeleton.enabled.value )
		{
			const auto skel_col = ov.m_skeleton.visible_color.value;
			const auto th = std::clamp( ov.m_skeleton.thickness.value, 1.0f, 3.0f );
			bool drew_3d_skeleton = false;

			if ( preview_tex && preview_pawn && systems::g_model_preview.is_matrix_valid( ) )
			{
				const auto skel = systems::g_bones.get_skeleton( preview_pawn );
				constexpr auto none{ ~0u };
				constexpr std::array chains
				{
					std::array{ cstypes::bone_ids::head, cstypes::bone_ids::neck, cstypes::bone_ids::spine_4, cstypes::bone_ids::spine_3, cstypes::bone_ids::spine_2, cstypes::bone_ids::spine_1, cstypes::bone_ids::pelvis },
					std::array{ cstypes::bone_ids::left_hand, cstypes::bone_ids::left_elbow, cstypes::bone_ids::left_shoulder, cstypes::bone_ids::left_clavicle, cstypes::bone_ids::spine_4, none, none },
					std::array{ cstypes::bone_ids::right_hand, cstypes::bone_ids::right_elbow, cstypes::bone_ids::right_shoulder, cstypes::bone_ids::right_clavicle, cstypes::bone_ids::spine_4, none, none },
					std::array{ cstypes::bone_ids::left_foot, cstypes::bone_ids::left_knee, cstypes::bone_ids::left_hip, cstypes::bone_ids::pelvis, none, none, none },
					std::array{ cstypes::bone_ids::right_foot, cstypes::bone_ids::right_knee, cstypes::bone_ids::right_hip, cstypes::bone_ids::pelvis, none, none, none },
				};

				int bones_drawn = 0;
				for ( const auto& chain : chains )
				{
					for ( std::size_t i = 0; i + 1 < chain.size( ); ++i )
					{
						const auto a = chain[ i ];
						const auto b = chain[ i + 1 ];
						if ( a == none || b == none || a >= 32 || b >= 32 )
							break;

						float ua{}, va{}, ub{}, vb{};
						if ( systems::g_model_preview.world_to_uv( skel[ a ].position, ua, va ) &&
						     systems::g_model_preview.world_to_uv( skel[ b ].position, ub, vb ) )
						{
							const auto p1 = systems::g_model_preview.uv_to_screen( ua, va, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
							const auto p2 = systems::g_model_preview.uv_to_screen( ub, vb, { render_x, render_y }, { render_x + render_size, render_y + render_size } );
							dl.line( p1.x, p1.y, p2.x, p2.y, skel_col, th );
							++bones_drawn;
						}
					}
				}

				if ( bones_drawn > 5 )
				{
					drew_3d_skeleton = true;
				}
			}

			if ( !drew_3d_skeleton )
			{

			}
		}

		if ( ov.m_box.enabled.value )
		{
			const auto b_col = ov.m_box.visible_color.value;
			if ( ov.m_box.fill.value )
				dl.rect_filled( bx + 1, by + 1, bw - 2, bh - 2, b_col.alpha( 25 ) );

			if ( ov.m_box.style == settings::esp::player::overlay::box::style_type::full )
			{
				if ( ov.m_box.outline.value )
				{
					dl.rect( bx - 1, by - 1, bw + 2, bh + 2, xdraw::color( 0, 0, 0, 180 ), 1.0f );
					dl.rect( bx + 1, by + 1, bw - 2, bh - 2, xdraw::color( 0, 0, 0, 180 ), 1.0f );
				}
				dl.rect( bx, by, bw, bh, b_col, 1.0f );
			}
			else
			{
				const auto cl = std::min( ov.m_box.corner_length.value, 16.0f );
				auto draw_corner = [ & ]( float cx1, float cy1, float cx2, float cy2, float clen )
				{
					dl.line( cx1, cy1, cx1 + ( cx2 > cx1 ? clen : -clen ), cy1, b_col, 1.0f );
					dl.line( cx1, cy1, cx1, cy1 + ( cy2 > cx1 ? clen : -clen ), b_col, 1.0f );
				};
				draw_corner( bx, by, bx + bw, by + bh, cl );
				draw_corner( bx + bw, by, bx, by + bh, cl );
				draw_corner( bx, by + bh, bx + bw, by, cl );
				draw_corner( bx + bw, by + bh, bx, by, cl );
			}
		}

		if ( ov.m_health_bar.enabled.value )
		{
			const auto hp_col = ov.m_health_bar.full_color.value;
			const auto hp_low = ov.m_health_bar.low_color.value;
			const auto hp_bg = ov.m_health_bar.background_color.value;
			const auto hp_off = ov.m_health_bar.offset.value;
			const auto hp_pos = ov.m_health_bar.position.value;

			const float hp_pct = 0.60f;
			const auto bar_thickness = 3.0f;

			if ( hp_pos == settings::esp::player::overlay::health_bar::position_type::left )
			{
				const auto bar_x = std::floorf( bx - 5.0f - bar_thickness - hp_off );
				const auto bar_y = by;
				const auto bar_w = bar_thickness;
				const auto bar_h = bh;
				const auto fill_h = std::floorf( bar_h * hp_pct );

				dl.rect_filled( bar_x, bar_y, bar_w, bar_h, hp_bg );
				const auto fill_y = bar_y + bar_h - fill_h;
				if ( ov.m_health_bar.gradient.value )
				{
					dl.rect_filled_gradient( bar_x, fill_y, bar_w, fill_h, hp_col, hp_col, hp_low, hp_low );
				}
				else
				{
					dl.rect_filled( bar_x, fill_y, bar_w, fill_h, hp_col );
				}

				if ( ov.m_health_bar.outline_setting.value )
					dl.rect( bar_x - 1, bar_y - 1, bar_w + 2, bar_h + 2, ov.m_health_bar.outline_color.value, 1.0f );

				if ( ov.m_health_bar.show_value.value )
				{
					xdraw::push_font( preview_esp_font );
					dl.text( bar_x - 13.0f, fill_y - 3.0f, "60", ov.m_health_bar.text_color.value, xdraw::text_style::outlined );
					xdraw::pop_font( );
				}
			}
			else if ( hp_pos == settings::esp::player::overlay::health_bar::position_type::top )
			{
				const auto bar_x = bx;
				const auto bar_y = std::floorf( by - 3.0f - bar_thickness - hp_off );
				const auto bar_w = bw;
				const auto bar_h = bar_thickness;
				const auto fill_w = std::floorf( bar_w * hp_pct );

				dl.rect_filled( bar_x, bar_y, bar_w, bar_h, hp_bg );
				dl.rect_filled( bar_x, bar_y, fill_w, bar_h, hp_col );
				if ( ov.m_health_bar.outline_setting.value )
					dl.rect( bar_x - 1, bar_y - 1, bar_w + 2, bar_h + 2, ov.m_health_bar.outline_color.value, 1.0f );

				if ( ov.m_health_bar.show_value.value )
				{
					xdraw::push_font( preview_esp_font );
					dl.text( bar_x + fill_w - 6.0f, bar_y - 9.0f, "60", ov.m_health_bar.text_color.value, xdraw::text_style::outlined );
					xdraw::pop_font( );
				}
			}
			else
			{
				const auto bar_x = bx;
				const auto bar_y = std::floorf( by + bh + 2.0f + hp_off );
				const auto bar_w = bw;
				const auto bar_h = bar_thickness;
				const auto fill_w = std::floorf( bar_w * hp_pct );

				dl.rect_filled( bar_x, bar_y, bar_w, bar_h, hp_bg );
				dl.rect_filled( bar_x, bar_y, fill_w, bar_h, hp_col );
				if ( ov.m_health_bar.outline_setting.value )
					dl.rect( bar_x - 1, bar_y - 1, bar_w + 2, bar_h + 2, ov.m_health_bar.outline_color.value, 1.0f );
			}
		}

		if ( ov.m_ammo_bar.enabled.value )
		{
			const auto ammo_col = ov.m_ammo_bar.full_color.value;
			const auto ammo_bg = ov.m_ammo_bar.background_color.value;
			const auto ammo_y = by + bh + 3.0f;
			const auto ammo_h = 3.0f;

			dl.rect_filled( bx, ammo_y, bw, ammo_h, ammo_bg );
			dl.rect_filled( bx, ammo_y, bw, ammo_h, ammo_col );
			if ( ov.m_ammo_bar.outline_setting.value )
				dl.rect( bx - 1, ammo_y - 1, bw + 2, ammo_h + 2, ov.m_ammo_bar.outline_color.value, 1.0f );
		}

		if ( ov.m_name.enabled.value )
		{
			auto* font_ptr = preview_esp_font;
			if ( !font_ptr || !font_ptr->atlas_srv )
			{
				font_ptr = preview_esp_font;
			}
			if ( !font_ptr || !font_ptr->atlas_srv )
			{
				font_ptr = preview_esp_font;
			}
			xdraw::push_font( font_ptr );

			const auto name_str = "estra.";
			auto [ nw, nh ] = xdraw::measure_text( name_str );
			if ( nw <= 0.0f || nh <= 0.0f )
			{
				font_ptr = preview_esp_font;
				xdraw::pop_font( );
				xdraw::push_font( font_ptr );
				auto fallback_m = xdraw::measure_text( name_str );
				nw = fallback_m.first;
				nh = fallback_m.second;
			}

			const auto avatar_size = std::clamp( nh * 1.5f, 18.0f, 24.0f );
			const auto avatar_gap = 4.0f;
			const auto chip_w = nw + avatar_size + avatar_gap + 10.0f;
			const auto chip_h = std::max( nh, avatar_size );
			const auto chip_x = std::floorf( bx + bw * 0.5f - chip_w * 0.5f );
			const auto name_x = chip_x + avatar_size + avatar_gap + 7.0f;
			const auto name_y = by - nh - 4.0f;
			const auto chip_y = name_y;
			if ( const auto steam_id = steam::user::get_steam_id( ); steam_id )
			{
				if ( auto* avatar = rendering::get_player_avatar( steam_id ) )
					dl.image( chip_x + 4.0f, chip_y + ( chip_h - avatar_size ) * 0.5f, avatar_size, avatar_size, avatar, xdraw::corner_radius{ avatar_size * 0.4f } );
			}

			dl.text( name_x + 1.0f, name_y + 1.0f, name_str, xdraw::color{ 0, 0, 0, 190 } );

			if ( ov.m_name.gradient.value )
			{
				const auto len = std::strlen( name_str );
				auto cur_x = name_x;
				for ( std::size_t i = 0; i < len; ++i )
				{
					const char ch_str[ 2 ]{ name_str[ i ], '\0' };
					const float t = len > 1 ? static_cast< float >( i ) / static_cast< float >( len - 1 ) : 0.0f;
					const auto ch_col = xdraw::color{
						static_cast< std::uint8_t >( std::lerp( static_cast< float >( ov.m_name.color.value.r ), static_cast< float >( ov.m_name.gradient_color.value.r ), t ) ),
						static_cast< std::uint8_t >( std::lerp( static_cast< float >( ov.m_name.color.value.g ), static_cast< float >( ov.m_name.gradient_color.value.g ), t ) ),
						static_cast< std::uint8_t >( std::lerp( static_cast< float >( ov.m_name.color.value.b ), static_cast< float >( ov.m_name.gradient_color.value.b ), t ) ),
						static_cast< std::uint8_t >( std::lerp( static_cast< float >( ov.m_name.color.value.a ), static_cast< float >( ov.m_name.gradient_color.value.a ), t ) )
					};
					dl.text( cur_x, name_y, ch_str, ch_col );
					const auto [ch_w, ch_h] = xdraw::measure_text( ch_str );
					cur_x += ( ch_w > 0.0f ? ch_w : 7.0f );
				}
			}
			else
			{
				dl.text( name_x, name_y, name_str, ov.m_name.color.value );
			}

			xdraw::pop_font( );
		}

		if ( ov.m_weapon.enabled.value )
		{
			const auto ico = systems::g_icons.get( "knife", 0.52f );
			if ( ico && ico->texture )
			{
				const auto iw = static_cast< float >( ico->width );
				const auto ih = static_cast< float >( ico->height );
				const auto ix = std::floorf( bx + ( bw * 0.5f ) - ( iw * 0.5f ) );
				const auto iy = std::floorf( by + bh + ( ov.m_ammo_bar.enabled.value ? 7.0f : 4.0f ) );
				dl.image( ix + 1.0f, iy + 1.5f, iw, ih, ico->texture.Get( ), xdraw::color{ 0, 0, 0, 170 } );
				dl.image( ix, iy, iw, ih, ico->texture.Get( ) );
			}
			else
			{
				xdraw::push_font( preview_esp_font );
				const auto wep_str = "knife";
				const auto [ ww, wh ] = xdraw::measure_text( wep_str );
				const auto wep_y = by + bh + ( ov.m_ammo_bar.enabled.value ? 8.0f : 4.0f );
				dl.text( std::floorf( bx + bw * 0.5f - ww * 0.5f ), wep_y, wep_str, ov.m_weapon.text_color.value, xdraw::text_style::outlined );
				xdraw::pop_font( );
			}
		}

		if ( ov.m_info_flags.enabled.value )
		{
			xdraw::push_font( preview_esp_font );
			const auto fx = std::floorf( bx + bw + 5.0f );
			auto fy = std::floorf( by + 4.0f );
			auto draw_flag_item = [ & ]( const char* ftext, xdraw::color fcol )
			{
				const auto [ fw, fh ] = xdraw::measure_text( ftext );
				dl.text( fx, fy, ftext, fcol, xdraw::text_style::outlined );
				fy += fh + 1.0f;
			};

			draw_flag_item( "HK", xdraw::color( 255, 255, 255 ) );
			draw_flag_item( "KIT", xdraw::color( 154, 163, 255 ) );
			draw_flag_item( "ZOOM", xdraw::color( 255, 255, 255 ) );
			draw_flag_item( "DEF", xdraw::color( 154, 163, 255 ) );
			draw_flag_item( "FLASH", xdraw::color( 255, 232, 115 ) );

			xdraw::pop_font( );
		}
		}

		dl.pop_clip( );
	}

}
