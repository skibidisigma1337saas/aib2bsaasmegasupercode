#include <core/pch.hpp>
#include <core/settings.hpp>
#include <ui/render_mgr.hpp>
#include <game/windows_media.hpp>
#include <features/misc/audio_deck.hpp>

#include <mmsystem.h>

namespace features::misc {

	namespace detail {

		using mciSendStringW_t = MCIERROR( WINAPI* )( LPCWSTR, LPWSTR, UINT, HWND );

		static bool send_mci( const std::wstring& cmd, wchar_t* return_buf = nullptr, UINT return_len = 0 )
		{
			static const auto winmm = []( ) -> HMODULE {
				HMODULE mod = GetModuleHandleW( L"winmm.dll" );
				return mod ? mod : LoadLibraryW( L"winmm.dll" );
			}( );

			if ( !winmm )
			{
				return false;
			}

			static const auto fn = reinterpret_cast< mciSendStringW_t >( GetProcAddress( winmm, "mciSendStringW" ) );
			if ( !fn )
			{
				return false;
			}

			return fn( cmd.c_str( ), return_buf, return_len, nullptr ) == 0;
		}

		static std::wstring get_short_path( const std::wstring& path )
		{
			wchar_t short_path[ MAX_PATH * 2 ]{};
			const auto len = GetShortPathNameW( path.c_str( ), short_path, static_cast< DWORD >( std::size( short_path ) ) );
			if ( len > 0 && len < std::size( short_path ) )
			{
				return std::wstring( short_path, len );
			}
			return path;
		}

		static bool is_supported_audio_extension( const std::string& ext )
		{
			std::string lower = ext;
			std::ranges::transform( lower, lower.begin( ), []( unsigned char c ) { return std::tolower( c ); } );
			return lower == ".mp3" || lower == ".wav" || lower == ".wma" || lower == ".mid" || lower == ".midi";
		}

		static std::string format_time( float seconds )
		{
			if ( seconds < 0.0f ) seconds = 0.0f;
			const auto total_sec = static_cast< int >( seconds );
			const auto min = total_sec / 60;
			const auto sec = total_sec % 60;
			char buf[ 16 ]{};
			std::snprintf( buf, sizeof( buf ), "%d:%02d", min, sec );
			return std::string( buf );
		}

		static std::string truncate_text( const std::string& str, float max_w )
		{
			const auto [full_w, full_h] = xdraw::measure_text( str.c_str( ) );
			if ( full_w <= max_w || str.empty( ) ) return str;

			const auto [dots_w, dots_h] = xdraw::measure_text( "..." );
			if ( dots_w >= max_w ) return std::string( "..." );

			std::string cur = str;
			while ( !cur.empty( ) )
			{
				while ( !cur.empty( ) && ( static_cast< unsigned char >( cur.back( ) ) & 0xC0 ) == 0x80 )
					cur.pop_back( );
				if ( !cur.empty( ) ) cur.pop_back( );

				const auto [w, h] = xdraw::measure_text( cur.c_str( ) );
				if ( w + dots_w <= max_w )
					return cur + "...";
			}
			return std::string( "..." );
		}

	}

	void music_player::initialize( )
	{
		this->refresh_playlist( );
	}

	void music_player::shutdown( )
	{
		this->stop( );
	}

	void music_player::refresh_playlist( )
	{
		std::scoped_lock lock( this->m_mtx );

		this->m_playlist.clear( );

		const auto& cfg = settings::g_misc.m_music_player;
		std::string dir_str = cfg.music_directory.value;
		if ( dir_str.empty( ) )
		{
			wchar_t music_path[ MAX_PATH ]{};
			if ( SUCCEEDED( SHGetFolderPathW( nullptr, CSIDL_MYMUSIC, nullptr, SHGFP_TYPE_CURRENT, music_path ) ) )
			{
				dir_str = std::filesystem::path( music_path ).string( ) + "\\estra";
			}
		}

		std::error_code ec{};
		std::filesystem::path dir_path( dir_str );
		if ( !std::filesystem::exists( dir_path, ec ) )
		{
			std::filesystem::create_directories( dir_path, ec );
		}

		if ( !std::filesystem::exists( dir_path, ec ) )
		{
			return;
		}

		for ( const auto& entry : std::filesystem::directory_iterator( dir_path, ec ) )
		{
			if ( ec || !entry.is_regular_file( ) )
			{
				continue;
			}

			const auto ext = entry.path( ).extension( ).string( );
			if ( !detail::is_supported_audio_extension( ext ) )
			{
				continue;
			}

			track_info track{};
			track.file_name = entry.path( ).filename( ).string( );
			track.display_name = entry.path( ).stem( ).string( );
			track.full_path = entry.path( ).string( );
			this->m_playlist.push_back( std::move( track ) );
		}

		std::sort( this->m_playlist.begin( ), this->m_playlist.end( ), []( const track_info& a, const track_info& b ) {
			return a.display_name < b.display_name;
		} );
	}

	void music_player::play( int index )
	{
		std::scoped_lock lock( this->m_mtx );

		if ( index < 0 || index >= static_cast< int >( this->m_playlist.size( ) ) )
		{
			return;
		}

		detail::send_mci( L"close vmusic" );

		const auto& track = this->m_playlist[ static_cast< std::size_t >( index ) ];
		std::wstring wide_path( track.full_path.begin( ), track.full_path.end( ) );
		const auto safe_path = detail::get_short_path( wide_path );

		std::wstring open_cmd = L"open \"" + safe_path + L"\" type mpegvideo alias vmusic";
		if ( !detail::send_mci( open_cmd ) )
		{
			open_cmd = L"open \"" + safe_path + L"\" alias vmusic";
			detail::send_mci( open_cmd );
		}

		detail::send_mci( L"set vmusic time format milliseconds" );

		wchar_t len_buf[ 64 ]{};
		if ( detail::send_mci( L"status vmusic length", len_buf, static_cast< UINT >( std::size( len_buf ) ) ) )
		{
			this->m_duration = static_cast< float >( std::wcstod( len_buf, nullptr ) ) / 1000.0f;
		}
		else
		{
			this->m_duration = 0.0f;
		}

		this->set_volume( settings::g_misc.m_music_player.volume.value );

		detail::send_mci( L"play vmusic" );

		this->m_is_playing = true;
		this->m_is_paused = false;
		this->m_position = 0.0f;
		this->m_current_track = index;
	}

