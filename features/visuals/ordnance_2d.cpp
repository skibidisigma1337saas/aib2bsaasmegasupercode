#include <core/pch.hpp>
#include <core/memory.hpp>
#include <ui/render_mgr.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>

namespace features::esp::projectile {

	namespace detail {

		static constexpr const char* k_fire_svg{ R"(<svg xmlns="http://www.w3.org/2000/svg" width="32" height="32" viewBox="0 0 24 24"><path fill="#ffffff" d="M12 23a7.5 7.5 0 0 1-5.138-12.963C8.204 8.774 11.5 6.5 11 1.5c6 4 9 8 3 14c1 0 2.5 0 5-2.47c.27.773.5 1.604.5 2.47A7.5 7.5 0 0 1 12 23"/></svg>)" };

		struct fire_icon
		{
			Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> texture{};
			int width{};
			int height{};
		};

		[[nodiscard]] static const fire_icon* get_fire_icon( )
		{
			static fire_icon ico{};
			static auto loaded{ false };

			if ( !loaded )
			{
				ico.texture = xdraw::load_svg( k_fire_svg, 0.75f, &ico.width, &ico.height );
				loaded = true;
			}

			return ico.texture ? &ico : nullptr;
		}

		constexpr auto edge_padding{ 52.0f };
		constexpr auto icon_radius{ 18.0f };
		constexpr auto arc_radius{ 22.0f };
		constexpr auto arc_thickness{ 2.75f };
		constexpr auto segments{ 32 };
		constexpr auto arrow_length{ 11.0f };
		constexpr auto arrow_spread{ 0.45f };
		constexpr auto arrow_arc_segments{ 10 };
		constexpr auto arrow_gap{ 3.5f };
		constexpr auto arrow_base_r{ arc_radius + arrow_gap };
		constexpr auto arrow_tip_r{ arrow_base_r + arrow_length };

		constexpr auto fade_speed{ 3.0f };
		constexpr auto anchor_world_offset_z{ 80.0f };

	}

	void overlay::on_render( xdraw::draw_list& draw_list, xdraw::draw_list& middle_draw_list )
	{
		const auto& overlay_cfg = settings::g_esp.m_projectile.m_overlay;
		if ( !overlay_cfg.enabled.value )
		{
			return;
		}

		for ( const auto& projectile : systems::g_entities.get_by_type( systems::entities::type::projectile ) )
		{
			if ( projectile.schema_hash == "C_Inferno"_hash )
			{
				if ( overlay_cfg.is_active( 5 ) || overlay_cfg.is_active( 3 ) )
				{
					this->add_inferno( draw_list, middle_draw_list, projectile, overlay_cfg.m_infernos );
				}
				continue;
			}

			const auto info = this->get_info( projectile );
			if ( !info.valid( ) || info.detonated )
			{
				continue;
			}

			const auto& cfg = overlay_cfg.get_group( info.group_id );
			if ( !overlay_cfg.is_active( info.group_id ) || info.distance > cfg.max_distance )
			{
				continue;
			}

			const auto screen = systems::g_view.project( info.origin );
			if ( !systems::g_view.projection_valid( screen ) )
			{
				continue;
			}

			this->add_label( middle_draw_list, screen, info, cfg );
		}

		this->add_landing_indicators( middle_draw_list );
	}

