#include <core/pch.hpp>
#include <core/settings.hpp>
#include <core/legacy_settings.hpp>
#include <core/memory.hpp>
#include <game/systems.hpp>
#include <game/hooks.hpp>
#include <features/features.hpp>
#include <features/visuals/legacy_esp.hpp>
#include <ui/render_mgr.hpp>
#include <ui/legacy_menu.hpp>

#include <imgui.h>
#include <imgui_impl_dx11.h>
#include <imgui_impl_win32.h>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler( HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam );

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace legacy_ui {

	namespace {

		bool g_ready{};

		void init_fonts( )
		{
			auto& io = ImGui::GetIO( );
			io.Fonts->Clear( );

			const char* candidates[] = {
				"C:\\Windows\\Fonts\\segoeui.ttf",
				"C:\\Windows\\Fonts\\arial.ttf",
				"C:\\Windows\\Fonts\\tahoma.ttf"
			};

			ImFont* loaded = nullptr;
			for ( const char* path : candidates )
			{
				if ( GetFileAttributesA( path ) == INVALID_FILE_ATTRIBUTES )
				{
					continue;
				}

				ImFontConfig cfg{};
				cfg.OversampleH = 3;
				cfg.OversampleV = 2;
				cfg.PixelSnapH = false;
				loaded = io.Fonts->AddFontFromFileTTF( path, 15.5f, &cfg, io.Fonts->GetGlyphRangesCyrillic( ) );
				if ( loaded )
				{
					break;
				}
			}

			if ( loaded )
			{
				io.FontDefault = loaded;
			}
			else
			{
				io.Fonts->AddFontDefault( );
			}
		}

	}

	void initialize( void* device, void* context, void* hwnd )
	{
		if ( g_ready || !device || !context || !hwnd )
		{
			return;
		}

		ImGui::CreateContext( );
		auto& io = ImGui::GetIO( );
		io.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
		io.IniFilename = nullptr;
		ImGui::StyleColorsDark( );

		ImGui_ImplWin32_Init( hwnd );
		init_fonts( );
		ImGui_ImplDX11_Init( static_cast< ID3D11Device* >( device ), static_cast< ID3D11DeviceContext* >( context ) );
		g_ready = true;
	}

	void shutdown( )
	{
		if ( !g_ready )
		{
			return;
		}

		ImGui_ImplDX11_Shutdown( );
		ImGui_ImplWin32_Shutdown( );
		ImGui::DestroyContext( );
		g_ready = false;
	}

	void on_resize_before( )
	{
		if ( g_ready )
		{
			ImGui_ImplDX11_InvalidateDeviceObjects( );
		}
	}

	void on_resize_after( )
	{
		if ( g_ready )
		{
			ImGui_ImplDX11_CreateDeviceObjects( );
		}
	}

	void new_frame( )
	{
		if ( !g_ready )
		{
			return;
		}

		ImGui_ImplDX11_NewFrame( );
		ImGui_ImplWin32_NewFrame( );
		ImGui::GetIO( ).MouseDrawCursor = rendering::g_menu.is_open( );
		ImGui::NewFrame( );

		features::esp::legacy::render( ImGui::GetBackgroundDrawList( ) );
	}

	void present( )
	{
		if ( !g_ready )
		{
			return;
		}

		ImGui::Render( );
		ImGui_ImplDX11_RenderDrawData( ImGui::GetDrawData( ) );
	}

	bool wndproc( void* hwnd, unsigned msg, std::uintptr_t wp, std::intptr_t lp )
	{
		if ( !g_ready )
		{
			return false;
		}

		return ImGui_ImplWin32_WndProcHandler( static_cast< HWND >( hwnd ), msg, static_cast< WPARAM >( wp ), static_cast< LPARAM >( lp ) ) != 0;
	}

}
namespace legacy_menu {

	namespace {

		constexpr ImU32 ColBg = IM_COL32( 6, 7, 10, 248 );
		constexpr ImU32 ColSidebar = IM_COL32( 4, 5, 8, 255 );
		constexpr ImU32 ColCard = IM_COL32( 12, 14, 19, 255 );
		constexpr ImU32 ColCardBorder = IM_COL32( 28, 32, 44, 255 );
		constexpr ImU32 ColBlue = IM_COL32( 16, 68, 224, 255 );
		constexpr ImU32 ColBlueDark = IM_COL32( 12, 34, 96, 255 );
		constexpr ImU32 ColText = IM_COL32( 242, 244, 250, 255 );
		constexpr ImU32 ColMuted = IM_COL32( 140, 146, 165, 255 );

		bool g_ru{};
		int s_active_tab{};
		int s_active_subtab{};
		int s_rage_group{};

		inline const char* TR( const char* en, const char* ru )
		{
			return g_ru ? ru : en;
		}

		void draw_chamfer_frame( ImDrawList* dl, ImVec2 p0, ImVec2 p1, float cut, ImU32 fill, ImU32 border )
		{
			ImVec2 pts[ 8 ]{
				{ p0.x + cut, p0.y }, { p1.x - cut, p0.y }, { p1.x, p0.y + cut }, { p1.x, p1.y - cut },
				{ p1.x - cut, p1.y }, { p0.x + cut, p1.y }, { p0.x, p1.y - cut }, { p0.x, p0.y + cut }
			};
			dl->AddConvexPolyFilled( pts, 8, fill );
			dl->AddPolyline( pts, 8, border, ImDrawFlags_Closed, 1.0f );
		}

		void draw_chamfer_left( ImDrawList* dl, ImVec2 p0, ImVec2 p1, float cut, ImU32 fill )
		{
			ImVec2 pts[ 6 ]{
				{ p0.x + cut, p0.y }, { p1.x, p0.y }, { p1.x, p1.y }, { p0.x + cut, p1.y }, { p0.x, p1.y - cut }, { p0.x, p0.y + cut }
			};
			dl->AddConvexPolyFilled( pts, 6, fill );
		}

