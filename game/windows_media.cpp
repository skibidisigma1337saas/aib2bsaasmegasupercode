#include <windows.h>
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.Media.Control.h>
#include <winrt/Windows.Storage.Streams.h>
#include <mmdeviceapi.h>
#include <endpointvolume.h>
#include <wrl/client.h>
#include <wininet.h>

#include <mutex>
#include <thread>
#include <atomic>
#include <chrono>
#include <algorithm>
#include <vector>
#include <sstream>

#include <game/windows_media.hpp>

#pragma comment(lib, "windowsapp.lib")

using namespace winrt::Windows::Media::Control;

namespace systems::media {

	namespace {
		std::atomic<bool> s_running{ false };
		std::thread s_worker{};
		std::mutex s_mutex{};
		media_info s_cached_info{};

		std::atomic<int> s_cmd_toggle_pause{ 0 };
		std::atomic<int> s_cmd_next{ 0 };
		std::atomic<int> s_cmd_prev{ 0 };
		std::atomic<float> s_cmd_seek{ -1.0f };
		std::atomic<float> s_cmd_volume{ -1.0f };

		std::string s_last_thumb_track{};
		std::vector<std::uint8_t> s_cached_thumbnail{};

		std::string s_last_lyrics_track{};
		std::vector<lyric_line> s_cached_lyrics{};

		float get_system_master_volume( )
		{
			float vol = 1.0f;
			Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator{};
			if ( SUCCEEDED( CoCreateInstance( __uuidof( MMDeviceEnumerator ), nullptr, CLSCTX_INPROC_SERVER, __uuidof( IMMDeviceEnumerator ), reinterpret_cast< void** >( enumerator.GetAddressOf( ) ) ) ) )
			{
				Microsoft::WRL::ComPtr<IMMDevice> device{};
				if ( SUCCEEDED( enumerator->GetDefaultAudioEndpoint( eRender, eConsole, device.GetAddressOf( ) ) ) )
				{
					Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint{};
					if ( SUCCEEDED( device->Activate( __uuidof( IAudioEndpointVolume ), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast< void** >( endpoint.GetAddressOf( ) ) ) ) )
					{
						endpoint->GetMasterVolumeLevelScalar( &vol );
					}
				}
			}
			return vol;
		}

		void set_system_master_volume( float vol )
		{
			Microsoft::WRL::ComPtr<IMMDeviceEnumerator> enumerator{};
			if ( SUCCEEDED( CoCreateInstance( __uuidof( MMDeviceEnumerator ), nullptr, CLSCTX_INPROC_SERVER, __uuidof( IMMDeviceEnumerator ), reinterpret_cast< void** >( enumerator.GetAddressOf( ) ) ) ) )
			{
				Microsoft::WRL::ComPtr<IMMDevice> device{};
				if ( SUCCEEDED( enumerator->GetDefaultAudioEndpoint( eRender, eConsole, device.GetAddressOf( ) ) ) )
				{
					Microsoft::WRL::ComPtr<IAudioEndpointVolume> endpoint{};
					if ( SUCCEEDED( device->Activate( __uuidof( IAudioEndpointVolume ), CLSCTX_INPROC_SERVER, nullptr, reinterpret_cast< void** >( endpoint.GetAddressOf( ) ) ) ) )
					{
						endpoint->SetMasterVolumeLevelScalar( std::clamp( vol, 0.0f, 1.0f ), nullptr );
					}
				}
			}
		}