	void overlay::add_landing_indicators( xdraw::draw_list& draw_list )
	{
		const auto now = std::chrono::steady_clock::now( );
		const auto delta_time = xdraw::delta_time( );

		const auto [screen_w, screen_h] = xdraw::viewport_size( );

		const auto sw = static_cast< float >( screen_w );
		const auto sh = static_cast< float >( screen_h );

		const auto center_x = sw * 0.5f;
		const auto center_y = sh * 0.5f;

		std::unordered_set<std::uintptr_t> seen;

		const auto& ind = settings::g_esp.m_projectile.m_overlay.m_indicator;

		for ( const auto& gren : features::misc::g_projectile_trajectory.in_flight( ) )
		{
			if ( !gren.traj.valid || gren.detonated )
			{
				continue;
			}

			const auto is_he = gren.weapon_hash == "weapon_hegrenade"_hash;
			const auto is_molotov = gren.weapon_hash == "weapon_molotov"_hash || gren.weapon_hash == "weapon_incgrenade"_hash;

			if ( !is_he && !is_molotov )
			{
				continue;
			}

			const auto group_id = is_molotov ? 1u : 0u;
			const auto& cfg = ind.get_group( group_id );

			if ( !cfg.enabled.value )
			{
				continue;
			}

			seen.insert( gren.entity );

			auto& state = this->m_indicator_states[ gren.entity ];
			state.was_active = true;
			state.fade_alpha = 1.0f;

			const auto elapsed = std::chrono::duration<float>( now - gren.throw_time ).count( );
			if ( elapsed >= gren.traj.duration )
			{
				continue;
			}

			const auto remaining = std::max( 0.0f, gren.traj.duration - elapsed );
			const auto frac = std::clamp( remaining / gren.traj.duration, 0.0f, 1.0f );

			const auto proj = systems::g_view.project_full( gren.traj.end_pos );
			const auto on_screen = proj.on_screen;

			if ( on_screen )
			{
				this->add_indicator( draw_list, proj.screen.x, proj.screen.y, 0.0f, false, frac, state.fade_alpha, is_molotov, cfg );
				continue;
			}

			auto dx = proj.screen.x - center_x;
			auto dy = proj.screen.y - center_y;

			if ( proj.w <= 0.0f )
			{
				dx = -dx;
				dy = -dy;
			}

			const auto len = std::sqrtf( dx * dx + dy * dy );
			if ( len < 1.0f )
			{
				continue;
			}

			dx /= len;
			dy /= len;

			auto t_min = std::numeric_limits<float>::max( );

			if ( std::fabsf( dx ) > 0.001f )
			{
				const auto t_left = ( detail::edge_padding - center_x ) / dx;
				const auto t_right = ( sw - detail::edge_padding - center_x ) / dx;

				if ( t_left > 0.0f )
				{
					t_min = std::fminf( t_min, t_left );
				}

				if ( t_right > 0.0f )
				{
					t_min = std::fminf( t_min, t_right );
				}
			}

			if ( std::fabsf( dy ) > 0.001f )
			{
				const auto t_top = ( detail::edge_padding - center_y ) / dy;
				const auto t_bottom = ( sh - detail::edge_padding - center_y ) / dy;

				if ( t_top > 0.0f )
				{
					t_min = std::fminf( t_min, t_top );
				}

				if ( t_bottom > 0.0f )
				{
					t_min = std::fminf( t_min, t_bottom );
				}
			}

			const auto edge_x = std::clamp( center_x + dx * t_min, detail::edge_padding, sw - detail::edge_padding );
			const auto edge_y = std::clamp( center_y + dy * t_min, detail::edge_padding, sh - detail::edge_padding );

			const auto dir_angle = std::atan2f( dy, dx );
			const auto cx = edge_x - std::cosf( dir_angle ) * detail::arrow_tip_r;
			const auto cy = edge_y - std::sinf( dir_angle ) * detail::arrow_tip_r;

			this->add_indicator( draw_list, cx, cy, dir_angle, true, frac, state.fade_alpha, is_molotov, cfg );
		}

		for ( auto it = this->m_indicator_states.begin( ); it != this->m_indicator_states.end( ); )
		{
			if ( seen.contains( it->first ) )
			{
				++it;
				continue;
			}

			it->second.fade_alpha -= detail::fade_speed * delta_time;

			if ( it->second.fade_alpha <= 0.0f )
			{
				it = this->m_indicator_states.erase( it );
			}
			else
			{
				++it;
			}
		}
	}

