#include <core/pch.hpp>
#include <core/math.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/profiler.hpp>
#include <game/systems.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>

#include <ui/render_mgr.hpp>
#include <core/security.hpp>
#include <game/steam.hpp>
#include <game/game_addresses.hpp>

namespace rendering {

	namespace detail {
		struct avatar_cache
		{
			struct entry
			{
				Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture{};
				bool attempted{};
			};

			std::unordered_map<std::uint64_t, entry> m_entries{};

			[[nodiscard]] ID3D11ShaderResourceView* get( std::uint64_t steam_id )
			{
				if ( !steam_id )
					return nullptr;

				auto it = this->m_entries.find( steam_id );
				if ( it != this->m_entries.end( ) )
				{
					return it->second.texture.Get( );
				}

				steam::friends::initialize( );
				steam::utils::initialize( );

				auto& e = this->m_entries[ steam_id ];
				e.attempted = true;

				const auto image_handle = steam::friends::get_medium_friend_avatar( steam_id );
				if ( image_handle <= 0 )
				{
					return nullptr;
				}

				std::uint32_t w{}, h{};
				if ( !steam::utils::get_image_size( image_handle, &w, &h ) || !w || !h )
				{
					return nullptr;
				}

				std::vector<std::uint8_t> rgba( w * h * 4 );
				if ( !steam::utils::get_image_rgba( image_handle, rgba.data( ), static_cast< int >( rgba.size( ) ) ) )
				{
					return nullptr;
				}

				e.texture = xdraw::create_srv_from_rgba( rgba.data( ), static_cast< int >( w ), static_cast< int >( h ) );
				return e.texture.Get( );
			}
		};

		static avatar_cache g_avatar_cache{};

		struct hud_drag_state
		{
			std::string active_id{};
			float offset_x{ 0.0f };
			float offset_y{ 0.0f };
		};

		static hud_drag_state g_drag_state{};

		struct drag_anim_t
		{
			float hover_alpha{ 0.0f };
			float drag_alpha{ 0.0f };
		};
		static std::unordered_map<std::string, drag_anim_t> g_drag_anims{};

		static bool handle_hud_drag( const char* id, config::val<float>& cfg_x, config::val<float>& cfg_y, config::val<float>& cfg_scale, float w, float h, float default_x, float default_y, xdraw::draw_list& draw_list )
		{
			const auto [screen_w, screen_h] = xdraw::viewport_size( );

			if ( cfg_scale.value < 0.5f || cfg_scale.value > 3.0f )
				cfg_scale.value = 1.0f;

			const float actual_w = w;
			const float actual_h = h;

			if ( cfg_x.value < 0.0f || cfg_y.value < 0.0f )
			{
				cfg_x.value = default_x;
				cfg_y.value = default_y;
			}

			cfg_x.value = std::clamp( cfg_x.value, 0.0f, std::max( 0.0f, static_cast<float>( screen_w ) - actual_w ) );
			cfg_y.value = std::clamp( cfg_y.value, 0.0f, std::max( 0.0f, static_cast<float>( screen_h ) - actual_h ) );

			const bool menu_open = rendering::g_menu.is_open( );
			if ( !menu_open )
			{
				if ( g_drag_state.active_id == id )
					g_drag_state.active_id.clear( );
				return false;
			}

			const auto& input = xui::ctx( ).input;
			const auto elem_rect = xui::rect{ cfg_x.value, cfg_y.value, actual_w, actual_h };
			const bool hovered = input.in_rect( elem_rect );

			if ( hovered && input.scroll_delta != 0.0f )
			{
				cfg_scale.value = std::clamp( cfg_scale.value + input.scroll_delta * 0.05f, 0.6f, 2.5f );
			}

			if ( input.mouse_clicked && hovered && g_drag_state.active_id.empty( ) )
			{
				g_drag_state.active_id = id;
				g_drag_state.offset_x = input.mouse_x - cfg_x.value;
				g_drag_state.offset_y = input.mouse_y - cfg_y.value;
			}

			const bool is_dragging = ( g_drag_state.active_id == id );
			if ( is_dragging )
			{
				g_hud_grid.is_dragging = true;
				if ( input.mouse_down )
				{
					float cur_x = input.mouse_x - g_drag_state.offset_x;
					float cur_y = input.mouse_y - g_drag_state.offset_y;

					const float mid_x = static_cast< float >( screen_w ) * 0.5f;
					const float mid_y = static_cast< float >( screen_h ) * 0.5f;
					const float elem_cx = cur_x + actual_w * 0.5f;
					const float elem_cy = cur_y + actual_h * 0.5f;

					g_hud_grid.snap_line_x = -1.0f;
					g_hud_grid.snap_line_y = -1.0f;

					if ( std::abs( elem_cx - mid_x ) <= 8.0f )
					{
						cur_x = mid_x - actual_w * 0.5f;
						g_hud_grid.snap_line_x = mid_x;
					}
					else if ( std::abs( cur_x - 15.0f ) <= 8.0f )
					{
						cur_x = 15.0f;
						g_hud_grid.snap_line_x = 15.0f;
					}
					else if ( std::abs( cur_x + actual_w - ( static_cast< float >( screen_w ) - 15.0f ) ) <= 8.0f )
					{
						cur_x = static_cast< float >( screen_w ) - 15.0f - actual_w;
						g_hud_grid.snap_line_x = static_cast< float >( screen_w ) - 15.0f;
					}
					else
					{
						const float snap_gx = std::round( cur_x / 16.0f ) * 16.0f;
						if ( std::abs( cur_x - snap_gx ) <= 4.0f )
						{
							cur_x = snap_gx;
						}
					}

					if ( std::abs( elem_cy - mid_y ) <= 8.0f )
					{
						cur_y = mid_y - actual_h * 0.5f;
						g_hud_grid.snap_line_y = mid_y;
					}
					else if ( std::abs( cur_y - 15.0f ) <= 8.0f )
					{
						cur_y = 15.0f;
						g_hud_grid.snap_line_y = 15.0f;
					}
					else if ( std::abs( cur_y + actual_h - ( static_cast< float >( screen_h ) - 15.0f ) ) <= 8.0f )
					{
						cur_y = static_cast< float >( screen_h ) - 15.0f - actual_h;
						g_hud_grid.snap_line_y = static_cast< float >( screen_h ) - 15.0f;
					}
					else
					{
						const float snap_gy = std::round( cur_y / 16.0f ) * 16.0f;
						if ( std::abs( cur_y - snap_gy ) <= 4.0f )
						{
							cur_y = snap_gy;
						}
					}

					cfg_x.value = cur_x;
					cfg_y.value = cur_y;
					cfg_x.value = std::clamp( cfg_x.value, 0.0f, std::max( 0.0f, static_cast<float>( screen_w ) - actual_w ) );
					cfg_y.value = std::clamp( cfg_y.value, 0.0f, std::max( 0.0f, static_cast<float>( screen_h ) - actual_h ) );
				}
				else
				{
					g_drag_state.active_id.clear( );
					g_hud_grid.is_dragging = false;
					g_hud_grid.snap_line_x = -1.0f;
					g_hud_grid.snap_line_y = -1.0f;
				}
			}

			const float dt = xdraw::delta_time( );
			auto& anim = g_drag_anims[ id ];
			anim.hover_alpha = std::clamp( std::lerp( anim.hover_alpha, hovered ? 1.0f : 0.0f, dt * 14.0f ), 0.0f, 1.0f );
			anim.drag_alpha  = std::clamp( std::lerp( anim.drag_alpha, is_dragging ? 1.0f : 0.0f, dt * 18.0f ), 0.0f, 1.0f );

			const float time_sec = static_cast<float>( GetTickCount64( ) ) / 1000.0f;
			const float pulse = 0.85f + 0.15f * std::sin( time_sec * 6.2831853f * 1.5f );

			const float combined_alpha = std::max( anim.hover_alpha * 0.6f, anim.drag_alpha );
			if ( combined_alpha > 0.01f )
			{
				const auto border_col = rendering::hud_accent( ).alpha( static_cast<std::uint8_t>( ( 80.0f * anim.hover_alpha + 140.0f * anim.drag_alpha ) * pulse ) );
				const auto glow_col   = rendering::hud_accent( ).alpha( static_cast<std::uint8_t>( ( 40.0f * anim.hover_alpha + 120.0f * anim.drag_alpha ) * pulse ) );

				draw_list.rect( cfg_x.value - 2.0f, cfg_y.value - 2.0f, actual_w + 4.0f, actual_h + 4.0f, border_col, xdraw::corner_radius{ 8.0f }, 1.5f );
				xdraw::get_glow( ).rect( cfg_x.value - 2.0f, cfg_y.value - 2.0f, actual_w + 4.0f, actual_h + 4.0f, glow_col, xdraw::corner_radius{ 8.0f }, 2.5f );

				if ( cfg_scale.value != 1.0f || hovered )
				{
					char scale_str[ 16 ]{};
					std::snprintf( scale_str, sizeof( scale_str ), "%.0f%%", cfg_scale.value * 100.0f );
					const auto [sw, sh] = xdraw::measure_text( scale_str );
					const float badge_w = sw + 8.0f;
					const float badge_h = 16.0f;
					const float badge_x = cfg_x.value + actual_w - badge_w;
					const float badge_y = cfg_y.value - badge_h - 4.0f;

					draw_list.rect_filled( badge_x, badge_y, badge_w, badge_h, xdraw::color{ 15, 16, 20, 200 }, xdraw::corner_radius{ 4.0f } );
					draw_list.rect( badge_x, badge_y, badge_w, badge_h, border_col, xdraw::corner_radius{ 4.0f }, 1.0f );
					draw_list.text( badge_x + 4.0f, badge_y + 1.0f, scale_str, xdraw::color{ 255, 255, 255, static_cast<std::uint8_t>( 255.0f * combined_alpha ) } );
				}
			}

			return is_dragging;
		}

		static void set_team_counter_offset( float offset_y )
		{

			if ( rendering::g_widgets.s_map_name.empty( ) && !systems::g_local.get( ).is_valid( ) )
			{
				return;
			}

			static bool s_restored_safezone = false;
			if ( !s_restored_safezone )
			{
				if ( auto* sz = CONVAR( "safezoney" ) )
				{
					sz->m_value.fl = 1.0f;
					++sz->m_change_count;
					s_restored_safezone = true;
				}
			}

			static float s_last_offset = -999.0f;
			static float s_last_run_time = 0.0f;
			const float cur_time = static_cast< float >( GetTickCount64( ) ) / 1000.0f;

			if ( std::abs( offset_y - s_last_offset ) < 0.5f )
			{
				return;
			}

			if ( cur_time - s_last_run_time < 0.05f )
			{
				return;
			}
			s_last_run_time = cur_time;
			s_last_offset = offset_y;

			if ( !addresses::globals::panorama )
			{
				return;
			}

			const auto ui_engine = memory::call_vfunc<std::uintptr_t>( addresses::globals::panorama, 13 );
			if ( !ui_engine )
			{
				return;
			}

			const auto try_panel = [ ]( std::uintptr_t global ) -> std::uintptr_t
			{
				if ( !global ) return 0;
				const auto root = memory::safe_read<std::uintptr_t>( global ).value_or( 0 );
				if ( !root ) return 0;

				const auto p8 = memory::safe_read<std::uintptr_t>( root + 0x8 ).value_or( 0 );
				if ( p8 )
				{
					const auto vt = memory::safe_read<std::uintptr_t>( p8 ).value_or( 0 );
					if ( vt && memory::safe_read<std::uintptr_t>( vt ).value_or( 0 ) )
						return p8;
				}

				return 0;
			};

			const auto csgo_hud = try_panel( addresses::globals::csgo_hud_panel );
			const auto hud_root = try_panel( addresses::globals::hud );

			char script[ 512 ]{};
			std::snprintf( script, sizeof( script ),
				"(function(){"
				"var cp=$.GetContextPanel();if(!cp)return;"
				"var tc=cp.FindChildTraverse('HudTeamCounter')||cp.FindChildTraverse('TeamCounter')||cp.FindChildTraverse('HudTopCenter')||cp.FindChildTraverse('ScoreAndTimeAndBomb');"
				"if(!tc){var r=cp;while(r&&r.GetParent&&r.GetParent())r=r.GetParent();if(r)tc=r.FindChildTraverse('HudTeamCounter')||r.FindChildTraverse('TeamCounter')||r.FindChildTraverse('HudTopCenter')||r.FindChildTraverse('ScoreAndTimeAndBomb');}"
				"if(tc){"
				"var off=%.1f;"
				"tc.style.transition='transform 0.18s ease-out';"
				"tc.style.transform=(off>0.0)?('translateY('+off+'px)'):'none';"
				"}"
				"})();",
				offset_y
			);

			const auto run_script = [&]( std::uintptr_t panel )
			{
				if ( !panel || !memory::is_valid_address( panel ) ) return;
				__try
				{
					memory::call_vfunc<void>(
						ui_engine,
						77,
						reinterpret_cast<void*>( panel ),
						script,
						"",
						static_cast<std::uint64_t>( 1 )
					);
				}
				__except ( EXCEPTION_EXECUTE_HANDLER )
				{
				}
			};

			if ( csgo_hud ) run_script( csgo_hud );
			else if ( hud_root ) run_script( hud_root );
		}
	}

	ID3D11ShaderResourceView* get_player_avatar( std::uint64_t steam_id )
	{
		return detail::g_avatar_cache.get( steam_id );
	}