	void music_player::pause( )
	{
		std::scoped_lock lock( this->m_mtx );

		if ( this->m_is_playing && !this->m_is_paused )
		{
			detail::send_mci( L"pause vmusic" );
			this->m_is_paused = true;
		}
	}

	void music_player::resume( )
	{
		std::scoped_lock lock( this->m_mtx );

		if ( this->m_is_playing && this->m_is_paused )
		{
			detail::send_mci( L"resume vmusic" );
			this->m_is_paused = false;
		}
	}

	void music_player::toggle_play_pause( )
	{
		if ( !this->m_is_playing )
		{
			if ( !this->m_playlist.empty( ) )
			{
				const auto idx = ( this->m_current_track >= 0 && this->m_current_track < static_cast< int >( this->m_playlist.size( ) ) ) ? this->m_current_track : 0;
				this->play( idx );
			}
			return;
		}

		if ( this->m_is_paused )
		{
			this->resume( );
		}
		else
		{
			this->pause( );
		}
	}

	void music_player::stop( )
	{
		std::scoped_lock lock( this->m_mtx );

		detail::send_mci( L"stop vmusic" );
		detail::send_mci( L"close vmusic" );

		this->m_is_playing = false;
		this->m_is_paused = false;
		this->m_position = 0.0f;
	}

	void music_player::next_track( )
	{
		if ( this->m_playlist.empty( ) )
		{
			return;
		}

		const auto& cfg = settings::g_misc.m_music_player;
		int next_idx{ 0 };

		if ( cfg.shuffle.value && this->m_playlist.size( ) > 1 )
		{
			do {
				next_idx = std::rand( ) % static_cast< int >( this->m_playlist.size( ) );
			} while ( next_idx == this->m_current_track );
		}
		else
		{
			next_idx = ( this->m_current_track + 1 ) % static_cast< int >( this->m_playlist.size( ) );
		}

		this->play( next_idx );
	}

	void music_player::prev_track( )
	{
		if ( this->m_playlist.empty( ) )
		{
			return;
		}

		const auto count = static_cast< int >( this->m_playlist.size( ) );
		const auto prev_idx = ( this->m_current_track - 1 + count ) % count;
		this->play( prev_idx );
	}

	void music_player::seek( float seconds )
	{
		std::scoped_lock lock( this->m_mtx );

		if ( !this->m_is_playing )
		{
			return;
		}

		const auto ms = static_cast< int >( seconds * 1000.0f );
		std::wstring cmd = L"seek vmusic to " + std::to_wstring( ms );
		detail::send_mci( cmd );

		if ( !this->m_is_paused )
		{
			detail::send_mci( L"play vmusic" );
		}

		this->m_position = seconds;
	}

	void music_player::set_volume( float vol_0_to_100 )
	{
		const auto val = std::clamp( static_cast< int >( vol_0_to_100 * 10.0f ), 0, 1000 );
		std::wstring cmd = L"setaudio vmusic volume to " + std::to_wstring( val );
		detail::send_mci( cmd );
		this->m_last_volume = vol_0_to_100;
	}

	std::string music_player::current_track_name( ) const
	{
		std::scoped_lock lock( this->m_mtx );

		if ( this->m_current_track >= 0 && this->m_current_track < static_cast< int >( this->m_playlist.size( ) ) )
		{
			return this->m_playlist[ static_cast< std::size_t >( this->m_current_track ) ].display_name;
		}

		return "No track playing";
	}

	void music_player::update( )
	{
		systems::media::update( );

		const auto& cfg = settings::g_misc.m_music_player;
		if ( !cfg.enabled.value )
		{
			return;
		}

		auto check_hotkey = []( const xui::setting& s, bool& state, auto&& callback ) {
			if ( s.bind.key != 0 )
			{
				const bool is_down = ( GetAsyncKeyState( s.bind.key ) & 0x8000 ) != 0;
				if ( is_down && !state )
				{
					callback( );
				}
				state = is_down;
			}
		};

		check_hotkey( cfg.hotkey_play_pause, this->m_hotkey_play_down, [ ] { systems::media::toggle_play_pause( ); } );
		check_hotkey( cfg.hotkey_next, this->m_hotkey_next_down, [ ] { systems::media::next_track( ); } );
		check_hotkey( cfg.hotkey_prev, this->m_hotkey_prev_down, [ ] { systems::media::prev_track( ); } );
	}