	void overlay::add_indicator( xdraw::draw_list& draw_list, float cx, float cy, float dir_angle, bool has_arrow, float timer_frac, float alpha, bool is_fire, const settings::esp::projectile::overlay::indicator::group& cfg )
	{
		if ( alpha <= 0.0f )
		{
			return;
		}

		constexpr auto two_pi{ std::numbers::pi_v<float> *2.0f };
		constexpr auto half_pi{ std::numbers::pi_v<float> *0.5f };

		{
			const auto& bg = cfg.background_color.value;
			const auto ba = static_cast< std::uint8_t >( static_cast< float >( bg.a ) * alpha );
			draw_list.circle_filled( cx, cy, detail::icon_radius, xdraw::color{ bg.r, bg.g, bg.b, ba }, detail::segments );
		}

		const auto& icon_col = cfg.icon_color.value;
		const auto icon_a = static_cast< std::uint8_t >( static_cast< float >( icon_col.a ) * alpha );
		const auto icon_tint = xdraw::color{ icon_col.r, icon_col.g, icon_col.b, icon_a };

		if ( is_fire )
		{
			const auto ico = detail::get_fire_icon( );
			if ( ico && ico->texture )
			{
				const auto iw = static_cast< float >( ico->width );
				const auto ih = static_cast< float >( ico->height );
				draw_list.image( std::floorf( cx - iw * 0.5f ), std::floorf( cy - ih * 0.5f ), iw, ih, ico->texture.Get( ), icon_tint );
			}
		}
		else
		{
			const auto ico = systems::g_icons.get( "hegrenade", 0.55f );
			if ( ico && ico->texture )
			{
				const auto iw = static_cast< float >( ico->width );
				const auto ih = static_cast< float >( ico->height );
				draw_list.image( std::floorf( cx - iw * 0.5f ), std::floorf( cy - ih * 0.5f ), iw, ih, ico->texture.Get( ), icon_tint );
			}
		}

		const auto arc_end = timer_frac * two_pi;

		if ( arc_end > 0.01f )
		{
			const auto& arc_col = cfg.arc_color.value;
			const auto aa = static_cast< std::uint8_t >( static_cast< float >( arc_col.a ) * alpha );
			const auto arc_tint = xdraw::color{ arc_col.r, arc_col.g, arc_col.b, aa };
			const auto arc_segs = std::max( 3, static_cast< int >( detail::segments * timer_frac ) );

			std::vector<float> arc_pts;
			arc_pts.reserve( ( static_cast< std::size_t >( arc_segs ) + 1 ) * 2 );

			for ( auto i = 0; i <= arc_segs; ++i )
			{
				const auto t = static_cast< float >( i ) / static_cast< float >( arc_segs );
				const auto a = -half_pi + t * arc_end;
				arc_pts.push_back( cx + std::cosf( a ) * detail::arc_radius );
				arc_pts.push_back( cy + std::sinf( a ) * detail::arc_radius );
			}

			const auto span = std::span<const float>( arc_pts.data( ), arc_pts.size( ) );
			draw_list.polyline( span, arc_tint, false, detail::arc_thickness );

			if ( cfg.glow.value )
			{
				auto& glow = xdraw::get_glow( );
				const auto ga = static_cast< std::uint8_t >( static_cast< float >( arc_col.a ) * cfg.glow_strength * alpha );
				glow.polyline( span, xdraw::color{ arc_col.r, arc_col.g, arc_col.b, ga }, false, detail::arc_thickness + 2.0f );
			}
		}

		if ( has_arrow )
		{
			const auto tip_x = cx + std::cosf( dir_angle ) * detail::arrow_tip_r;
			const auto tip_y = cy + std::sinf( dir_angle ) * detail::arrow_tip_r;

			const auto base_left_angle = dir_angle - detail::arrow_spread;
			const auto base_right_angle = dir_angle + detail::arrow_spread;

			std::vector<float> arrow_pts;
			arrow_pts.reserve( ( detail::arrow_arc_segments + 3 ) * 2 );

			arrow_pts.push_back( tip_x );
			arrow_pts.push_back( tip_y );

			arrow_pts.push_back( cx + std::cosf( base_right_angle ) * detail::arrow_base_r );
			arrow_pts.push_back( cy + std::sinf( base_right_angle ) * detail::arrow_base_r );

			for ( auto i = detail::arrow_arc_segments - 1; i >= 1; --i )
			{
				const auto t = static_cast< float >( i ) / static_cast< float >( detail::arrow_arc_segments );
				const auto a = base_left_angle + t * ( base_right_angle - base_left_angle );
				arrow_pts.push_back( cx + std::cosf( a ) * detail::arrow_base_r );
				arrow_pts.push_back( cy + std::sinf( a ) * detail::arrow_base_r );
			}

			arrow_pts.push_back( cx + std::cosf( base_left_angle ) * detail::arrow_base_r );
			arrow_pts.push_back( cy + std::sinf( base_left_angle ) * detail::arrow_base_r );

			const auto arrow_span = std::span<const float>( arrow_pts.data( ), arrow_pts.size( ) );

			const auto& arc_col = cfg.arc_color.value;
			const auto aa = static_cast< std::uint8_t >( static_cast< float >( arc_col.a ) * alpha );
			draw_list.convex_filled( arrow_span, xdraw::color{ arc_col.r, arc_col.g, arc_col.b, aa } );

			if ( cfg.glow.value )
			{
				auto& glow = xdraw::get_glow( );
				const auto ga = static_cast< std::uint8_t >( static_cast< float >( arc_col.a ) * cfg.glow_strength * alpha );
				glow.convex_filled( arrow_span, xdraw::color{ arc_col.r, arc_col.g, arc_col.b, ga } );
			}
		}
	}