	void widgets::draw_alignment_grid( xdraw::draw_list& dl )
	{
		const auto [vp_w, vp_h] = xdraw::viewport_size( );
		if ( vp_w <= 100 || vp_h <= 100 ) return;

		static float s_grid_anim = 0.0f;
		s_grid_anim = std::lerp( s_grid_anim, g_hud_grid.is_dragging ? 1.0f : 0.0f, std::min( 16.0f * xdraw::delta_time( ), 1.0f ) );
		if ( s_grid_anim <= 0.005f )
		{
			return;
		}

		const float center_x = std::round( static_cast< float >( vp_w ) * 0.5f );
		const float center_y = std::round( static_cast< float >( vp_h ) * 0.5f );
		const float step = 32.0f;

		const auto grid_line_col = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 32.0f * s_grid_anim ) };
		const auto axis_line_col = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 75.0f * s_grid_anim ) };
		const auto snap_line_col = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 220.0f * s_grid_anim ) };

		for ( float gx = std::fmod( center_x, step ); gx < static_cast< float >( vp_w ); gx += step )
		{
			dl.line( gx, 0.0f, gx, static_cast< float >( vp_h ), grid_line_col, 1.0f );
		}

		for ( float gy = std::fmod( center_y, step ); gy < static_cast< float >( vp_h ); gy += step )
		{
			dl.line( 0.0f, gy, static_cast< float >( vp_w ), gy, grid_line_col, 1.0f );
		}

		dl.line( center_x, 0.0f, center_x, static_cast< float >( vp_h ), axis_line_col, 1.0f );
		dl.line( 0.0f, center_y, static_cast< float >( vp_w ), center_y, axis_line_col, 1.0f );

		if ( g_hud_grid.snap_line_x >= 0.0f )
		{
			const float sx = g_hud_grid.snap_line_x;
			dl.line( sx, 0.0f, sx, static_cast< float >( vp_h ), snap_line_col, 1.5f );
		}

		if ( g_hud_grid.snap_line_y >= 0.0f )
		{
			const float sy = g_hud_grid.snap_line_y;
			dl.line( 0.0f, sy, static_cast< float >( vp_w ), sy, snap_line_col, 1.5f );
		}
	}

	void widgets::draw( )
	{
		auto& dl = xdraw::get( );

		this->draw_alignment_grid( dl );

		if ( settings::g_misc.m_watermark.enabled.value )
		{
			profiler::scope _wm{ profiler::present_wm_watermark };
			this->watermark( dl );
		}
		else
		{
			detail::set_team_counter_offset( 0.0f );
		}

		{
			profiler::scope _kb{ profiler::present_wm_keybinds };
			this->keybinds( dl );
			this->event_logs( dl );
			this->bomb_hud( dl );
			this->spectators( dl );
		}

		{
			profiler::scope _ind{ profiler::present_wm_indicators };
			if ( settings::g_misc.m_indicators.keystrokes.value )
			{
				this->keystrokes( dl );
			}

			if ( settings::g_misc.m_indicators.velocity.value )
			{
				this->velocity( dl );
			}

			if ( settings::g_misc.m_indicators.movement.value )
			{
				this->movement_indicators( dl );
			}

			if ( settings::g_misc.m_indicators.velocity_graph.value )
			{
				this->velocity_graph( dl );
			}
		}

	}

	void widgets::watermark( xdraw::draw_list& draw_list )
	{
		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto& s  = xui::ctx( ).style;
		const auto& wm = settings::g_misc.m_watermark;
		const auto framerate = xdraw::framerate( );
		const auto local = systems::g_local.get( );

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.watermark_scale.value >= 0.5f && pos.watermark_scale.value <= 3.0f ) ? pos.watermark_scale.value : 1.0f;
		const auto h = std::round( 29.4f * scale );
		const auto wm_h = h;
		const auto margin = 10.0f;
		const auto r = std::round( 10.0f * scale );
		const auto wm_r = r;
		const auto inner_r = std::round( 6.0f * scale );
		const auto inner_pad = std::round( 2.0f * scale );
		const auto text_pad_x = std::round( 8.0f * scale );
		const auto text_nudge = 0.5f;
		const auto section_spacing = std::round( 2.0f * scale );
		const auto logo_icon_size = std::round( 14.0f * scale );
		const auto logo_icon_pad = std::round( 7.0f * scale );

		auto* font_med = rendering::g_fonts.get_inter_bold( std::round( 15.0f * scale ) );
		xdraw::push_font( font_med );

		SYSTEMTIME st{};
		GetLocalTime( &st );
		char time_buf[ 8 ]{};
		std::snprintf( time_buf, sizeof( time_buf ), "%02d:%02d", st.wHour, st.wMinute );

		static auto last_fps_update{ 0.0f };
		static auto displayed_fps{ 0.0f };
		static char prev_fps_val[ 8 ]{ "" };
		static char fps_val[ 8 ]{ "0" };
		static float fps_roll_timer{ 1.0f };
		const auto cur_real_time = static_cast<float>( GetTickCount64( ) ) / 1000.0f;
		if ( cur_real_time - last_fps_update >= 1.0f || displayed_fps == 0.0f )
		{
			if ( displayed_fps != 0.0f )
			{
				std::memcpy( prev_fps_val, fps_val, sizeof( fps_val ) );
				fps_roll_timer = 0.0f;
			}
			displayed_fps = framerate;
			std::snprintf( fps_val, sizeof( fps_val ), "%.0f", displayed_fps );
			last_fps_update = cur_real_time;
		}

		if ( fps_roll_timer < 1.0f )
		{
			fps_roll_timer = std::min( 1.0f, fps_roll_timer + xdraw::delta_time( ) / 0.32f );
		}

		auto ping{ 0 };
		if ( local.is_alive && local.controller && systems::g_entities.exists( local.controller ) )
			ping = memory::read<std::uint32_t>( local.controller + SCHEMA( "CCSPlayerController", "m_iPing"_hash ) );
		char ping_val[ 8 ]{};
		std::snprintf( ping_val, sizeof( ping_val ), "%d", ping );

		const bool has_map = wm.show_map.value && !s_map_name.empty( );

		static auto last_server_tick{ 0 };
		static auto last_curtime{ 0.0f };
		static auto measured_tickrate{ 0 };

		if ( local.controller )
		{
			const auto net_for_tick = addresses::globals::network_client_service;
			const auto tick_state   = net_for_tick ? memory::call_vfunc<std::uintptr_t>( net_for_tick, 23 ) : 0;
			const auto server_tick  = tick_state   ? memory::read<int>( tick_state + 892 ) : 0;
			const auto gv           = memory::read<std::uintptr_t>( addresses::globals::global_vars );
			const auto curtime      = gv ? memory::read<float>( gv + 0x30 ) : 0.0f;

			if ( server_tick > 0 && last_server_tick > 0 && curtime - last_curtime >= 2.0f )
			{
				const auto tick_delta = server_tick - last_server_tick;
				const auto time_delta = curtime - last_curtime;
				if ( tick_delta > 0 && time_delta > 0.5f )
				{
					const auto rate = static_cast<int>( std::round( tick_delta / time_delta ) );
					if ( rate >= 16 && rate <= 256 ) measured_tickrate = rate;
				}
				last_server_tick = server_tick;
				last_curtime     = curtime;
			}
			else if ( last_server_tick == 0 && server_tick > 0 )
			{
				last_server_tick = server_tick;
				last_curtime     = curtime;
			}
		}
		else
		{
			last_server_tick = 0;
			last_curtime     = 0.0f;
			measured_tickrate = 0;
		}

		const bool has_tick = wm.show_tick.value && local.controller && measured_tickrate > 0;
		char tick_val[ 8 ]{};
		if ( has_tick ) std::snprintf( tick_val, sizeof( tick_val ), "%d", measured_tickrate );

		const bool has_velocity = wm.show_velocity.value && local.is_alive && local.pawn;
		static auto smoothed_velocity{ 0.0f };
		char vel_val[ 8 ]{};
		if ( has_velocity )
		{
			const auto velocity = memory::read<math::vector3>( local.pawn + SCHEMA( "C_BaseEntity", "m_vecAbsVelocity"_hash ) );
			const auto speed = velocity.length_2d( );
			smoothed_velocity += ( speed - smoothed_velocity ) * std::min( 8.0f * xdraw::delta_time( ), 1.0f );
			std::snprintf( vel_val, sizeof( vel_val ), "%.0f", smoothed_velocity );
		}
		else
		{
			smoothed_velocity = 0.0f;
		}

		static auto logo_w = 0, logo_h = 0;
		static const auto logo = xdraw::load_svg( R"(<svg width="16" height="13" viewBox="4.01 4.01 16.03 12.96" fill="none" xmlns="http://www.w3.org/2000/svg"><path d="M5.76413 4.00826L6.16664 4.59681L6.52831 5.23245L6.88707 5.86808L7.24875 6.50372L7.6075 7.13936L7.96918 7.77499L8.32794 8.41063L8.73336 9.04627L9.09212 9.6819L9.45379 10.3175L9.81255 10.9532L10.1713 11.5888L10.533 12.2244L10.7576 12.8601L10.8917 13.4957V14.1314L10.8013 14.767L10.5767 15.4026L10.218 16.0383L9.63172 16.6739L9.04837 16.9917L8.68669 16.3561L8.32794 15.7204L7.96918 15.0848L7.6075 14.4492L7.24875 13.8135L6.88707 13.1779L6.48164 12.5423L6.12289 11.9066L5.76413 11.271L5.40245 10.6354L5.0437 9.99972L4.68202 9.36408L4.32326 8.72845L4.14243 8.09281L4.00826 7.45717V6.82154L4.14243 6.1859L4.36701 5.55026L4.77244 4.91463L5.3587 4.32607L5.76413 4.00826Z" fill="#FFFFFF"/><path d="M11.9101 4.00827L12.2688 4.59682L12.6305 5.23246L12.9893 5.8681L13.3947 6.50373L13.7535 7.13937L14.1151 7.77501L14.4739 8.41064L14.8356 9.04628L15.1943 9.68192L15.5531 10.3176L15.9148 10.9532L16.2735 11.5888L16.6352 12.2245L16.8598 12.8601L16.9939 13.4957V14.1314L16.9035 14.767L16.6789 15.4026L16.3202 16.0383L15.7806 16.6268L15.1506 16.9917L14.7889 16.3561L14.4301 15.7205L14.0685 15.0848L13.7097 14.4492L13.3509 13.8136L12.9893 13.1779L12.6305 12.5423L12.2688 11.9066L11.9101 11.271L11.5047 10.6354L11.1459 9.99974L10.7842 9.3641L10.4255 8.72846L10.2446 8.09283L10.1105 7.45719L10.1542 6.82155L10.2446 6.18592L10.4692 5.55028L10.8746 4.91464L11.4609 4.32609L11.9101 4.00827Z" fill="#FFFFFF"/><path d="M18.0943 4.00827L18.3232 4.33556L18.5522 4.7083L18.7365 5.08104L18.9654 5.45681L19.1468 5.82955L19.3787 6.20533L19.6076 6.57807L19.7889 6.95081L19.8811 7.32658L20.0208 7.69932L20.0654 8.07509V8.44784V8.82058L20.0208 9.19635L19.8811 9.56909L19.7889 9.94486L19.6076 10.3176L19.3787 10.6934L19.0576 11.0661L18.6889 11.3934L18.3232 11.6752L18.0467 11.4389L17.8654 11.0661L17.6335 10.6934L17.4046 10.3176L17.2232 9.94486L16.9913 9.56909L16.7624 9.19635L16.581 8.82058L16.4413 8.44784L16.3491 8.07509L16.3045 7.69932L16.2599 7.32658L16.3045 6.95081L16.3491 6.57807L16.4413 6.20533L16.5335 5.82955L16.7178 5.45681L16.9467 5.08104L17.2678 4.7083L17.5889 4.38101L17.9546 4.09918L18.0943 4.00827Z" fill="#FFFFFF"/></svg>)", 3.0f, &logo_w, &logo_h );

		const auto lavender_accent = rendering::hud_accent( );
		const auto lavender_logo   = rendering::hud_accent_scaled( 0.824f, 0.845f, 1.0f );
		const auto lavender_dim    = xdraw::color{ 160, 165, 181, 255 };
		const auto white_text      = xdraw::color{ 255, 255, 255, 255 };
		const auto dark_bg         = xdraw::color{ 15, 16, 20, 160 };
		const auto border_col      = rendering::hud_accent( ).alpha( 45 );

		std::string user_name = "user";
		if ( local.controller && systems::g_entities.exists( local.controller ) )
		{
			const auto name_ptr = memory::safe_read<std::uintptr_t>( local.controller + SCHEMA( "CCSPlayerController", "m_sSanitizedPlayerName"_hash ) ).value_or( 0 );
			if ( name_ptr && memory::is_valid_address( name_ptr ) )
			{
				const auto s = memory::read_string( name_ptr, 64 );
				if ( !s.empty( ) )
					user_name = s;
			}
		}

		std::uint64_t steam_id = 0;
		if ( local.controller )
			steam_id = memory::read<std::uint64_t>( local.controller + SCHEMA( "CBasePlayerController", "m_steamID"_hash ) );
		if ( !steam_id )
			steam_id = steam::user::get_steam_id( );

		constexpr auto avatar_size = 22.0f;

		const auto [user_tw, user_th] = xdraw::measure_text( user_name.c_str( ) );
		const auto [fps_vw,  fps_vh]  = xdraw::measure_text( fps_val );
		const auto [fps_uw,  fps_uh]  = xdraw::measure_text( " fps" );
		const auto [ping_vw, ping_vh] = xdraw::measure_text( ping_val );
		const auto [ping_uw, ping_uh] = xdraw::measure_text( " ms" );
		const auto [dot_tw,  dot_th]  = xdraw::measure_text( " · " );

		float total_content_w = 10.0f + 16.0f + 6.0f + dot_tw + 6.0f + avatar_size + 8.0f + user_tw + dot_tw + fps_vw + fps_uw + dot_tw + ping_vw + ping_uw + 12.0f;

		if ( has_map )
		{
			const auto [map_tw, map_th] = xdraw::measure_text( s_map_name.c_str( ) );
			total_content_w += dot_tw + map_tw;
		}

		if ( has_tick )
		{
			const auto [tick_vw, tick_vh] = xdraw::measure_text( tick_val );
			const auto [tick_uw, tick_uh] = xdraw::measure_text( " tick" );
			total_content_w += dot_tw + tick_vw + tick_uw;
		}

		if ( wm.show_time.value )
		{
			const auto [time_tw, time_th] = xdraw::measure_text( time_buf );
			total_content_w += dot_tw + time_tw;
		}

		static auto smoothed_w{ 0.0f };
		if ( smoothed_w == 0.0f ) smoothed_w = total_content_w;
		smoothed_w += ( total_content_w - smoothed_w ) * std::min( 8.0f * xdraw::delta_time( ), 1.0f );

		const auto w = smoothed_w;
		const auto def_x = static_cast<float>( screen_w ) - w - margin;
		const auto def_y = margin;
		detail::handle_hud_drag( "watermark", pos.watermark_x, pos.watermark_y, pos.watermark_scale, w, wm_h, def_x, def_y, draw_list );

		const auto x = pos.watermark_x.value;
		const auto y = pos.watermark_y.value;

		const float mid_x = static_cast< float >( screen_w ) * 0.5f;
		const float wm_left = x;
		const float wm_right = x + w;
		const float tc_left = mid_x - 420.0f;
		const float tc_right = mid_x + 420.0f;
		const bool overlaps_team_counter = ( wm_left < tc_right ) && ( wm_right > tc_left );
		const bool is_top = ( y < 85.0f * scale );
		const bool should_shift = ( is_top && overlaps_team_counter );
		const float needed_shift = should_shift ? std::clamp( y + wm_h + 8.0f, 40.0f, 120.0f ) : 0.0f;
		detail::set_team_counter_offset( needed_shift );

		draw_list.rect_filled_blurred( x, y, w, wm_h, xdraw::corner_radius{ wm_r } );
		draw_list.rect_filled( x, y, w, wm_h, dark_bg, xdraw::corner_radius{ wm_r } );
		draw_list.rect( x, y, w, wm_h, border_col, xdraw::corner_radius{ wm_r }, 1.0f );
		xdraw::get_glow( ).rect( x, y, w, wm_h, border_col.alpha( 75 ), xdraw::corner_radius{ wm_r }, 1.5f );

		auto cx = x + 10.0f;

		if ( logo )
		{
			const auto ly = y + ( wm_h - 13.0f ) * 0.5f;
			draw_list.image( cx, ly, 16.0f, 13.0f, logo.Get( ), lavender_logo );
			xdraw::get_glow( ).image( cx, ly, 16.0f, 13.0f, logo.Get( ), lavender_logo.alpha( 180 ) );
		}
		cx += 16.0f + 6.0f;

		draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
		cx += dot_tw + 2.0f;

		const auto avatar_srv = detail::g_avatar_cache.get( steam_id );
		const auto av_y = y + ( wm_h - avatar_size ) * 0.5f;
		const auto av_r = avatar_size * 0.5f;

		const auto av_corner = avatar_size * 0.4f;
		if ( avatar_srv )
		{
			draw_list.image( cx, av_y, avatar_size, avatar_size, avatar_srv, xdraw::corner_radius{ av_corner } );
		}
		else
		{
			draw_list.rect_filled( cx, av_y, avatar_size, avatar_size, xdraw::color{ 45, 48, 60, 255 }, xdraw::corner_radius{ av_corner } );
		}
		draw_list.rect( cx, av_y, avatar_size, avatar_size, lavender_accent, xdraw::corner_radius{ av_corner }, 1.0f );
		xdraw::get_glow( ).rect( cx, av_y, avatar_size, avatar_size, lavender_accent.alpha( 140 ), xdraw::corner_radius{ av_corner }, 2.0f );
		cx += avatar_size + 8.0f;

		draw_list.text( cx, y + ( wm_h - user_th ) * 0.5f, user_name.c_str( ), lavender_accent );
		xdraw::get_glow( ).text( cx, y + ( wm_h - user_th ) * 0.5f, user_name.c_str( ), lavender_accent.alpha( 140 ) );
		cx += user_tw;

		draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
		cx += dot_tw;

		const auto [prev_fps_vw, prev_fps_vh] = prev_fps_val[ 0 ] ? xdraw::measure_text( prev_fps_val ) : std::pair{ 0.0f, 0.0f };
		const float max_fps_box_w = std::max( fps_vw, prev_fps_vw );
		const float base_fps_y = y + ( wm_h - fps_vh ) * 0.5f;

		draw_list.push_clip( cx, y, max_fps_box_w + 2.0f, wm_h );

		if ( fps_roll_timer < 1.0f && prev_fps_val[ 0 ] != '\0' )
		{
			const float t = fps_roll_timer;
			const float ease = 1.0f - std::pow( 1.0f - t, 3.0f );
			const float roll_dist = fps_vh + 6.0f;

			const float old_y = base_fps_y - ease * roll_dist;
			const float new_y = base_fps_y + ( 1.0f - ease ) * roll_dist;

			const auto old_alpha = static_cast<std::uint8_t>( ( 1.0f - ease ) * 255.0f );
			const auto new_alpha = static_cast<std::uint8_t>( ease * 255.0f );

			const float blur_spread = std::sin( t * 3.14159265f ) * 3.5f;
			if ( blur_spread > 0.5f )
			{
				for ( float step = -blur_spread; step <= blur_spread; step += 1.0f )
				{
					if ( std::abs( step ) < 0.1f ) continue;
					const float weight = 1.0f - ( std::abs( step ) / ( blur_spread + 0.5f ) );
					const auto col_old = white_text.alpha( static_cast<std::uint8_t>( old_alpha * weight * 0.35f ) );
					const auto col_new = white_text.alpha( static_cast<std::uint8_t>( new_alpha * weight * 0.35f ) );
					draw_list.text( cx, old_y + step, prev_fps_val, col_old );
					draw_list.text( cx, new_y + step, fps_val, col_new );
				}
			}

			draw_list.text( cx, old_y, prev_fps_val, white_text.alpha( old_alpha ) );
			draw_list.text( cx, new_y, fps_val, white_text.alpha( new_alpha ) );
			xdraw::get_glow( ).text( cx, old_y, prev_fps_val, white_text.alpha( static_cast<std::uint8_t>( old_alpha * 0.4f ) ) );
			xdraw::get_glow( ).text( cx, new_y, fps_val, white_text.alpha( static_cast<std::uint8_t>( new_alpha * 0.4f ) ) );
		}
		else
		{
			draw_list.text( cx, base_fps_y, fps_val, white_text );
		}

		draw_list.pop_clip( );

		cx += max_fps_box_w;
		draw_list.text( cx, y + ( wm_h - fps_uh ) * 0.5f, " fps", lavender_accent );
		xdraw::get_glow( ).text( cx, y + ( wm_h - fps_uh ) * 0.5f, " fps", lavender_accent.alpha( 140 ) );
		cx += fps_uw;

		draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
		cx += dot_tw;
		draw_list.text( cx, y + ( wm_h - ping_vh ) * 0.5f, ping_val, white_text );
		cx += ping_vw;
		draw_list.text( cx, y + ( wm_h - ping_uh ) * 0.5f, " ms", lavender_accent );
		xdraw::get_glow( ).text( cx, y + ( wm_h - ping_uh ) * 0.5f, " ms", lavender_accent.alpha( 140 ) );
		cx += ping_uw;

		if ( has_map )
		{
			const auto [map_tw, map_th] = xdraw::measure_text( s_map_name.c_str( ) );
			draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
			cx += dot_tw;
			draw_list.text( cx, y + ( wm_h - map_th ) * 0.5f, s_map_name.c_str( ), white_text );
			cx += map_tw;
		}

		if ( has_tick )
		{
			const auto [tick_vw, tick_vh] = xdraw::measure_text( tick_val );
			const auto [tick_uw, tick_uh] = xdraw::measure_text( " tick" );
			draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
			cx += dot_tw;
			draw_list.text( cx, y + ( wm_h - tick_vh ) * 0.5f, tick_val, lavender_accent );
			cx += tick_vw;
			draw_list.text( cx, y + ( wm_h - tick_uh ) * 0.5f, " tick", lavender_dim );
			cx += tick_uw;
		}

		if ( wm.show_time.value )
		{
			const auto [time_tw, time_th] = xdraw::measure_text( time_buf );
			draw_list.text( cx, y + ( wm_h - dot_th ) * 0.5f, " · ", lavender_dim );
			cx += dot_tw;
			draw_list.text( cx, y + ( wm_h - time_th ) * 0.5f, time_buf, white_text );
		}

		xdraw::pop_font( );
	}

	void widgets::keybinds( xdraw::draw_list& draw_list )
	{
		struct row_anim_t
		{
			animation::fade alpha;
			animation::spring offset_y;
			bool active_this_frame{ false };
		};

		static std::map<std::string, row_anim_t> row_states;
		static animation::fade container_alpha;
		static animation::spring smoothed_base_y;

		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto& s = xui::ctx( ).style;

		constexpr auto margin{ 10.0f };
		constexpr auto row_spacing{ 3.0f };
		constexpr auto row_h{ 21.0f };
		constexpr auto header_h{ 24.0f };
		constexpr auto r{ 8.0f };
		constexpr auto inner_r{ 6.0f };
		constexpr auto inner_pad{ 2.0f };
		constexpr auto text_pad_x{ 8.0f };
		constexpr auto text_nudge{ 0.5f };
		constexpr auto icon_size{ 20.0f };
		constexpr auto icon_inner_pad{ 4.0f };

		struct bind_entry
		{
			const char* name;
			char value[ 32 ];
			bool has_value_pill;
			xui::bind_mode mode;
		};

		bind_entry entries[ 32 ]{};
		auto count{ 0 };

		const auto& ctx = features::combat::g_shared.ctx( );
		const auto has_weapon = ctx.valid && ctx.weapon_type >= cstypes::weapon_type::pistol && ctx.weapon_type <= cstypes::weapon_type::lmg;

		for ( const auto setting : xui::binds::all( ) )
		{
			if ( !setting || setting->bind.key == 0 || !setting->bind.active || !setting->bind.visible || count >= 32 )
			{
				continue;
			}

			auto is_rage_group{ false };
			for ( auto i = 0u; i < settings::combat::ragebot::k_group_count; ++i )
			{
				const auto& g = settings::g_combat.m_ragebot.groups[ i ];
				if ( setting == &g.min_damage_override || setting == &g.hitchance_override || setting == &g.force_shot || setting == &g.force_shot_air || setting == &g.body_aim || setting == &g.baim_if_lethal || setting == &g.doubletap || setting == &g.double_precision || setting == &g.silent || setting == &g.no_spread )
				{
					is_rage_group = true;
					break;
				}
			}

			if ( is_rage_group )
			{
				if ( !settings::g_combat.m_ragebot.enabled || !has_weapon )
				{
					continue;
				}

				const auto active_group = &settings::g_combat.m_ragebot.get_group( ctx.weapon_type );
				auto is_active{ false };

				for ( auto i = 0u; i < settings::combat::ragebot::k_group_count; ++i )
				{
					const auto& g = settings::g_combat.m_ragebot.groups[ i ];
					if ( &g == active_group )
					{
						if ( setting == &g.min_damage_override || setting == &g.hitchance_override || setting == &g.force_shot || setting == &g.force_shot_air || setting == &g.body_aim || setting == &g.baim_if_lethal || setting == &g.doubletap || setting == &g.double_precision )
						{
							is_active = true;
						}
						break;
					}
				}

				if ( !is_active )
				{
					continue;
				}

				auto& e = entries[ count++ ];
				e.name = setting->name.c_str( );
				e.mode = setting->bind.mode;

				if ( setting == &active_group->min_damage_override )
				{
					std::snprintf( e.value, sizeof( e.value ), "%d", active_group->min_damage_override_value.value );
					e.has_value_pill = true;
				}
				else if ( setting == &active_group->hitchance_override )
				{
					std::snprintf( e.value, sizeof( e.value ), "%d%%", active_group->hitchance_override_value.value );
					e.has_value_pill = true;
				}
				else
				{
					e.value[ 0 ] = '\0';
					e.has_value_pill = false;
				}
				continue;
			}

			auto is_legit_group{ false };
			for ( auto i = 0u; i < settings::combat::legitbot::k_group_count; ++i )
			{
				const auto& g = settings::g_combat.m_legitbot.groups[ i ];
				if ( setting == &g.aimbot || setting == &g.rcs || setting == &g.standalone_rcs || setting == &g.triggerbot || setting == &g.autowall || setting == &g.visualize_fov || setting == &g.trigger_head_only || setting == &g.give_me_your_seed )
				{
					is_legit_group = true;
					break;
				}
			}

			if ( is_legit_group )
			{
				if ( !settings::g_combat.m_legitbot.enabled.value || !has_weapon )
				{
					continue;
				}

				const auto* active_group = &settings::g_combat.m_legitbot.get_group( ctx.weapon_type );
				auto is_active{ false };

				for ( auto i = 0u; i < settings::combat::legitbot::k_group_count; ++i )
				{
					if ( &settings::g_combat.m_legitbot.groups[ i ] == active_group )
					{
						const auto& g = settings::g_combat.m_legitbot.groups[ i ];
						if ( setting == &g.aimbot || setting == &g.rcs || setting == &g.standalone_rcs || setting == &g.triggerbot || setting == &g.autowall || setting == &g.visualize_fov || setting == &g.trigger_head_only || setting == &g.give_me_your_seed )
						{
							is_active = true;
						}

						if ( is_active && setting == &active_group->give_me_your_seed && !active_group->triggerbot.value )
						{
							is_active = false;
						}
						break;
					}
				}

				if ( !is_active )
				{
					continue;
				}

				auto& e = entries[ count++ ];
				e.name = setting->name.c_str( );
				e.mode = setting->bind.mode;
				e.value[ 0 ] = '\0';
				e.has_value_pill = false;
				continue;
			}

			if ( setting == &settings::g_combat.m_antiaim.enabled || setting == &settings::g_combat.m_antiaim.at_targets || setting == &settings::g_combat.m_antiaim.manual_left || setting == &settings::g_combat.m_antiaim.manual_right || setting == &settings::g_combat.m_antiaim.hide_shots || setting == &settings::g_combat.m_antiaim.avoid_backstab || setting == &settings::g_combat.m_antiaim.direction_indicator )
			{
				if ( !settings::g_combat.m_antiaim.enabled.value )
				{
					continue;
				}
			}

			auto& e = entries[ count++ ];
			e.name = setting->name.c_str( );
			e.mode = setting->bind.mode;
			e.value[ 0 ] = '\0';
			e.has_value_pill = false;
		}

		if ( count == 0 && rendering::g_menu.is_open( ) )
		{
			auto& e = entries[ count++ ];
			e.name = "double tap";
			e.mode = xui::bind_mode::toggle;
			e.has_value_pill = true;
			std::strcpy( e.value, "t" );
		}

		if ( count > 0 )
			container_alpha.fade_in( 0.2f );
		else
			container_alpha.fade_out( 0.2f );

		container_alpha.update( );
		if ( !container_alpha.visible( ) )
			return;

		const auto master_alpha = container_alpha.alpha( );
		const auto total_h = header_h + row_spacing + ( static_cast< float >( count ) * ( row_h + row_spacing ) );
		const auto target_base_y = ( static_cast< float >( screen_h ) * 0.5f ) - ( total_h * 0.5f );

		smoothed_base_y.set_target( target_base_y );
		smoothed_base_y.update( );

		static auto icon_w_px = 0, icon_h_px = 0;
		static const auto kb_icon = xdraw::load_svg( R"(<svg width="13" height="11" viewBox="5 5 13 11" fill="none" xmlns="http://www.w3.org/2000/svg"><path d="M6.3 16C5.9425 16 5.63646 15.8461 5.38188 15.5384C5.12729 15.2307 5 14.8607 5 14.4286V6.57143C5 6.13929 5.12729 5.76935 5.38188 5.46161C5.63646 5.15387 5.9425 5 6.3 5H16.7C17.0575 5 17.3635 5.15387 17.6181 5.46161C17.8727 5.76935 18 6.13929 18 6.57143V14.4286C18 14.8607 17.8727 15.2307 17.6181 15.5384C17.3635 15.8461 17.0575 16 16.7 16H6.3ZM6.3 14.4286H16.7V6.57143H6.3V14.4286ZM8.9 13.6429H14.1V12.0714H8.9V13.6429ZM6.95 11.2857H8.25V9.71429H6.95V11.2857ZM8.9 11.2857H10.2V9.71429H8.9V11.2857ZM10.85 11.2857H12.15V9.71429H10.85V11.2857ZM12.8 11.2857H14.1V9.71429H12.8V11.2857ZM14.75 11.2857H16.05V9.71429H14.75V11.2857ZM6.95 8.92857H8.25V7.35714H6.95V8.92857ZM8.9 8.92857H10.2V7.35714H8.9V8.92857ZM10.85 8.92857H12.15V7.35714H10.85V8.92857ZM12.8 8.92857H14.1V7.35714H12.8V8.92857ZM14.75 8.92857H16.05V7.35714H14.75V8.92857Z" fill="#FFFFFF"/></svg>)", 3.0f, &icon_w_px, &icon_h_px );

		const auto lavender_col  = rendering::hud_accent( );
		const auto lavender_dim  = xdraw::color{ 160, 165, 181, 220 };
		const auto white_col     = xdraw::color{ 255, 255, 255, 255 };
		const auto dark_bg       = xdraw::color{ 15, 16, 20, 160 };
		const auto border_col    = rendering::hud_accent( ).alpha( 40 );

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.keybinds_scale.value >= 0.5f && pos.keybinds_scale.value <= 3.0f ) ? pos.keybinds_scale.value : 1.0f;
		const auto pill_h = std::round( 26.0f * scale );
		const auto pill_r = std::round( 10.0f * scale );
		const auto icon_box_size = pill_h;

		auto* font = rendering::g_fonts.get_inter_bold( std::round( 14.0f * scale ) );
		xdraw::push_font( font );

		const auto [header_tw, header_th] = xdraw::measure_text( "hotkeys" );
		const auto header_text_w = header_tw + 20.0f * scale;
		const auto master_u8 = static_cast< std::uint8_t >( 255.0f * master_alpha );

		float max_row_w = icon_box_size + 4.0f * scale + header_text_w;
		for ( auto i = 0; i < count; ++i )
		{
			const auto [nw, nh] = xdraw::measure_text( entries[ i ].name );
			const auto [vw, vh] = xdraw::measure_text( entries[ i ].has_value_pill ? entries[ i ].value : "t" );
			const float row_w = ( nw + 18.0f * scale ) + 4.0f * scale + std::max( 26.0f * scale, vw + 14.0f * scale );
			if ( row_w > max_row_w ) max_row_w = row_w;
		}

		detail::handle_hud_drag( "keybinds", pos.keybinds_x, pos.keybinds_y, pos.keybinds_scale, max_row_w, total_h, margin, target_base_y, draw_list );

		const auto x = pos.keybinds_x.value;
		const auto base_ry = pos.keybinds_y.value;

		draw_list.rect_filled_blurred( x, base_ry, icon_box_size, pill_h, xdraw::corner_radius{ pill_r }, xdraw::color{ 255, 255, 255, master_u8 } );
		draw_list.rect_filled( x, base_ry, icon_box_size, pill_h, dark_bg.alpha( static_cast< std::uint8_t >( dark_bg.a * master_alpha ) ), xdraw::corner_radius{ pill_r } );
		draw_list.rect( x, base_ry, icon_box_size, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * master_alpha ) ), xdraw::corner_radius{ pill_r }, 1.0f );
		xdraw::get_glow( ).rect( x, base_ry, icon_box_size, pill_h, border_col.alpha( static_cast< std::uint8_t >( 60.0f * master_alpha ) ), xdraw::corner_radius{ pill_r }, 1.5f );

		if ( kb_icon )
		{
			const auto ix = std::floor( x + ( icon_box_size - 13.0f ) * 0.5f );
			const auto iy = std::floor( base_ry + ( pill_h - 11.0f ) * 0.5f );
			draw_list.image( ix, iy, 13.0f, 11.0f, kb_icon.Get( ), lavender_col.alpha( static_cast< std::uint8_t >( lavender_col.a * master_alpha ) ) );
			xdraw::get_glow( ).image( ix, iy, 13.0f, 11.0f, kb_icon.Get( ), lavender_col.alpha( static_cast< std::uint8_t >( 160.0f * master_alpha ) ) );
		}

		const auto htx = x + icon_box_size + 4.0f;
		draw_list.rect_filled_blurred( htx, base_ry, header_text_w, pill_h, xdraw::corner_radius{ pill_r }, xdraw::color{ 255, 255, 255, master_u8 } );
		draw_list.rect_filled( htx, base_ry, header_text_w, pill_h, dark_bg.alpha( static_cast< std::uint8_t >( dark_bg.a * master_alpha ) ), xdraw::corner_radius{ pill_r } );
		draw_list.rect( htx, base_ry, header_text_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * master_alpha ) ), xdraw::corner_radius{ pill_r }, 1.0f );
		xdraw::get_glow( ).rect( htx, base_ry, header_text_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( 60.0f * master_alpha ) ), xdraw::corner_radius{ pill_r }, 1.5f );
		draw_list.text( htx + 10.0f, base_ry + ( pill_h - header_th ) * 0.5f, "hotkeys", white_col.alpha( static_cast< std::uint8_t >( white_col.a * master_alpha ) ) );
		xdraw::get_glow( ).text( htx + 10.0f, base_ry + ( pill_h - header_th ) * 0.5f, "hotkeys", lavender_col.alpha( static_cast< std::uint8_t >( 140.0f * master_alpha ) ) );

		for ( auto& [name, state] : row_states )
			state.active_this_frame = false;

		float current_offset_y = pill_h + 4.0f;
		for ( auto i = 0; i < count; ++i )
		{
			const auto& e = entries[ i ];
			auto& anim = row_states[ e.name ];

			if ( !anim.active_this_frame && anim.alpha.alpha( ) <= 0.01f )
				anim.offset_y.snap( current_offset_y );

			anim.active_this_frame = true;
			anim.alpha.fade_in( 0.2f );
			anim.offset_y.set_target( current_offset_y );
			anim.alpha.update( );
			anim.offset_y.update( );

			const auto row_alpha = anim.alpha.alpha( ) * master_alpha;
			const auto draw_y = base_ry + anim.offset_y.value( );
			const auto [nw, nh] = xdraw::measure_text( e.name );
			const auto row_u8 = static_cast< std::uint8_t >( 255.0f * row_alpha );

			const char* val_str = e.has_value_pill ? e.value : ( ( e.mode == xui::bind_mode::toggle ) ? "t" : "h" );
			const auto [vw, vh] = xdraw::measure_text( val_str );

			const auto name_pill_w = nw + 18.0f;
			const auto value_box_w = std::max( 26.0f, vw + 14.0f );

			draw_list.rect_filled_blurred( x, draw_y, name_pill_w, pill_h, xdraw::corner_radius{ pill_r }, xdraw::color{ 255, 255, 255, row_u8 } );
			draw_list.rect_filled( x, draw_y, name_pill_w, pill_h, dark_bg.alpha( static_cast< std::uint8_t >( dark_bg.a * row_alpha ) ), xdraw::corner_radius{ pill_r } );
			draw_list.rect( x, draw_y, name_pill_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * row_alpha ) ), xdraw::corner_radius{ pill_r }, 1.0f );
			xdraw::get_glow( ).rect( x, draw_y, name_pill_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * row_alpha * 0.7f ) ), xdraw::corner_radius{ pill_r }, 1.0f );
			draw_list.text( x + 9.0f, draw_y + ( pill_h - nh ) * 0.5f, e.name, white_col.alpha( static_cast< std::uint8_t >( white_col.a * row_alpha ) ) );

			const auto vx = x + name_pill_w + 4.0f;
			draw_list.rect_filled_blurred( vx, draw_y, value_box_w, pill_h, xdraw::corner_radius{ pill_r }, xdraw::color{ 255, 255, 255, row_u8 } );
			draw_list.rect_filled( vx, draw_y, value_box_w, pill_h, dark_bg.alpha( static_cast< std::uint8_t >( dark_bg.a * row_alpha ) ), xdraw::corner_radius{ pill_r } );
			draw_list.rect( vx, draw_y, value_box_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * row_alpha ) ), xdraw::corner_radius{ pill_r }, 1.0f );
			xdraw::get_glow( ).rect( vx, draw_y, value_box_w, pill_h, border_col.alpha( static_cast< std::uint8_t >( border_col.a * row_alpha * 0.7f ) ), xdraw::corner_radius{ pill_r }, 1.0f );
			draw_list.text( vx + ( value_box_w - vw ) * 0.5f, draw_y + ( pill_h - vh ) * 0.5f, val_str, lavender_col.alpha( static_cast< std::uint8_t >( lavender_col.a * row_alpha ) ) );
			xdraw::get_glow( ).text( vx + ( value_box_w - vw ) * 0.5f, draw_y + ( pill_h - vh ) * 0.5f, val_str, lavender_col.alpha( static_cast< std::uint8_t >( lavender_col.a * row_alpha * 0.8f ) ) );

			current_offset_y += pill_h + 4.0f;
		}

		for ( auto it = row_states.begin( ); it != row_states.end( ); )
		{
			if ( !it->second.active_this_frame )
			{
				it->second.alpha.fade_out( 0.15f );
				it->second.alpha.update( );
				it->second.offset_y.update( );

				if ( it->second.alpha.alpha( ) <= 0.001f )
				{
					it = row_states.erase( it );
					continue;
				}

				const auto row_alpha = it->second.alpha.alpha( ) * master_alpha;
				const auto row_u8 = static_cast< std::uint8_t >( 255.0f * row_alpha );
				const auto draw_y = base_ry + it->second.offset_y.value( );
				const auto [nw, nh] = xdraw::measure_text( it->first.c_str( ) );
				const auto row_w = inner_pad + ( nw + text_pad_x * 2.0f ) + inner_pad;

				draw_list.rect_filled_blurred( x, draw_y, row_w, row_h, xdraw::corner_radius{ r }, xdraw::color{ 255, 255, 255, row_u8 } );
				draw_list.rect_filled( x, draw_y, row_w, row_h, dark_bg.alpha( static_cast< std::uint8_t >( dark_bg.a * row_alpha ) ), xdraw::corner_radius{ r } );
			}
			++it;
		}

		xdraw::pop_font( );
	}

	void widgets::keystrokes( xdraw::draw_list& draw_list )
	{
		if ( !settings::g_misc.m_indicators.keystrokes.value )
			return;

		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto local = systems::g_local.get( );

		static animation::fade keystrokes_fade{};
		static bool s_fade_init = false;
		if ( !s_fade_init )
		{
			s_fade_init = true;
			keystrokes_fade.fade_out( 0.001f );
		}

		if ( ( local.is_alive && local.pawn ) || rendering::g_menu.is_open( ) )
			keystrokes_fade.fade_in( 0.25f );
		else
			keystrokes_fade.fade_out( 0.25f );

		keystrokes_fade.update( );
		if ( !keystrokes_fade.visible( ) || keystrokes_fade.alpha( ) <= 0.005f )
			return;

		const float master_alpha = keystrokes_fade.alpha( );

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.keystrokes_scale.value >= 0.5f && pos.keystrokes_scale.value <= 3.0f ) ? pos.keystrokes_scale.value : 1.0f;
		const float cell_size = std::round( 35.0f * scale );
		const float cell_r = std::round( 10.0f * scale );
		const float gap = std::round( 5.0f * scale );
		const float total_cluster_w = cell_size * 3.0f + gap * 2.0f;
		const float total_cluster_h = cell_size * 2.0f + gap;

		const float def_x = ( screen_w - total_cluster_w ) * 0.5f;
		const float def_y = screen_h - total_cluster_h - 180.0f - settings::g_misc.m_indicators.offset_y.value;
		detail::handle_hud_drag( "keystrokes", pos.keystrokes_x, pos.keystrokes_y, pos.keystrokes_scale, total_cluster_w, total_cluster_h, def_x, def_y, draw_list );

		const float base_x = pos.keystrokes_x.value;
		const float base_y = pos.keystrokes_y.value;

		const auto dark_bg      = xdraw::color{ 15, 16, 20, static_cast<std::uint8_t>( 160.0f * master_alpha ) };
		const auto border_col   = rendering::hud_accent( ).alpha( static_cast<std::uint8_t>( 40.0f * master_alpha ) );
		const auto lavender_col = rendering::hud_accent( );
		const auto white_col    = xdraw::color{ 255, 255, 255, 255 };
		const auto blur_tint    = xdraw::color{ 255, 255, 255, static_cast<std::uint8_t>( 255.0f * master_alpha ) };

		struct key_slot_t { const char* label; int vk; float ox; float oy; };
		const key_slot_t keys[ 4 ] = {
			{ "w", 'W', cell_size + gap, 0.0f },
			{ "a", 'A', 0.0f, cell_size + gap },
			{ "s", 'S', cell_size + gap, cell_size + gap },
			{ "d", 'D', ( cell_size + gap ) * 2.0f, cell_size + gap },
		};

		static float s_key_anims[ 4 ]{};
		const float dt = xdraw::delta_time( );

		for ( int i = 0; i < 4; ++i )
		{
			const auto& k = keys[ i ];
			const bool pressed = ( GetAsyncKeyState( k.vk ) & 0x8000 ) != 0;
			const float target = pressed ? 1.0f : 0.0f;
			s_key_anims[ i ] += ( target - s_key_anims[ i ] ) * std::min( 1.0f, 18.0f * dt );
			s_key_anims[ i ] = std::clamp( s_key_anims[ i ], 0.0f, 1.0f );
			const auto anim = s_key_anims[ i ];

			const float cx = base_x + k.ox;
			const float cy = base_y + k.oy;

			draw_list.rect_filled_blurred( cx, cy, cell_size, cell_size, xdraw::corner_radius{ cell_r }, blur_tint );
			draw_list.rect_filled( cx, cy, cell_size, cell_size, dark_bg, xdraw::corner_radius{ cell_r } );

			if ( anim > 0.01f )
			{

				const auto active_fill = lavender_col.alpha( static_cast<std::uint8_t>( 45.0f * anim * master_alpha ) );
				draw_list.rect_filled( cx, cy, cell_size, cell_size, active_fill, xdraw::corner_radius{ cell_r } );
				xdraw::get_glow( ).rect( cx, cy, cell_size, cell_size, lavender_col.alpha( static_cast<std::uint8_t>( 170.0f * anim * master_alpha ) ), xdraw::corner_radius{ cell_r }, 1.5f );
			}
			else
			{
				draw_list.rect( cx, cy, cell_size, cell_size, border_col, xdraw::corner_radius{ cell_r }, 1.0f );
				xdraw::get_glow( ).rect( cx, cy, cell_size, cell_size, border_col.alpha( static_cast<std::uint8_t>( 40.0f * master_alpha ) ), xdraw::corner_radius{ cell_r }, 1.0f );
			}

			xdraw::push_font( rendering::g_fonts.get_inter_bold( std::round( 16.0f * scale ) ) );
			const auto text = pressed ? k.label : "_";
			const auto [tw, th] = xdraw::measure_text( text );
			const auto tx = cx + ( cell_size - tw ) * 0.5f;
			const auto ty = cy + ( cell_size - th ) * 0.5f - ( pressed ? 1.0f : 2.0f );

			if ( pressed )
			{
				const auto text_col = lavender_col.alpha( static_cast<std::uint8_t>( 255.0f * master_alpha ) );
				draw_list.text( tx, ty, text, text_col, xdraw::text_style::shadowed );
				xdraw::get_glow( ).text( tx, ty, text, lavender_col.alpha( static_cast<std::uint8_t>( 210.0f * master_alpha ) ) );
			}
			else
			{
				const auto text_col = lavender_col.alpha( static_cast<std::uint8_t>( 130.0f * master_alpha ) );
				draw_list.text( tx, ty, text, text_col, xdraw::text_style::shadowed );
			}
			xdraw::pop_font( );
		}
	}

	void widgets::velocity( xdraw::draw_list& draw_list )
	{
		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto local = systems::g_local.get( );
		if ( ( !local.is_alive || !local.pawn ) && !rendering::g_menu.is_open( ) )
			return;

		float speed_2d = 0.0f;
		if ( local.is_alive && local.pawn )
		{
			const auto vel_vec = memory::read<math::vector3>( local.pawn + SCHEMA( "C_BaseEntity", "m_vecAbsVelocity"_hash ) );
			speed_2d = vel_vec.length_2d( );
		}
		else if ( rendering::g_menu.is_open( ) )
		{
			speed_2d = 250.0f;
		}

		static bool s_was_on_ground = true;
		static float s_jump_velocity = 0.0f;

		if ( local.is_alive && local.pawn )
		{
			const auto flags = memory::read<std::uint32_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_fFlags"_hash ) );
			const bool on_ground = ( flags & ( 1 << 0 ) ) != 0;

			if ( s_was_on_ground && !on_ground )
			{
				s_jump_velocity = speed_2d;
			}
			s_was_on_ground = on_ground;
		}
		else if ( rendering::g_menu.is_open( ) )
		{
			s_jump_velocity = 298.0f;
			s_was_on_ground = true;
		}
		else
		{
			s_jump_velocity = 0.0f;
			s_was_on_ground = true;
		}

		if ( speed_2d <= 0.0f && s_jump_velocity <= 0.0f && !rendering::g_menu.is_open( ) )
			return;

		char speed_text[ 32 ]{};
		std::snprintf( speed_text, sizeof( speed_text ), "%.0f", speed_2d );

		char jump_text[ 32 ]{};
		const bool has_jump = ( s_jump_velocity > 0.0f );
		if ( has_jump )
		{
			std::snprintf( jump_text, sizeof( jump_text ), " (%.0f)", s_jump_velocity );
		}

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.velocity_scale.value >= 0.5f && pos.velocity_scale.value <= 3.0f ) ? pos.velocity_scale.value : 1.0f;
		const float font_size = std::round( 22.0f * scale );
		auto* font = rendering::g_fonts.get_indicator_font( font_size );
		if ( !font )
			font = rendering::g_fonts.get_inter_bold( font_size );

		xdraw::push_font( font );
		const auto [sw, sh] = xdraw::measure_text( speed_text );
		const auto [tw, th] = has_jump ? xdraw::measure_text( jump_text ) : std::pair{ 0.0f, 0.0f };
		const float total_w = sw + tw;

		const float def_x = ( screen_w - total_w ) * 0.5f;
		const float def_y = screen_h - sh - 180.0f - settings::g_misc.m_indicators.offset_y.value;
		detail::handle_hud_drag( "velocity", pos.velocity_x, pos.velocity_y, pos.velocity_scale, total_w, sh, def_x, def_y, draw_list );

		const float pos_x = pos.velocity_x.value;
		const float pos_y = pos.velocity_y.value;

		const auto& ind_cfg = settings::g_misc.m_indicators;
		xdraw::color vel_col{ 255, 255, 255, 255 };

		if ( ind_cfg.velocity_mode.value == settings::misc::indicators_cfg::velocity_style::dynamic_3color )
		{
			static float s_color_clock = 0.0f;
			static float s_color_prev_speed = 0.0f;
			static xdraw::color s_velo3{ 209, 170, 80, 255 };

			const float dt = xdraw::delta_time( );
			s_color_clock += dt;
			if ( s_color_clock >= ( 1.0f / 32.0f ) )
			{
				const float diff = speed_2d - s_color_prev_speed;
				if ( diff > 0.25f )
					s_velo3 = xdraw::color{ ind_cfg.velocity_up.value.r, ind_cfg.velocity_up.value.g, ind_cfg.velocity_up.value.b, 255 };
				else if ( diff < -0.25f )
					s_velo3 = xdraw::color{ ind_cfg.velocity_down.value.r, ind_cfg.velocity_down.value.g, ind_cfg.velocity_down.value.b, 255 };
				else
					s_velo3 = xdraw::color{ ind_cfg.velocity_stable.value.r, ind_cfg.velocity_stable.value.g, ind_cfg.velocity_stable.value.b, 255 };

				s_color_prev_speed = speed_2d;
				s_color_clock = std::fmod( s_color_clock, 1.0f / 32.0f );
			}
			vel_col = s_velo3;
		}
		else
		{

			const auto& base_col = ind_cfg.velocity_color.value;
			const float threshold = 250.0f;
			const float t = std::clamp( speed_2d / threshold, 0.0f, 1.0f );

			const auto low_r = static_cast<std::uint8_t>( base_col.r * 0.35f );
			const auto low_g = static_cast<std::uint8_t>( base_col.g * 0.35f );
			const auto low_b = static_cast<std::uint8_t>( base_col.b * 0.35f );

			const auto r = static_cast<std::uint8_t>( std::lerp( static_cast<float>( low_r ), static_cast<float>( base_col.r ), t ) );
			const auto g = static_cast<std::uint8_t>( std::lerp( static_cast<float>( low_g ), static_cast<float>( base_col.g ), t ) );
			const auto b = static_cast<std::uint8_t>( std::lerp( static_cast<float>( low_b ), static_cast<float>( base_col.b ), t ) );
			vel_col = xdraw::color{ r, g, b, 255 };
		}

		const auto lavender_col = rendering::hud_accent( );

		draw_list.text( pos_x, pos_y, speed_text, vel_col, xdraw::text_style::outlined );
		if ( has_jump )
		{
			draw_list.text( pos_x + sw, pos_y, jump_text, lavender_col, xdraw::text_style::outlined );
		}
		xdraw::pop_font( );
	}

	void widgets::velocity_graph( xdraw::draw_list& draw_list )
	{
		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto local = systems::g_local.get( );
		if ( ( !local.is_alive || !local.pawn ) && !rendering::g_menu.is_open( ) )
			return;

		constexpr std::size_t max_samples = 60;
		static std::vector<float> s_history{};

		if ( local.is_alive && local.pawn )
		{
			const auto vel_vec = memory::read<math::vector3>( local.pawn + SCHEMA( "C_BaseEntity", "m_vecAbsVelocity"_hash ) );
			const float speed_2d = vel_vec.length_2d( );
			s_history.push_back( speed_2d );
			if ( s_history.size( ) > max_samples )
			{
				s_history.erase( s_history.begin( ) );
			}
		}
		else if ( rendering::g_menu.is_open( ) && s_history.size( ) < max_samples )
		{
			for ( std::size_t i = s_history.size( ); i < max_samples; ++i )
			{
				s_history.push_back( 250.0f + 45.0f * std::sinf( static_cast<float>( i ) * 0.2f ) );
			}
		}

		if ( s_history.size( ) < 2 )
			return;

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.velocity_graph_scale.value >= 0.5f && pos.velocity_graph_scale.value <= 3.0f ) ? pos.velocity_graph_scale.value : 1.0f;
		const float graph_w = std::round( 280.0f * scale );
		const float graph_h = std::round( 60.0f * scale );

		const float def_x = ( screen_w - graph_w ) * 0.5f;
		const float def_y = screen_h - graph_h - 170.0f - settings::g_misc.m_indicators.offset_y.value;
		detail::handle_hud_drag( "velocity_graph", pos.velocity_graph_x, pos.velocity_graph_y, pos.velocity_graph_scale, graph_w, graph_h, def_x, def_y, draw_list );

		const float pos_x = pos.velocity_graph_x.value;
		const float pos_y = pos.velocity_graph_y.value;

		float max_vel = 350.0f;
		for ( float v : s_history )
		{
			if ( v > max_vel ) max_vel = v;
		}

		const auto base_col = settings::g_misc.m_indicators.velocity_graph_color.value;
		const float inv_samples = 1.0f / static_cast<float>( max_samples - 1 );

		std::vector<float> points;
		points.reserve( s_history.size( ) * 2 );

		for ( std::size_t i = 0; i < s_history.size( ); ++i )
		{
			const float x = pos_x + ( graph_w * static_cast<float>( i ) ) * inv_samples;
			const float y = ( pos_y + graph_h ) - ( graph_h * s_history[ i ] / max_vel );
			points.push_back( x );
			points.push_back( y );
		}

		if ( points.size( ) >= 4 )
		{
			draw_list.polyline( points, base_col, false, 1.5f );
			xdraw::get_glow( ).polyline( points, base_col.alpha( 130 ), false, 3.0f );
		}
	}

	static std::vector<widgets::event_log_entry> s_event_logs{};
	static std::mutex s_event_logs_mtx{};

	void widgets::add_event_log( const std::string& prefix, const std::string& highlight, bool is_hit )
	{
		std::lock_guard lock( s_event_logs_mtx );
		event_log_entry entry{};
		entry.prefix = prefix;
		entry.highlight = highlight;
		entry.is_hit = is_hit;
		entry.time = static_cast<float>( GetTickCount64( ) ) / 1000.0f;
		entry.alpha = 0.0f;
		entry.y_offset = -10.0f;
		s_event_logs.push_back( entry );
		if ( s_event_logs.size( ) > 8 )
			s_event_logs.erase( s_event_logs.begin( ) );
	}

	void widgets::event_logs( xdraw::draw_list& draw_list )
	{
		std::lock_guard lock( s_event_logs_mtx );
		const auto cur_time = static_cast<float>( GetTickCount64( ) ) / 1000.0f;
		const auto dt = xdraw::delta_time( );
		const auto& s = xui::ctx( ).style;

		if ( s_event_logs.empty( ) )
		{
			if ( rendering::g_menu.is_open( ) )
			{
				event_log_entry preview{};
				preview.prefix = "hit enemy in head for ";
				preview.highlight = "100";
				preview.is_hit = true;
				preview.time = cur_time;
				preview.alpha = 1.0f;
				preview.y_offset = 0.0f;
				s_event_logs.push_back( preview );
			}
			else
			{
				return;
			}
		}

		static auto hit_icon_w = 0, hit_icon_h = 0;
		static const auto hit_icon = xdraw::load_svg( R"(<svg width="14" height="14" viewBox="14 14 14 14" fill="none" xmlns="http://www.w3.org/2000/svg"><path d="M21 14C17.1342 14 14 17.1342 14 21C14 24.8657 17.1342 28 21 28C24.8657 28 28 24.8657 28 21C28 17.1342 24.8657 14 21 14ZM24.9124 19.6624L20.5024 24.0724C20.3927 24.1821 20.2446 24.2433 20.09 24.2433C19.9354 24.2433 19.7867 24.1821 19.6776 24.0724L17.6633 22.0582C17.4352 21.8301 17.4352 21.4614 17.6633 21.2333C17.8914 21.0052 18.2601 21.0052 18.4882 21.2333L20.09 22.8352L24.0876 18.8376C24.3157 18.6095 24.6843 18.6095 24.9124 18.8376C25.1405 19.0657 25.1405 19.4343 24.9124 19.6624Z" fill="#FFFFFF"/></svg>)", 3.0f, &hit_icon_w, &hit_icon_h );

		static auto miss_icon_w = 0, miss_icon_h = 0;
		static const auto miss_icon = xdraw::load_svg( R"(<svg width="14" height="14" viewBox="13 13 14 14" fill="none" xmlns="http://www.w3.org/2000/svg"><path d="M20 13C16.1343 13 13 16.1343 13 20C13 23.8657 16.1343 27 20 27C23.8657 27 27 23.8657 27 20C27 16.1343 23.8657 13 20 13ZM20.8248 20C20.8248 20 22.6559 21.8311 22.7458 21.9209C22.9738 22.149 22.9738 22.5183 22.7458 22.7458C22.5177 22.9738 22.1484 22.9738 21.9209 22.7458C21.8311 22.6565 20 20.8248 20 20.8248C20 20.8248 18.1689 22.6559 18.0791 22.7458C17.851 22.9738 17.4818 22.9738 17.2543 22.7458C17.0262 22.5177 17.0262 22.1484 17.2543 21.9209C17.3435 21.8311 19.1752 20 19.1752 20C19.1752 20 17.3441 18.1689 17.2543 18.0791C17.0262 17.851 17.0262 17.4818 17.2543 17.2543C17.4823 17.0262 17.8516 17.0262 18.0791 17.2543C18.1689 17.3435 20 19.1752 20 19.1752C20 19.1752 21.8311 17.3441 21.9209 17.2543C22.149 17.0262 22.5183 17.0262 22.7458 17.2543C22.9738 17.4823 22.9738 17.8516 22.7458 18.0791C22.6565 18.1689 20.8248 20 20.8248 20Z" fill="#FFFFFF"/></svg>)", 3.0f, &miss_icon_w, &miss_icon_h );

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.event_logs_scale.value >= 0.5f && pos.event_logs_scale.value <= 3.0f ) ? pos.event_logs_scale.value : 1.0f;
		const auto log_h = std::round( 28.0f * scale );
		const auto log_r = std::round( 10.0f * scale );
		const auto pad_x = std::round( 10.0f * scale );
		const auto spacing = std::round( 5.0f * scale );
		const auto icon_box_size = std::round( 14.0f * scale );

		auto* font = rendering::g_fonts.get_inter_bold( std::round( 14.0f * scale ) );
		xdraw::push_font( font );

		detail::handle_hud_drag( "event_logs", pos.event_logs_x, pos.event_logs_y, pos.event_logs_scale, 180.0f * scale, log_h, 15.0f, 15.0f, draw_list );

		const auto start_x = pos.event_logs_x.value;
		auto curr_y = pos.event_logs_y.value;

		const auto dark_bg      = xdraw::color{ 15, 16, 20, 160 };
		const auto border_col   = rendering::hud_accent( ).alpha( 40 );
		const auto lavender_col = rendering::hud_accent( );
		const auto white_col    = xdraw::color{ 255, 255, 255, 255 };

		for ( auto it = s_event_logs.begin( ); it != s_event_logs.end( ); )
		{
			const auto lifetime = cur_time - it->time;
			if ( lifetime > 4.5f )
			{
				it->alpha -= dt * 4.0f;
				if ( it->alpha <= 0.0f )
				{
					it = s_event_logs.erase( it );
					continue;
				}
			}
			else
			{
				it->alpha = std::min( 1.0f, it->alpha + dt * 6.0f );
				it->y_offset += ( 0.0f - it->y_offset ) * std::min( 1.0f, dt * 14.0f );
			}

			const auto alpha_u8 = static_cast<std::uint8_t>( it->alpha * 255.0f );
			const auto [pw, ph] = xdraw::measure_text( it->prefix.c_str( ) );
			const auto [hw, hh] = xdraw::measure_text( it->highlight.c_str( ) );

			const auto total_w = 10.0f + icon_box_size + 8.0f + pw + ( it->highlight.empty( ) ? 0.0f : 4.0f + hw ) + 12.0f;
			const auto y = curr_y + it->y_offset;

			draw_list.rect_filled_blurred( start_x, y, total_w, log_h, xdraw::corner_radius{ log_r }, xdraw::color{ 255, 255, 255, alpha_u8 } );
			draw_list.rect_filled( start_x, y, total_w, log_h, dark_bg.alpha( static_cast<std::uint8_t>( dark_bg.a * it->alpha ) ), xdraw::corner_radius{ log_r } );
			draw_list.rect( start_x, y, total_w, log_h, border_col.alpha( static_cast<std::uint8_t>( border_col.a * it->alpha ) ), xdraw::corner_radius{ log_r }, 1.0f );
			xdraw::get_glow( ).rect( start_x, y, total_w, log_h, border_col.alpha( static_cast<std::uint8_t>( 50.0f * it->alpha ) ), xdraw::corner_radius{ log_r }, 1.0f );

			const auto& ic = it->is_hit ? hit_icon : miss_icon;
			if ( ic )
			{
				draw_list.image( start_x + 10.0f, y + ( log_h - icon_box_size ) * 0.5f, icon_box_size, icon_box_size, ic.Get( ), lavender_col.alpha( alpha_u8 ) );
				xdraw::get_glow( ).image( start_x + 10.0f, y + ( log_h - icon_box_size ) * 0.5f, icon_box_size, icon_box_size, ic.Get( ), lavender_col.alpha( static_cast<std::uint8_t>( alpha_u8 * 0.85f ) ) );
			}

			auto tx = start_x + 10.0f + icon_box_size + 8.0f;
			draw_list.text( tx, y + ( log_h - ph ) * 0.5f, it->prefix.c_str( ), lavender_col.alpha( alpha_u8 ) );
			xdraw::get_glow( ).text( tx, y + ( log_h - ph ) * 0.5f, it->prefix.c_str( ), lavender_col.alpha( static_cast<std::uint8_t>( alpha_u8 * 0.6f ) ) );
			if ( !it->highlight.empty( ) )
			{
				tx += pw + 4.0f;
				draw_list.text( tx, y + ( log_h - hh ) * 0.5f, it->highlight.c_str( ), white_col.alpha( alpha_u8 ) );
			}

			curr_y += log_h + spacing;
			++it;
		}

		xdraw::pop_font( );
	}

	void widgets::bomb_hud( xdraw::draw_list& draw_list )
	{
		const auto local = systems::g_local.get( );
		if ( !local.is_valid( ) )
			return;

		bool is_preview = false;
		float time_remaining = 35.0f;
		float timer_length = 40.0f;
		int bomb_site = 0;

		const auto planted_c4_head = memory::read<std::uintptr_t>( addresses::globals::planted_c4 );
		const auto global_vars = memory::read<std::uintptr_t>( addresses::globals::global_vars );
		if ( !planted_c4_head || !global_vars )
		{
			if ( rendering::g_menu.is_open( ) )
				is_preview = true;
			else
				return;
		}

		std::uintptr_t planted_c4 = 0;
		if ( !is_preview )
		{
			for ( auto node = planted_c4_head; node; node = memory::safe_read<std::uintptr_t>( node + 0x1280 ).value_or( 0 ) )
			{
				if ( memory::safe_read<bool>( node + 0x1288 ).value_or( false ) )
				{
					planted_c4 = node;
					break;
				}
			}
			if ( !planted_c4 ) planted_c4 = planted_c4_head;

			const auto bomb_defused = memory::read<bool>( planted_c4 + SCHEMA( "C_PlantedC4", "m_bBombDefused"_hash ) );
			if ( bomb_defused )
			{
				if ( rendering::g_menu.is_open( ) )
					is_preview = true;
				else
					return;
			}

			if ( !is_preview )
			{
				const auto current_time = memory::read<float>( global_vars + 0x30 );
				const auto blow_time = memory::read<float>( planted_c4 + SCHEMA( "C_PlantedC4", "m_flC4Blow"_hash ) );
				time_remaining = blow_time - current_time;
				if ( time_remaining < -2.0f )
				{
					if ( rendering::g_menu.is_open( ) )
						is_preview = true;
					else
						return;
				}

				bomb_site = memory::read<int>( planted_c4 + SCHEMA( "C_PlantedC4", "m_nBombSite"_hash ) );
				timer_length = memory::read<float>( planted_c4 + SCHEMA( "C_PlantedC4", "m_flTimerLength"_hash ) );
			}
		}

		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.bomb_hud_scale.value >= 0.5f && pos.bomb_hud_scale.value <= 3.0f ) ? pos.bomb_hud_scale.value : 1.0f;
		const auto bomb_w = std::round( 140.0f * scale );
		const auto bomb_h = std::round( 51.0f * scale );
		const auto bomb_r = std::round( 17.0f * scale );

		const auto dark_bg      = xdraw::color{ 15, 16, 20, 160 };
		const auto border_col   = rendering::hud_accent( ).alpha( 40 );
		const auto lavender_col = rendering::hud_accent( );
		const auto white_col    = xdraw::color{ 255, 255, 255, 255 };

		detail::handle_hud_drag( "bomb_hud", pos.bomb_hud_x, pos.bomb_hud_y, pos.bomb_hud_scale, bomb_w, bomb_h, 15.0f, 20.0f, draw_list );

		const auto x = pos.bomb_hud_x.value;
		const auto y = pos.bomb_hud_y.value;

		draw_list.rect_filled_blurred( x, y, bomb_w, bomb_h, xdraw::corner_radius{ bomb_r } );
		draw_list.rect_filled( x, y, bomb_w, bomb_h, dark_bg, xdraw::corner_radius{ bomb_r } );
		draw_list.rect( x, y, bomb_w, bomb_h, border_col, xdraw::corner_radius{ bomb_r }, 1.0f );
		xdraw::get_glow( ).rect( x, y, bomb_w, bomb_h, border_col.alpha( 75 ), xdraw::corner_radius{ bomb_r }, 1.5f );

		static auto c4_icon_w = 0, c4_icon_h = 0;
		static const auto c4_icon = xdraw::load_svg( R"(<svg width="21" height="28" viewBox="12.97 12.97 21.03 28.14" fill="none" xmlns="http://www.w3.org/2000/svg"><path fill-rule="evenodd" clip-rule="evenodd" d="M18.2215 15.4901L18.1697 15.9397H17.3104L16.8548 14.9507C16.8483 14.9438 16.841 14.9359 16.8331 14.9272C16.7157 14.7992 16.4427 14.5012 15.8609 14.5012C15.2853 14.5012 15.0665 14.6422 14.7987 14.8148L14.7738 14.8309C14.4943 15.0107 14.3539 15.3091 14.3389 15.64C14.3152 16.1671 14.3823 16.7292 14.4151 17.0047L14.4238 17.0784H13.345C13.2415 17.5179 13.0282 18.5468 13.0034 19.1462C12.9785 19.7455 13.0966 20.9742 13.1587 21.5136H13.345V26.5481H15.1155V28.7656L14.5874 29.2752C14.5538 29.3264 14.4848 29.3986 14.403 29.4843C14.1821 29.7153 13.8678 30.0441 13.9041 30.3239C13.9445 30.6356 14.0917 31.0949 14.1984 31.4277C14.2559 31.6069 14.3016 31.7496 14.3125 31.8125C14.3236 31.877 14.4715 32.0522 14.6463 32.2593C14.809 32.4519 14.9949 32.6723 15.1155 32.8564V35.7481L14.898 38.8946C14.8256 39.3142 14.7241 40.2013 14.898 40.393C15.072 40.5848 15.6952 40.6327 15.9851 40.6327C17.3828 40.8026 20.2093 41.1063 20.3335 40.9624C20.4578 40.8186 20.6752 40.5229 20.7684 40.393C20.8098 40.473 20.9299 40.6327 21.079 40.6327H26.2971L26.6077 40.1832C26.6905 40.4429 26.9928 40.9624 27.5395 40.9624H31.6705C31.9397 40.9624 32.4718 40.7766 32.4469 40.0334C32.4238 39.3376 32.435 36.538 32.4449 34.9707C32.7683 34.8313 33.4905 34.2319 33.6583 34.0699C33.8447 33.8901 34 33.3823 34 33.111C34 32.7533 33.8691 32.421 33.7755 32.1834L33.7515 32.1221C33.7387 32.089 33.7228 32.0447 33.7038 31.9916C33.6037 31.712 33.417 31.1901 33.1303 30.8034C33.0088 30.6395 32.8304 30.4599 32.6644 30.3068V25.9187V25.7689V22.6524V21.9631L32.8818 16.4191C32.8197 16.2793 32.5215 15.9876 31.8258 15.9397C31.7868 15.937 31.7429 15.9345 31.695 15.9323C31.6511 15.8843 31.5726 15.8231 31.4792 15.7583L31.1114 14.741C31.0286 14.5611 30.7511 14.0937 30.6766 14.0217C30.6672 14.0127 30.655 14.0007 30.6405 13.9863C30.51 13.8572 30.1888 13.5392 29.9933 13.5123C29.8276 13.4894 29.4963 13.4823 29.3099 13.5123C29.1235 13.5422 28.844 13.9019 28.7819 14.0217C28.7748 14.0354 28.7658 14.0524 28.7554 14.0719C28.6929 14.1897 28.5822 14.3984 28.5645 14.5012L28.5304 14.7231C28.4483 14.7023 28.3853 14.6877 28.347 14.681C28.2903 14.6711 28.1957 14.6561 28.0744 14.6382C27.815 14.3534 27.5048 14.0469 27.0736 13.6921C26.7642 13.4375 26.4835 13.3924 26.0797 13.3924C25.6758 13.3924 25.4896 13.4823 25.2721 13.782C25.1496 13.9508 25.071 14.1195 25.012 14.2866C24.325 14.1185 23.3866 13.7646 22.7961 13.542C22.6726 13.4954 22.5643 13.4546 22.4767 13.4224C21.8244 13.1827 21.11 12.9729 20.551 13.0029C19.9918 13.0328 19.4283 13.3165 19.1532 13.4823C18.9047 13.6322 18.6356 14.1116 18.5321 14.3814L18.3768 14.8908L18.2836 15.2804L18.2215 15.4901ZM32.6311 31.294L32.4646 34.346C32.5749 34.3543 32.6895 34.349 32.7576 34.3096L32.7806 34.2964C32.9519 34.1983 33.3535 33.9682 33.534 33.4705C33.7236 32.9482 33.6299 32.6307 33.5617 32.3991C33.5516 32.365 33.5421 32.3326 33.534 32.3018C33.4889 32.1274 33.0682 31.6125 32.9129 31.4627C32.8571 31.4089 32.7491 31.349 32.6311 31.294ZM15.1155 32.0761V30.3126C14.9252 30.4686 14.5392 30.7909 14.4632 31.1331C14.4121 31.363 14.7031 31.653 14.9248 31.8738C15.003 31.9518 15.0726 32.0211 15.1155 32.0761ZM30.4902 14.5012C30.5849 14.6536 30.7439 15.0462 30.8774 15.3953C30.4184 15.2581 29.6619 15.0353 29.0878 14.8741C29.0898 14.733 29.1037 14.6051 29.1546 14.4413C29.1814 14.3552 29.3099 14.1116 29.372 14.0217C29.4341 13.9318 29.7758 13.9019 29.9001 13.9318C29.9995 13.9558 30.3038 14.2015 30.4902 14.5012ZM29.2167 15.7299V15.9204C29.7874 15.9142 30.4027 15.9108 30.9131 15.9151C30.7942 15.8405 30.6267 15.7484 30.4591 15.6999C30.3565 15.6702 30.2615 15.6425 30.1717 15.6162C29.7933 15.5056 29.5045 15.4212 29.1052 15.3264L29.2167 15.7299ZM24.8756 14.7588C23.7238 14.5321 22.2282 13.9019 22.2282 13.9019C21.814 13.762 20.961 13.4823 20.6131 13.4823C20.1782 13.4823 19.2393 13.8419 19.029 14.5012C18.8302 15.1245 18.8634 15.3603 18.9047 15.4002L18.8426 15.6999L18.82 15.9397H20.7684C21.0762 15.9397 21.2284 16.3753 21.269 16.4914C21.2753 16.5095 21.28 16.5196 21.28 16.5196C21.28 16.5196 21.2784 16.5 21.2711 16.4552L21.2653 16.4191C21.2156 16.1075 21.4931 15.9696 21.6381 15.9397H24.5422L24.6198 15.4901L24.7441 15.1605C24.7999 15.029 24.839 14.8948 24.8756 14.7588ZM25.21 15.9397V15.8198L25.3653 15.1605C25.3653 15.1605 25.3954 15.0295 25.4447 14.8428C25.715 14.8718 25.9686 14.886 26.2269 14.9004C26.6013 14.9212 26.9857 14.9427 27.4463 15.0107C27.5386 15.0243 27.6245 15.0372 27.7058 15.0499L28.5563 15.929C28.3259 15.9325 28.1169 15.9362 27.9432 15.9397C27.6741 16.0395 27.1171 16.3053 27.0425 16.569C27.0039 16.7056 26.96 16.6209 26.8842 16.4749C26.777 16.2686 26.6063 15.9397 26.2971 15.9397H25.21ZM27.1922 14.519C26.6144 14.4475 25.9726 14.3814 25.6137 14.3814C25.6016 14.3814 25.5892 14.3811 25.5764 14.3807C25.5983 14.3104 25.6212 14.2399 25.6448 14.1716C25.7066 13.9925 25.8933 13.8719 26.1418 13.8719C26.3541 13.8719 26.6802 14.0617 26.8561 14.1716L27.1922 14.519ZM16.6063 15.61L16.7528 15.9397H15.8298C15.6849 15.9397 15.395 16.0355 15.395 16.4191V17.0784H14.8873C14.8572 16.9041 14.7738 16.3816 14.7738 15.9397C14.7738 15.7261 14.867 15.4002 14.867 15.4002C14.9602 15.2304 15.2521 14.8908 15.6745 14.8908C16.097 14.8908 16.3475 15.0906 16.42 15.1905L16.6063 15.61ZM19.3397 18.5648C19.3397 18.3232 19.5355 18.1273 19.7772 18.1273H29.8353C30.0769 18.1273 30.2728 18.3232 30.2728 18.5648V20.9862C30.2728 21.2279 30.0769 21.4237 29.8353 21.4237H19.7772C19.5355 21.4237 19.3397 21.2279 19.3397 20.9862V18.5648ZM20.1499 26.9377C19.9083 26.9377 19.7124 27.1336 19.7124 27.3752V35.4304C19.7124 35.6721 19.9083 35.8679 20.1499 35.8679H27.2263C27.4679 35.8679 27.6638 35.6721 27.6638 35.4304V27.3752C27.6638 27.1336 27.4679 26.9377 27.2263 26.9377H20.1499ZM20.9548 27.9566H22.1971V29.0953H20.9548V27.9566ZM24.3093 27.9566H23.0669V29.0953H24.3093V27.9566ZM25.3032 27.9566H26.5456V29.0953H25.3032V27.9566ZM22.1971 29.9344H20.9548V31.0732H22.1971V29.9344ZM23.0669 29.9344H24.3093V31.0732H23.0669V29.9344ZM26.5456 29.9344H25.3032V31.0732H26.5456V29.9344ZM20.9548 31.8523H22.1971V32.9911H20.9548V31.8523ZM24.3093 31.8523H23.0669V32.9911H24.3093V31.8523ZM25.3032 31.8523H26.5456V32.9911H25.3032V31.8523ZM22.1971 33.8301H20.9548V34.969H22.1971V33.8301ZM23.0669 33.8301H24.3093V34.969H23.0669V33.8301ZM26.5456 33.8301H25.3032V34.969H26.5456V33.8301Z" fill="#FFFFFF"/></svg>)", 3.0f, &c4_icon_w, &c4_icon_h );

		const float icon_w = std::round( 21.0f * scale );
		const float icon_h = std::round( 28.0f * scale );
		const float icon_x = x + std::round( 12.0f * scale );
		const float icon_y = y + ( bomb_h - icon_h ) * 0.5f;

		if ( c4_icon )
		{
			draw_list.image( icon_x, icon_y, icon_w, icon_h, c4_icon.Get( ), lavender_col );
			xdraw::get_glow( ).image( icon_x, icon_y, icon_w, icon_h, c4_icon.Get( ), lavender_col.alpha( 160 ) );
		}

		const auto site_str = bomb_site == 0 ? "Site: A" : "Site: B";
		const float text_x = x + std::round( 42.0f * scale );

		auto* font_site = rendering::g_fonts.get_inter_bold( std::round( 14.0f * scale ) );
		xdraw::push_font( font_site );
		const auto [site_tw, site_th] = xdraw::measure_text( site_str );
		draw_list.text( text_x, y + std::round( 8.0f * scale ), site_str, white_col );
		xdraw::pop_font( );

		float calculated_damage = 0.0f;
		if ( !is_preview && local.pawn && planted_c4 )
		{
			const auto local_scene = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
			const auto bomb_scene = memory::read<std::uintptr_t>( planted_c4 + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
			if ( local_scene && bomb_scene )
			{
				const auto local_pos = memory::read<math::vector3>( local_scene + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
				const auto bomb_pos = memory::read<math::vector3>( bomb_scene + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
				const float distance = ( local_pos - bomb_pos ).length( );

				constexpr float base_damage = 500.0f;
				constexpr float radius = 1750.0f;
				if ( distance < radius )
				{
					const float d = ( distance - 75.68f ) / radius;
					float raw_damage = base_damage * std::exp( -d * d * 1.5f );
					if ( raw_damage < 0.0f ) raw_damage = 0.0f;

					const auto armor = memory::read<int>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_ArmorValue"_hash ) );
					if ( armor > 0 )
					{
						raw_damage *= 0.5f;
					}
					calculated_damage = raw_damage;
				}
			}
		}

		char sub_text[ 16 ]{};
		if ( is_preview )
		{
			std::snprintf( sub_text, sizeof( sub_text ), "-99" );
		}
		else if ( calculated_damage <= 0.0f )
		{
			std::snprintf( sub_text, sizeof( sub_text ), "-0" );
		}
		else
		{
			std::snprintf( sub_text, sizeof( sub_text ), "-%.0f", calculated_damage );
		}

		auto* font_sub = rendering::g_fonts.get_inter_bold( std::round( 12.0f * scale ) );
		xdraw::push_font( font_sub );
		const auto [sub_tw, sub_th] = xdraw::measure_text( sub_text );
		const float sub_y = y + bomb_h - std::round( 10.0f * scale ) - sub_th;
		draw_list.text( text_x, sub_y, sub_text, lavender_col );
		xdraw::get_glow( ).text( text_x, sub_y, sub_text, lavender_col.alpha( 160 ) );
		xdraw::pop_font( );

		const float circle_rad = std::round( 16.0f * scale );
		const float circle_cx = x + bomb_w - circle_rad - std::round( 10.0f * scale );
		const float circle_cy = y + bomb_h * 0.5f;

		draw_list.circle( circle_cx, circle_cy, circle_rad, rendering::hud_accent( ).alpha( 45 ), std::max( 1.0f, 1.5f * scale ) );

		const float progress = std::clamp( time_remaining / std::max( 1.0f, timer_length ), 0.0f, 1.0f );
		std::vector<float> arc_pts;
		constexpr int segs = 32;
		const float start_angle = -1.5707963f;
		const float sweep = 6.2831853f * progress;
		for ( int i = 0; i <= segs; ++i )
		{
			const float theta = start_angle + sweep * ( static_cast<float>( i ) / static_cast<float>( segs ) );
			arc_pts.push_back( circle_cx + std::cos( theta ) * circle_rad );
			arc_pts.push_back( circle_cy + std::sin( theta ) * circle_rad );
		}
		if ( arc_pts.size( ) >= 4 )
		{
			draw_list.polyline( arc_pts, lavender_col, false, std::max( 1.5f, 2.0f * scale ) );
			xdraw::get_glow( ).polyline( arc_pts, lavender_col.alpha( 150 ), false, std::max( 2.5f, 3.5f * scale ) );
		}

		char timer_str[ 16 ]{};
		std::snprintf( timer_str, sizeof( timer_str ), "%02d:%02d",
			static_cast<int>( std::max( 0.0f, time_remaining ) ) / 60,
			static_cast<int>( std::max( 0.0f, time_remaining ) ) % 60 );

		auto* font_timer = rendering::g_fonts.get_inter_bold( std::round( 11.0f * scale ) );
		xdraw::push_font( font_timer );
		const auto [ttw, tth] = xdraw::measure_text( timer_str );
		draw_list.text( circle_cx - ttw * 0.5f, circle_cy - tth * 0.5f, timer_str, lavender_col );
		xdraw::get_glow( ).text( circle_cx - ttw * 0.5f, circle_cy - tth * 0.5f, timer_str, lavender_col.alpha( 180 ) );
		xdraw::pop_font( );
	}

	void widgets::spectators( xdraw::draw_list& draw_list )
	{
		const auto local = systems::g_local.get( );
		if ( !local.is_valid( ) || !local.view_controller( ) )
			return;

		const auto [screen_w, screen_h] = xdraw::viewport_size( );

		struct spectator_item
		{
			std::string name;
			std::uint64_t steam_id;
		};
		std::vector<spectator_item> spectator_list{};

		for ( const auto& player : systems::g_entities.get_by_type( systems::entities::type::player ) )
		{
			if ( player.ptr == local.view_controller( ) || player.ptr == local.controller )
				continue;

			if ( memory::read<bool>( player.ptr + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ) )
				continue;

			const auto obs_pawn_handle = memory::read<std::uint32_t>( player.ptr + SCHEMA( "CCSPlayerController", "m_hObserverPawn"_hash ) );
			if ( !obs_pawn_handle || obs_pawn_handle == 0xffffffff )
				continue;

			const auto obs_pawn = systems::g_entities.lookup( obs_pawn_handle );
			if ( !obs_pawn ) continue;

			const auto obs_services = memory::safe_read<std::uintptr_t>( obs_pawn + SCHEMA( "C_BasePlayerPawn", "m_pObserverServices"_hash ) ).value_or( 0 );
			if ( !obs_services || ( obs_services >> 48 ) != 0 ) continue;

			const auto target_handle = memory::safe_read<std::uint32_t>( obs_services + SCHEMA( "CPlayer_ObserverServices", "m_hObserverTarget"_hash ) ).value_or( 0 );
			if ( target_handle && systems::g_entities.lookup( target_handle ) == local.view_pawn( ) )
			{
				std::string spec_name{};
				const auto name_ptr = memory::safe_read<std::uintptr_t>( player.ptr + SCHEMA( "CCSPlayerController", "m_sSanitizedPlayerName"_hash ) ).value_or( 0 );
				if ( name_ptr && memory::is_valid_address( name_ptr ) )
				{
					spec_name = memory::read_string( name_ptr, 64 );
				}
				if ( spec_name.empty( ) )
					spec_name = "spectator";

				const auto steam_id = memory::read<std::uint64_t>( player.ptr + SCHEMA( "CBasePlayerController", "m_steamID"_hash ) );
				spectator_list.push_back( { spec_name, steam_id } );
			}
		}

		if ( spectator_list.empty( ) )
		{
			if ( rendering::g_menu.is_open( ) )
			{
				spectator_list.push_back( { "spectator", 0 } );
			}
			else
			{
				return;
			}
		}

		constexpr auto margin_x{ 15.0f };
		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.spectators_scale.value >= 0.5f && pos.spectators_scale.value <= 3.0f ) ? pos.spectators_scale.value : 1.0f;
		const auto row_h = std::round( 29.0f * scale );
		const auto spacing = std::round( 6.0f * scale );
		const auto r = std::round( 13.0f * scale );
		const auto avatar_badge_w = std::round( 33.0f * scale );
		const auto avatar_size = std::round( 22.0f * scale );

		auto* font = rendering::g_fonts.get_inter_bold( std::round( 15.0f * scale ) );
		xdraw::push_font( font );

		const auto dark_bg      = xdraw::color{ 15, 16, 20, 160 };
		const auto border_col   = rendering::hud_accent( ).alpha( 40 );
		const auto badge_bg     = xdraw::color{ 25, 27, 36, 180 };
		const auto lavender_col = rendering::hud_accent( );

		float max_row_w = 140.0f * scale;
		for ( const auto& spec : spectator_list )
		{
			const auto [nw, nh] = xdraw::measure_text( spec.name.c_str( ) );
			const auto row_w = avatar_badge_w + std::round( 10.0f * scale ) + nw + std::round( 14.0f * scale );
			if ( row_w > max_row_w ) max_row_w = row_w;
		}

		const auto total_height = static_cast<float>( spectator_list.size( ) ) * ( row_h + spacing );
		const auto def_x = static_cast<float>( screen_w ) - max_row_w - margin_x;
		const auto def_y = ( static_cast<float>( screen_h ) * 0.5f ) - ( total_height * 0.5f );

		detail::handle_hud_drag( "spectators", pos.spectators_x, pos.spectators_y, pos.spectators_scale, max_row_w, total_height, def_x, def_y, draw_list );

		const auto rx = pos.spectators_x.value;
		auto cur_y = pos.spectators_y.value;

		for ( const auto& spec : spectator_list )
		{
			const auto [nw, nh] = xdraw::measure_text( spec.name.c_str( ) );
			const auto row_w = avatar_badge_w + std::round( 10.0f * scale ) + nw + std::round( 14.0f * scale );

			draw_list.rect_filled_blurred( rx, cur_y, row_w, row_h, xdraw::corner_radius{ r } );
			draw_list.rect_filled( rx, cur_y, row_w, row_h, dark_bg, xdraw::corner_radius{ r } );
			draw_list.rect( rx, cur_y, row_w, row_h, border_col, xdraw::corner_radius{ r }, 1.0f );
			xdraw::get_glow( ).rect( rx, cur_y, row_w, row_h, border_col.alpha( 50 ), xdraw::corner_radius{ r }, 1.0f );

			draw_list.rect_filled( rx, cur_y, avatar_badge_w, row_h, badge_bg, xdraw::corner_radius{ r } );

			const float badge_cx = rx + avatar_badge_w * 0.5f;
			const float badge_cy = cur_y + row_h * 0.5f;
			const float av_r = avatar_size * 0.5f;
			const float av_x = badge_cx - av_r;
			const float av_y = badge_cy - av_r;

			const auto avatar_srv = detail::g_avatar_cache.get( spec.steam_id );
			if ( avatar_srv )
			{
				draw_list.image( av_x, av_y, avatar_size, avatar_size, avatar_srv, xdraw::corner_radius{ av_r } );
			}
			else
			{
				draw_list.circle_filled( badge_cx, badge_cy, av_r, xdraw::color{ 45, 48, 60, 255 } );
			}
			draw_list.circle( badge_cx, badge_cy, av_r, lavender_col, 0.7f );
			xdraw::get_glow( ).circle( badge_cx, badge_cy, av_r, lavender_col.alpha( 140 ), 1.5f );

			draw_list.text( rx + avatar_badge_w + std::round( 10.0f * scale ), cur_y + ( row_h - nh ) * 0.5f, spec.name.c_str( ), lavender_col );
			xdraw::get_glow( ).text( rx + avatar_badge_w + std::round( 10.0f * scale ), cur_y + ( row_h - nh ) * 0.5f, spec.name.c_str( ), lavender_col.alpha( 150 ) );

			cur_y += row_h + spacing;
		}

		xdraw::pop_font( );
	}

	void widgets::movement_indicators( xdraw::draw_list& draw_list )
	{
		const auto [screen_w, screen_h] = xdraw::viewport_size( );
		const auto local = systems::g_local.get( );

		struct indicator_def
		{
			const char* tag;
			bool enabled;
			bool active;
			bool approaching;
		};

		const indicator_def defs[] = {
			{ "jb", settings::g_movement.jumpbug.value, features::movement::g_jumpbug.active_this_tick( ), features::movement::g_jumpbug.preparing( ) },
			{ "mj", settings::g_movement.mini_jump.value, features::movement::g_jump_styles.mini_jump_active( ), false },
			{ "lj", settings::g_movement.long_jump.value, features::movement::g_jump_styles.long_jump_active( ), false },
			{ "ch", settings::g_movement.crouch_hop.value, features::movement::g_jump_styles.crouch_hop_active( ), false },
			{ "eb", settings::g_movement.edgebug.value, features::movement::g_edgebug.active_this_tick( ), features::movement::g_edgebug.approaching( ) },
			{ "ej", settings::g_movement.edgejump.value, features::movement::g_edgejump.active_this_tick( ), features::movement::g_edgejump.approaching( ) },
			{ "lej", settings::g_movement.ladder_edgejump.value, features::movement::g_ladder_edgejump.active_this_tick( ), false },
			{ "es", settings::g_movement.edgestop.value, features::movement::g_edgestop.active_this_tick( ), features::movement::g_edgestop.approaching( ) },
			{ "ps", settings::g_movement.m_pixelsurf.enabled.value, features::movement::g_pixelsurf.active_this_tick( ), features::movement::g_pixelsurf.surface_detected( ) },
			{ "tb", settings::g_movement.m_texturebug.enabled.value, features::movement::g_texturebug.active_this_tick( ), features::movement::g_texturebug.approaching( ) || features::movement::g_texturebug.surface_detected( ) },
			{ "fl", settings::g_movement.fastladder.value, features::movement::g_fastladder.active_this_tick( ), false },
			{ "sw", settings::g_movement.slowwalk.value, features::movement::g_slowwalk.active_this_tick( ), false },
		};

		struct indicator_state
		{
			float alpha{ 0.0f };
			float hit_timer{ 0.0f };
			float pred_timer{ 0.0f };
		};
		static std::array<indicator_state, std::size( defs )> states{};

		if ( !local.is_alive || !local.pawn )
		{
			for ( auto& st : states )
			{
				st.alpha = 0.0f;
				st.hit_timer = 0.0f;
				st.pred_timer = 0.0f;
			}
			return;
		}

		const auto dt = xdraw::delta_time( );

		struct render_item
		{
			const char* tag;
			xdraw::color col;
			float w;
			float h;
		};
		std::vector<render_item> items{};
		items.reserve( std::size( defs ) );

		auto* font = rendering::g_fonts.get_indicator_font( 22.0f );
		xdraw::push_font( font );

		float total_w = 0.0f;
		constexpr float spacing = 10.0f;

		for ( std::size_t i = 0; i < std::size( defs ); ++i )
		{
			const auto& def = defs[ i ];
			auto& st = states[ i ];

			if ( def.enabled && def.active )
			{
				st.hit_timer = 0.55f;
				st.pred_timer = 0.0f;
			}
			else if ( st.hit_timer > 0.0f )
			{
				st.hit_timer = std::max( 0.0f, st.hit_timer - dt );
			}

			if ( def.enabled && def.approaching )
			{
				st.pred_timer = 0.40f;
			}
			else if ( st.pred_timer > 0.0f )
			{
				st.pred_timer = std::max( 0.0f, st.pred_timer - dt );
			}

			const bool is_hit = ( st.hit_timer > 0.0f );
			const bool is_upcoming = ( st.pred_timer > 0.0f );

			float target_alpha = 0.0f;
			if ( is_hit )
			{
				target_alpha = ( st.hit_timer < 0.15f ) ? ( st.hit_timer / 0.15f ) : 1.0f;
			}
			else if ( is_upcoming )
			{
				target_alpha = ( st.pred_timer < 0.10f ) ? ( st.pred_timer / 0.10f ) : 1.0f;
			}

			if ( is_upcoming || is_hit )
			{
				st.alpha = std::max( st.alpha, target_alpha );
			}
			else
			{
				st.alpha = std::lerp( st.alpha, 0.0f, std::clamp( dt * 8.0f, 0.0f, 1.0f ) );
			}

			if ( st.alpha < 0.01f )
			{
				st.alpha = 0.0f;
				continue;
			}

			const auto alpha_u8 = static_cast<std::uint8_t>( std::clamp( st.alpha, 0.0f, 1.0f ) * 255.0f );

			const xdraw::color col = is_hit ? xdraw::color{ 28, 190, 84, alpha_u8 } : xdraw::color{ 255, 255, 255, alpha_u8 };

			const auto [w, h] = xdraw::measure_text( def.tag );
			items.push_back( { def.tag, col, w, h } );
			total_w += w;
		}

		if ( items.empty( ) )
		{
			xdraw::pop_font( );
			return;
		}

		total_w += static_cast< float >( items.size( ) - 1 ) * spacing;

		const float center_x = screen_w * 0.5f;
		const float base_y = screen_h * 0.5f + 42.0f - settings::g_misc.m_indicators.offset_y.value;

		float cur_x = center_x - total_w * 0.5f;
		for ( const auto& it : items )
		{
			draw_list.text( cur_x, base_y - it.h * 0.5f, it.tag, it.col, xdraw::text_style::outlined );
			cur_x += it.w + spacing;
		}
		xdraw::pop_font( );
	}

}