	void music_player::on_render_hud( xdraw::draw_list&   )
	{
		const auto& cfg = settings::g_misc.m_music_player;
		const bool menu_open = rendering::g_menu.is_open( );

		if ( !cfg.enabled.value )
		{
			return;
		}

		const auto [vp_w, vp_h] = xdraw::viewport_size( );
		if ( vp_w <= 100 || vp_h <= 100 )
		{
			return;
		}

		const auto media = systems::media::get_current_media( );
		const bool has_media = media.valid && ( !media.title.empty( ) || !media.artist.empty( ) );

		auto& dl = xdraw::get( xdraw::layer::middle );
		auto& pos = settings::g_misc.m_hud_positions;
		const float scale = ( pos.music_player_scale.value >= 0.5f && pos.music_player_scale.value <= 3.0f ) ? pos.music_player_scale.value : 1.0f;

		std::string title = "";
		std::string artist = "";
		if ( has_media )
		{
			title = media.title;
			artist = media.artist;

			if ( artist.empty( ) )
			{
				const auto sep_pos = title.find( " - " );
				if ( sep_pos != std::string::npos )
				{
					artist = title.substr( sep_pos + 3 );
					title = title.substr( 0, sep_pos );
				}
			}

			if ( title.empty( ) )
			{
				title = media.album.empty( ) ? "music player" : media.album;
			}
		}
		else
		{
			title = "music player";
			artist = "no media playing";
		}

		auto* font_title_exp     = rendering::g_fonts.get_comfortaa_bold( std::round( 17.5f * scale ) );
		auto* font_artist_exp    = rendering::g_fonts.get_comfortaa_medium( std::round( 13.5f * scale ) );
		auto* font_lyrics_prev   = rendering::g_fonts.get_comfortaa_medium( std::round( 13.5f * scale ) );
		auto* font_lyrics_curr   = rendering::g_fonts.get_comfortaa_bold( std::round( 16.5f * scale ) );
		auto* font_lyrics_next   = rendering::g_fonts.get_comfortaa_medium( std::round( 13.5f * scale ) );
		auto* font_time_exp      = rendering::g_fonts.get_comfortaa_medium( std::round( 12.5f * scale ) );
		auto* font_compact_text  = rendering::g_fonts.get_comfortaa_bold( std::round( 13.5f * scale ) );

		static Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> s_cover_srv{ nullptr };
		static std::size_t s_last_thumb_size{ 0 };
		static std::string s_last_cover_title{ "" };

		if ( media.thumbnail_bytes.size( ) != s_last_thumb_size || title != s_last_cover_title )
		{
			s_last_thumb_size = media.thumbnail_bytes.size( );
			s_last_cover_title = title;
			if ( !media.thumbnail_bytes.empty( ) )
			{
				s_cover_srv = xdraw::load_texture( std::as_bytes( std::span( media.thumbnail_bytes ) ) );
			}
			else
			{
				s_cover_srv = nullptr;
			}
		}

		xdraw::push_font( font_compact_text );
		const auto [c_tw, c_th] = xdraw::measure_text( title.c_str( ) );
		xdraw::pop_font( );

		const int matrix_cols = 8;
		const int matrix_rows = 4;
		const float matrix_dot_r = 0.95f * scale;
		const float matrix_gap = 1.6f * scale;
		const float matrix_w = static_cast< float >( matrix_cols ) * ( matrix_dot_r * 2.0f ) + static_cast< float >( matrix_cols - 1 ) * matrix_gap;
		const float matrix_h = static_cast< float >( matrix_rows ) * ( matrix_dot_r * 2.0f ) + static_cast< float >( matrix_rows - 1 ) * matrix_gap;

		const float compact_h = std::round( 32.0f * scale );
		const float compact_cover_size = std::round( 22.0f * scale );
		const float compact_cover_r = std::round( 6.0f * scale );

		float compact_target_w = std::round( 6.0f * scale ) + compact_cover_size + std::round( 10.0f * scale ) + c_tw + std::round( 14.0f * scale ) + matrix_w + std::round( 12.0f * scale );
		compact_target_w = std::clamp( compact_target_w, 140.0f * scale, 480.0f * scale );

		const bool has_lyrics = !media.lyrics.empty( );
		const float expanded_w = std::round( 340.0f * scale );
		const float expanded_h = has_lyrics ? std::round( 184.0f * scale ) : std::round( 132.0f * scale );
		const float expanded_card_r = std::round( 20.0f * scale );
		const float expanded_cover_size = std::round( 48.0f * scale );
		const float expanded_cover_r = std::round( 10.0f * scale );

		const auto& input = xui::ctx( ).input;
		static bool s_user_expanded = false;
		static bool s_prev_rmb = false;
		const bool rmb_now = ( GetAsyncKeyState( VK_RBUTTON ) & 0x8000 ) != 0 || input.rmb_clicked || input.rmb_down;
		const bool rmb_pressed = ( rmb_now && !s_prev_rmb ) || input.rmb_clicked;
		s_prev_rmb = rmb_now;

		const bool should_expand = s_user_expanded;
		static float s_anim_expand = 0.0f;
		s_anim_expand = std::lerp( s_anim_expand, should_expand ? 1.0f : 0.0f, std::min( 14.0f * xdraw::delta_time( ), 1.0f ) );

		const float target_w = std::lerp( compact_target_w, expanded_w, s_anim_expand );
		const float target_h = std::lerp( compact_h, expanded_h, s_anim_expand );

		static float s_smoothed_w = 0.0f;
		static float s_smoothed_h = 0.0f;
		if ( s_smoothed_w <= 0.0f ) s_smoothed_w = target_w;
		if ( s_smoothed_h <= 0.0f ) s_smoothed_h = target_h;
		s_smoothed_w += ( target_w - s_smoothed_w ) * std::min( 14.0f * xdraw::delta_time( ), 1.0f );
		s_smoothed_h += ( target_h - s_smoothed_h ) * std::min( 14.0f * xdraw::delta_time( ), 1.0f );

		const float w = s_smoothed_w;
		const float h = s_smoothed_h;
		const float cr = std::lerp( compact_h * 0.5f, expanded_card_r, s_anim_expand );

		static bool s_converted_to_center = false;
		if ( !s_converted_to_center )
		{
			s_converted_to_center = true;
			if ( pos.music_player_x.value < 0.0f )
			{
				pos.music_player_x.value = static_cast< float >( vp_w ) * 0.5f;
			}
			else if ( pos.music_player_x.value > 0.0f && pos.music_player_x.value < static_cast< float >( vp_w ) * 0.5f )
			{

				if ( std::abs( ( pos.music_player_x.value + compact_target_w * 0.5f ) - static_cast< float >( vp_w ) * 0.5f ) < 50.0f )
				{
					pos.music_player_x.value = static_cast< float >( vp_w ) * 0.5f;
				}
			}
		}

		if ( pos.music_player_y.value < 0.0f )
		{
			pos.music_player_y.value = 50.0f;
		}

		const float center_x = pos.music_player_x.value;
		const float x = center_x - w * 0.5f;
		const float y = pos.music_player_y.value;

		static float s_smooth_pos = 0.0f;
		static std::string s_last_track_title = "";
		if ( title != s_last_track_title )
		{
			s_last_track_title = title;
			s_smooth_pos = media.position;
		}
		else if ( media.is_playing )
		{
			s_smooth_pos += xdraw::delta_time( );
			if ( media.position > 0.0f )
			{
				const float diff = std::abs( s_smooth_pos - media.position );
				if ( diff > 1.2f )
				{
					s_smooth_pos = media.position;
				}
				else
				{
					s_smooth_pos = std::lerp( s_smooth_pos, media.position, std::min( 2.5f * xdraw::delta_time( ), 0.15f ) );
				}
			}
		}
		else
		{
			s_smooth_pos = media.position;
		}

		if ( media.duration > 0.0f )
		{
			s_smooth_pos = std::clamp( s_smooth_pos, 0.0f, media.duration );
		}

		const float progress_frac = ( media.duration > 0.0f ) ? std::clamp( s_smooth_pos / media.duration, 0.0f, 1.0f ) : 0.0f;
		const float exp_pad_x = 18.0f * scale;
		const float exp_time_w = 34.0f * scale;
		const float exp_bar_x = x + exp_pad_x + exp_time_w + 10.0f * scale;
		const float exp_bar_w = w - ( ( exp_pad_x + exp_time_w + 10.0f * scale ) * 2.0f );
		const float exp_bar_y = y + ( has_lyrics ? ( 138.0f * scale ) : ( 78.0f * scale ) );
		const float exp_bar_h = 3.5f * scale;

		const float btn_row_y = y + ( has_lyrics ? ( 162.0f * scale ) : ( 106.0f * scale ) );

		const float play_btn_size = 28.0f * scale;
		const float prev_btn_size = 22.0f * scale;
		const float next_btn_size = 22.0f * scale;

		const auto play_rect = xui::rect{ center_x - play_btn_size * 0.5f, btn_row_y - play_btn_size * 0.5f, play_btn_size, play_btn_size };
		const auto prev_rect = xui::rect{ center_x - 52.0f * scale - prev_btn_size * 0.5f, btn_row_y - prev_btn_size * 0.5f, prev_btn_size, prev_btn_size };
		const auto next_rect = xui::rect{ center_x + 52.0f * scale - next_btn_size * 0.5f, btn_row_y - next_btn_size * 0.5f, next_btn_size, next_btn_size };
		const auto bar_hit_rect = xui::rect{ exp_bar_x - 4.0f, exp_bar_y - 8.0f * scale, exp_bar_w + 8.0f, exp_bar_h + 16.0f * scale };

		bool clicked_interactive = false;

		const auto cur_hud_rect = xui::rect{ x, y, w, h };
		const bool hud_hovered = input.in_rect( cur_hud_rect );

		if ( hud_hovered && rmb_pressed )
		{
			s_user_expanded = !s_user_expanded;
			clicked_interactive = true;
		}

		if ( s_user_expanded && s_anim_expand > 0.4f )
		{
			if ( input.in_rect( play_rect ) && input.mouse_clicked )
			{
				systems::media::toggle_play_pause( );
				clicked_interactive = true;
			}
			else if ( input.in_rect( prev_rect ) && input.mouse_clicked )
			{
				systems::media::prev_track( );
				clicked_interactive = true;
			}
			else if ( input.in_rect( next_rect ) && input.mouse_clicked )
			{
				systems::media::next_track( );
				clicked_interactive = true;
			}
			else if ( input.in_rect( bar_hit_rect ) && input.mouse_down )
			{
				if ( media.duration > 0.0f && exp_bar_w > 0.0f )
				{
					const float frac = std::clamp( ( input.mouse_x - exp_bar_x ) / exp_bar_w, 0.0f, 1.0f );
					systems::media::seek( frac * media.duration );
					s_smooth_pos = frac * media.duration;
				}
				clicked_interactive = true;
			}
		}

		struct drag_info_t
		{
			bool dragging{ false };
			float offset_x{ 0.0f };
			float offset_y{ 0.0f };
		};
		static drag_info_t s_drag{};

		if ( menu_open || s_user_expanded )
		{
			if ( hud_hovered && input.scroll_delta != 0.0f )
			{
				pos.music_player_scale.value = std::clamp( pos.music_player_scale.value + input.scroll_delta * 0.05f, 0.6f, 2.5f );
			}

			if ( ( input.mouse_clicked || ( input.mouse_down && !s_drag.dragging ) ) && hud_hovered && !clicked_interactive )
			{
				s_drag.dragging = true;
				s_drag.offset_x = input.mouse_x - pos.music_player_x.value;
				s_drag.offset_y = input.mouse_y - pos.music_player_y.value;
			}

			if ( s_drag.dragging )
			{
				rendering::g_hud_grid.is_dragging = true;
				if ( input.mouse_down )
				{
					float cur_cx = input.mouse_x - s_drag.offset_x;
					float cur_y  = input.mouse_y - s_drag.offset_y;

					const float mid_x = static_cast< float >( vp_w ) * 0.5f;
					const float mid_y = static_cast< float >( vp_h ) * 0.5f;

					rendering::g_hud_grid.snap_line_x = -1.0f;
					rendering::g_hud_grid.snap_line_y = -1.0f;

					if ( std::abs( cur_cx - mid_x ) <= 8.0f )
					{
						cur_cx = mid_x;
						rendering::g_hud_grid.snap_line_x = mid_x;
					}
					else
					{
						const float snap_gx = std::round( ( cur_cx - w * 0.5f ) / 16.0f ) * 16.0f + w * 0.5f;
						if ( std::abs( cur_cx - snap_gx ) <= 4.0f )
						{
							cur_cx = snap_gx;
						}
					}

					if ( std::abs( cur_y - 15.0f ) <= 8.0f )
					{
						cur_y = 15.0f;
						rendering::g_hud_grid.snap_line_y = 15.0f;
					}
					else if ( std::abs( ( cur_y + h * 0.5f ) - mid_y ) <= 8.0f )
					{
						cur_y = mid_y - h * 0.5f;
						rendering::g_hud_grid.snap_line_y = mid_y;
					}
					else
					{
						const float snap_gy = std::round( cur_y / 16.0f ) * 16.0f;
						if ( std::abs( cur_y - snap_gy ) <= 4.0f )
						{
							cur_y = snap_gy;
						}
					}

					pos.music_player_x.value = cur_cx;
					pos.music_player_y.value = cur_y;
				}
				else
				{
					s_drag.dragging = false;
					rendering::g_hud_grid.is_dragging = false;
					rendering::g_hud_grid.snap_line_x = -1.0f;
					rendering::g_hud_grid.snap_line_y = -1.0f;
				}
			}
		}
		else
		{
			if ( s_drag.dragging )
			{
				s_drag.dragging = false;
				rendering::g_hud_grid.is_dragging = false;
				rendering::g_hud_grid.snap_line_x = -1.0f;
				rendering::g_hud_grid.snap_line_y = -1.0f;
			}
		}

		pos.music_player_x.value = std::clamp( pos.music_player_x.value, w * 0.5f, std::max( w * 0.5f, static_cast< float >( vp_w ) - w * 0.5f ) );
		pos.music_player_y.value = std::clamp( pos.music_player_y.value, 0.0f, std::max( 0.0f, static_cast< float >( vp_h ) - h ) );

		const auto col_border  = rendering::hud_accent( ).alpha( 45 );
		const auto col_dark_bg = xdraw::color{ 15, 16, 20, 160 };

		dl.rect_filled_blurred( x, y, w, h, xdraw::corner_radius{ cr } );
		dl.rect_filled( x, y, w, h, col_dark_bg, xdraw::corner_radius{ cr } );
		dl.rect( x, y, w, h, col_border, xdraw::corner_radius{ cr }, 1.0f );
		xdraw::get_glow( ).rect( x, y, w, h, col_border.alpha( 75 ), xdraw::corner_radius{ cr }, 1.5f );

		auto draw_cover = [&]( float cx, float cy, float cw, float ch, float cv_r ) {
			if ( s_cover_srv )
			{
				dl.image( cx, cy, cw, ch, s_cover_srv.Get( ), xdraw::corner_radius{ cv_r } );
				dl.rect( cx, cy, cw, ch, xdraw::color{ 255, 255, 255, 25 }, xdraw::corner_radius{ cv_r }, 1.0f );
			}
			else
			{

				dl.rect_filled( cx, cy, cw, ch, xdraw::color{ 24, 26, 33, 255 }, xdraw::corner_radius{ cv_r } );
				dl.rect( cx, cy, cw, ch, rendering::hud_accent_scaled( 0.738f, 0.767f, 0.831f, 60 ), xdraw::corner_radius{ cv_r }, 1.0f );

				const float mid_x = cx + cw * 0.5f;
				const float mid_y = cy + ch * 0.5f;
				const auto note_col = rendering::hud_accent_scaled( 0.856f, 0.881f, 0.882f, 240 );
				const float ns = cw * 0.16f;

				dl.circle_filled( mid_x - ns * 1.1f, mid_y + ns * 0.8f, ns * 0.85f, note_col );
				dl.circle_filled( mid_x + ns * 0.8f, mid_y + ns * 0.3f, ns * 0.85f, note_col );
				dl.rect_filled( mid_x - ns * 0.45f, mid_y - ns * 1.3f, 1.8f * scale, ns * 2.2f, note_col );
				dl.rect_filled( mid_x + ns * 1.45f, mid_y - ns * 1.8f, 1.8f * scale, ns * 2.2f, note_col );
				dl.line( mid_x - ns * 0.45f, mid_y - ns * 1.3f, mid_x + ns * 1.5f + 1.8f * scale, mid_y - ns * 1.8f, note_col, 2.2f * scale );
			}
		};

		auto draw_dot_matrix = [&]( float sx, float sy, bool playing ) {
			const float t = static_cast< float >( GetTickCount64( ) ) * 0.0055f;
			static const float speeds[ 8 ] = { 1.3f, 1.9f, 0.95f, 2.2f, 1.4f, 1.7f, 1.1f, 1.5f };
			static const float phases[ 8 ] = { 0.3f, 1.9f, 3.5f, 0.8f, 2.6f, 4.4f, 1.3f, 3.2f };

			static const xdraw::color col_palette[ 8 ] = {
				xdraw::color{ 135, 215, 255, 255 },
				xdraw::color{ 162, 195, 255, 255 },
				rendering::hud_accent( ),
				xdraw::color{ 192, 168, 255, 255 },
				xdraw::color{ 218, 155, 255, 255 },
				xdraw::color{ 245, 152, 235, 255 },
				xdraw::color{ 255, 142, 198, 255 },
				xdraw::color{ 255, 160, 180, 255 }
			};

			for ( int c = 0; c < matrix_cols; ++c )
			{
				float level = 1.0f;
				if ( playing )
				{
					const float s = std::sin( t * speeds[ c % 8 ] + phases[ c % 8 ] );
					level = 1.0f + static_cast< float >( matrix_rows - 1 ) * ( 0.5f + 0.5f * s );
				}

				const float dcx = sx + static_cast< float >( c ) * ( matrix_dot_r * 2.0f + matrix_gap ) + matrix_dot_r;
				const auto col = col_palette[ c % 8 ];

				for ( int r = 0; r < matrix_rows; ++r )
				{
					const float dcy = sy + static_cast< float >( ( matrix_rows - 1 ) - r ) * ( matrix_dot_r * 2.0f + matrix_gap ) + matrix_dot_r;
					const bool lit = ( static_cast< float >( r + 1 ) <= std::round( level ) );

					if ( lit )
					{

						dl.circle_filled( dcx, dcy, matrix_dot_r + 2.0f * scale, col.alpha( 32 ) );
						dl.circle_filled( dcx, dcy, matrix_dot_r + 1.1f * scale, col.alpha( 75 ) );
						xdraw::get_glow( ).circle_filled( dcx, dcy, matrix_dot_r + 1.4f * scale, col.alpha( 170 ) );
						dl.circle_filled( dcx, dcy, matrix_dot_r, col );
					}
					else
					{
						dl.circle_filled( dcx, dcy, matrix_dot_r, xdraw::color{ 120, 130, 165, 32 } );
					}
				}
			}
		};

		if ( s_anim_expand > 0.15f )
		{

			const float alpha_fade = std::clamp( ( s_anim_expand - 0.15f ) / 0.85f, 0.0f, 1.0f );
			const auto text_white  = xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 255.0f * alpha_fade ) };
			const auto text_dim    = xdraw::color{ 142, 146, 158, static_cast< std::uint8_t >( 255.0f * alpha_fade ) };
			const auto text_time   = xdraw::color{ 176, 180, 192, static_cast< std::uint8_t >( 240.0f * alpha_fade ) };
			const auto text_lyric  = xdraw::color{ 142, 146, 158, static_cast< std::uint8_t >( 190.0f * alpha_fade ) };