	void overlay::add_inferno( xdraw::draw_list& draw_list, xdraw::draw_list& middle_draw_list, const systems::entities::cached& entity, const settings::esp::projectile::overlay::infernos& cfg )
	{
		constexpr auto num_directions{ 16 };
		constexpr auto two_pi{ std::numbers::pi_v<float> * 2.0f };
		constexpr auto lerp_speed{ 6.0f };

		const auto delta_time = xdraw::delta_time( );
		const auto fire_count = memory::read<int>( entity.ptr + SCHEMA( "C_Inferno", "m_fireCount"_hash ) );
		auto& state = this->m_inferno_states[ entity.ptr ];

		const auto count = ( fire_count > 0 && fire_count <= 64 ) ? fire_count : 64;
		const auto lerp_t = std::fminf( lerp_speed * delta_time, 1.0f );

		const auto scene_node = memory::read<std::uintptr_t>( entity.ptr + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
		const auto origin = scene_node ? memory::read<math::vector3>( scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) ) : math::vector3{};

		std::vector<math::vector3> world_points;
		math::vector3 avg_pos{};
		auto active_count{ 0 };
		auto any_active{ false };

		const auto fire_pos_offset = SCHEMA( "C_Inferno", "m_firePositions"_hash );
		const auto fire_burning_offset = SCHEMA( "C_Inferno", "m_bFireIsBurning"_hash );

		for ( auto i = 0; i < count; ++i )
		{
			if ( fire_burning_offset && !memory::read<bool>( entity.ptr + fire_burning_offset + i ) )
			{
				continue;
			}

			math::vector3 position = origin;
			if ( fire_pos_offset )
			{
				const auto fire_pos = memory::read<math::vector3>( entity.ptr + fire_pos_offset + i * sizeof( math::vector3 ) );
				if ( fire_pos.length_sqr( ) > 1.0f )
				{
					position = fire_pos;
				}
			}

			any_active = true;
			avg_pos = avg_pos + position;
			++active_count;

			constexpr auto target_radius{ 55.0f };

			for ( auto d = 0; d < num_directions; ++d )
			{
				const auto idx = i * num_directions + d;
				const auto angle = two_pi * static_cast< float >( d ) / static_cast< float >( num_directions );
				const auto dx = std::cosf( angle );
				const auto dy = std::sinf( angle );

				if ( idx < state.current_radii.size( ) )
				{
					state.current_radii[ idx ] += ( target_radius - state.current_radii[ idx ] ) * lerp_t;
					world_points.push_back( position + math::vector3{ dx * state.current_radii[ idx ], dy * state.current_radii[ idx ], 0.0f } );
				}
				else
				{
					world_points.push_back( position + math::vector3{ dx * target_radius, dy * target_radius, 0.0f } );
				}
			}
		}

		const auto in_post_effect = memory::read<bool>( entity.ptr + SCHEMA( "C_Inferno", "m_bInPostEffectTime"_hash ) );
		if ( in_post_effect )
		{
			this->m_inferno_states.erase( entity.ptr );
			return;
		}

		if ( !any_active && !state.was_active && origin.length_sqr( ) > 1.0f )
		{
			any_active = true;
			avg_pos = origin;
			active_count = 1;
			constexpr auto fallback_radius = 135.0f;
			constexpr auto fallback_segments = 24;
			for ( auto d = 0; d < fallback_segments; ++d )
			{
				const auto angle = two_pi * static_cast< float >( d ) / static_cast< float >( fallback_segments );
				world_points.push_back( origin + math::vector3{ std::cosf( angle ) * fallback_radius, std::sinf( angle ) * fallback_radius, 2.0f } );
			}
		}

		if ( !any_active || active_count == 0 )
		{
			this->m_inferno_states.erase( entity.ptr );
			return;
		}

		state.fade_alpha = std::fminf( state.fade_alpha + detail::fade_speed * delta_time, 1.0f );
		state.was_active = true;
		state.last_world_points = world_points;

		if ( state.spawn_time == std::chrono::steady_clock::time_point{} )
		{
			state.spawn_time = std::chrono::steady_clock::now( );
		}

		std::vector<math::vector2> projected_pts;
		projected_pts.reserve( world_points.size( ) );

		for ( const auto& wp : world_points )
		{
			const auto p = systems::g_view.project( wp );
			if ( systems::g_view.projection_valid( p ) )
			{
				projected_pts.push_back( p );
			}
		}

		if ( projected_pts.size( ) >= 3 )
		{
			std::ranges::sort( projected_pts, [ ]( const math::vector2& a, const math::vector2& b ) {
				return a.x < b.x || ( a.x == b.x && a.y < b.y );
			} );

			std::vector<math::vector2> hull;
			hull.reserve( projected_pts.size( ) + 1 );

			for ( const auto& p : projected_pts )
			{
				while ( hull.size( ) >= 2 )
				{
					const auto& p1 = hull[ hull.size( ) - 2 ];
					const auto& p2 = hull[ hull.size( ) - 1 ];
					if ( ( p2.x - p1.x ) * ( p.y - p1.y ) - ( p2.y - p1.y ) * ( p.x - p1.x ) <= 0.0f )
					{
						hull.pop_back( );
					}
					else
					{
						break;
					}
				}
				hull.push_back( p );
			}

			const auto lower_count = hull.size( );
			for ( auto i = static_cast< int >( projected_pts.size( ) ) - 2; i >= 0; --i )
			{
				const auto& p = projected_pts[ i ];
				while ( hull.size( ) > lower_count )
				{
					const auto& p1 = hull[ hull.size( ) - 2 ];
					const auto& p2 = hull[ hull.size( ) - 1 ];
					if ( ( p2.x - p1.x ) * ( p.y - p1.y ) - ( p2.y - p1.y ) * ( p.x - p1.x ) <= 0.0f )
					{
						hull.pop_back( );
					}
					else
					{
						break;
					}
				}
				hull.push_back( p );
			}

			if ( hull.size( ) > 1 )
			{
				hull.pop_back( );
			}

			if ( hull.size( ) >= 3 )
			{
				float hx{ 0.0f };
				float hy{ 0.0f };

				for ( const auto& p : hull )
				{
					hx += p.x;
					hy += p.y;
				}

				const auto inv_count = 1.0f / static_cast< float >( hull.size( ) );
				hx *= inv_count;
				hy *= inv_count;

				const auto alpha_scale = state.fade_alpha;
				const auto& fill_col = cfg.fill_color.value;
				const auto fill_a = static_cast< float >( fill_col.a ) * alpha_scale;

				const auto& outline_col = cfg.outline_color.value;
				const auto outline_a = static_cast< std::uint8_t >( static_cast< float >( outline_col.a ) * alpha_scale );
				const auto hull_span = std::span<const float>( reinterpret_cast< const float* >( hull.data( ) ), hull.size( ) * 2 );

				constexpr auto k_fade_rings = 14;
				const auto hull_sz = hull.size( );

				draw_list.ensure_cmd( nullptr );

				for ( auto r = 0; r < k_fade_rings; ++r )
				{
					const auto t0 = static_cast< float >( r ) / static_cast< float >( k_fade_rings );
					const auto t1 = static_cast< float >( r + 1 ) / static_cast< float >( k_fade_rings );

					const auto f0 = ( 1.0f - t0 ) * ( 1.0f - t0 );
					const auto f1 = ( 1.0f - t1 ) * ( 1.0f - t1 );

					const auto a0 = static_cast< std::uint8_t >( fill_a * f0 );
					const auto a1 = static_cast< std::uint8_t >( fill_a * f1 );

					if ( a0 == 0 && a1 == 0 )
					{
						continue;
					}

					const auto col0 = xdraw::color{ fill_col.r, fill_col.g, fill_col.b, a0 };
					const auto col1 = xdraw::color{ fill_col.r, fill_col.g, fill_col.b, a1 };

					for ( std::size_t i = 0; i < hull_sz; ++i )
					{
						const auto next = ( i + 1 ) % hull_sz;

						const auto p0_0 = math::vector2{ hull[ i ].x + ( hx - hull[ i ].x ) * t0, hull[ i ].y + ( hy - hull[ i ].y ) * t0 };
						const auto p1_0 = math::vector2{ hull[ next ].x + ( hx - hull[ next ].x ) * t0, hull[ next ].y + ( hy - hull[ next ].y ) * t0 };
						const auto p1_1 = math::vector2{ hull[ next ].x + ( hx - hull[ next ].x ) * t1, hull[ next ].y + ( hy - hull[ next ].y ) * t1 };
						const auto p0_1 = math::vector2{ hull[ i ].x + ( hx - hull[ i ].x ) * t1, hull[ i ].y + ( hy - hull[ i ].y ) * t1 };

						const auto v0 = draw_list.emit_vtx( p0_0.x, p0_0.y, 0.0f, 0.0f, col0 );
						const auto v1 = draw_list.emit_vtx( p1_0.x, p1_0.y, 0.0f, 0.0f, col0 );
						const auto v2 = draw_list.emit_vtx( p1_1.x, p1_1.y, 0.0f, 0.0f, col1 );
						const auto v3 = draw_list.emit_vtx( p0_1.x, p0_1.y, 0.0f, 0.0f, col1 );

						draw_list.emit_quad( v0, v1, v2, v3 );
					}
				}

				draw_list.polyline( hull_span, xdraw::color{ outline_col.r, outline_col.g, outline_col.b, outline_a }, true, cfg.outline_thickness );

				if ( cfg.glow.value )
				{
					auto& glow = xdraw::get_glow( );
					const auto ga = static_cast< std::uint8_t >( static_cast< float >( outline_col.a ) * cfg.glow_strength * alpha_scale );
					glow.polyline( hull_span, xdraw::color{ outline_col.r, outline_col.g, outline_col.b, ga }, true, cfg.outline_thickness + 2.0f );
				}
			}
		}

		const auto& ind_cfg = settings::g_esp.m_projectile.m_overlay.m_indicator.get_group( 2 );
		if ( ind_cfg.enabled.value )
		{
			if ( active_count > 0 )
			{
				state.last_avg_pos = avg_pos * ( 1.0f / static_cast< float >( active_count ) );
			}

			if ( state.last_avg_pos.length_sqr( ) > 0.0f )
			{
				const auto indicator_pos = state.last_avg_pos;
				const auto fire_lifetime = memory::read<float>( entity.ptr + SCHEMA( "C_Inferno", "m_nFireLifetime"_hash ) );
				const auto elapsed = std::chrono::duration<float>( std::chrono::steady_clock::now( ) - state.spawn_time ).count( );
				const auto remaining = std::max( 0.0f, fire_lifetime - elapsed );
				const auto frac = std::clamp( remaining / fire_lifetime, 0.0f, 1.0f );

				const auto target_proj = systems::g_view.project_full( indicator_pos );
				const auto anchor_proj = systems::g_view.project_full( indicator_pos + math::vector3{ 0.0f, 0.0f, detail::anchor_world_offset_z } );

				const auto [screen_w, screen_h] = xdraw::viewport_size( );
				const auto sw = static_cast< float >( screen_w );
				const auto sh = static_cast< float >( screen_h );
				const auto center_x = sw * 0.5f;
				const auto center_y = sh * 0.5f;

				constexpr auto half_pi{ std::numbers::pi_v<float> *0.5f };

				float icx{}, icy{};
				float dir_angle{};

				if ( anchor_proj.on_screen && target_proj.w > 0.0f )
				{
					icx = anchor_proj.screen.x;
					icy = anchor_proj.screen.y;

					const auto dx = target_proj.screen.x - icx;
					const auto dy = target_proj.screen.y - icy;
					const auto len = std::sqrtf( dx * dx + dy * dy );

					dir_angle = len > 0.1f ? std::atan2f( dy, dx ) : half_pi;
				}
				else
				{
					auto dx = target_proj.screen.x - center_x;
					auto dy = target_proj.screen.y - center_y;

					if ( target_proj.w <= 0.0f )
					{
						dx = -dx;
						dy = -dy;
					}

					const auto len = std::sqrtf( dx * dx + dy * dy );
					if ( len >= 1.0f )
					{
						dx /= len;
						dy /= len;

						auto t_min = std::numeric_limits<float>::max( );

						if ( std::fabsf( dx ) > 0.001f )
						{
							const auto t_left = ( detail::edge_padding - center_x ) / dx;
							const auto t_right = ( sw - detail::edge_padding - center_x ) / dx;

							if ( t_left > 0.0f )
							{
								t_min = std::fminf( t_min, t_left );
							}

							if ( t_right > 0.0f )
							{
								t_min = std::fminf( t_min, t_right );
							}
						}

						if ( std::fabsf( dy ) > 0.001f )
						{
							const auto t_top = ( detail::edge_padding - center_y ) / dy;
							const auto t_bottom = ( sh - detail::edge_padding - center_y ) / dy;

							if ( t_top > 0.0f )
							{
								t_min = std::fminf( t_min, t_top );
							}

							if ( t_bottom > 0.0f )
							{
								t_min = std::fminf( t_min, t_bottom );
							}
						}

						const auto edge_x = std::clamp( center_x + dx * t_min, detail::edge_padding, sw - detail::edge_padding );
						const auto edge_y = std::clamp( center_y + dy * t_min, detail::edge_padding, sh - detail::edge_padding );

						dir_angle = std::atan2f( dy, dx );
						icx = edge_x - std::cosf( dir_angle ) * detail::arrow_tip_r;
						icy = edge_y - std::sinf( dir_angle ) * detail::arrow_tip_r;

						this->add_indicator( middle_draw_list, icx, icy, dir_angle, true, frac, state.fade_alpha, true, ind_cfg );
					}

					return;
				}

				this->add_indicator( middle_draw_list, icx, icy, dir_angle, true, frac, state.fade_alpha, true, ind_cfg );
			}
		}
	}