		void draw_toggle_switch( ImDrawList* dl, ImVec2 pos, bool on )
		{
			const float w = 36.0f, h = 18.0f;
			const ImU32 track = on ? IM_COL32( 248, 250, 255, 255 ) : IM_COL32( 26, 29, 40, 255 );
			const ImU32 knob = on ? ColBlue : IM_COL32( 130, 136, 154, 255 );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), track, 1.0f );
			const float kw = 12.0f;
			const float kx = on ? ( pos.x + w - 3.0f - kw ) : ( pos.x + 3.0f );
			dl->AddRectFilled( ImVec2( kx, pos.y + 3.0f ), ImVec2( kx + kw, pos.y + h - 3.0f ), knob, 1.0f );
		}

		void draw_corner_frame( ImDrawList* dl, ImVec2 c, float r, float len, ImU32 col )
		{
			dl->AddLine( ImVec2( c.x - r, c.y - r ), ImVec2( c.x - r + len, c.y - r ), col, 1.4f );
			dl->AddLine( ImVec2( c.x - r, c.y - r ), ImVec2( c.x - r, c.y - r + len ), col, 1.4f );
			dl->AddLine( ImVec2( c.x + r, c.y - r ), ImVec2( c.x + r - len, c.y - r ), col, 1.4f );
			dl->AddLine( ImVec2( c.x + r, c.y - r ), ImVec2( c.x + r, c.y - r + len ), col, 1.4f );
			dl->AddLine( ImVec2( c.x - r, c.y + r ), ImVec2( c.x - r + len, c.y + r ), col, 1.4f );
			dl->AddLine( ImVec2( c.x - r, c.y + r ), ImVec2( c.x - r, c.y + r - len ), col, 1.4f );
			dl->AddLine( ImVec2( c.x + r, c.y + r ), ImVec2( c.x + r - len, c.y + r ), col, 1.4f );
			dl->AddLine( ImVec2( c.x + r, c.y + r ), ImVec2( c.x + r, c.y + r - len ), col, 1.4f );
		}

		void draw_sidebar_icon( ImDrawList* dl, int idx, ImVec2 c, ImU32 col )
		{
			switch ( idx )
			{
			case 0:
				dl->AddCircle( c, 7.2f, col, 20, 1.5f );
				dl->AddCircleFilled( c, 2.0f, col );
				dl->AddLine( ImVec2( c.x - 10.0f, c.y ), ImVec2( c.x - 4.2f, c.y ), col, 1.5f );
				dl->AddLine( ImVec2( c.x + 4.2f, c.y ), ImVec2( c.x + 10.0f, c.y ), col, 1.5f );
				dl->AddLine( ImVec2( c.x, c.y - 10.0f ), ImVec2( c.x, c.y - 4.2f ), col, 1.5f );
				dl->AddLine( ImVec2( c.x, c.y + 4.2f ), ImVec2( c.x, c.y + 10.0f ), col, 1.5f );
				break;
			case 1:
				dl->AddBezierQuadratic( ImVec2( c.x - 9.5f, c.y ), ImVec2( c.x, c.y - 8.5f ), ImVec2( c.x + 9.5f, c.y ), col, 1.5f );
				dl->AddBezierQuadratic( ImVec2( c.x - 9.5f, c.y ), ImVec2( c.x, c.y + 8.5f ), ImVec2( c.x + 9.5f, c.y ), col, 1.5f );
				dl->AddCircleFilled( c, 3.0f, col );
				break;
			case 2:
				draw_corner_frame( dl, c, 9.0f, 3.8f, col );
				dl->AddCircleFilled( ImVec2( c.x, c.y - 2.6f ), 2.3f, col );
				dl->AddRectFilled( ImVec2( c.x - 3.0f, c.y + 0.8f ), ImVec2( c.x + 3.0f, c.y + 5.6f ), col, 1.0f );
				break;
			case 3:
				draw_corner_frame( dl, c, 9.0f, 3.8f, col );
				dl->AddCircle( c, 4.5f, col, 16, 1.4f );
				dl->AddLine( ImVec2( c.x - 4.5f, c.y ), ImVec2( c.x + 4.5f, c.y ), col, 1.2f );
				break;
			case 4:
				draw_corner_frame( dl, c, 9.0f, 3.8f, col );
				dl->AddTriangleFilled( ImVec2( c.x - 5.5f, c.y + 4.5f ), ImVec2( c.x - 0.5f, c.y - 3.5f ), ImVec2( c.x + 3.5f, c.y + 4.5f ), col );
				dl->AddTriangleFilled( ImVec2( c.x + 0.5f, c.y + 4.5f ), ImVec2( c.x + 3.5f, c.y - 1.0f ), ImVec2( c.x + 6.5f, c.y + 4.5f ), col );
				break;
			case 5:
				dl->AddLine( ImVec2( c.x - 8.5f, c.y - 1.5f ), ImVec2( c.x + 8.5f, c.y - 1.5f ), col, 2.2f );
				dl->AddLine( ImVec2( c.x - 4.0f, c.y - 1.5f ), ImVec2( c.x - 6.0f, c.y + 5.5f ), col, 2.2f );
				dl->AddLine( ImVec2( c.x + 1.0f, c.y - 1.5f ), ImVec2( c.x + 1.0f, c.y + 2.5f ), col, 1.5f );
				break;
			case 6:
				for ( int row = -1; row <= 1; ++row )
				{
					const float y = c.y + row * 5.0f;
					dl->AddRectFilled( ImVec2( c.x - 8.0f, y - 1.0f ), ImVec2( c.x - 5.5f, y + 1.0f ), col );
					dl->AddLine( ImVec2( c.x - 3.0f, y ), ImVec2( c.x + 8.0f, y ), col, 1.6f );
				}
				break;
			case 7:
				dl->AddCircle( c, 5.2f, col, 16, 1.6f );
				dl->AddCircleFilled( c, 1.8f, col );
				for ( int k = 0; k < 8; ++k )
				{
					const float a = k * ( 3.14159265f * 0.25f );
					dl->AddLine( ImVec2( c.x + std::cos( a ) * 6.0f, c.y + std::sin( a ) * 6.0f ), ImVec2( c.x + std::cos( a ) * 8.6f, c.y + std::sin( a ) * 8.6f ), col, 1.8f );
				}
				break;
			default: break;
			}
		}




		struct column_layout
		{
			float x[ 2 ]{}, w{}, y[ 2 ]{};

			void begin( float start_x, float start_y, float width )
			{
				w = ( width - 12.0f ) * 0.5f;
				x[ 0 ] = start_x;
				x[ 1 ] = start_x + w + 12.0f;
				y[ 0 ] = y[ 1 ] = start_y;
			}

			[[nodiscard]] ImVec2 pos( int col ) const { return ImVec2( x[ col ], y[ col ] ); }
			void advance( int col, float h ) { y[ col ] += h + 8.0f; }
		};

		void reset_cursor( ImVec2 pos, float h )
		{
			ImGui::SetCursorScreenPos( ImVec2( pos.x, pos.y + h + 8.0f ) );
		}

		bool hero_banner( ImVec2 pos, float w, const char* id, const char* title, bool& enabled, const char* badge, bool* badge_clicked )
		{
			const float h = 44.0f;
			ImGui::PushID( id );
			auto dl = ImGui::GetWindowDrawList( );
			const ImU32 bg = enabled ? ColBlue : ColBlueDark;
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), bg, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), IM_COL32( 45, 105, 255, 145 ), 1.0f );
			dl->AddText( ImVec2( pos.x + 14.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColText, title );

			const float switch_x = pos.x + w - 50.0f;
			const float switch_y = pos.y + ( h - 18.0f ) * 0.5f;
			draw_toggle_switch( dl, ImVec2( switch_x, switch_y ), enabled );

			bool badge_hit = false;
			if ( badge && badge[ 0 ] )
			{
				const auto bsz = ImGui::CalcTextSize( badge );
				const float bw = (std::max)( 38.0f, bsz.x + 14.0f );
				const float bh = 20.0f;
				const float bx = switch_x - bw - 10.0f;
				const float by = pos.y + ( h - bh ) * 0.5f;
				dl->AddRectFilled( ImVec2( bx, by ), ImVec2( bx + bw, by + bh ), IM_COL32( 8, 18, 56, 200 ), 1.0f );
				dl->AddRect( ImVec2( bx, by ), ImVec2( bx + bw, by + bh ), IM_COL32( 90, 140, 255, 130 ), 1.0f );
				dl->AddText( ImVec2( bx + ( bw - bsz.x ) * 0.5f, by + ( bh - bsz.y ) * 0.5f ), ColText, badge );
				ImGui::SetCursorScreenPos( ImVec2( bx, by ) );
				if ( ImGui::InvisibleButton( "##badge", ImVec2( bw, bh ) ) )
				{
					badge_hit = true;
				}
			}

			ImGui::SetCursorScreenPos( pos );
			bool toggled = false;
			if ( ImGui::InvisibleButton( "##hero", ImVec2( w, h ) ) && !badge_hit )
			{
				enabled = !enabled;
				toggled = true;
			}

			if ( badge_clicked )
			{
				*badge_clicked = badge_hit;
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return toggled;
		}

		bool toggle_card( ImVec2 pos, float w, const char* label, bool& value )
		{
			const float h = 42.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), value ? ColBlue : ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), value ? IM_COL32( 55, 115, 255, 150 ) : ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), value ? ColText : ColMuted, label );
			draw_toggle_switch( dl, ImVec2( pos.x + w - 48.0f, pos.y + ( h - 18.0f ) * 0.5f ), value );

			ImGui::SetCursorScreenPos( pos );
			const bool clicked = ImGui::InvisibleButton( "##card", ImVec2( w, h ) );
			if ( clicked )
			{
				value = !value;
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return clicked;
		}


		bool slider_card( ImVec2 pos, float w, const char* label, float& v, float vmin, float vmax, const char* fmt, float step = 0.0f )
		{
			const float h = 64.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + 10.0f ), ColMuted, label );

			char val_buf[ 32 ];
			std::snprintf( val_buf, sizeof( val_buf ), fmt, v );
			const auto vsz = ImGui::CalcTextSize( val_buf );
			dl->AddText( ImVec2( pos.x + w - 12.0f - vsz.x, pos.y + 10.0f ), ColText, val_buf );

			const float btn = 16.0f;
			const float row_y = pos.y + 37.0f;
			const float minus_x = pos.x + 12.0f;
			const float plus_x = pos.x + w - 12.0f - btn;
			const float bar_x0 = minus_x + btn + 8.0f;
			const float bar_x1 = plus_x - 8.0f;
			const float bar_w = (std::max)( 20.0f, bar_x1 - bar_x0 );
			if ( step <= 0.0f )
			{
				step = ( vmax - vmin ) * 0.01f;
			}

			dl->AddRectFilled( ImVec2( minus_x, row_y ), ImVec2( minus_x + btn, row_y + btn ), IM_COL32( 26, 29, 40, 255 ), 1.0f );
			dl->AddLine( ImVec2( minus_x + 4.0f, row_y + btn * 0.5f ), ImVec2( minus_x + btn - 4.0f, row_y + btn * 0.5f ), ColText, 1.5f );
			dl->AddRectFilled( ImVec2( plus_x, row_y ), ImVec2( plus_x + btn, row_y + btn ), IM_COL32( 26, 29, 40, 255 ), 1.0f );
			dl->AddLine( ImVec2( plus_x + 4.0f, row_y + btn * 0.5f ), ImVec2( plus_x + btn - 4.0f, row_y + btn * 0.5f ), ColText, 1.5f );
			dl->AddLine( ImVec2( plus_x + btn * 0.5f, row_y + 4.0f ), ImVec2( plus_x + btn * 0.5f, row_y + btn - 4.0f ), ColText, 1.5f );

			const float t = std::clamp( ( v - vmin ) / ( vmax - vmin ), 0.0f, 1.0f );
			const float track_y = row_y + btn * 0.5f - 1.5f;
			dl->AddRectFilled( ImVec2( bar_x0, track_y ), ImVec2( bar_x1, track_y + 3.0f ), IM_COL32( 34, 38, 52, 255 ), 1.0f );
			const float fill_x = bar_x0 + bar_w * t;
			dl->AddRectFilled( ImVec2( bar_x0, track_y ), ImVec2( fill_x, track_y + 3.0f ), ColText, 1.0f );
			dl->AddRectFilled( ImVec2( fill_x - 4.0f, row_y + 3.0f ), ImVec2( fill_x + 4.0f, row_y + btn - 3.0f ), ColText, 1.0f );

			bool changed = false;
			ImGui::SetCursorScreenPos( ImVec2( minus_x, row_y ) );
			if ( ImGui::InvisibleButton( "##minus", ImVec2( btn, btn ) ) )
			{
				v = std::clamp( v - step, vmin, vmax );
				changed = true;
			}
			ImGui::SetCursorScreenPos( ImVec2( plus_x, row_y ) );
			if ( ImGui::InvisibleButton( "##plus", ImVec2( btn, btn ) ) )
			{
				v = std::clamp( v + step, vmin, vmax );
				changed = true;
			}
			ImGui::SetCursorScreenPos( ImVec2( bar_x0, row_y ) );
			ImGui::InvisibleButton( "##track", ImVec2( bar_w, btn ) );
			if ( ImGui::IsItemActive( ) )
			{
				const float nt = std::clamp( ( ImGui::GetIO( ).MousePos.x - bar_x0 ) / bar_w, 0.0f, 1.0f );
				v = vmin + nt * ( vmax - vmin );
				changed = true;
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return changed;
		}

		bool slider_int_card( ImVec2 pos, float w, const char* label, int& value, int vmin, int vmax )
		{
			float fv = static_cast< float >( value );
			const float step = static_cast< float >( (std::max)( 1, ( vmax - vmin ) / 50 ) );
			if ( slider_card( pos, w, label, fv, static_cast< float >( vmin ), static_cast< float >( vmax ), "%.0f", step ) )
			{
				value = static_cast< int >( std::lround( fv ) );
				return true;
			}
			return false;
		}


		bool dropdown_card( ImVec2 pos, float w, const char* label, const std::vector<const char*>& items, int& index, float list_h = 260.0f )
		{
			const float h = 42.0f;
			const auto count = static_cast< int >( items.size( ) );
			if ( count <= 0 )
			{
				return false;
			}

			index = std::clamp( index, 0, count - 1 );

			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColMuted, label );

			const float gear = 20.0f;
			const float gx = pos.x + w - 12.0f - gear;
			const float gy = pos.y + ( h - gear ) * 0.5f;
			dl->AddRectFilled( ImVec2( gx, gy ), ImVec2( gx + gear, gy + gear ), IM_COL32( 28, 32, 44, 255 ), 1.0f );
			// chevron
			const float ccx = gx + gear * 0.5f;
			const float ccy = gy + gear * 0.5f;
			dl->AddLine( ImVec2( ccx - 4.0f, ccy - 2.0f ), ImVec2( ccx, ccy + 2.5f ), ColText, 1.6f );
			dl->AddLine( ImVec2( ccx, ccy + 2.5f ), ImVec2( ccx + 4.0f, ccy - 2.0f ), ColText, 1.6f );

			const char* value_text = items[ index ];
			const auto vsz = ImGui::CalcTextSize( value_text );
			dl->AddText( ImVec2( gx - 8.0f - vsz.x, pos.y + ( h - vsz.y ) * 0.5f ), ColText, value_text );

			ImGui::SetCursorScreenPos( pos );
			const bool clicked = ImGui::InvisibleButton( "##dd", ImVec2( w, h ) );
			if ( clicked )
			{
				ImGui::OpenPopup( "##ddpop" );
			}

			bool changed = false;
			if ( ImGui::BeginPopup( "##ddpop" ) )
			{
				const float popup_w = (std::max)( 140.0f, w - 16.0f );
				const float row_h = 22.0f;
				const auto visible_rows = (std::min)( count, 12 );
				const float child_h = (std::min)( list_h, visible_rows * row_h + 4.0f );

				if ( ImGui::BeginChild( "##ddlist", ImVec2( popup_w, child_h ), false ) )
				{
					for ( auto i = 0; i < count; ++i )
					{
						if ( ImGui::Selectable( items[ i ], i == index, 0, ImVec2( popup_w - 12.0f, row_h ) ) )
						{
							if ( index != i )
							{
								index = i;
								changed = true;
							}
							ImGui::CloseCurrentPopup( );
						}
					}
				}
				ImGui::EndChild( );
				ImGui::EndPopup( );
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return changed;
		}

		bool combo_card( ImVec2 pos, float w, const char* label, const char* const* names, int count, int& index )
		{
			if ( !names || count <= 0 )
			{
				return false;
			}

			index = std::clamp( index, 0, count - 1 );
			std::vector<const char*> items( names, names + count );
			return dropdown_card( pos, w, label, items, index );
		}

		[[nodiscard]] const char* key_name( int vk )
		{
			if ( vk <= 0 )
			{
				return "none";
			}
			const auto n = xui::vk_name( vk );
			return ( n && n[ 0 ] ) ? n : "key";
		}

		struct bind_capture
		{
			int* raw_key{};
			xui::bind_info* bind{};
			bool prev[ 256 ]{};
		};

		bind_capture g_capture{};

		[[nodiscard]] bool capture_active( )
		{
			return g_capture.raw_key != nullptr || g_capture.bind != nullptr;
		}

		[[nodiscard]] bool capturing_target( const int* raw, const xui::bind_info* bind )
		{
			return ( raw && g_capture.raw_key == raw ) || ( bind && g_capture.bind == bind );
		}

		void begin_capture( int* raw_key, xui::bind_info* bind )
		{
			g_capture.raw_key = raw_key;
			g_capture.bind = bind;
			for ( auto vk = 1; vk < 256; ++vk )
			{
				g_capture.prev[ vk ] = ( GetAsyncKeyState( vk ) & 0x8000 ) != 0;
			}
		}

		// resolves the bind that is waiting for a key press; returns true when captured
		bool poll_capture( )
		{
			if ( !capture_active( ) )
			{
				return false;
			}

			for ( auto vk = 1; vk < 256; ++vk )
			{
				if ( vk == VK_PACKET || vk == VK_CANCEL )
				{
					continue;
				}

				const bool down = ( GetAsyncKeyState( vk ) & 0x8000 ) != 0;
				const bool was_down = g_capture.prev[ vk ];
				g_capture.prev[ vk ] = down;

				if ( !down || was_down )
				{
					continue;
				}

				const int key = ( vk == VK_ESCAPE ) ? 0 : vk;

				if ( g_capture.raw_key )
				{
					*g_capture.raw_key = key;
				}
				if ( g_capture.bind )
				{
					g_capture.bind->key = key;
					if ( key == 0 )
					{
						g_capture.bind->active = false;
					}
				}

				g_capture = {};
				return true;
			}

			return false;
		}

		bool key_card( ImVec2 pos, float w, const char* label, int& vk )
		{
			const float h = 42.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );

			const bool listening = capturing_target( &vk, nullptr );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), listening ? ColBlueDark : ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), listening ? ColBlue : ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColMuted, label );

			const char* text = listening ? "PRESS KEY..." : key_name( vk );
			const auto vsz = ImGui::CalcTextSize( text );
			dl->AddText( ImVec2( pos.x + w - 12.0f - vsz.x, pos.y + ( h - vsz.y ) * 0.5f ), listening ? ColText : ColText, text );

			ImGui::SetCursorScreenPos( pos );
			const bool clicked = ImGui::InvisibleButton( "##bind", ImVec2( w, h ) );
			if ( clicked )
			{
				begin_capture( &vk, nullptr );
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return clicked;
		}

		bool bind_card( ImVec2 pos, float w, const char* label, xui::setting& s )
		{
			const float h = 42.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );

			const bool listening = capturing_target( nullptr, &s.bind );
			const bool bound = s.bind.key != 0 || listening;
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), listening ? ColBlueDark : ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), listening ? ColBlue : ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColMuted, label );

			const auto key_text = listening ? std::string{ "PRESS KEY..." } : std::string{ bound ? key_name( s.bind.key ) : "none" };
			const auto mode_text = std::string{ xui::binds::mode_name( s.bind.mode ) };
			const auto ksz = ImGui::CalcTextSize( key_text.c_str( ) );
			const auto msz = ImGui::CalcTextSize( mode_text.c_str( ) );

			const float key_x = pos.x + w - 12.0f - ksz.x;
			dl->AddText( ImVec2( key_x, pos.y + ( h - ksz.y ) * 0.5f ), ColText, key_text.c_str( ) );

			const float mode_x = key_x - 14.0f - msz.x;
			dl->AddText( ImVec2( mode_x, pos.y + ( h - msz.y ) * 0.5f ), ColMuted, mode_text.c_str( ) );

			// mode button (left of key text)
			ImGui::SetCursorScreenPos( ImVec2( mode_x - 6.0f, pos.y + 4.0f ) );
			if ( ImGui::InvisibleButton( "##bindmode", ImVec2( msz.x + 12.0f, h - 8.0f ) ) )
			{
				auto mode = static_cast< int >( s.bind.mode ) + 1;
				if ( mode > static_cast< int >( xui::bind_mode::always ) )
				{
					mode = 0;
				}
				s.bind.mode = static_cast< xui::bind_mode >( mode );
			}

			// key button (right part)
			ImGui::SetCursorScreenPos( ImVec2( key_x - 8.0f, pos.y + 4.0f ) );
			if ( ImGui::InvisibleButton( "##bindkey", ImVec2( ksz.x + 20.0f, h - 8.0f ) ) )
			{
				begin_capture( nullptr, &s.bind );
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return false;
		}

		bool color_card( ImVec2 pos, float w, const char* label, config::col& col )
		{
			const float h = 42.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), ColCardBorder, 1.0f );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColMuted, label );

			const float sw = 18.0f;
			const float sx = pos.x + w - 12.0f - sw;
			const float sy = pos.y + ( h - sw ) * 0.5f;
			const auto& c = col.value;
			dl->AddRectFilled( ImVec2( sx, sy ), ImVec2( sx + sw, sy + sw ), IM_COL32( c.r, c.g, c.b, 255 ), 1.0f );
			dl->AddRect( ImVec2( sx, sy ), ImVec2( sx + sw, sy + sw ), ColText, 1.0f );

			ImGui::SetCursorScreenPos( ImVec2( sx, sy ) );
			if ( ImGui::InvisibleButton( "##swatch", ImVec2( sw, sw ) ) )
			{
				ImGui::OpenPopup( "##colpop" );
			}

			if ( ImGui::BeginPopup( "##colpop" ) )
			{
				float rgba[ 4 ]{ c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f };
				if ( ImGui::ColorPicker4( "##pick", rgba, ImGuiColorEditFlags_NoSidePreview | ImGuiColorEditFlags_AlphaBar ) )
				{
					col.value = xdraw::color{ static_cast< std::uint8_t >( std::clamp( rgba[ 0 ], 0.0f, 1.0f ) * 255.0f ), static_cast< std::uint8_t >( std::clamp( rgba[ 1 ], 0.0f, 1.0f ) * 255.0f ), static_cast< std::uint8_t >( std::clamp( rgba[ 2 ], 0.0f, 1.0f ) * 255.0f ), static_cast< std::uint8_t >( std::clamp( rgba[ 3 ], 0.0f, 1.0f ) * 255.0f ) };
				}
				ImGui::EndPopup( );
			}

			reset_cursor( pos, h );
			ImGui::PopID( );
			return false;
		}

		bool small_button( ImVec2 pos, float w, float h, const char* label, ImU32 bg = ColBlue )
		{
			ImGui::PushID( label );
			const ImU32 base = bg;
			const ImU32 hov = IM_COL32( 40, 96, 255, 255 );
			ImGui::PushStyleColor( ImGuiCol_Button, ImGui::ColorConvertU32ToFloat4( base ) );
			ImGui::PushStyleColor( ImGuiCol_ButtonHovered, ImGui::ColorConvertU32ToFloat4( hov ) );
			ImGui::PushStyleColor( ImGuiCol_ButtonActive, ImGui::ColorConvertU32ToFloat4( ColBlueDark ) );
			ImGui::PushStyleColor( ImGuiCol_Text, ImGui::ColorConvertU32ToFloat4( ColText ) );
			ImGui::SetCursorScreenPos( pos );
			const bool clicked = ImGui::Button( label, ImVec2( w, h ) );
			ImGui::PopStyleColor( 4 );
			reset_cursor( pos, h );
			ImGui::PopID( );
			return clicked;
		}

		void info_text( ImVec2 pos, const char* text, ImU32 col = ColMuted )
		{
			ImGui::GetWindowDrawList( )->AddText( pos, col, text );
			reset_cursor( pos, ImGui::GetTextLineHeight( ) );
		}


		bool tgl( column_layout& g, int col, const char* label, xui::setting& s )
		{
			const bool clicked = toggle_card( g.pos( col ), g.w, label, s.value );
			g.advance( col, 42.0f );
			return clicked;
		}

		bool tglb( column_layout& g, int col, const char* label, bool& b )
		{
			const bool clicked = toggle_card( g.pos( col ), g.w, label, b );
			g.advance( col, 42.0f );
			return clicked;
		}

		void sld( column_layout& g, int col, const char* label, config::val<float>& v, float mn, float mx, const char* fmt, float step = 0.0f )
		{
			slider_card( g.pos( col ), g.w, label, v.value, mn, mx, fmt, step );
			g.advance( col, 64.0f );
		}

		bool sldf( column_layout& g, int col, const char* label, float& v, float mn, float mx, const char* fmt, float step = 0.0f )
		{
			const bool changed = slider_card( g.pos( col ), g.w, label, v, mn, mx, fmt, step );
			g.advance( col, 64.0f );
			return changed;
		}

		void sldi( column_layout& g, int col, const char* label, config::val<int>& v, int mn, int mx )
		{
			slider_int_card( g.pos( col ), g.w, label, v.value, mn, mx );
			g.advance( col, 64.0f );
		}

		bool sldfi( column_layout& g, int col, const char* label, int& v, int mn, int mx )
		{
			const bool changed = slider_int_card( g.pos( col ), g.w, label, v, mn, mx );
			g.advance( col, 64.0f );
			return changed;
		}

		void clr( column_layout& g, int col, const char* label, config::col& c )
		{
			color_card( g.pos( col ), g.w, label, c );
			g.advance( col, 42.0f );
		}

		void keyc( column_layout& g, int col, const char* label, int& vk )
		{
			key_card( g.pos( col ), g.w, label, vk );
			g.advance( col, 42.0f );
		}

		template<typename E>
		void cmb( column_layout& g, int col, const char* label, config::enm<E>& e, const char* const* names, int count )
		{
			int idx = static_cast< int >( e.value );
			if ( idx < 0 || idx >= count )
			{
				idx = 0;
			}

			combo_card( g.pos( col ), g.w, label, names, count, idx );
			e.value = static_cast< E >( idx );
			g.advance( col, 42.0f );
		}

		void cmbi( column_layout& g, int col, const char* label, int& idx, const char* const* names, int count )
		{
			if ( idx < 0 || idx >= count )
			{
				idx = 0;
			}

			combo_card( g.pos( col ), g.w, label, names, count, idx );
			g.advance( col, 42.0f );
		}

		void cmbs( column_layout& g, int col, const char* label, const std::vector<std::string>& names, int& idx, float list_h = 260.0f )
		{
			if ( names.empty( ) )
			{
				info_text( g.pos( col ), label );
				g.advance( col, ImGui::GetTextLineHeight( ) );
				return;
			}

			std::vector<const char*> ptrs;
			ptrs.reserve( names.size( ) );
			for ( const auto& n : names )
			{
				ptrs.push_back( n.c_str( ) );
			}

			idx = std::clamp( idx, 0, static_cast< int >( names.size( ) ) - 1 );
			dropdown_card( g.pos( col ), g.w, label, ptrs, idx, list_h );
			g.advance( col, 42.0f );
		}

		void note( column_layout& g, int col, const char* text )
		{
			info_text( g.pos( col ), text );
			g.advance( col, ImGui::GetTextLineHeight( ) );
		}


		void page_shooting( float x, float y, float w )
		{
			auto& aim = features::combat::g_our_aim.cfg( );
			column_layout g{};

			if ( s_active_subtab == 0 )
			{
				hero_banner( ImVec2( x, y ), w, "aim_hero", aim.enabled.value ? "Enable: Vector aimbot" : "Disable: Vector aimbot", aim.enabled.value, key_name( aim.key.value ), nullptr );
				g.begin( x, y + 52.0f, w );

				sld( g, 0, "DISTANCE (M)", aim.max_distance, 10.0f, 300.0f, "%.0f", 5.0f );
				sld( g, 1, "RADIUS (FOV)", aim.fov, 1.0f, 90.0f, "%.1f", 0.5f );
				sld( g, 0, "SMOOTH (1=LOCK, 10=SLOW)", aim.smooth, 1.0f, 10.0f, "%.1f", 0.1f );

				const char* bones[]{ "HEAD", "NECK", "CHEST", "STOMACH" };
				cmb( g, 1, "TARGET BONE", aim.aim_bone, bones, 4 );
				tgl( g, 0, "DRAW FOV", aim.draw_fov );
				keyc( g, 1, "AIM KEY", aim.key.value );
				clr( g, 0, "FOV COLOR", aim.fov_color );
			}
			else if ( s_active_subtab == 1 )
			{
				hero_banner( ImVec2( x, y ), w, "trig_hero", aim.triggerbot.value ? "Enable: Triggerbot" : "Disable: Triggerbot", aim.triggerbot.value, key_name( aim.trigger_key.value ), nullptr );
				g.begin( x, y + 52.0f, w );

				sldi( g, 0, "REACTION DELAY (MS)", aim.trigger_delay, 0, 250 );
				sld( g, 1, "TRIGGER FOV", aim.trigger_fov, 0.1f, 15.0f, "%.2f", 0.1f );
				keyc( g, 0, "TRIGGER KEY", aim.trigger_key.value );
			}
			else if ( s_active_subtab == 2 )
			{
				auto& rb = settings::g_combat.m_ragebot;
				hero_banner( ImVec2( x, y ), w, "rage_hero", rb.enabled.value ? "Enable: Ragebot" : "Disable: Ragebot", rb.enabled.value, "RAGE", nullptr );
				g.begin( x, y + 52.0f, w );

				const char* group_names[]{ "pistol", "smg", "rifle", "shotgun", "sniper", "lmg" };
				cmbi( g, 0, "weapon group", s_rage_group, group_names, 6 );
				s_rage_group = std::clamp( s_rage_group, 0, static_cast< int >( settings::combat::ragebot::k_group_count ) - 1 );
				auto& cfg = rb.groups[ s_rage_group ];

				tgl( g, 0, "silent", cfg.silent );
				tgl( g, 1, "autowall (no spread)", cfg.no_spread );
				tgl( g, 0, "force body aim", cfg.body_aim );
				tgl( g, 1, "baim if lethal", cfg.baim_if_lethal );
				tgl( g, 0, "doubletap", cfg.doubletap );
				tgl( g, 1, "double precision", cfg.double_precision );
				tgl( g, 0, "force shot on ground", cfg.force_shot );
				tgl( g, 1, "force shot in air", cfg.force_shot_air );
				tgl( g, 0, "autostop", cfg.autostop );
				tgl( g, 1, "dynamic point scale", cfg.dynamic_pointscale );

				tglb( g, 0, "hitbox: head", cfg.hitboxes.values[ 0 ] );
				tglb( g, 1, "hitbox: chest", cfg.hitboxes.values[ 1 ] );
				tglb( g, 0, "hitbox: stomach", cfg.hitboxes.values[ 2 ] );
				tglb( g, 1, "hitbox: arms", cfg.hitboxes.values[ 3 ] );
				tglb( g, 0, "hitbox: legs", cfg.hitboxes.values[ 4 ] );
				tglb( g, 1, "hitbox: feet", cfg.hitboxes.values[ 5 ] );

				sld( g, 0, "MAX FOV", cfg.max_fov, 0.0f, 180.0f, "%.0f", 1.0f );
				sldi( g, 1, "HIT CHANCE (%)", cfg.hitchance, 0, 100 );
				sldi( g, 0, "MIN DAMAGE", cfg.min_damage, 1, 130 );
				sld( g, 1, "POINT SCALE (%)", cfg.pointscale, 0.0f, 100.0f, "%.0f", 1.0f );

				tgl( g, 0, "min damage override", cfg.min_damage_override );
				sldi( g, 1, "min damage override value", cfg.min_damage_override_value, 1, 130 );
				tgl( g, 0, "hit chance override", cfg.hitchance_override );
				sldi( g, 1, "hit chance override value", cfg.hitchance_override_value, 0, 100 );

				tgl( g, 0, "peek visualization", cfg.peek_viz );
				tgl( g, 1, "debug multipoints", cfg.debug_multipoints );
			}
			else
			{
				auto& c = settings::g_combat;
				g.begin( x, y, w );

				tgl( g, 0, "auto revolver", c.m_autos.revolver );
				tgl( g, 1, "revolver on rmb", c.m_autos.revolver_secondary );
				tgl( g, 0, "auto scope", c.m_autos.scope );
				tgl( g, 1, "zeusbot", c.m_zeusbot.enabled );
				sld( g, 0, "zeusbot fov", c.m_zeusbot.max_fov, 1.0f, 180.0f, "%.0f", 5.0f );
				tgl( g, 1, "zeusbot drop after", c.m_zeusbot.drop_after );
				tgl( g, 0, "knifebot", c.m_knifebot.enabled );
				sld( g, 1, "knifebot fov", c.m_knifebot.max_fov, 1.0f, 180.0f, "%.0f", 5.0f );
				tgl( g, 0, "penetration crosshair", c.m_penetration_crosshair.enabled );
				tgl( g, 1, "pen crosshair glow", c.m_penetration_crosshair.glow );
			}
		}


		constexpr const char* k_cham_visible_names[]{
			"liquid", "metallic", "matte", "flat", "bloom", "outlines", "glow", "electric", "distortion", "hologram", "pearl", "lava", "glow 2", "wireframe",
			"pulsed electric", "water shimmer", "crystal", "fire", "halo", "flow", "dark matter", "data", "pbr", "plasma"
		};
		constexpr auto k_cham_visible_count = static_cast< int >( std::size( k_cham_visible_names ) );

		constexpr const char* k_cham_occluded_names[]{
			"liquid (iz)", "matte (iz)", "flat (iz)", "bloom (iz)", "outlines (iz)", "glow (iz)", "electric (iz)", "distortion (iz)", "hologram (iz)", "lava (iz)", "glow 2 (iz)", "wireframe (iz)",
			"metallic (iz)", "pulsed electric (iz)", "water shimmer (iz)", "crystal (iz)", "fire (iz)", "halo (iz)", "flow (iz)", "dark matter (iz)", "data (iz)", "pbr (iz)", "plasma (iz)"
		};
		constexpr auto k_cham_occluded_count = static_cast< int >( std::size( k_cham_occluded_names ) );

		void cham_layer_cards( column_layout& g, int& col, const char* label_prefix, settings::esp::chams_layer& layer, bool occluded, bool show_color = true )
		{
			char buf[ 96 ]{};

			std::snprintf( buf, sizeof( buf ), "%s enabled", label_prefix );
			tgl( g, col, buf, layer.enabled );
			col ^= 1;

			if ( show_color )
			{
				std::snprintf( buf, sizeof( buf ), "%s color", label_prefix );
				clr( g, col, buf, layer.color );
				col ^= 1;
			}

			std::snprintf( buf, sizeof( buf ), "%s material", label_prefix );
			int idx{};
			if ( occluded )
			{
				idx = static_cast< int >( layer.material.value ) - static_cast< int >( settings::esp::cham_ids::liquid_ignorez );
				if ( idx < 0 || idx >= k_cham_occluded_count )
				{
					idx = 2; // flat (iz)
				}

				combo_card( g.pos( col ), g.w, buf, k_cham_occluded_names, k_cham_occluded_count, idx );
				layer.material.value = static_cast< settings::esp::cham_ids >( idx + static_cast< int >( settings::esp::cham_ids::liquid_ignorez ) );
			}
			else
			{
				idx = static_cast< int >( layer.material.value );
				if ( idx < 0 || idx >= k_cham_visible_count )
				{
					idx = 3; // flat
				}

				combo_card( g.pos( col ), g.w, buf, k_cham_visible_names, k_cham_visible_count, idx );
				layer.material.value = static_cast< settings::esp::cham_ids >( idx );
			}
			g.advance( col, 42.0f );
			col ^= 1;
		}

		void cham_config_cards( column_layout& g, int& col, const char* title, settings::esp::chams_config& cfg, bool show_overlay = true )
		{
			char buf[ 96 ]{};

			tgl( g, col, title, cfg.enabled );
			col ^= 1;

			std::snprintf( buf, sizeof( buf ), "%s primary", title );
			cham_layer_cards( g, col, buf, cfg.primary, false );

			std::snprintf( buf, sizeof( buf ), "%s secondary", title );
			cham_layer_cards( g, col, buf, cfg.secondary, true );

			if ( show_overlay )
			{
				std::snprintf( buf, sizeof( buf ), "%s overlay", title );
				cham_layer_cards( g, col, buf, cfg.overlay, false );
			}
		}

		void page_visuals( float x, float y, float w )
		{
			column_layout g{};

			if ( s_active_subtab == 0 )
			{
				auto& e = settings::g_legacy_esp;
				hero_banner( ImVec2( x, y ), w, "esp_hero", e.enabled.value ? "Enable: Visuals ESP" : "Disable: Visuals ESP", e.enabled.value, "ESP", nullptr );
				g.begin( x, y + 52.0f, w );

				tgl( g, 0, "CORNER BOX", e.box );
				tgl( g, 1, "SKELETON", e.skeleton );
				tgl( g, 0, "HEALTH BAR", e.health_bar );
				tgl( g, 1, "HEAD DOT", e.head_dot );
				tgl( g, 0, "SNAPLINES", e.snaplines );
				tgl( g, 1, "DISTANCE & HP", e.distance_text );
				tgl( g, 0, "SHOW BONE IDS (DEBUG)", e.debug_bone_ids );
				sld( g, 1, "RENDER DISTANCE (M)", e.render_distance, 10.0f, 300.0f, "%.0f", 5.0f );
				sld( g, 0, "SKELETON THICKNESS", e.skeleton_thickness, 1.0f, 3.5f, "%.1f", 0.1f );
				clr( g, 1, "BOX COLOR", e.box_color );
				clr( g, 0, "SKELETON COLOR", e.skeleton_color );
				clr( g, 1, "HEAD DOT COLOR", e.head_dot_color );
				clr( g, 0, "SNAPLINE COLOR", e.snapline_color );
			}
			else if ( s_active_subtab == 1 )
			{
				auto& p = settings::g_esp.m_player;
				auto& ce = p.m_chams.enemy;
				auto& ct = p.m_chams.team;
				auto& vm = settings::g_esp.m_viewmodel;

				hero_banner( ImVec2( x, y ), w, "chams_hero", ce.enabled.value ? "Enable: Model Chams" : "Disable: Model Chams", ce.enabled.value, "3D", nullptr );
				g.begin( x, y + 52.0f, w );

				int col = 0;
				cham_config_cards( g, col, "enemy chams", ce );
				cham_config_cards( g, col, "team chams", ct );
				tgl( g, col, "enemy ragdoll chams", p.m_chams.enemy_ragdoll.enabled );
				col ^= 1;
				tgl( g, col, "team ragdoll chams", p.m_chams.team_ragdoll.enabled );
				col ^= 1;

				cham_config_cards( g, col, "backtrack chams", p.m_chams.backtrack );
				cham_config_cards( g, col, "onshot chams", p.m_chams.onshot );
				sld( g, col, "onshot fade time", p.m_chams.onshot_fade_time, 0.0f, 3.0f, "%.2f", 0.05f );
				col ^= 1;

				tgl( g, col, "damage flash", p.m_chams.damage.enabled );
				col ^= 1;
				clr( g, col, "damage flash color", p.m_chams.damage.color );
				col ^= 1;
				sld( g, col, "damage flash duration", p.m_chams.damage.duration, 0.05f, 2.0f, "%.2f", 0.05f );

				cham_config_cards( g, col, "local chams", p.m_chams.local );
				tgl( g, col, "local ragdoll chams", p.m_chams.local_ragdoll.enabled );
				col ^= 1;
				tgl( g, col, "local lower opacity", settings::g_esp.m_local_alpha.enabled );
				col ^= 1;
				sld( g, col, "local opacity", settings::g_esp.m_local_alpha.opacity, 0.05f, 1.0f, "%.2f", 0.05f );
				col ^= 1;

				cham_config_cards( g, col, "viewmodel weapon chams", vm.weapon );
				cham_config_cards( g, col, "viewmodel arms chams", vm.arms );
			}
			else
			{
				auto& glow = settings::g_esp.m_player.m_glow;
				hero_banner( ImVec2( x, y ), w, "glow_hero", glow.enemy.enabled.value ? "Enable: Player Glow" : "Disable: Player Glow", glow.enemy.enabled.value, "GLOW", nullptr );
				g.begin( x, y + 52.0f, w );

				clr( g, 0, "enemy glow color", glow.enemy.color );
				tgl( g, 1, "enemy ragdoll glow", glow.enemy_ragdoll.enabled );
				tgl( g, 0, "team glow", glow.team.enabled );
				clr( g, 1, "team glow color", glow.team.color );
				tgl( g, 0, "local glow", glow.local.enabled );
				clr( g, 1, "local glow color", glow.local.color );
			}
		}


		void page_player( float x, float y, float w )
		{
			column_layout g{};

			if ( s_active_subtab == 0 )
			{
				auto& m = settings::g_movement;
				g.begin( x, y, w );

				tgl( g, 0, "bhop", m.bhop );
				tgl( g, 1, "airstrafe", m.airstrafe );
				tgl( g, 0, "fully directional", m.airstrafe_fully_directional );
				tgl( g, 1, "jumpbug", m.jumpbug );
				tgl( g, 0, "fastladder", m.fastladder );
				tgl( g, 1, "ladder edgejump", m.ladder_edgejump );
				tgl( g, 0, "edgebug", m.edgebug );
				tgl( g, 1, "advanced edgebug", m.edgebug_advanced );
				tgl( g, 0, "edgebug include jump", m.edgebug_include_jump_steps );
				tgl( g, 1, "mini jump", m.mini_jump );
				tgl( g, 0, "long jump", m.long_jump );
				tgl( g, 1, "long jump adaptive cancel", m.long_jump_adaptive );
				tgl( g, 0, "crouch hop", m.crouch_hop );
				sld( g, 1, "slowwalk speed", m.slowwalk_speed, 1.0f, 100.0f, "%.0f", 1.0f );
				tgl( g, 0, "pixel surf", m.m_pixelsurf.enabled );
				tgl( g, 1, "pixel surf silent", m.m_pixelsurf.ps_silent );
				tgl( g, 0, "texture bug", m.m_texturebug.enabled );
				tgl( g, 1, "texture bug lock yaw", m.m_texturebug.lock_yaw );
				tgl( g, 0, "test strafer", m.m_test_strafer.enabled );
				tgl( g, 1, "velocity debug", m.m_velocity_debug.enabled );
				keyc( g, 0, "slowwalk key", m.slowwalk.bind.key );
			}
			else if ( s_active_subtab == 1 )
			{
				auto& aa = settings::g_combat.m_antiaim;
				hero_banner( ImVec2( x, y ), w, "aa_hero", aa.enabled.value ? "Enable: Anti-Aim" : "Disable: Anti-Aim", aa.enabled.value, "AA", nullptr );
				g.begin( x, y + 52.0f, w );

				const char* pitch_names[]{ "none", "down", "up", "custom" };
				cmb( g, 0, "pitch", aa.pitch, pitch_names, 4 );
				const char* yaw_names[]{ "backwards", "at targets", "spin" };
				cmb( g, 1, "yaw", aa.yaw, yaw_names, 3 );
				const char* jitter_names[]{ "none", "center", "offset", "3-way", "random" };
				cmb( g, 0, "yaw jitter", aa.jitter, jitter_names, 5 );
				sld( g, 1, "jitter range", aa.jitter_range, 0.0f, 180.0f, "%.0f", 1.0f );
				sld( g, 0, "yaw offset", aa.yaw_offset, -90.0f, 90.0f, "%.0f", 1.0f );
				sld( g, 1, "spin speed", aa.spin_speed, 1.0f, 180.0f, "%.0f", 1.0f );
				sld( g, 0, "custom pitch", aa.custom_pitch, -89.0f, 89.0f, "%.0f", 1.0f );
				tgl( g, 1, "at targets", aa.at_targets );
				tgl( g, 0, "compensate roll", aa.auto_yaw_adjust );
				tgl( g, 1, "force left", aa.manual_left );
				tgl( g, 0, "force right", aa.manual_right );
				bind_card( g.pos( 1 ), g.w, "force left bind", aa.manual_left );
				g.advance( 1, 42.0f );
				bind_card( g.pos( 0 ), g.w, "force right bind", aa.manual_right );
				g.advance( 0, 42.0f );
				tgl( g, 1, "hide onshot", aa.hide_shots );
				tgl( g, 0, "avoid backstab", aa.avoid_backstab );
				tgl( g, 1, "slide walk", aa.slidewalk );
				tgl( g, 0, "direction indicator", aa.direction_indicator );
				clr( g, 1, "indicator color", aa.direction_indicator_color );
				tgl( g, 0, "indicator glow", aa.direction_indicator_glow );
				sld( g, 1, "indicator glow strength", aa.direction_indicator_glow_strength, 0.05f, 1.0f, "%.2f", 0.05f );
			}
			else
			{
				auto& c = settings::g_combat;
				hero_banner( ImVec2( x, y ), w, "peek_hero", c.m_quickpeek.enabled.value ? "Enable: Quick Peek" : "Disable: Quick Peek", c.m_quickpeek.enabled.value, "PEEK", nullptr );
				g.begin( x, y + 52.0f, w );

				clr( g, 0, "quick peek color", c.m_quickpeek.color );
				clr( g, 1, "retracting color", c.m_quickpeek.retrack_color );
				tgl( g, 0, "duck peek", c.m_duckpeek.enabled );
				tgl( g, 1, "backtrack extrapolation", c.m_lagcomp.extrapolation );
				sldi( g, 0, "max backtrack ticks", c.m_lagcomp.max_backtrack_ticks, 1, 16 );
			}
		}


		void page_world( float x, float y, float w )
		{
			column_layout g{};

			if ( s_active_subtab == 0 )
			{
				auto& wr = settings::g_world;
				auto& we = wr.m_weather;
				auto& sc = wr.m_scene;
				g.begin( x, y, w );

				tgl( g, 0, "weather", we.enabled );
				const char* weather_names[]{ "snow", "rain", "stars" };
				cmb( g, 1, "weather type", we.type, weather_names, 3 );
				clr( g, 0, "weather color", we.color );
				tgl( g, 1, "weather fog", we.fog_enabled );
				sld( g, 0, "fog density", we.fog_density, 0.0f, 1.0f, "%.2f", 0.05f );
				sld( g, 1, "fog draw distance", we.fog_draw_distance, 500.0f, 20000.0f, "%.0f", 100.0f );
				clr( g, 0, "fog color", we.fog_color );
				tgl( g, 1, "wetness", we.wetness );
				sld( g, 0, "wetness density", we.wetness_density, 0.0f, 5.0f, "%.1f", 0.1f );
				sld( g, 1, "wetness speed", we.wetness_speed, 0.0f, 3.0f, "%.1f", 0.1f );
				tgl( g, 0, "wind", we.wind );
				sld( g, 1, "wind strength", we.wind_strength, 0.0f, 10.0f, "%.1f", 0.5f );
				sld( g, 0, "wind direction", we.wind_direction, 0.0f, 360.0f, "%.0f", 5.0f );
				sld( g, 1, "wind turbulence", we.wind_turbulence, 0.0f, 5.0f, "%.1f", 0.1f );

				if ( tgl( g, 0, "skybox material", sc.skybox.custom_skybox ) && sc.skybox.custom_skybox.value && sc.skybox.selected_skybox.value <= 0 )
				{
					sc.skybox.selected_skybox.value = 1;
				}
				{
					const auto& skyboxes = features::world::g_scene.get_skyboxes( );
					std::vector<std::string> names;
					names.reserve( skyboxes.size( ) );
					for ( const auto& skybox : skyboxes )
					{
						names.push_back( skybox.display_name );
					}

					cmbs( g, 1, "skybox", names, sc.skybox.selected_skybox.value, 260.0f );
					sc.skybox.selected_skybox.value = std::clamp(
						sc.skybox.selected_skybox.value, 0,
						( std::max )( 0, static_cast< int >( skyboxes.size( ) ) - 1 ) );
				}
				tgl( g, 1, "skybox color", sc.skybox.custom_color );
				clr( g, 0, "skybox color value", sc.skybox.skybox_color );
				clr( g, 1, "cloud color", sc.skybox.cloud_color );
				clr( g, 0, "sun color", sc.skybox.sun_color );

				tgl( g, 1, "lighting", sc.lighting );
				clr( g, 0, "lighting color", sc.lighting_color );
				sld( g, 1, "lighting intensity", sc.lighting_intensity, 0.0f, 2.0f, "%.2f", 0.05f );

				tgl( g, 0, "world color", sc.world_setting );
				clr( g, 1, "world color value", sc.world_color );
				tgl( g, 0, "bloom", sc.bloom );
				sld( g, 1, "bloom value", sc.bloom_value, 0.0f, 5.0f, "%.1f", 0.1f );
				tgl( g, 0, "gamma", sc.gamma );
				sld( g, 1, "gamma value", sc.gamma_value, 0.5f, 4.0f, "%.2f", 0.05f );
				tgl( g, 0, "ambient", sc.ambient );
				clr( g, 1, "ambient color", sc.ambient_color );
				sld( g, 0, "ambient intensity", sc.ambient_intensity, 0.0f, 3.0f, "%.2f", 0.05f );

				tgl( g, 1, "depth of field", sc.dof );
				sld( g, 0, "dof near blurry", sc.dof_near_blurry, 0.0f, 50.0f, "%.1f", 0.5f );
				sld( g, 1, "dof near crisp", sc.dof_near_crisp, 0.0f, 100.0f, "%.1f", 0.5f );
				sld( g, 0, "dof far crisp", sc.dof_far_crisp, 100.0f, 3000.0f, "%.0f", 10.0f );
				sld( g, 1, "dof far blurry", sc.dof_far_blurry, 100.0f, 5000.0f, "%.0f", 10.0f );

				tgl( g, 0, "motion blur", sc.motion_blur );
				sld( g, 1, "motion blur strength", sc.motion_blur_strength, 0.1f, 3.0f, "%.2f", 0.05f );

				tgl( g, 0, "screen rain drops", sc.screen_rain );
				sld( g, 1, "rain amount", sc.screen_rain_amount, 0.0f, 1.0f, "%.2f", 0.05f );
				sld( g, 0, "rain speed", sc.screen_rain_speed, 0.0f, 3.0f, "%.1f", 0.1f );
				sld( g, 1, "rain trails", sc.screen_rain_trails, 0.0f, 1.0f, "%.2f", 0.05f );
				sld( g, 0, "rain drop size", sc.screen_rain_size, 0.5f, 2.0f, "%.2f", 0.05f );
				sld( g, 1, "rain opacity", sc.screen_rain_opacity, 0.2f, 2.0f, "%.2f", 0.05f );
				sld( g, 0, "rain glass blur", sc.screen_rain_blur, 0.0f, 2.0f, "%.2f", 0.05f );

				tgl( g, 1, "chromatic aberration", sc.chromatic_aberration );
				sld( g, 0, "chromatic amount", sc.chromatic_aberration_value, 0.0f, 20.0f, "%.1f", 0.5f );
				tgl( g, 1, "color correction", sc.color_correction );
				sld( g, 0, "cc saturation", sc.color_correction_saturation, 0.0f, 2.0f, "%.2f", 0.05f );
				sld( g, 1, "cc contrast", sc.color_correction_contrast, 0.5f, 1.5f, "%.2f", 0.05f );
				sld( g, 0, "cc warmth", sc.color_correction_warmth, -1.0f, 1.0f, "%.2f", 0.05f );

				tgl( g, 1, "movement trails", wr.m_trails.enabled );
				sld( g, 0, "trail width", wr.m_trails.width, 1.0f, 40.0f, "%.0f", 1.0f );
				sld( g, 1, "trail length", wr.m_trails.length, 0.5f, 10.0f, "%.1f", 0.5f );
				tgl( g, 0, "trail glow", wr.m_trails.glow );
			}
			else if ( s_active_subtab == 1 )
			{
				auto& r = settings::g_misc.m_removals;
				g.begin( x, y, w );

				tgl( g, 0, "remove crosshair", r.crosshair );
				tgl( g, 1, "force crosshair", r.force_crosshair );
				tgl( g, 0, "remove scope", r.scope );
				tgl( g, 1, "scope lines", r.scope_lines );
				clr( g, 0, "scope lines color", r.scope_lines_color );
				tgl( g, 1, "remove skybox fog", r.skybox_fog );
				tgl( g, 0, "remove overhead", r.overhead );
				tgl( g, 1, "remove legs", r.legs );
				tgl( g, 0, "remove 3d skybox", r.skybox_3d );
				tgl( g, 1, "remove recoil", r.recoil );
				tgl( g, 0, "remove decals", r.decals );
				tgl( g, 1, "remove smoke", r.smoke );
				sld( g, 0, "flash alpha", r.flash_alpha, 0.0f, 255.0f, "%.0f", 5.0f );
				tgl( g, 1, "remove bobbing", r.bobbing );
				sld( g, 0, "bobbing modifier", r.bobbing_modifier, 0.0f, 10.0f, "%.1f", 0.5f );
				tgl( g, 1, "hands sway", r.hands_sway );
				tgl( g, 0, "remove team intro", r.team_intro );
				tgl( g, 1, "remove post-processing", r.post_processing );
				tgl( g, 0, "remove shadows", r.shadows );
			}
			else
			{
				auto& it = settings::g_esp.m_item;
				auto& pr = settings::g_esp.m_projectile;
				g.begin( x, y, w );

				tgl( g, 0, "item esp", it.m_overlay.enabled );
				tgl( g, 1, "item esp: pistol", it.m_overlay.pistol );
				tgl( g, 0, "item esp: smg", it.m_overlay.smg );
				tgl( g, 1, "item esp: rifle", it.m_overlay.rifle );
				tgl( g, 0, "item esp: shotgun", it.m_overlay.shotgun );
				tgl( g, 1, "item esp: sniper", it.m_overlay.sniper );
				tgl( g, 0, "item esp: utility", it.m_overlay.utility );
				tgl( g, 1, "item chams", it.m_chams.enabled );
				tgl( g, 0, "item glow", it.m_glow.enabled );
				tgl( g, 1, "projectile esp", pr.m_overlay.enabled );
				tgl( g, 0, "nade: he grenade", pr.m_overlay.he_grenade );
				tgl( g, 1, "nade: flashbang", pr.m_overlay.flashbang );
				tgl( g, 0, "nade: smoke", pr.m_overlay.smoke );
				tgl( g, 1, "nade: molotov", pr.m_overlay.molotov );
				tgl( g, 0, "nade: decoy", pr.m_overlay.decoy );
				tgl( g, 1, "nade: inferno", pr.m_overlay.inferno );
				clr( g, 0, "inferno fill color", pr.m_overlay.m_infernos.fill_color );
				clr( g, 1, "inferno outline color", pr.m_overlay.m_infernos.outline_color );
				tgl( g, 0, "bomb timer", settings::g_esp.m_other.bomb_timer );
				tgl( g, 1, "spectator list", settings::g_esp.m_other.spectator_list );
			}
		}


		void page_effects( float x, float y, float w )
		{
			column_layout g{};

			if ( s_active_subtab == 0 )
			{
				auto& cam = settings::g_misc.m_camera;
				auto& vm = settings::g_misc.m_viewmodel_adjust;
				hero_banner( ImVec2( x, y ), w, "cam_hero", cam.change_fov.value ? "Enable: Custom FOV" : "Disable: Custom FOV", cam.change_fov.value, "CAM", nullptr );
				g.begin( x, y + 52.0f, w );

				sld( g, 0, "CAMERA FOV", cam.fov, 60.0f, 140.0f, "%.0f", 1.0f );
				tgl( g, 1, "scoped fov override", cam.scoped_fov_override );
				sld( g, 0, "SCOPED FOV", cam.scoped_fov, 10.0f, 90.0f, "%.0f", 1.0f );
				tgl( g, 1, "third person", cam.thirdperson );
				bind_card( g.pos( 1 ), g.w, "third person bind", cam.thirdperson );
				g.advance( 1, 42.0f );
				sld( g, 0, "THIRD PERSON DIST", cam.thirdperson_distance, 40.0f, 400.0f, "%.0f", 5.0f );
				sld( g, 1, "thirdperson hull size", cam.thirdperson_hull_size, 2.0f, 40.0f, "%.0f", 1.0f );
				tgl( g, 0, "smooth thirdperson", cam.smooth_transition );
				sld( g, 1, "smooth speed", cam.smooth_speed, 1.0f, 30.0f, "%.1f", 0.5f );
				tgl( g, 0, "custom aspect ratio", cam.change_aspect_ratio );
				sld( g, 1, "aspect ratio", cam.aspect_ratio, 1.0f, 2.4f, "%.2f", 0.01f );
				tgl( g, 0, "viewmodel adjust", vm.enabled );
				sld( g, 1, "viewmodel fov", vm.fov, 30.0f, 100.0f, "%.0f", 1.0f );
				sld( g, 0, "viewmodel offset x", vm.offset_x, -10.0f, 10.0f, "%.1f", 0.5f );
				sld( g, 1, "viewmodel offset y", vm.offset_y, -10.0f, 10.0f, "%.1f", 0.5f );
				sld( g, 0, "viewmodel offset z", vm.offset_z, -10.0f, 10.0f, "%.1f", 0.5f );
			}
			else if ( s_active_subtab == 1 )
			{
				auto& h = settings::g_misc.m_hud;
				auto& m = settings::g_misc;
				g.begin( x, y, w );

				tgl( g, 0, "sniper crosshair", h.m_sniper_crosshair.enabled );
				tgl( g, 1, "scope overlay", h.m_scope.enabled );
				tgl( g, 0, "scope full screen", h.m_scope.full_screen );
				clr( g, 1, "scope color", h.m_scope.color );
				sld( g, 0, "scope line length", h.m_scope.line_length, 20.0f, 400.0f, "%.0f", 5.0f );
				tgl( g, 1, "hat", h.m_hat.enabled );
				const char* hat_names[]{ "kasa", "bucket" };
				cmb( g, 0, "hat type", h.m_hat.type, hat_names, 2 );
				clr( g, 1, "hat color", h.m_hat.color );
				tgl( g, 0, "hat glow", h.m_hat.glow );
				tgl( g, 1, "velocity counter", h.m_velocity.counter );
				tgl( g, 0, "velocity chart", h.m_velocity.chart );
				clr( g, 1, "velocity color", h.m_velocity.color );
				tgl( g, 0, "watermark", m.m_watermark.enabled );
				tgl( g, 1, "watermark fps", m.m_watermark.show_fps );
				tgl( g, 0, "movement indicators", m.m_indicators.movement );
				tgl( g, 1, "keystrokes", m.m_indicators.keystrokes );
				tgl( g, 0, "velocity indicator", m.m_indicators.velocity );
				tgl( g, 1, "velocity graph", m.m_indicators.velocity_graph );
				clr( g, 0, "hud accent", m.m_hud_accent.color );
			}
			else
			{
				auto& i = settings::g_misc.m_impacts;
				auto& m = settings::g_misc;
				g.begin( x, y, w );

				tgl( g, 0, "hit logs", i.hit_log );
				tgl( g, 1, "console logs", i.console_log );
				tgl( g, 0, "chat logs", i.chat_log );
				tgl( g, 1, "miss logs", i.miss_log );
				tgl( g, 0, "hit sound", i.hit_sound );
				tgl( g, 1, "death sound", i.death_sound );
				tgl( g, 0, "hit effect", i.hit_effect );
				clr( g, 1, "hit effect color", i.hit_effect_color );
				tgl( g, 0, "death effect", i.death_effect );
				tgl( g, 1, "bullet impacts", i.bullet_impact_effect );
				tgl( g, 0, "bullet tracers", i.bullet_tracers );
				clr( g, 1, "bullet tracer color", i.bullet_tracer_color );
				tgl( g, 0, "hit marker", i.hit_marker );
				clr( g, 1, "hit marker color", i.hit_marker_color );
				tgl( g, 0, "dynamic light", m.m_dlight.enabled );
				clr( g, 1, "dlight color", m.m_dlight.color );
				sld( g, 0, "dlight radius", m.m_dlight.radius, 50.0f, 1000.0f, "%.0f", 25.0f );
				tgl( g, 1, "projectile trajectory", m.m_projectile_trajectory.enabled );
				tgl( g, 0, "straight throw", m.m_projectile_trajectory.straight_throw );
				tgl( g, 1, "chromatic aberration", m.m_post_process.m_chromatic_aberration.enabled );
				tgl( g, 0, "music player", m.m_music_player.enabled );
				sld( g, 1, "music volume", m.m_music_player.volume, 0.0f, 100.0f, "%.0f", 5.0f );
			}
		}


		void text_input_card( ImVec2 pos, float w, const char* label, char* buf, std::size_t buf_size, const char* hint )
		{
			const float h = 42.0f;
			ImGui::PushID( label );
			auto dl = ImGui::GetWindowDrawList( );
			dl->AddRectFilled( pos, ImVec2( pos.x + w, pos.y + h ), ColCard, 1.0f );
			dl->AddRect( pos, ImVec2( pos.x + w, pos.y + h ), ColCardBorder, 1.0f );
			const auto lsz = ImGui::CalcTextSize( label );
			dl->AddText( ImVec2( pos.x + 12.0f, pos.y + ( h - ImGui::GetTextLineHeight( ) ) * 0.5f ), ColMuted, label );

			const float field_x = pos.x + 12.0f + lsz.x + 14.0f;
			const float field_w = (std::max)( 40.0f, pos.x + w - 12.0f - field_x );
			ImGui::SetCursorScreenPos( ImVec2( field_x, pos.y + 9.0f ) );
			ImGui::PushStyleColor( ImGuiCol_FrameBg, ImVec4( 0.06f, 0.07f, 0.10f, 1.0f ) );
			ImGui::PushStyleColor( ImGuiCol_Text, ImVec4( 0.95f, 0.95f, 0.98f, 1.0f ) );
			ImGui::PushStyleColor( ImGuiCol_TextDisabled, ImVec4( 0.45f, 0.47f, 0.55f, 1.0f ) );
			ImGui::SetNextItemWidth( field_w );
			ImGui::InputTextWithHint( "##ti", hint, buf, buf_size );
			ImGui::PopStyleColor( 3 );

			reset_cursor( pos, h );
			ImGui::PopID( );
		}

		std::string to_ascii( const std::wstring& value )
		{
			std::string out;
			out.reserve( value.size( ) );
			for ( const auto c : value )
			{
				out.push_back( c < 128 ? static_cast< char >( c ) : '?' );
			}
			return out;
		}

		std::wstring to_wide( const std::string& value )
		{
			return std::wstring( value.begin( ), value.end( ) );
		}

		void page_skins( float x, float y, float w )
		{
			auto& econ = features::changer::g_econ_item_system;
			auto& skin_map = settings::g_changer.skins.data;
			auto& changer = features::changer::g_inventory_changer;

			column_layout g{};
			g.begin( x, y, w );

			if ( s_active_subtab <= 2 )
			{
				const auto subtab = std::clamp( s_active_subtab, 0, 2 );
				const auto& list = subtab == 0 ? econ.guns( ) : subtab == 1 ? econ.knives( ) : econ.gloves( );

				if ( list.empty( ) )
				{
					note( g, 0, "econ catalog is not loaded yet (join a map first)" );
					return;
				}

				static int s_weapon_index[ 3 ]{ 0, 0, 0 };
				auto& weapon_index = s_weapon_index[ subtab ];
				weapon_index = std::clamp( weapon_index, 0, static_cast< int >( list.size( ) ) - 1 );

				std::vector<std::string> weapon_names;
				weapon_names.reserve( list.size( ) );
				for ( const auto* def : list )
				{
					auto label = def->localized_name.empty( ) ? def->name : def->localized_name;
					if ( label.empty( ) )
					{
						label = std::to_string( def->def_index );
					}
					weapon_names.push_back( std::move( label ) );
				}

				cmbs( g, 0, "weapon", weapon_names, weapon_index, 240.0f );

				const auto* def = list[ static_cast< std::size_t >( weapon_index ) ];
				if ( !def )
				{
					return;
				}

				std::unordered_set<int> valid_ids;
				for ( const auto& entry : econ.skins( ) )
				{
					if ( entry.def_index == def->def_index )
					{
						valid_ids.insert( entry.paint_kit_id );
					}
				}

				std::vector<const features::changer::econ_item_system::paint_kit*> kits;
				kits.reserve( valid_ids.empty( ) ? econ.paint_kits( ).size( ) : valid_ids.size( ) );
				for ( const auto& p : econ.paint_kits( ) )
				{
					if ( valid_ids.empty( ) || valid_ids.contains( p.id ) )
					{
						kits.push_back( &p );
					}
				}

				auto it = skin_map.find( def->def_index );
				const bool has_skin = it != skin_map.end( );

				int kit_index{ -1 };
				if ( has_skin )
				{
					for ( auto i = 0; i < static_cast< int >( kits.size( ) ); ++i )
					{
						if ( kits[ static_cast< std::size_t >( i ) ]->id == it->second.paint_kit_id )
						{
							kit_index = i;
							break;
						}
					}
				}

				static int s_pending_kit[ 3 ]{ 0, 0, 0 };
				int pending_kit = std::clamp( s_pending_kit[ subtab ], 0, (std::max)( 0, static_cast< int >( kits.size( ) ) - 1 ) );

				int chosen_kit = has_skin && kit_index >= 0 ? kit_index : pending_kit;
				if ( !kits.empty( ) )
				{
					std::vector<std::string> kit_names;
					kit_names.reserve( kits.size( ) );
					for ( const auto* pk : kits )
					{
						auto label = pk->localized_name.empty( ) ? pk->name : pk->localized_name;
						if ( label.empty( ) )
						{
							label = std::to_string( pk->id );
						}
						kit_names.push_back( std::move( label ) );
					}

					cmbs( g, 1, "paint kit", kit_names, chosen_kit, 280.0f );

					if ( !has_skin )
					{
						s_pending_kit[ subtab ] = chosen_kit;
					}
					else if ( kit_index >= 0 && chosen_kit != kit_index )
					{
						auto& skin = it->second;
						skin.paint_kit_id = kits[ static_cast< std::size_t >( chosen_kit ) ]->id;
						changer.apply_or_request_update( );
					}
				}
				else
				{
					note( g, 1, "no paint kits found for this weapon" );
				}

				if ( it != skin_map.end( ) )
				{
					auto& skin = it->second;
					bool changed = false;

					changed |= sldf( g, 0, "wear", skin.wear, 0.0f, 1.0f, "%.3f", 0.01f );
					changed |= sldfi( g, 1, "pattern seed", skin.seed, 0, 1000 );

					changed |= tglb( g, 0, "stat trak", skin.stattrak );
					changed |= sldfi( g, 1, "stat trak kills", skin.stattrak_value, 0, 99999 );

					const char* variant_names[]{ "normal", "holo", "foil", "glitter" };
					changed |= combo_card( g.pos( 0 ), g.w, "variant", variant_names, 4, skin.variant );
					g.advance( 0, 42.0f );

					char info_buf[ 128 ]{};
					std::snprintf( info_buf, sizeof( info_buf ), "applied paint kit: %d", skin.paint_kit_id );
					note( g, 1, info_buf );

					if ( changed )
					{
						changer.apply_or_request_update( );
					}

					const auto y_row = (std::max)( g.y[ 0 ], g.y[ 1 ] ) + 8.0f;
					if ( small_button( ImVec2( x, y_row ), g.w, 32.0f, "REMOVE SKIN", IM_COL32( 180, 45, 55, 255 ) ) )
					{
						skin_map.erase( def->def_index );
						changer.apply_or_request_update( );
					}
				}
				else
				{
					note( g, 1, "pick a paint kit above and press apply" );
					if ( !kits.empty( ) )
					{
						const auto y_row = (std::max)( g.y[ 0 ], g.y[ 1 ] ) + 8.0f;
						if ( small_button( ImVec2( x, y_row ), g.w, 32.0f, "APPLY SKIN" ) )
						{
							auto& skin = skin_map[ def->def_index ];
							skin.wear = 0.01f;
							skin.paint_kit_id = kits[ static_cast< std::size_t >( pending_kit ) ]->id;
							changer.apply_or_request_update( );
						}
					}
				}
			}
			else
			{
				const auto& agents = econ.agents( );

				std::vector<std::string> ct_names{ "default" };
				std::vector<std::string> t_names{ "default" };
				std::vector< std::int16_t > ct_defs{ 0 };
				std::vector< std::int16_t > t_defs{ 0 };

				std::unordered_set<std::string> seen;
				for ( const auto* agent : agents )
				{
					if ( !agent || agent->model_player.empty( ) || agent->localized_name.empty( ) ||
						agent->localized_name.starts_with( "#" ) || agent->rarity < 3 ||
						agent->def_index < 4600 || agent->def_index == 5036 || agent->def_index == 5038 )
					{
						continue;
					}

					auto low = agent->localized_name;
					for ( auto& c : low )
					{
						c = static_cast< char >( std::tolower( static_cast< unsigned char >( c ) ) );
					}
					if ( low.find( "default" ) != std::string::npos || low.find( "standard" ) != std::string::npos )
					{
						continue;
					}
					if ( !seen.insert( agent->name ).second )
					{
						continue;
					}

					const auto is_ct = agent->model_player.find( "ctm_" ) != std::string::npos ||
						agent->model_player.find( "ctf_" ) != std::string::npos ||
						agent->name.find( "_ct_" ) != std::string::npos ||
						agent->name.starts_with( "customplayer_ct" );

					if ( is_ct )
					{
						ct_names.push_back( agent->localized_name );
						ct_defs.push_back( agent->def_index );
					}
					else
					{
						t_names.push_back( agent->localized_name );
						t_defs.push_back( agent->def_index );
					}
				}

				auto find_index = [ ]( const std::vector< std::int16_t >& defs, std::int16_t def )
					{
						for ( auto i = 0; i < static_cast< int >( defs.size( ) ); ++i )
						{
							if ( defs[ static_cast< std::size_t >( i ) ] == def )
							{
								return i;
							}
						}
						return 0;
					};

				auto ct_index = find_index( ct_defs, settings::g_changer.agents.ct_def );
				auto t_index = find_index( t_defs, settings::g_changer.agents.t_def );

				cmbs( g, 0, "counter-terrorist agent", ct_names, ct_index, 260.0f );
				cmbs( g, 1, "terrorist agent", t_names, t_index, 260.0f );

				settings::g_changer.agents.ct_def = ct_defs[ static_cast< std::size_t >( ct_index ) ];
				settings::g_changer.agents.t_def = t_defs[ static_cast< std::size_t >( t_index ) ];

				char info_buf[ 96 ]{};
				std::snprintf( info_buf, sizeof( info_buf ), "selected: ct=%d t=%d", settings::g_changer.agents.ct_def, settings::g_changer.agents.t_def );
				note( g, 0, info_buf );
				note( g, 1, "agent model is applied automatically on spawn" );
			}
		}

		void page_misc( float x, float y, float w )
		{
			column_layout g{};
			auto& m = settings::g_misc;
			g.begin( x, y, w );

			keyc( g, 0, "menu toggle key", m.menu_key.value );
			keyc( g, 1, "unload key", m.unload_key.value );
			tgl( g, 0, "watermark", m.m_watermark.enabled );
			tgl( g, 1, "show ping", m.m_watermark.show_ping );
			tgl( g, 0, "show time", m.m_watermark.show_time );
			tgl( g, 1, "show user", m.m_watermark.show_user );
			tgl( g, 0, "show map", m.m_watermark.show_map );
			tgl( g, 1, "show tick", m.m_watermark.show_tick );
			tgl( g, 0, "show velocity", m.m_watermark.show_velocity );

			const char* style_names[]{ "modern", "classic", "neo", "glass" };
			cmb( g, 1, "widget style", m.m_widgets.widget_style, style_names, 4 );

			tgl( g, 0, "scoreboard weapons", m.m_scoreboard_weapons.enabled );
			clr( g, 1, "scoreboard weapons color", m.m_scoreboard_weapons.color );
			tgl( g, 0, "clantag", m.m_name_changer.clantag );
			tgl( g, 1, "override name", m.m_name_changer.override_name );
			tgl( g, 0, "auto buy", m.m_autobuy.enabled );
			tgl( g, 1, "auto buy armor", m.m_autobuy.armor );
			tgl( g, 0, "auto buy defuser", m.m_autobuy.defuser );
			tgl( g, 1, "auto buy taser", m.m_autobuy.taser );
			tgl( g, 0, "unlock loadout", m.unlock_loadout );
			tgl( g, 1, "unlock spectating", m.unlock_spectating );
			tgl( g, 0, "reveal radar", m.reveal_radar );
			tgl( g, 1, "reveal money", m.reveal_money );
			tgl( g, 0, "preserve killfeed", m.preserve_killfeed );
			tgl( g, 1, "auto accept", m.auto_accept );
			tgl( g, 0, "disable game logs", m.disable_game_logs );

			static char s_cfg_name[ 48 ]{};
			static std::vector<std::string> s_cfg_list{};
			static int s_cfg_selected{ -1 };
			static bool s_cfg_dirty{ true };
			static std::string s_cfg_status{};

			if ( s_cfg_dirty )
			{
				s_cfg_list.clear( );
				for ( const auto& name : config::registry::list( ) )
				{
					s_cfg_list.push_back( to_ascii( name ) );
				}
				std::sort( s_cfg_list.begin( ), s_cfg_list.end( ) );
				s_cfg_dirty = false;
				if ( s_cfg_selected >= static_cast< int >( s_cfg_list.size( ) ) )
				{
					s_cfg_selected = -1;
				}
			}

			const auto half_w = ( w - 12.0f ) * 0.5f;
			float cy = (std::max)( g.y[ 0 ], g.y[ 1 ] ) + 8.0f;

			info_text( ImVec2( x, cy ), "CONFIGS" );
			cy += ImGui::GetTextLineHeight( ) + 6.0f;

			text_input_card( ImVec2( x, cy ), w, "config name", s_cfg_name, sizeof( s_cfg_name ), "type a name and press save" );
			cy += 50.0f;

			auto selected_name = [ & ]( ) -> std::string
				{
					if ( s_cfg_selected >= 0 && s_cfg_selected < static_cast< int >( s_cfg_list.size( ) ) )
					{
						return s_cfg_list[ static_cast< std::size_t >( s_cfg_selected ) ];
					}
					return s_cfg_name[ 0 ] ? std::string( s_cfg_name ) : std::string( );
				};

			if ( small_button( ImVec2( x, cy ), half_w, 30.0f, "SAVE" ) )
			{
				auto name = s_cfg_name[ 0 ] ? std::string( s_cfg_name ) : selected_name( );
				if ( !name.empty( ) && config::registry::save( to_wide( name ) ) )
				{
					s_cfg_status = "saved: " + name;
					s_cfg_dirty = true;
				}
				else
				{
					s_cfg_status = "save failed (empty or bad name)";
				}
			}
			if ( small_button( ImVec2( x + half_w + 12.0f, cy ), half_w, 30.0f, "LOAD" ) )
			{
				const auto name = selected_name( );
				if ( !name.empty( ) && config::registry::load( to_wide( name ) ) )
				{
					s_cfg_status = "loaded: " + name;
				}
				else
				{
					s_cfg_status = "load failed";
				}
			}
			cy += 38.0f;

			if ( small_button( ImVec2( x, cy ), half_w, 30.0f, "DELETE", IM_COL32( 150, 45, 55, 255 ) ) )
			{
				const auto name = selected_name( );
				if ( !name.empty( ) && config::registry::remove( to_wide( name ) ) )
				{
					s_cfg_status = "deleted: " + name;
					s_cfg_selected = -1;
					s_cfg_dirty = true;
				}
				else
				{
					s_cfg_status = "delete failed";
				}
			}
			if ( small_button( ImVec2( x + half_w + 12.0f, cy ), half_w, 30.0f, "REFRESH" ) )
			{
				s_cfg_dirty = true;
			}
			cy += 38.0f;

			if ( !s_cfg_list.empty( ) )
			{
				for ( auto i = 0; i < static_cast< int >( s_cfg_list.size( ) ); ++i )
				{
					const xui::rect row{ x, cy, w - 10.0f, 26.0f };
					const bool selected = ( s_cfg_selected == i );
					auto* dl = ImGui::GetWindowDrawList( );
					dl->AddRectFilled( ImVec2( row.x, row.y ), ImVec2( row.x + row.w, row.y + row.h ), selected ? ColBlue : IM_COL32( 16, 18, 26, 255 ), 1.0f );
					dl->AddRect( ImVec2( row.x, row.y ), ImVec2( row.x + row.w, row.y + row.h ), selected ? IM_COL32( 60, 120, 255, 160 ) : ColCardBorder, 1.0f );
					dl->AddText( ImVec2( row.x + 10.0f, row.y + ( row.h - ImGui::GetTextLineHeight( ) ) * 0.5f ), selected ? ColText : ColMuted, s_cfg_list[ static_cast< std::size_t >( i ) ].c_str( ) );

					ImGui::SetCursorScreenPos( ImVec2( row.x, row.y ) );
					ImGui::PushID( 500 + i );
					if ( ImGui::InvisibleButton( "##cfgrow", ImVec2( row.w, row.h ) ) )
					{
						s_cfg_selected = i;
						std::snprintf( s_cfg_name, sizeof( s_cfg_name ), "%s", s_cfg_list[ static_cast< std::size_t >( i ) ].c_str( ) );
					}
					ImGui::PopID( );
					cy += 30.0f;
				}
			}
			else
			{
				info_text( ImVec2( x, cy ), "no configs yet" );
				cy += ImGui::GetTextLineHeight( ) + 6.0f;
			}

			if ( !s_cfg_status.empty( ) )
			{
				info_text( ImVec2( x, cy ), s_cfg_status.c_str( ) );
				cy += ImGui::GetTextLineHeight( ) + 6.0f;
			}

			cy += 4.0f;
			if ( small_button( ImVec2( x, cy ), w, 32.0f, "UNLOAD DLL", IM_COL32( 180, 45, 55, 255 ) ) )
			{
				hooks::request_unload( );
			}
			cy += 40.0f;

			info_text( ImVec2( x, cy ), "FILES: %APPDATA%\\\\estra\\\\configs" );
		}

		void page_diagnostics( float x, float y, float w )
		{
			ImDrawList* dl = ImGui::GetWindowDrawList( );
			float ty = y;
			auto line = [ & ]( const char* text )
			{
				dl->AddText( ImVec2( x, ty ), ColMuted, text );
				ty += ImGui::GetTextLineHeight( ) + 4.0f;
			};

			const auto local = systems::g_local.get( );
			const auto players = systems::g_entities.get_by_type( systems::entities::type::player );
			const auto angles = systems::g_view.angles( );

			char buf[ 160 ];
			std::snprintf( buf, sizeof( buf ), "FPS: %.0f   (%.2f ms)", ImGui::GetIO( ).Framerate, ImGui::GetIO( ).Framerate > 0.0f ? 1000.0f / ImGui::GetIO( ).Framerate : 0.0f );
			line( buf );
			std::snprintf( buf, sizeof( buf ), "Players cached: %d", static_cast< int >( players.size( ) ) );
			line( buf );
			std::snprintf( buf, sizeof( buf ), "Local pawn: 0x%llX   controller: 0x%llX   hp: %d",
				static_cast< unsigned long long >( local.pawn ),
				static_cast< unsigned long long >( local.controller ),
				local.pawn ? memory::safe_read<int>( local.pawn + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) ).value_or( 0 ) : 0 );
			line( buf );
			std::snprintf( buf, sizeof( buf ), "Camera angles: pitch = %.2f   yaw = %.2f", angles.x, angles.y );
			line( buf );
			std::snprintf( buf, sizeof( buf ), "Camera fov: %.1f   origin = %.0f %.0f %.0f", systems::g_view.fov( ), systems::g_view.origin( ).x, systems::g_view.origin( ).y, systems::g_view.origin( ).z );
			line( buf );
			std::snprintf( buf, sizeof( buf ), "Applied skins: %d   agents: ct=%d t=%d",
				static_cast< int >( settings::g_changer.skins.data.size( ) ),
				settings::g_changer.agents.ct_def, settings::g_changer.agents.t_def );
			line( buf );
			reset_cursor( ImVec2( x, ty ), 0.0f );
		}


		void draw_menu_window( bool& open )
		{
			ImGui::SetNextWindowSize( ImVec2( 720.0f, 520.0f ), ImGuiCond_FirstUseEver );
			ImGui::PushStyleVar( ImGuiStyleVar_WindowPadding, ImVec2( 0.0f, 0.0f ) );
			ImGui::PushStyleVar( ImGuiStyleVar_WindowRounding, 0.0f );
			ImGui::PushStyleVar( ImGuiStyleVar_WindowBorderSize, 0.0f );

			if ( !ImGui::Begin( "##GoywareMenu", nullptr,
				ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse |
				ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoSavedSettings ) )
			{
				ImGui::End( );
				ImGui::PopStyleVar( 3 );
				return;
			}

			const ImVec2 win_pos = ImGui::GetWindowPos( );
			const ImVec2 win_size = ImGui::GetWindowSize( );
			poll_capture( );
			const ImVec2 win_end( win_pos.x + win_size.x, win_pos.y + win_size.y );
			ImDrawList* dl = ImGui::GetWindowDrawList( );

			constexpr float cut = 14.0f;
			constexpr float side_w = 68.0f;

			draw_chamfer_frame( dl, win_pos, win_end, cut, ColBg, ColCardBorder );
			draw_chamfer_left( dl, win_pos, ImVec2( win_pos.x + side_w, win_end.y ), cut, ColSidebar );
			dl->AddLine( ImVec2( win_pos.x + side_w, win_pos.y ), ImVec2( win_pos.x + side_w, win_end.y ), ColCardBorder, 1.0f );

			const ImVec2 logo_c( win_pos.x + side_w * 0.5f, win_pos.y + 30.0f );
			dl->AddTriangleFilled( ImVec2( logo_c.x - 12.0f, logo_c.y - 7.0f ), ImVec2( logo_c.x - 2.5f, logo_c.y + 7.0f ), ImVec2( logo_c.x - 1.5f, logo_c.y - 1.5f ), ColText );
			dl->AddTriangleFilled( ImVec2( logo_c.x + 12.0f, logo_c.y - 7.0f ), ImVec2( logo_c.x + 2.5f, logo_c.y + 7.0f ), ImVec2( logo_c.x + 1.5f, logo_c.y - 1.5f ), ColText );
			dl->AddCircleFilled( ImVec2( logo_c.x, logo_c.y - 4.0f ), 2.3f, ColBlue );

			for ( int t = 0; t < 8; ++t )
			{
				constexpr float bs = 38.0f;
				const float bx = win_pos.x + ( side_w - bs ) * 0.5f;
				const float by = ( t < 7 ) ? ( win_pos.y + 68.0f + t * 48.0f ) : ( win_end.y - 54.0f );

				const bool active = ( s_active_tab == t );
				if ( active )
				{
					dl->AddRectFilled( ImVec2( bx, by ), ImVec2( bx + bs, by + bs ), ColBlue, 0.0f );
				}
				draw_sidebar_icon( dl, t, ImVec2( bx + bs * 0.5f, by + bs * 0.5f ), active ? ColText : ColMuted );

				ImGui::SetCursorScreenPos( ImVec2( bx, by ) );
				ImGui::PushID( 100 + t );
				if ( ImGui::InvisibleButton( "##side", ImVec2( bs, bs ) ) )
				{
					s_active_tab = t;
					s_active_subtab = 0;
				}
				ImGui::PopID( );
			}

			const float content_x = win_pos.x + side_w + 20.0f;
			const float content_w = win_size.x - side_w - 40.0f;

			const char* tab_titles[]{ "Shooting", "Visuals", "Player", "World", "Effects", "Skinchanger", "Misc", "Diagnostics" };
			const char* cur_title = tab_titles[ s_active_tab ];

			const float header_y = win_pos.y + 18.0f;
			const ImVec2 tsz = ImGui::CalcTextSize( cur_title );
			dl->AddText( ImVec2( content_x + ( content_w - tsz.x ) * 0.5f, header_y ), ColText, cur_title );

			const ImVec2 close_pos( content_x + content_w - 18.0f, header_y - 2.0f );
			dl->AddText( ImVec2( close_pos.x + 5.0f, close_pos.y + 2.0f ), ColMuted, "X" );
			ImGui::SetCursorScreenPos( close_pos );
			if ( ImGui::InvisibleButton( "##closebtn", ImVec2( 18.0f, 18.0f ) ) )
			{
				open = false;
			}

			struct subtab_def
			{
				const char* names[ 4 ]{};
				int count{};
			};
			static constexpr subtab_def subtabs[]
			{
				{ { "VECTOR AIMBOT", "TRIGGERBOT", "RAGEBOT", "OTHER BOTS" }, 4 },
				{ { "ESP OVERLAY", "CHAMS", "GLOW" }, 3 },
				{ { "MOVEMENT", "ANTI-AIM", "PEEK ASSIST" }, 3 },
				{ { "WORLD", "REMOVALS", "ITEMS & NADES" }, 3 },
				{ { "CAMERA", "HUD", "EFFECTS" }, 3 },
				{ { "GUNS", "KNIVES", "GLOVES", "AGENTS" }, 4 },
				{ { "GENERAL" }, 1 },
				{ { "SYSTEM INFO" }, 1 },
			};

			const float sub_y = win_pos.y + 52.0f;
			const auto& st = subtabs[ s_active_tab ];
			float sx = content_x;
			for ( int i = 0; i < st.count; ++i )
			{
				const ImVec2 ssz = ImGui::CalcTextSize( st.names[ i ] );
				const float bw = ssz.x + 22.0f;
				constexpr float bh = 28.0f;
				const bool act = ( s_active_subtab == i );
				if ( act )
				{
					dl->AddRect( ImVec2( sx, sub_y ), ImVec2( sx + bw, sub_y + bh ), ColCardBorder, 0.0f );
					dl->AddLine( ImVec2( sx, sub_y + bh ), ImVec2( sx + bw, sub_y + bh ), ColText, 1.5f );
				}
				dl->AddText( ImVec2( sx + 11.0f, sub_y + ( bh - ssz.y ) * 0.5f ), act ? ColText : ColMuted, st.names[ i ] );

				ImGui::SetCursorScreenPos( ImVec2( sx, sub_y ) );
				ImGui::PushID( 200 + i );
				if ( ImGui::InvisibleButton( "##sub", ImVec2( bw, bh ) ) )
				{
					s_active_subtab = i;
				}
				ImGui::PopID( );
				sx += bw + 6.0f;
			}



			const float body_y = sub_y + 40.0f;
			ImGui::SetCursorScreenPos( ImVec2( content_x, body_y ) );
			ImGui::BeginChild( "##BodyScroll", ImVec2( content_w, win_end.y - body_y - 16.0f ), false );
			{
				const ImVec2 start = ImGui::GetCursorScreenPos( );
				switch ( s_active_tab )
				{
				case 0: page_shooting( start.x, start.y, content_w ); break;
				case 1: page_visuals( start.x, start.y, content_w ); break;
				case 2: page_player( start.x, start.y, content_w ); break;
				case 3: page_world( start.x, start.y, content_w ); break;
				case 4: page_effects( start.x, start.y, content_w ); break;
				case 5: page_skins( start.x, start.y, content_w ); break;
				case 6: page_misc( start.x, start.y, content_w ); break;
				default: page_diagnostics( start.x, start.y, content_w ); break;
				}
			}
			ImGui::EndChild( );
			ImGui::End( );
			ImGui::PopStyleVar( 3 );
		}

	}

	void draw( bool& open )
	{
		if ( !open || !ImGui::GetCurrentContext( ) )
		{
			g_capture = {};
			return;
		}

		draw_menu_window( open );
	}

}