			const float cv_x = x + exp_pad_x;
			const float cv_y = y + 14.0f * scale;
			draw_cover( cv_x, cv_y, expanded_cover_size, expanded_cover_size, expanded_cover_r );

			const float eq_x = x + w - exp_pad_x - matrix_w;
			const float eq_y = cv_y + 8.0f * scale;
			draw_dot_matrix( eq_x, eq_y, media.is_playing );

			const float t_x = cv_x + expanded_cover_size + 14.0f * scale;
			const float t_y = cv_y + 2.0f * scale;
			const float max_header_text_w = std::max( 40.0f, ( eq_x - 12.0f * scale ) - t_x );
			const std::string disp_title = detail::truncate_text( title, max_header_text_w );
			const std::string disp_artist = detail::truncate_text( artist, max_header_text_w );

			xdraw::push_font( font_title_exp );
			dl.text( t_x, t_y, disp_title.c_str( ), text_white );
			xdraw::pop_font( );

			if ( !artist.empty( ) )
			{
				xdraw::push_font( font_artist_exp );
				dl.text( t_x, t_y + 22.0f * scale, disp_artist.c_str( ), text_dim );
				xdraw::pop_font( );
			}

			if ( has_lyrics )
			{
				int cur_idx = -1;
				for ( int i = 0; i < static_cast< int >( media.lyrics.size( ) ); ++i )
				{
					if ( media.lyrics[ i ].timestamp <= s_smooth_pos )
					{
						cur_idx = i;
					}
					else
					{
						break;
					}
				}

				std::string line_prev = "";
				std::string line_curr = "";
				std::string line_next = "";

				if ( cur_idx >= 0 && cur_idx < static_cast< int >( media.lyrics.size( ) ) )
				{
					if ( cur_idx > 0 ) line_prev = media.lyrics[ cur_idx - 1 ].text;
					line_curr = media.lyrics[ cur_idx ].text;
					if ( cur_idx + 1 < static_cast< int >( media.lyrics.size( ) ) ) line_next = media.lyrics[ cur_idx + 1 ].text;
					if ( line_curr.empty( ) )
					{
						line_curr = "♪  ♪  ♪";
					}
				}
				else if ( !media.lyrics.empty( ) )
				{

					line_prev = "";
					line_curr = "♪  ♪  ♪";
					for ( const auto& item : media.lyrics )
					{
						if ( !item.text.empty( ) )
						{
							line_next = item.text;
							break;
						}
					}
				}

				static int s_prev_lyric_idx = -1;
				static float s_line_anim = 1.0f;

				if ( cur_idx != s_prev_lyric_idx )
				{
					s_prev_lyric_idx = cur_idx;
					s_line_anim = 0.0f;
				}

				s_line_anim = std::lerp( s_line_anim, 1.0f, std::min( 12.0f * xdraw::delta_time( ), 1.0f ) );
				const float slide_offset = ( 1.0f - s_line_anim ) * 6.0f * scale;

				const float lyrics_x = cv_x;
				const float max_lyric_w = w - exp_pad_x * 2.0f;
				const float line1_y = y + 70.0f * scale;
				const float line2_y = y + 90.0f * scale;
				const float line3_y = y + 114.0f * scale;

				const float lyric_clip_y = y + 64.0f * scale;
				const float lyric_clip_h = ( exp_bar_y - 8.0f * scale ) - lyric_clip_y;
				dl.push_clip( lyrics_x, lyric_clip_y, max_lyric_w, lyric_clip_h );
				xdraw::get_glow( ).push_clip( lyrics_x, lyric_clip_y, max_lyric_w, lyric_clip_h );

				if ( !line_prev.empty( ) )
				{
					const std::string trunc_prev = detail::truncate_text( line_prev, max_lyric_w );
					xdraw::push_font( font_lyrics_prev );
					dl.text( lyrics_x, line1_y - slide_offset, trunc_prev.c_str( ), xdraw::color{ 142, 146, 158, static_cast< std::uint8_t >( 145.0f * alpha_fade * s_line_anim ) } );
					xdraw::pop_font( );
				}

				if ( !line_curr.empty( ) )
				{
					xdraw::push_font( font_lyrics_curr );

					const float wy = line2_y - slide_offset;

					if ( cur_idx < 0 )
					{

						const auto intro_col = xdraw::color{ 160, 168, 205, static_cast< std::uint8_t >( 180.0f * alpha_fade ) };
						dl.text( lyrics_x, wy, line_curr.c_str( ), intro_col );
					}
					else
					{
						float line_t_start = media.lyrics[ cur_idx ].timestamp;
						float line_t_end = ( cur_idx + 1 < static_cast< int >( media.lyrics.size( ) ) ) ? media.lyrics[ cur_idx + 1 ].timestamp : ( line_t_start + 4.0f );

						std::vector<std::string> words{};
						std::string temp_w{};
						for ( char ch : line_curr )
						{
							if ( ch == ' ' || ch == '\t' )
							{
								if ( !temp_w.empty( ) ) { words.push_back( temp_w ); temp_w.clear( ); }
							}
							else
							{
								temp_w += ch;
							}
						}
						if ( !temp_w.empty( ) ) words.push_back( temp_w );

						float line_dur = line_t_end - line_t_start;
						if ( line_dur <= 0.2f || line_dur > 15.0f )
						{
							line_dur = static_cast< float >( words.size( ) ) * 0.45f + 0.6f;
						}
						float line_prog = std::clamp( ( s_smooth_pos - line_t_start ) / line_dur, 0.0f, 1.0f );

						if ( words.empty( ) || words.size( ) == 1 )
						{
							const std::string single_str = detail::truncate_text( line_curr, max_lyric_w );
							xdraw::get_glow( ).text( lyrics_x, wy, single_str.c_str( ), rendering::hud_accent( ).alpha( static_cast< std::uint8_t >( 210.0f * alpha_fade ) ) );
							dl.text( lyrics_x, wy, single_str.c_str( ), text_white );
						}
						else
						{
							float cur_wx = lyrics_x;
							const auto [space_w, space_h] = xdraw::measure_text( " " );
							const float word_cursor = line_prog * static_cast< float >( words.size( ) );

							for ( int wi = 0; wi < static_cast< int >( words.size( ) ); ++wi )
							{
								const auto [ww, wh] = xdraw::measure_text( words[ wi ].c_str( ) );
								if ( cur_wx + ww > lyrics_x + max_lyric_w && wi > 0 )
								{
									break;
								}

								const float center = static_cast< float >( wi ) + 0.5f;
								const float dist = word_cursor - center;

								const float speaking = std::clamp( 1.0f - std::abs( dist ) * 1.5f, 0.0f, 1.0f );

								const float sung = std::clamp( dist + 0.5f, 0.0f, 1.0f );

								const float base_a = std::lerp( 115.0f, 235.0f, sung );
								const float final_a = std::lerp( base_a, 255.0f, speaking );
								const auto word_col = xdraw::color{
									static_cast< std::uint8_t >( std::lerp( std::lerp( 145.0f, 235.0f, sung ), 255.0f, speaking ) ),
									static_cast< std::uint8_t >( std::lerp( std::lerp( 150.0f, 238.0f, sung ), 255.0f, speaking ) ),
									static_cast< std::uint8_t >( std::lerp( std::lerp( 168.0f, 250.0f, sung ), 255.0f, speaking ) ),
									static_cast< std::uint8_t >( final_a * alpha_fade )
								};

								if ( speaking > 0.02f )
								{
									xdraw::get_glow( ).text( cur_wx, wy, words[ wi ].c_str( ), rendering::hud_accent( ).alpha( static_cast< std::uint8_t >( 220.0f * speaking * alpha_fade ) ) );
									xdraw::get_glow( ).text( cur_wx, wy, words[ wi ].c_str( ), xdraw::color{ 255, 255, 255, static_cast< std::uint8_t >( 150.0f * speaking * alpha_fade ) } );
								}

								dl.text( cur_wx, wy, words[ wi ].c_str( ), word_col );
								cur_wx += ww + space_w;
							}
						}
					}
					xdraw::pop_font( );
				}

				if ( !line_next.empty( ) )
				{
					const std::string trunc_next = detail::truncate_text( line_next, max_lyric_w );
					xdraw::push_font( font_lyrics_next );
					dl.text( lyrics_x, line3_y - slide_offset, trunc_next.c_str( ), xdraw::color{ 142, 146, 158, static_cast< std::uint8_t >( 145.0f * alpha_fade ) } );
					xdraw::pop_font( );
				}

				xdraw::get_glow( ).pop_clip( );
				dl.pop_clip( );
			}
			else
			{
				std::string status_line = "";
				if ( !media.album.empty( ) && media.album != title )
				{
					status_line = "(" + media.album + ")";
				}
				else if ( !media.is_playing )
				{
					status_line = "(paused)";
				}
				else if ( !artist.empty( ) && artist != "no media playing" )
				{
					status_line = "(" + artist + ")";
				}

				if ( !status_line.empty( ) )
				{
					xdraw::push_font( font_lyrics_prev );
					dl.text( cv_x, y + 54.0f * scale, status_line.c_str( ), text_lyric );
					xdraw::pop_font( );
				}
			}