	void overlay::add_label( xdraw::draw_list& draw_list, const math::vector2& screen, const info& info, const settings::esp::projectile::overlay::group& cfg )
	{
		static constexpr const char* k_names[ ]{ "he", "flash", "smoke", "molotov", "decoy" };
		static constexpr std::uint32_t k_hashes[ ]{ "C_HEGrenadeProjectile"_hash, "C_FlashbangProjectile"_hash, "C_SmokeGrenadeProjectile"_hash, "C_MolotovProjectile"_hash, "C_DecoyProjectile"_hash };

		const auto show_icon = cfg.display == settings::esp::projectile::overlay::group::display_type::icon || cfg.display == settings::esp::projectile::overlay::group::display_type::text_and_icon;
		const auto show_text = cfg.display == settings::esp::projectile::overlay::group::display_type::text || cfg.display == settings::esp::projectile::overlay::group::display_type::text_and_icon;
		auto y = screen.y;

		if ( show_icon )
		{
			const auto ico = systems::g_icons.get( k_hashes[ info.group_id ], 0.35f );
			if ( ico && ico->texture )
			{
				const auto iw = static_cast< float >( ico->width );
				const auto ih = static_cast< float >( ico->height );
				const auto ix = std::floorf( screen.x - iw * 0.5f );
				const auto iy = std::floorf( y - ih * 0.5f );

				constexpr auto outline{ xdraw::color{ 0, 0, 0, 255 } };

				draw_list.image( ix - 1.0f, iy, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix + 1.0f, iy, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy - 1.0f, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy + 1.0f, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy, iw, ih, ico->texture.Get( ), cfg.icon_color );

				y += ih * 0.5f + 1.0f;
			}
		}

		if ( show_text )
		{
			xdraw::push_font( rendering::g_fonts.smallest_pixel7[ rendering::fonts::size::normal ] );

			const auto name = k_names[ info.group_id ];
			const auto [w, h] = xdraw::measure_text( name );
			draw_list.text( std::floorf( screen.x - w * 0.5f ), std::floorf( y ), name, cfg.text_color, xdraw::text_style::outlined );

			y += h + 1.0f;
			xdraw::pop_font( );
		}

		if ( info.group_id == 2 && cfg.timer.value && info.smoke_active && info.effect_tick_begin > 0 )
		{
			const auto global_vars = memory::read<std::uintptr_t>( addresses::globals::global_vars );
			if ( global_vars )
			{
				const auto cur_tick = memory::read<int>( global_vars + 0x40 );
				if ( cur_tick >= info.effect_tick_begin )
				{
					constexpr auto smoke_duration_seconds{ 20.0f };
					constexpr auto smoke_duration_ticks{ static_cast<int>( smoke_duration_seconds * 64.0f ) };

					const auto elapsed_ticks = cur_tick - info.effect_tick_begin;
					const auto remaining_ticks = std::max( 0, smoke_duration_ticks - elapsed_ticks );
					const auto remaining_seconds = static_cast<float>( remaining_ticks ) / 64.0f;
					const auto frac = std::clamp( static_cast<float>( remaining_ticks ) / static_cast<float>( smoke_duration_ticks ), 0.0f, 1.0f );

					if ( remaining_seconds > 0.05f )
					{
						xdraw::push_font( rendering::g_fonts.smallest_pixel7[ rendering::fonts::size::normal ] );

						char timer_str[ 16 ]{};
						std::snprintf( timer_str, sizeof( timer_str ), "%.1fs", remaining_seconds );
						const auto [tw, th] = xdraw::measure_text( timer_str );
						draw_list.text( std::floorf( screen.x - tw * 0.5f ), std::floorf( y ), timer_str, cfg.timer_color.value, xdraw::text_style::outlined );

						y += th + 1.0f;
						xdraw::pop_font( );

						constexpr auto bar_w{ 36.0f };
						constexpr auto bar_h{ 3.0f };
						const auto bx = std::floorf( screen.x - bar_w * 0.5f );
						const auto by = std::floorf( y );

						draw_list.rect_filled( bx - 1.0f, by - 1.0f, bar_w + 2.0f, bar_h + 2.0f, xdraw::color{ 0, 0, 0, 200 } );
						draw_list.rect_filled( bx, by, std::floorf( bar_w * frac ), bar_h, cfg.timer_color.value );
					}
				}
			}
		}
	}