		static std::vector<std::uint8_t> http_get( const std::string& url )
		{
			std::vector<std::uint8_t> result{};
			HMODULE h_inet = LoadLibraryA( "wininet.dll" );
			if ( !h_inet ) return result;
			auto pInternetOpenA = reinterpret_cast<decltype(&InternetOpenA)>( GetProcAddress( h_inet, "InternetOpenA" ) );
			auto pInternetOpenUrlA = reinterpret_cast<decltype(&InternetOpenUrlA)>( GetProcAddress( h_inet, "InternetOpenUrlA" ) );
			auto pInternetReadFile = reinterpret_cast<decltype(&InternetReadFile)>( GetProcAddress( h_inet, "InternetReadFile" ) );
			auto pInternetCloseHandle = reinterpret_cast<decltype(&InternetCloseHandle)>( GetProcAddress( h_inet, "InternetCloseHandle" ) );
			if ( !pInternetOpenA || !pInternetOpenUrlA || !pInternetReadFile || !pInternetCloseHandle ) return result;
			HINTERNET h_net = pInternetOpenA( "Mozilla/5.0 (Windows NT 10.0; Win64; x64)", INTERNET_OPEN_TYPE_PRECONFIG, nullptr, nullptr, 0 );
			if ( !h_net ) return result;
			HINTERNET h_url = pInternetOpenUrlA( h_net, url.c_str( ), nullptr, 0, INTERNET_FLAG_RELOAD | INTERNET_FLAG_SECURE, 0 );
			if ( h_url )
			{
				std::uint8_t buf[ 8192 ];
				DWORD read = 0;
				while ( pInternetReadFile( h_url, buf, sizeof( buf ), &read ) && read > 0 )
				{
					result.insert( result.end( ), buf, buf + read );
					if ( result.size( ) > 5 * 1024 * 1024 ) break;
				}
				pInternetCloseHandle( h_url );
			}
			pInternetCloseHandle( h_net );
			return result;
		}