			const std::string cur_time = detail::format_time( s_smooth_pos );
			const std::string dur_time = detail::format_time( media.duration );

			const float actual_bar_x = exp_bar_x;
			const float actual_bar_y = exp_bar_y;
			const float actual_bar_w = exp_bar_w;
			const float actual_bar_h = exp_bar_h;

			xdraw::push_font( font_time_exp );
			dl.text( x + exp_pad_x, actual_bar_y - 6.0f * scale, cur_time.c_str( ), text_time );
			dl.text( x + w - exp_pad_x - exp_time_w, actual_bar_y - 6.0f * scale, dur_time.c_str( ), text_time );
			xdraw::pop_font( );

			dl.rect_filled( actual_bar_x, actual_bar_y, actual_bar_w, actual_bar_h, xdraw::color{ 30, 32, 38, static_cast< std::uint8_t >( 240.0f * alpha_fade ) }, xdraw::corner_radius{ actual_bar_h * 0.5f } );

			const float thumb_w = 3.2f * scale;
			const float thumb_h = 16.0f * scale;
			const float thumb_center_x = actual_bar_x + actual_bar_w * progress_frac;
			const float thumb_x = thumb_center_x - thumb_w * 0.5f;
			const float thumb_y = actual_bar_y + actual_bar_h * 0.5f - thumb_h * 0.5f;

