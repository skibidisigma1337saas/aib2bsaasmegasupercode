#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/legacy_settings.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <features/visuals/legacy_esp.hpp>

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace features::esp::legacy {

	namespace {

		[[nodiscard]] ImU32 to_u32( const config::col& c )
		{
			return IM_COL32( static_cast<int>( c.value.r ), static_cast<int>( c.value.g ), static_cast<int>( c.value.b ), static_cast<int>( c.value.a ) );
		}

		[[nodiscard]] bool project( const math::vector3& pos, ImVec2& out )
		{
			const auto p = systems::g_view.project( pos );
			if ( !systems::g_view.projection_valid( p ) )
			{
				return false;
			}

			out = ImVec2( p.x, p.y );
			return true;
		}

		constexpr auto k_none{ ~0u };
		constexpr std::array k_chains
		{
			std::array{ cstypes::bone_ids::head, cstypes::bone_ids::neck, cstypes::bone_ids::spine_4, cstypes::bone_ids::spine_3, cstypes::bone_ids::spine_2, cstypes::bone_ids::spine_1, cstypes::bone_ids::pelvis },
			std::array{ cstypes::bone_ids::left_hand, cstypes::bone_ids::left_elbow, cstypes::bone_ids::left_shoulder, cstypes::bone_ids::left_clavicle, cstypes::bone_ids::spine_4, k_none, k_none },
			std::array{ cstypes::bone_ids::right_hand, cstypes::bone_ids::right_elbow, cstypes::bone_ids::right_shoulder, cstypes::bone_ids::right_clavicle, cstypes::bone_ids::spine_4, k_none, k_none },
			std::array{ cstypes::bone_ids::left_foot, cstypes::bone_ids::left_knee, cstypes::bone_ids::left_hip, cstypes::bone_ids::pelvis, k_none, k_none, k_none },
			std::array{ cstypes::bone_ids::right_foot, cstypes::bone_ids::right_knee, cstypes::bone_ids::right_hip, cstypes::bone_ids::pelvis, k_none, k_none, k_none },
		};

	}

	void render( ImDrawList* dl )
	{
		if ( !settings::g_legacy_esp.enabled.value || !systems::g_view.has_camera( ) )
		{
			return;
		}

		const auto& cfg = settings::g_legacy_esp;
		const auto local = systems::g_local.get( );
		const auto [w, h] = ImGui::GetIO( ).DisplaySize;
		if ( !local.is_valid( ) || w <= 0.0f || h <= 0.0f )
		{
			return;
		}

		const auto col_box = to_u32( cfg.box_color );
		const auto col_skel = to_u32( cfg.skeleton_color );
		const auto col_head = to_u32( cfg.head_dot_color );
		const auto col_snap = to_u32( cfg.snapline_color );

		const auto node_offset = SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash );
		const auto origin_offset = SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash );

		for ( const auto& p : systems::g_entities.get_by_type( systems::entities::type::player ) )
		{
			if ( !p.ptr || p.ptr == local.view_controller( ) )
			{
				continue;
			}

			if ( !memory::read<bool>( p.ptr + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ) )
			{
				continue;
			}

			const auto pawn_handle = memory::read<std::uint32_t>( p.ptr + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) );
			const auto pawn = systems::g_entities.lookup( pawn_handle );
			if ( !pawn || pawn == local.view_pawn( ) )
			{
				continue;
			}

			const auto team = memory::read<std::int32_t>( pawn + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) );
			if ( !local.is_this_other_team( team ) )
			{
				continue;
			}

			const auto health = memory::read<std::int32_t>( pawn + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) );
			if ( health < 1 || health > 100 )
			{
				continue;
			}

			if ( memory::read<bool>( pawn + SCHEMA( "C_CSPlayerPawn", "m_bGunGameImmunity"_hash ) ) )
			{
				continue;
			}

			const auto node = memory::read<std::uintptr_t>( pawn + node_offset );
			if ( !node || !memory::is_valid_address( node ) )
			{
				continue;
			}

			auto origin = memory::read<math::vector3>( node + origin_offset );
			auto bones = systems::g_bones.get_skeleton( pawn );

			const auto has_bones = bones[ cstypes::bone_ids::pelvis ].position.length_sqr( ) > 1.0f &&
				bones[ cstypes::bone_ids::head ].position.length_sqr( ) > 1.0f;

			if ( has_bones )
			{
				const auto lz = bones[ cstypes::bone_ids::left_foot ].position.z;
				const auto rz = bones[ cstypes::bone_ids::right_foot ].position.z;
				origin.x = bones[ cstypes::bone_ids::pelvis ].position.x;
				origin.y = bones[ cstypes::bone_ids::pelvis ].position.y;
				origin.z = ( lz > 1.0f && rz > 1.0f ) ? std::min( lz, rz ) : origin.z;
			}

			const auto dist_m = systems::g_view.origin( ).distance( origin ) * 0.01905f;
			if ( dist_m > cfg.render_distance.value )
			{
				continue;
			}

			float min_x = 1e9f, min_y = 1e9f, max_x = -1e9f, max_y = -1e9f;
			int pts_on_screen = 0;
			ImVec2 screen_bones[ 32 ]{};
			bool bone_on_screen[ 32 ]{};

			if ( has_bones )
			{
				for ( auto i = 0u; i < 32u; ++i )
				{
					const auto& bp = bones[ i ].position;
					if ( bp.length_sqr( ) < 1.0f || bp.distance( origin ) > 120.0f )
					{
						continue;
					}

					ImVec2 s{};
					if ( project( bp, s ) )
					{
						screen_bones[ i ] = s;
						bone_on_screen[ i ] = true;
						min_x = std::min( min_x, s.x );
						min_y = std::min( min_y, s.y );
						max_x = std::max( max_x, s.x );
						max_y = std::max( max_y, s.y );
						++pts_on_screen;
					}
				}
			}

			ImVec2 feet_s{}, top_s{};
			const auto has_feet = project( origin, feet_s );
			const auto has_top = project( origin + math::vector3{ 0.0f, 0.0f, 72.0f }, top_s );

			if ( pts_on_screen < 4 )
			{
				if ( !has_feet || !has_top )
				{
					continue;
				}

				const auto box_h = std::fabs( feet_s.y - top_s.y );
				const auto box_w = box_h * 0.48f;
				min_x = feet_s.x - box_w * 0.5f;
				max_x = feet_s.x + box_w * 0.5f;
				min_y = top_s.y;
				max_y = feet_s.y;
			}
			else
			{
				if ( has_feet )
				{
					max_y = std::max( max_y, feet_s.y );
				}

				const auto box_h = std::max( 10.0f, max_y - min_y );
				const auto pad_x = box_h * 0.14f;
				const auto pad_y = box_h * 0.10f;
				min_x -= pad_x;
				max_x += pad_x;
				min_y -= pad_y;
				max_y += pad_y * 0.4f;
			}

			if ( max_x < 0.0f || min_x > w || max_y < 0.0f || min_y > h )
			{
				continue;
			}

			const auto box_w = std::max( 6.0f, max_x - min_x );
			const auto box_h = std::max( 12.0f, max_y - min_y );

			if ( cfg.box.value )
			{
				const auto c_len = std::min( box_w, box_h ) * 0.28f;
				dl->AddLine( ImVec2( min_x, min_y ), ImVec2( min_x + c_len, min_y ), col_box, 1.5f );
				dl->AddLine( ImVec2( min_x, min_y ), ImVec2( min_x, min_y + c_len ), col_box, 1.5f );
				dl->AddLine( ImVec2( max_x, min_y ), ImVec2( max_x - c_len, min_y ), col_box, 1.5f );
				dl->AddLine( ImVec2( max_x, min_y ), ImVec2( max_x, min_y + c_len ), col_box, 1.5f );
				dl->AddLine( ImVec2( min_x, max_y ), ImVec2( min_x + c_len, max_y ), col_box, 1.5f );
				dl->AddLine( ImVec2( min_x, max_y ), ImVec2( min_x, max_y - c_len ), col_box, 1.5f );
				dl->AddLine( ImVec2( max_x, max_y ), ImVec2( max_x - c_len, max_y ), col_box, 1.5f );
				dl->AddLine( ImVec2( max_x, max_y ), ImVec2( max_x, max_y - c_len ), col_box, 1.5f );
			}

			if ( cfg.health_bar.value )
			{
				const auto hp_ratio = std::clamp( static_cast<float>( health ) / 100.0f, 0.0f, 1.0f );
				const auto bar_x = min_x - 5.0f;
				dl->AddRectFilled( ImVec2( bar_x - 1.0f, min_y - 1.0f ), ImVec2( bar_x + 3.0f, max_y + 1.0f ), IM_COL32( 0, 0, 0, 170 ) );
				const auto hp_col = IM_COL32( static_cast<int>( ( 1.0f - hp_ratio ) * 255.0f ), static_cast<int>( hp_ratio * 255.0f ), 40, 235 );
				dl->AddRectFilled( ImVec2( bar_x, max_y - box_h * hp_ratio ), ImVec2( bar_x + 2.0f, max_y ), hp_col );
			}

			if ( cfg.distance_text.value )
			{
				char buf[ 64 ];
				std::snprintf( buf, sizeof( buf ), "%.1fm | %d HP", dist_m, health );
				const auto ts = ImGui::CalcTextSize( buf );
				const auto tx = min_x + ( box_w - ts.x ) * 0.5f;
				const auto ty = min_y - ts.y - 3.0f;
				dl->AddText( ImVec2( tx + 1.0f, ty + 1.0f ), IM_COL32( 0, 0, 0, 200 ), buf );
				dl->AddText( ImVec2( tx, ty ), IM_COL32( 245, 245, 245, 255 ), buf );
			}

			if ( cfg.snaplines.value )
			{
				dl->AddLine( ImVec2( w * 0.5f, h ), ImVec2( ( min_x + max_x ) * 0.5f, max_y ), col_snap, 1.2f );
			}

			if ( has_bones )
			{
				if ( cfg.skeleton.value )
				{
					const auto thick = cfg.skeleton_thickness.value;
					for ( const auto& chain : k_chains )
					{
						for ( auto i = 0u; i + 1u < chain.size( ); ++i )
						{
							const auto a = chain[ i ];
							const auto b = chain[ i + 1u ];
							if ( a == k_none || b == k_none || a >= 32u || b >= 32u )
							{
								break;
							}

							if ( bone_on_screen[ a ] && bone_on_screen[ b ] )
							{
								dl->AddLine( screen_bones[ a ], screen_bones[ b ], col_skel, thick );
							}
						}
					}
				}

				if ( cfg.head_dot.value && bone_on_screen[ cstypes::bone_ids::head ] )
				{
					const auto rad = std::clamp( box_h * 0.045f, 2.5f, 7.0f );
					dl->AddCircleFilled( screen_bones[ cstypes::bone_ids::head ], rad, col_head );
				}

				if ( cfg.debug_bone_ids.value )
				{
					for ( auto i = 0u; i < 32u; ++i )
					{
						if ( !bone_on_screen[ i ] )
						{
							continue;
						}
						char id_buf[ 8 ];
						std::snprintf( id_buf, sizeof( id_buf ), "%u", i );
						dl->AddText( screen_bones[ i ], IM_COL32( 255, 230, 50, 255 ), id_buf );
					}
				}
			}
		}
	}

}