		static std::string url_encode( const std::string& s )
		{
			std::string out{};
			for ( unsigned char c : s )
			{
				if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) || ( c >= '0' && c <= '9' ) || c == '-' || c == '_' || c == '.' || c == '~' )
				{
					out += static_cast< char >( c );
				}
				else if ( c == ' ' )
				{
					out += '+';
				}
				else
				{
					char buf[ 8 ];
					std::snprintf( buf, sizeof( buf ), "%%%02X", static_cast< unsigned int >( c ) );
					out += buf;
				}
			}
			return out;
		}

		static std::string clean_search_title( const std::string& raw )
		{
			std::string s = raw;
			auto strip_bracketed = []( std::string& str, char open_c, char close_c ) {
				auto p1 = str.find( open_c );
				while ( p1 != std::string::npos )
				{
					auto p2 = str.find( close_c, p1 );
					if ( p2 != std::string::npos )
						str.erase( p1, p2 - p1 + 1 );
					else
						break;
					p1 = str.find( open_c );
				}
			};
			strip_bracketed( s, '(', ')' );
			strip_bracketed( s, '[', ']' );
			while ( !s.empty( ) && ( s.back( ) == ' ' || s.back( ) == '-' || s.back( ) == '|' ) ) s.pop_back( );
			while ( !s.empty( ) && ( s.front( ) == ' ' || s.front( ) == '-' || s.front( ) == '|' ) ) s.erase( s.begin( ) );
			return s.empty( ) ? raw : s;
		}

		static std::vector<std::uint8_t> fetch_artwork_online( const std::string& title, const std::string& artist )
		{
			if ( title.empty( ) ) return {};
			const std::string clean_title = clean_search_title( title );
			const bool has_artist = !artist.empty( ) && artist != "no media playing";

			std::vector<std::string> queries{};
			if ( has_artist )
			{
				queries.push_back( clean_title + " " + artist );
				queries.push_back( title + " " + artist );
			}
			queries.push_back( clean_title );
			queries.push_back( title );

			for ( const auto& q : queries )
			{
				const std::string eq = url_encode( q );

				const auto itunes_bytes = http_get( "https://itunes.apple.com/search?term=" + eq + "&entity=song&limit=1" );
				if ( !itunes_bytes.empty( ) )
				{
					std::string json( itunes_bytes.begin( ), itunes_bytes.end( ) );
					auto pos = json.find( "\"artworkUrl100\":\"" );
					if ( pos != std::string::npos )
					{
						pos += 17;
						auto end_pos = json.find( '\"', pos );
						if ( end_pos != std::string::npos )
						{
							std::string img_url = json.substr( pos, end_pos - pos );
							auto rpos = img_url.find( "100x100bb.jpg" );
							if ( rpos != std::string::npos )
							{
								img_url.replace( rpos, 13, "300x300bb.jpg" );
							}
							const auto img = http_get( img_url );
							if ( !img.empty( ) ) return img;
						}
					}
				}

				const auto deezer_bytes = http_get( "https://api.deezer.com/search?q=" + eq + "&limit=1" );
				if ( !deezer_bytes.empty( ) )
				{
					std::string json( deezer_bytes.begin( ), deezer_bytes.end( ) );
					auto pos = json.find( "\"cover_medium\":\"" );
					if ( pos == std::string::npos ) pos = json.find( "\"picture_medium\":\"" );
					if ( pos != std::string::npos )
					{
						pos = json.find( "\":\"", pos ) + 3;
						auto end_pos = json.find( '\"', pos );
						if ( end_pos != std::string::npos )
						{
							std::string img_url = json.substr( pos, end_pos - pos );
							std::string clean_url{};
							for ( std::size_t i = 0; i < img_url.size( ); ++i )
							{
								if ( img_url[ i ] == '\\' && i + 1 < img_url.size( ) && img_url[ i + 1 ] == '/' )
								{
									clean_url += '/';
									++i;
								}
								else clean_url += img_url[ i ];
							}
							const auto img = http_get( clean_url );
							if ( !img.empty( ) ) return img;
						}
					}
				}
			}

			return {};
		}

		static std::string extract_json_string( const std::string& json, const std::string& key )
		{
			std::size_t pos = 0;
			while ( ( pos = json.find( key, pos ) ) != std::string::npos )
			{
				pos += key.length( );
				std::size_t end_pos = pos;
				while ( end_pos < json.size( ) )
				{
					if ( json[ end_pos ] == '\\' )
					{
						end_pos += 2;
						continue;
					}
					if ( json[ end_pos ] == '"' )
					{
						break;
					}
					++end_pos;
				}
				if ( end_pos > pos && end_pos < json.size( ) )
				{
					std::string val = json.substr( pos, end_pos - pos );
					if ( !val.empty( ) && val != "null" )
					{
						return val;
					}
				}
			}
			return "";
		}

		static std::vector<lyric_line> fetch_lyrics_from_lrclib( const std::string& title, const std::string& artist )
		{
			std::vector<lyric_line> result{};
			if ( title.empty( ) ) return result;

			const std::string clean_title = clean_search_title( title );
			const bool has_artist = !artist.empty( ) && artist != "no media playing";

			std::vector<std::string> endpoints{};
			if ( has_artist )
			{
				endpoints.push_back( "https://lrclib.net/api/get?track_name=" + url_encode( clean_title ) + "&artist_name=" + url_encode( artist ) );
				endpoints.push_back( "https://lrclib.net/api/search?q=" + url_encode( clean_title + " " + artist ) );
				endpoints.push_back( "https://lrclib.net/api/search?q=" + url_encode( title + " " + artist ) );
			}
			endpoints.push_back( "https://lrclib.net/api/search?q=" + url_encode( clean_title ) );
			endpoints.push_back( "https://lrclib.net/api/search?q=" + url_encode( title ) );

			std::string lrc_text{};

			for ( const auto& url : endpoints )
			{
				const auto resp_bytes = http_get( url );
				if ( resp_bytes.empty( ) ) continue;

				std::string json( resp_bytes.begin( ), resp_bytes.end( ) );

				lrc_text = extract_json_string( json, "\"syncedLyrics\":\"" );
				if ( !lrc_text.empty( ) ) break;

				lrc_text = extract_json_string( json, "\"plainLyrics\":\"" );
				if ( !lrc_text.empty( ) ) break;
			}

			if ( lrc_text.empty( ) ) return result;

			std::string clean_lrc{};
			for ( std::size_t i = 0; i < lrc_text.size( ); ++i )
			{
				if ( lrc_text[ i ] == '\\' && i + 1 < lrc_text.size( ) )
				{
					if ( lrc_text[ i + 1 ] == 'n' ) { clean_lrc += '\n'; ++i; }
					else if ( lrc_text[ i + 1 ] == 'r' ) { ++i; }
					else if ( lrc_text[ i + 1 ] == '\"' ) { clean_lrc += '\"'; ++i; }
					else if ( lrc_text[ i + 1 ] == '\\' ) { clean_lrc += '\\'; ++i; }
					else { clean_lrc += lrc_text[ i ]; }
				}
				else
				{
					clean_lrc += lrc_text[ i ];
				}
			}

			std::istringstream stream( clean_lrc );
			std::string line{};
			while ( std::getline( stream, line ) )
			{
				while ( !line.empty( ) && ( line.back( ) == '\r' || line.back( ) == ' ' || line.back( ) == '\t' ) ) line.pop_back( );
				if ( line.empty( ) ) continue;

				if ( line.size( ) >= 2 && line.front( ) == '[' && ( line[ 1 ] < '0' || line[ 1 ] > '9' ) )
				{
					continue;
				}

				auto close_bracket = line.find( ']' );
				if ( line.front( ) == '[' && close_bracket != std::string::npos && close_bracket >= 4 )
				{
					std::string time_str = line.substr( 1, close_bracket - 1 );
					auto colon = time_str.find( ':' );
					if ( colon != std::string::npos && colon > 0 && colon + 1 < time_str.size( ) )
					{
						const int min = std::atoi( time_str.substr( 0, colon ).c_str( ) );
						const float sec = static_cast< float >( std::atof( time_str.substr( colon + 1 ).c_str( ) ) );
						const float timestamp = static_cast< float >( min * 60 ) + sec;

						std::string text = line.substr( close_bracket + 1 );
						while ( !text.empty( ) && ( text.front( ) == ' ' || text.front( ) == '\t' ) ) text.erase( text.begin( ) );

						result.push_back( { timestamp, text } );
						continue;
					}
				}
			}

			std::sort( result.begin( ), result.end( ), []( const lyric_line& a, const lyric_line& b ) {
				return a.timestamp < b.timestamp;
			} );

			return result;
		}

		void worker_func( )
		{
			winrt::init_apartment( winrt::apartment_type::multi_threaded );

			while ( s_running.load( ) )
			{
				try
				{

					const float target_vol = s_cmd_volume.exchange( -1.0f );
					if ( target_vol >= 0.0f )
					{
						set_system_master_volume( target_vol );
					}

					auto session_manager = GlobalSystemMediaTransportControlsSessionManager::RequestAsync( ).get( );
					if ( session_manager )
					{
						auto current_session = session_manager.GetCurrentSession( );
						if ( !current_session )
						{
							try
							{
								auto sessions = session_manager.GetSessions( );
								if ( sessions )
								{
									for ( uint32_t i = 0; i < sessions.Size( ); ++i )
									{
										auto s = sessions.GetAt( i );
										auto pb = s.GetPlaybackInfo( );
										if ( pb && pb.PlaybackStatus( ) == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing )
										{
											current_session = s;
											break;
										}
									}
									if ( !current_session && sessions.Size( ) > 0 )
									{
										current_session = sessions.GetAt( 0 );
									}
								}
							}
							catch ( ... )
							{
							}
						}

						if ( current_session )
						{

							if ( s_cmd_toggle_pause.exchange( 0 ) > 0 )
							{
								current_session.TryTogglePlayPauseAsync( );
							}
							if ( s_cmd_next.exchange( 0 ) > 0 )
							{
								current_session.TrySkipNextAsync( );
							}
							if ( s_cmd_prev.exchange( 0 ) > 0 )
							{
								current_session.TrySkipPreviousAsync( );
							}
							const float seek_pos = s_cmd_seek.exchange( -1.0f );
							if ( seek_pos >= 0.0f )
							{
								const auto ts = std::chrono::duration_cast< winrt::Windows::Foundation::TimeSpan >(
									std::chrono::duration< float >( seek_pos )
								);
								current_session.TryChangePlaybackPositionAsync( ts.count( ) );
							}

							media_info info{};
							info.valid = true;

							auto props = current_session.TryGetMediaPropertiesAsync( ).get( );
							if ( props )
							{
								info.title = winrt::to_string( props.Title( ) );
								info.artist = winrt::to_string( props.Artist( ) );
								info.album = winrt::to_string( props.AlbumTitle( ) );

								if ( info.artist.empty( ) )
								{
									const auto sep = info.title.find( " - " );
									if ( sep != std::string::npos )
									{
										info.artist = info.title.substr( 0, sep );
										info.title  = info.title.substr( sep + 3 );
									}
								}

								const std::string track_sig = info.title + " - " + info.artist;
								if ( track_sig != s_last_thumb_track )
								{
									s_last_thumb_track = track_sig;
									s_cached_thumbnail.clear( );

									try
									{
										auto thumb_ref = props.Thumbnail( );
										if ( thumb_ref )
										{
											auto stream = thumb_ref.OpenReadAsync( ).get( );
											if ( stream )
											{
												const auto size = stream.Size( );
												if ( size > 0 && size < 5 * 1024 * 1024 )
												{
													auto reader = winrt::Windows::Storage::Streams::DataReader( stream );
													reader.LoadAsync( static_cast< uint32_t >( size ) ).get( );
													s_cached_thumbnail.resize( static_cast< std::size_t >( size ) );
													reader.ReadBytes( winrt::array_view< uint8_t >( s_cached_thumbnail ) );
												}
											}
										}
									}
									catch ( ... )
									{
									}

									if ( s_cached_thumbnail.empty( ) && !info.title.empty( ) )
									{
										try
										{
											s_cached_thumbnail = fetch_artwork_online( info.title, info.artist );
										}
										catch ( ... )
										{
										}
									}

									if ( track_sig != s_last_lyrics_track )
									{
										s_last_lyrics_track = track_sig;
										s_cached_lyrics.clear( );
										try
										{
											s_cached_lyrics = fetch_lyrics_from_lrclib( info.title, info.artist );
										}
										catch ( ... )
										{
										}
									}
								}

								info.thumbnail_bytes = s_cached_thumbnail;
								info.lyrics = s_cached_lyrics;
							}

							auto playback = current_session.GetPlaybackInfo( );
							if ( playback )
							{
								info.is_playing = ( playback.PlaybackStatus( ) == GlobalSystemMediaTransportControlsSessionPlaybackStatus::Playing );
							}

							auto timeline = current_session.GetTimelineProperties( );
							if ( timeline )
							{
								float base_pos = static_cast< float >( timeline.Position( ).count( ) ) / 10000000.0f;
								const float dur = static_cast< float >( timeline.EndTime( ).count( ) ) / 10000000.0f;

								if ( info.is_playing )
								{
									try
									{
										const auto last_updated = timeline.LastUpdatedTime( );
										const auto now = winrt::clock::now( );
										const auto diff_ms = std::chrono::duration_cast< std::chrono::milliseconds >( now - last_updated ).count( );
										if ( diff_ms > 0 && diff_ms < 86400000LL )
										{
											base_pos += static_cast< float >( diff_ms ) / 1000.0f;
										}
									}
									catch ( ... )
									{
									}
								}

								if ( dur > 0.0f )
								{
									base_pos = std::clamp( base_pos, 0.0f, dur );
								}
								info.position = base_pos;
								info.duration = dur;
							}

							info.volume = get_system_master_volume( );

							{
								std::scoped_lock lock( s_mutex );
								s_cached_info = info;
							}
						}
						else
						{
							std::scoped_lock lock( s_mutex );
							s_cached_info = {};
							s_cached_info.volume = get_system_master_volume( );
						}
					}
				}
				catch ( ... )
				{
				}

				for ( int i = 0; i < 25 && s_running.load( ); ++i )
				{
					if ( s_cmd_toggle_pause.load( ) > 0 || s_cmd_next.load( ) > 0 || s_cmd_prev.load( ) > 0 || s_cmd_seek.load( ) >= 0.0f || s_cmd_volume.load( ) >= 0.0f )
					{
						break;
					}
					std::this_thread::sleep_for( std::chrono::milliseconds( 10 ) );
				}
			}

			winrt::uninit_apartment( );
		}
	}

	void initialize( )
	{
		if ( s_running.exchange( true ) )
		{
			return;
		}

		s_worker = std::thread( worker_func );
	}

	void shutdown( )
	{
		if ( !s_running.exchange( false ) )
		{
			return;
		}

		if ( s_worker.joinable( ) )
		{
			s_worker.join( );
		}
	}

	void update( )
	{
		if ( !s_running.load( ) )
		{
			initialize( );
		}
	}

	media_info get_current_media( )
	{
		std::scoped_lock lock( s_mutex );
		return s_cached_info;
	}

	void toggle_play_pause( )
	{
		s_cmd_toggle_pause.fetch_add( 1 );
	}

	void next_track( )
	{
		s_cmd_next.fetch_add( 1 );
	}

	void prev_track( )
	{
		s_cmd_prev.fetch_add( 1 );
	}

	void seek( float seconds )
	{
		s_cmd_seek.store( seconds );
	}

	void set_volume( float volume )
	{
		s_cmd_volume.store( volume );
	}

}