			const auto col_accent = rendering::hud_accent_scaled( 0.759f, 0.798f, 0.910f, static_cast< std::uint8_t >( 255.0f * alpha_fade ) );
			const float slider_gap = 4.0f * scale;
			const float fill_w = std::clamp( ( thumb_x - slider_gap ) - actual_bar_x, 0.0f, actual_bar_w );
			if ( fill_w > 1.0f )
			{
				dl.rect_filled( actual_bar_x, actual_bar_y, fill_w, actual_bar_h, col_accent, xdraw::corner_radius{ actual_bar_h * 0.5f } );
				xdraw::get_glow( ).rect( actual_bar_x, actual_bar_y, fill_w, actual_bar_h, col_accent.alpha( 70 ), xdraw::corner_radius{ actual_bar_h * 0.5f }, 1.5f );
			}

			dl.rect_filled( thumb_x, thumb_y, thumb_w, thumb_h, col_accent, xdraw::corner_radius{ thumb_w * 0.5f } );
			xdraw::get_glow( ).rect( thumb_x, thumb_y, thumb_w, thumb_h, col_accent.alpha( 130 ), xdraw::corner_radius{ thumb_w * 0.5f }, 2.0f );

			const float btn_center_y = btn_row_y;
			const float mid_x = x + w * 0.5f;

