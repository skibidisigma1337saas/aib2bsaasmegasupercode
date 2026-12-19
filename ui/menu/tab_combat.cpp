#include <core/pch.hpp>
#include <core/settings.hpp>

#include <features/features.hpp>
#include <ui/render_mgr.hpp>

namespace rendering {

	namespace detail {

		constexpr const char* aim_bone_names[ ]{ "head", "neck", "chest", "stomach" };

	}

	// combat tab: our original aimbot; the ragebot page lives in the legacy menu
	void menu::draw_aimbot( float group_w ) const
	{
		(void)group_w;

		auto& cfg = features::combat::g_our_aim.cfg( );

		const auto wx = this->m_x;
		const auto wy = this->m_y;
		const auto content_x = wx + 14.0f;
		const auto body_y = this->m_body_y + 4.0f;
		const auto content_w = this->m_w - 28.0f;
		const auto col_w = ( content_w - tokens::gap ) * 0.5f;
		const auto col_h = this->m_body_h - 14.0f;
		const auto right_x = content_x + col_w + tokens::gap;

		xui::layout::set_cursor( content_x - wx, body_y - wy );
		if ( xui::begin_child( "##aim_col_left", col_w, col_h, true ) )
		{
			xui::checkbox( "enabled", cfg.enabled );
			xui::keybind( "key", cfg.key.value );
			xui::combo( "bone", cfg.aim_bone.value, detail::aim_bone_names, 4 );
			xui::slider_float( "fov", cfg.fov.value, 1.0f, 90.0f, "%.1f°" );
			xui::slider_float( "smooth", cfg.smooth.value, 1.0f, 10.0f, "%.1f" );
			xui::slider_float( "max distance", cfg.max_distance.value, 5.0f, 300.0f, "%.0f m" );

			xui::end_child( );
		}

		xui::layout::set_cursor( right_x - wx, body_y - wy );
		if ( xui::begin_child( "##aim_col_right", col_w, col_h, true ) )
		{
			xui::checkbox( "triggerbot", cfg.triggerbot );
			xui::keybind( "trigger key", cfg.trigger_key.value );
			xui::slider_float( "trigger fov", cfg.trigger_fov.value, 0.1f, 15.0f, "%.2f°" );
			xui::slider_int( "trigger delay", cfg.trigger_delay.value, 0, 250, "%d ms" );

			xui::checkbox( "draw fov", cfg.draw_fov );
			xui::color_picker( "fov color", cfg.fov_color );

			xui::end_child( );
		}
	}

}