	overlay::info overlay::get_info( const systems::entities::cached& entity )
	{
		info info{};
		info.entity = entity.ptr;
		info.schema_hash = entity.schema_hash;
		info.group_id = this->get_projectile_group( entity.schema_hash );

		if ( !info.entity || info.group_id == UINT32_MAX )
		{
			return info;
		}

		const auto game_scene_node = memory::read<std::uintptr_t>( info.entity + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
		if ( !game_scene_node )
		{
			info.entity = 0;
			return info;
		}

		info.origin = memory::read<math::vector3>( game_scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
		info.distance = systems::g_view.origin( ).distance( info.origin ) * 0.01905f;

		if ( info.group_id == 0 || info.group_id == 1 )
		{
			const auto explode_tick = memory::read<int>( info.entity + SCHEMA( "C_BaseCSGrenadeProjectile", "m_nExplodeEffectTickBegin"_hash ) );
			info.detonated = explode_tick > 0;
		}
		else if ( info.group_id == 2 )
		{
			info.effect_tick_begin = memory::read<int>( info.entity + SCHEMA( "C_SmokeGrenadeProjectile", "m_nSmokeEffectTickBegin"_hash ) );
			info.smoke_active = memory::read<bool>( info.entity + SCHEMA( "C_SmokeGrenadeProjectile", "m_bDidSmokeEffect"_hash ) );
		}
		else if ( info.group_id == 4 )
		{
			info.effect_tick_begin = memory::read<int>( info.entity + SCHEMA( "C_DecoyProjectile", "m_nDecoyShotTick"_hash ) );
		}

		return info;
	}

	std::uint32_t overlay::get_projectile_group( std::uint32_t schema_hash )
	{
		switch ( schema_hash )
		{
		case "C_HEGrenadeProjectile"_hash:    return 0;
		case "C_FlashbangProjectile"_hash:    return 1;
		case "C_SmokeGrenadeProjectile"_hash: return 2;
		case "C_MolotovProjectile"_hash:      return 3;
		case "C_DecoyProjectile"_hash:        return 4;
		default:                              return UINT32_MAX;
		}
	}

}