			const bool prev_hov = hud_hovered && input.in_rect( prev_rect );
			const bool play_hov = hud_hovered && input.in_rect( play_rect );
			const bool next_hov = hud_hovered && input.in_rect( next_rect );

			const auto btn_col_normal = xdraw::color{ 230, 233, 245, static_cast< std::uint8_t >( 240.0f * alpha_fade ) };
			const auto pr_col = prev_hov ? text_white : btn_col_normal;
			const auto pl_col = play_hov ? text_white : text_white;
			const auto nx_col = next_hov ? text_white : btn_col_normal;

			if ( prev_hov )
			{
				dl.circle_filled( mid_x - 52.0f * scale, btn_center_y, 14.0f * scale, xdraw::color{ 255, 255, 255, 22 } );
			}
			if ( play_hov )
			{
				dl.circle_filled( mid_x, btn_center_y, 16.0f * scale, xdraw::color{ 255, 255, 255, 26 } );
			}
			if ( next_hov )
			{
				dl.circle_filled( mid_x + 52.0f * scale, btn_center_y, 14.0f * scale, xdraw::color{ 255, 255, 255, 22 } );
			}

			const float p_cx = mid_x - 52.0f * scale;
			const float btn_bar_w = 2.4f * scale;
			const float btn_bar_h = 11.5f * scale;
			const float btn_gap = 2.0f * scale;
			const float btn_tri_w = 7.5f * scale;
			const float btn_icon_w = btn_bar_w + btn_gap + btn_tri_w;

