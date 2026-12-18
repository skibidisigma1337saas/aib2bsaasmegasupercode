#include <core/pch.hpp>
#include <fstream>
#include <filesystem>
#include <ui/assets/fonts/inter.hpp>
#include <ui/assets/fonts/pixel7.hpp>
#include <ui/assets/fonts/nunito.hpp>
#include <ui/assets/fonts/bricolage.hpp>
#include <ui/assets/fonts/comfortaa.hpp>
#include <ui/assets/fonts/extra_fonts.hpp>
#include <ui/assets/fonts/esp_extra.hpp>
#include <ui/render_mgr.hpp>

namespace rendering {

	void fonts::initialize( )
	{
		this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::comfortaa::bold } ), { 13.0f, 16.0f, 20.0f } );
		this->gui_font_bold = this->gui_font;
		this->load_family( this->inter_medium, std::as_bytes( std::span{ resources::fonts::inter::regular } ), { 13.0f, 16.0f, 20.0f } );
		this->load_family( this->inter_bold, std::as_bytes( std::span{ resources::fonts::inter::bold } ), { 13.0f, 16.0f, 20.0f } );
		this->load_family( this->smallest_pixel7, std::as_bytes( std::span{ resources::fonts::pixel7::smallest } ), { 9.0f, 10.5f, 14.0f } );
		this->load_family( this->nunito_semibold, std::as_bytes( std::span{ resources::fonts::nunito::semibold } ), { 14.0f, 19.0f, 24.0f } );
		this->load_family( this->bricolage_grotesque, std::as_bytes( std::span{ resources::fonts::bricolage::font_data } ), { 12.0f, 14.0f, 18.0f } );

		this->load_family( this->cutive_mono, std::as_bytes( std::span{ resources::fonts::cutive_mono::font_data } ), { 15.0f, 18.0f, 22.0f } );
		this->load_family( this->indie_flower, std::as_bytes( std::span{ resources::fonts::indie_flower::font_data } ), { 13.0f, 16.0f, 20.0f } );
		this->load_family( this->press_start_2p, std::as_bytes( std::span{ resources::fonts::press_start_2p::font_data } ), { 9.0f, 11.0f, 14.0f } );
		this->load_family( this->rubik_spray_paint, std::as_bytes( std::span{ resources::fonts::rubik_spray_paint::font_data } ), { 13.0f, 16.0f, 20.0f } );
		this->set_gui_font( 0 );
	}

	void fonts::load_family( family_t& family, std::span<const std::byte> data, const std::array<float, static_cast< std::size_t >( size::count )>& sizes )
	{
		for ( auto i = 0ull; i < sizes.size( ); ++i )
		{
			family.sizes[ i ] = xdraw::load_font( data, sizes[ i ] );
		}
	}

	namespace {
		xdraw::font* get_cached_font( std::span<const std::byte> data, float size_px )
		{
			static std::unordered_map<std::uint64_t, xdraw::font*> s_font_cache;
			const auto key_size = static_cast<std::uint32_t>( std::clamp( std::round( size_px ), 8.0f, 96.0f ) );
			const auto key = ( reinterpret_cast<std::uintptr_t>( data.data( ) ) ) ^ static_cast<std::uint64_t>( key_size );
			auto it = s_font_cache.find( key );
			if ( it != s_font_cache.end( ) )
				return it->second;

			auto* f = xdraw::load_font( data, static_cast<float>( key_size ) );
			s_font_cache[ key ] = f;
			return f;
		}
	}

	xdraw::font* fonts::get_inter_medium( float size_px )
	{
		return get_cached_font( std::as_bytes( std::span{ resources::fonts::inter::regular } ), size_px );
	}

	xdraw::font* fonts::get_inter_bold( float size_px )
	{
		return get_cached_font( std::as_bytes( std::span{ resources::fonts::inter::bold } ), size_px );
	}

	xdraw::font* fonts::get_nunito( float size_px )
	{
		return get_cached_font( std::as_bytes( std::span{ resources::fonts::nunito::semibold } ), size_px );
	}

	xdraw::font* fonts::get_comfortaa_medium( float size_px )
	{
		return get_cached_font( std::as_bytes( std::span{ resources::fonts::comfortaa::medium } ), size_px );
	}

	xdraw::font* fonts::get_comfortaa_bold( float size_px )
	{
		return get_cached_font( std::as_bytes( std::span{ resources::fonts::comfortaa::bold } ), size_px );
	}

	xdraw::font* fonts::get_indicator_font( float size_px )
	{
		static std::vector<std::byte> s_verdana_data{};
		static bool s_tried_loading = false;
		if ( !s_tried_loading )
		{
			s_tried_loading = true;
			const char* paths[] = {
				"C:\\Windows\\Fonts\\verdanab.ttf",
				"C:\\Windows\\Fonts\\tahomabd.ttf",
				"C:\\Windows\\Fonts\\verdana.ttf"
			};
			for ( const auto* p : paths )
			{
				std::ifstream stream( p, std::ios::binary | std::ios::ate );
				if ( stream.is_open( ) )
				{
					const auto sz = stream.tellg( );
					if ( sz > 0 )
					{
						s_verdana_data.resize( static_cast<std::size_t>( sz ) );
						stream.seekg( 0, std::ios::beg );
						stream.read( reinterpret_cast<char*>( s_verdana_data.data( ) ), sz );
						break;
					}
				}
			}
		}

		if ( !s_verdana_data.empty( ) )
		{
			return get_cached_font( std::span<const std::byte>( s_verdana_data ), size_px );
		}

		return get_cached_font( std::as_bytes( std::span{ resources::fonts::inter::bold } ), size_px );
	}

	xdraw::font* fonts::get_esp_font( int index, size font_size )
	{
		const auto i = static_cast<std::size_t>( font_size );
		const auto safe_index = std::clamp( index, 0, 8 );
		xdraw::font* selected{};
		switch ( safe_index )
		{
		case 1: selected = this->inter_medium[ font_size ]; break;
		case 2: selected = this->inter_bold[ font_size ]; break;
		case 3: selected = this->nunito_semibold[ font_size ]; break;
		case 4: selected = this->bricolage_grotesque[ font_size ]; break;
		case 5: selected = this->cutive_mono[ font_size ]; break;
		case 6: selected = this->indie_flower[ font_size ]; break;
		case 7: selected = this->press_start_2p[ font_size ]; break;
		case 8: selected = this->rubik_spray_paint[ font_size ]; break;
		default: selected = this->smallest_pixel7[ font_size ]; break;
		}
		if ( selected && selected->atlas_srv )
			return selected;

		auto* fallback = this->smallest_pixel7[ font_size ];
		return fallback && fallback->atlas_srv ? fallback : nullptr;
	}

	static std::unordered_map<int, fonts::family_t> s_loaded_gui_fonts;

	void fonts::set_gui_font( int index )
	{
		this->m_current_font_index = std::clamp( index, 0, 6 );

		if ( auto it = s_loaded_gui_fonts.find( this->m_current_font_index ); it != s_loaded_gui_fonts.end( ) )
		{
			this->gui_font = it->second;
			this->gui_font_bold = it->second;
			return;
		}

		switch ( this->m_current_font_index )
		{
		default:
		case 0:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::comfortaa::bold } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		case 1:
			this->gui_font = this->inter_medium;
			this->gui_font_bold = this->inter_bold;
			break;
		case 2:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::geist_mono::medium } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		case 3:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::jetbrains_mono::medium } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		case 4:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::merriweather_sans::medium } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		case 5:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::nunito::semibold } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		case 6:
			this->load_family( this->gui_font, std::as_bytes( std::span{ resources::fonts::quicksand::medium } ), { 13.0f, 16.0f, 20.0f } );
			this->gui_font_bold = this->gui_font;
			break;
		}

		s_loaded_gui_fonts[ this->m_current_font_index ] = this->gui_font;
		return;
	}
}