			const float p_left_x = p_cx - btn_icon_w * 0.5f;

			dl.rect_filled( p_left_x, btn_center_y - btn_bar_h * 0.5f, btn_bar_w, btn_bar_h, pr_col, xdraw::corner_radius{ btn_bar_w * 0.5f } );

			const float p_tri_tip_x  = p_left_x + btn_bar_w + btn_gap;
			const float p_tri_base_x = p_tri_tip_x + btn_tri_w;
			dl.triangle_filled( p_tri_base_x, btn_center_y - btn_bar_h * 0.5f, p_tri_base_x, btn_center_y + btn_bar_h * 0.5f, p_tri_tip_x, btn_center_y, pr_col );

			if ( media.is_playing )
			{
				const float bar_w = 3.6f * scale;
				const float bar_h = 13.5f * scale;
				const float bar_gap = 4.0f * scale;
				dl.rect_filled( mid_x - bar_gap * 0.5f - bar_w, btn_center_y - bar_h * 0.5f, bar_w, bar_h, pl_col, xdraw::corner_radius{ bar_w * 0.5f } );
				dl.rect_filled( mid_x + bar_gap * 0.5f, btn_center_y - bar_h * 0.5f, bar_w, bar_h, pl_col, xdraw::corner_radius{ bar_w * 0.5f } );
			}
			else
			{
				const float pw = 10.5f * scale;
				const float ph = 13.5f * scale;
				dl.triangle_filled( mid_x - pw * 0.45f, btn_center_y - ph * 0.5f, mid_x - pw * 0.45f, btn_center_y + ph * 0.5f, mid_x + pw * 0.55f, btn_center_y, pl_col );
			}

			const float n_cx = mid_x + 52.0f * scale;
			const float n_left_x = n_cx - btn_icon_w * 0.5f;

			const float n_tri_base_x = n_left_x;
			const float n_tri_tip_x  = n_left_x + btn_tri_w;
			dl.triangle_filled( n_tri_base_x, btn_center_y - btn_bar_h * 0.5f, n_tri_base_x, btn_center_y + btn_bar_h * 0.5f, n_tri_tip_x, btn_center_y, nx_col );

			const float n_bar_x = n_tri_tip_x + btn_gap;
			dl.rect_filled( n_bar_x, btn_center_y - btn_bar_h * 0.5f, btn_bar_w, btn_bar_h, nx_col, xdraw::corner_radius{ btn_bar_w * 0.5f } );
		}
		else
		{

			const float cv_x = x + std::round( 5.0f * scale );
			const float cv_y = y + ( h - compact_cover_size ) * 0.5f;
			draw_cover( cv_x, cv_y, compact_cover_size, compact_cover_size, compact_cover_r );

			const float eq_x = x + w - std::round( 12.0f * scale ) - matrix_w;
			const float eq_y = y + ( h - matrix_h ) * 0.5f;
			draw_dot_matrix( eq_x, eq_y, media.is_playing );

			const float t_x = cv_x + compact_cover_size + std::round( 10.0f * scale );
			const float t_y = y + ( h - c_th ) * 0.5f - 0.5f;
			const float max_pill_title_w = std::max( 30.0f, ( eq_x - 10.0f * scale ) - t_x );
			const std::string disp_pill_title = detail::truncate_text( title, max_pill_title_w );

			xdraw::push_font( font_compact_text );
			dl.text( t_x, t_y, disp_pill_title.c_str( ), xdraw::color{ 255, 255, 255, 255 } );
			xdraw::pop_font( );
		}
	}

}
