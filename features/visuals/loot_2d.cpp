#include <core/pch.hpp>
#include <core/memory.hpp>
#include <ui/render_mgr.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>

namespace features::esp::item {

	void overlay::on_render( xdraw::draw_list& draw_list )
	{
		const auto& overlay_cfg = settings::g_esp.m_item.m_overlay;
		if ( !overlay_cfg.enabled.value )
		{
			return;
		}

		for ( const auto& item : systems::g_entities.get_by_type( systems::entities::type::item ) )
		{
			const auto info = this->get_info( item );
			if ( !info.valid( ) )
			{
				continue;
			}

			const auto group_id = this->get_item_group( info.schema_hash );
			if ( group_id == UINT32_MAX )
			{
				continue;
			}

			if ( !overlay_cfg.is_active( group_id ) || info.distance > overlay_cfg.get_group( group_id ).max_distance )
			{
				continue;
			}

			this->add_label( draw_list, info, overlay_cfg.get_group( group_id ) );
		}
	}

	void overlay::add_label( xdraw::draw_list& draw_list, const info& info, const settings::esp::item::overlay::group& cfg )
	{
		const auto screen = systems::g_view.project( info.origin );
		if ( !systems::g_view.projection_valid( screen ) )
		{
			return;
		}

		const auto show_icon = cfg.display == settings::esp::item::overlay::group::display_type::icon || cfg.display == settings::esp::item::overlay::group::display_type::text_and_icon;
		const auto show_text = cfg.display == settings::esp::item::overlay::group::display_type::text || cfg.display == settings::esp::item::overlay::group::display_type::text_and_icon;
		auto y = screen.y;

		if ( show_icon )
		{
			const auto ico = systems::g_icons.get( info.schema_hash, 0.35f );
			if ( ico && ico->texture )
			{
				const auto iw = static_cast< float >( ico->width );
				const auto ih = static_cast< float >( ico->height );
				const auto ix = std::floorf( screen.x - iw * 0.5f );
				const auto iy = std::floorf( y );

				constexpr auto outline{ xdraw::color{ 0, 0, 0, 255 } };

				draw_list.image( ix - 1.0f, iy, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix + 1.0f, iy, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy - 1.0f, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy + 1.0f, iw, ih, ico->texture.Get( ), outline );
				draw_list.image( ix, iy, iw, ih, ico->texture.Get( ), cfg.icon_color );

				y += ih + 1.0f;
			}
		}

		if ( show_text )
		{
			xdraw::push_font( rendering::g_fonts.smallest_pixel7[ rendering::fonts::size::normal ] );

			const auto [w, h] = xdraw::measure_text( info.name );
			draw_list.text( std::floorf( screen.x - w * 0.5f ), std::floorf( y ), info.name, cfg.text_color, xdraw::text_style::outlined );

			xdraw::pop_font( );
		}
	}

	overlay::info overlay::get_info( const systems::entities::cached& entity )
	{
		info info{};
		info.entity = entity.ptr;
		info.schema_hash = entity.schema_hash;

		if ( !info.entity )
		{
			return info;
		}

		const auto game_scene_node = memory::read<std::uintptr_t>( info.entity + SCHEMA( "C_BaseEntity", "m_pGameSceneNode"_hash ) );
		if ( !game_scene_node )
		{
			return info;
		}

		const auto dormant_offset = SCHEMA( "CGameSceneNode", "m_bDormant"_hash );
		if ( dormant_offset && memory::read<bool>( game_scene_node + dormant_offset ) )
		{
			return info;
		}

		const auto owner_handle = memory::read<std::uint32_t>( info.entity + SCHEMA( "C_BaseEntity", "m_hOwnerEntity"_hash ) );
		if ( owner_handle && owner_handle != 0xffffffff )
		{
			return info;
		}

		const auto parent_offset = SCHEMA( "CGameSceneNode", "m_pParent"_hash );
		if ( parent_offset )
		{
			const auto parent_node = memory::read<std::uintptr_t>( game_scene_node + parent_offset );
			if ( parent_node )
			{
				return info;
			}
		}

		info.origin = memory::read<math::vector3>( game_scene_node + SCHEMA( "CGameSceneNode", "m_vecAbsOrigin"_hash ) );
		info.distance = systems::g_view.origin( ).distance( info.origin ) * 0.01905f;

		const auto subclass_offset = SCHEMA( "C_BaseEntity", "m_nSubclassID"_hash );
		if ( subclass_offset )
		{
			info.vdata = memory::read<std::uintptr_t>( info.entity + subclass_offset + 0x8 );
			if ( info.vdata )
			{
				const auto name_offset = SCHEMA( "CCSWeaponBaseVData", "m_szName"_hash );
				if ( name_offset )
				{
					const auto name_ptr = memory::read<const char*>( info.vdata + name_offset );
					if ( name_ptr )
					{
						info.name = memory::read_string( reinterpret_cast< std::uintptr_t >( name_ptr ), 64 );
						if ( info.name.starts_with( "weapon_" ) )
						{
							info.name.erase( 0, 7 );
						}
					}
				}
			}
		}

		if ( info.name.empty( ) )
		{
			switch ( info.schema_hash )
			{
			case "C_DEagle"_hash:              info.name = "deagle"; break;
			case "C_WeaponElite"_hash:          info.name = "elite"; break;
			case "C_WeaponFiveSeven"_hash:      info.name = "fiveseven"; break;
			case "C_WeaponGlock"_hash:          info.name = "glock"; break;
			case "C_WeaponHKP2000"_hash:        info.name = "hkp2000"; break;
			case "C_WeaponUSPSilencer"_hash:    info.name = "usp-s"; break;
			case "C_WeaponP250"_hash:           info.name = "p250"; break;
			case "C_WeaponCZ75a"_hash:          info.name = "cz75a"; break;
			case "C_WeaponTec9"_hash:           info.name = "tec9"; break;
			case "C_WeaponRevolver"_hash:       info.name = "revolver"; break;
			case "C_WeaponMAC10"_hash:          info.name = "mac10"; break;
			case "C_WeaponMP5SD"_hash:          info.name = "mp5-sd"; break;
			case "C_WeaponMP7"_hash:            info.name = "mp7"; break;
			case "C_WeaponMP9"_hash:            info.name = "mp9"; break;
			case "C_WeaponBizon"_hash:          info.name = "bizon"; break;
			case "C_WeaponP90"_hash:            info.name = "p90"; break;
			case "C_WeaponUMP45"_hash:          info.name = "ump-45"; break;
			case "C_AK47"_hash:                 info.name = "ak47"; break;
			case "C_WeaponM4A1"_hash:           info.name = "m4a4"; break;
			case "C_WeaponM4A1Silencer"_hash:   info.name = "m4a1-s"; break;
			case "C_WeaponAug"_hash:            info.name = "aug"; break;
			case "C_WeaponFamas"_hash:          info.name = "famas"; break;
			case "C_WeaponGalilAR"_hash:        info.name = "galil"; break;
			case "C_WeaponSG556"_hash:          info.name = "sg556"; break;
			case "C_WeaponNOVA"_hash:           info.name = "nova"; break;
			case "C_WeaponSawedoff"_hash:       info.name = "sawedoff"; break;
			case "C_WeaponXM1014"_hash:         info.name = "xm1014"; break;
			case "C_WeaponMag7"_hash:           info.name = "mag7"; break;
			case "C_WeaponAWP"_hash:            info.name = "awp"; break;
			case "C_WeaponG3SG1"_hash:          info.name = "g3sg1"; break;
			case "C_WeaponSCAR20"_hash:         info.name = "scar20"; break;
			case "C_WeaponSSG08"_hash:          info.name = "ssg08"; break;
			case "C_WeaponM249"_hash:           info.name = "m249"; break;
			case "C_WeaponNegev"_hash:          info.name = "negev"; break;
			case "C_HEGrenade"_hash:            info.name = "he grenade"; break;
			case "C_Flashbang"_hash:            info.name = "flashbang"; break;
			case "C_SmokeGrenade"_hash:         info.name = "smoke"; break;
			case "C_MolotovGrenade"_hash:       info.name = "molotov"; break;
			case "C_IncendiaryGrenade"_hash:    info.name = "incendiary"; break;
			case "C_DecoyGrenade"_hash:         info.name = "decoy"; break;
			case "C_C4"_hash:                   info.name = "c4"; break;
			case "C_WeaponTaser"_hash:          info.name = "zeus"; break;
			case "C_Item_Healthshot"_hash:      info.name = "healthshot"; break;
			case "C_Knife"_hash:                info.name = "knife"; break;
			default: break;
			}
		}

		return info;
	}

	std::uint32_t overlay::get_item_group( std::uint32_t schema_hash )
	{
		switch ( schema_hash )
		{
		case "C_DEagle"_hash:
		case "C_WeaponElite"_hash:
		case "C_WeaponFiveSeven"_hash:
		case "C_WeaponGlock"_hash:
		case "C_WeaponHKP2000"_hash:
		case "C_WeaponUSPSilencer"_hash:
		case "C_WeaponP250"_hash:
		case "C_WeaponCZ75a"_hash:
		case "C_WeaponTec9"_hash:
		case "C_WeaponRevolver"_hash:
			return 0;

		case "C_WeaponMAC10"_hash:
		case "C_WeaponMP5SD"_hash:
		case "C_WeaponMP7"_hash:
		case "C_WeaponMP9"_hash:
		case "C_WeaponBizon"_hash:
		case "C_WeaponP90"_hash:
		case "C_WeaponUMP45"_hash:
			return 1;

		case "C_AK47"_hash:
		case "C_WeaponM4A1"_hash:
		case "C_WeaponM4A1Silencer"_hash:
		case "C_WeaponAug"_hash:
		case "C_WeaponFamas"_hash:
		case "C_WeaponGalilAR"_hash:
		case "C_WeaponSG556"_hash:
			return 2;

		case "C_WeaponNOVA"_hash:
		case "C_WeaponSawedoff"_hash:
		case "C_WeaponXM1014"_hash:
		case "C_WeaponMag7"_hash:
			return 3;

		case "C_WeaponAWP"_hash:
		case "C_WeaponG3SG1"_hash:
		case "C_WeaponSCAR20"_hash:
		case "C_WeaponSSG08"_hash:
		case "C_WeaponM249"_hash:
		case "C_WeaponNegev"_hash:
			return 4;

		case "C_HEGrenade"_hash:
		case "C_Flashbang"_hash:
		case "C_SmokeGrenade"_hash:
		case "C_MolotovGrenade"_hash:
		case "C_IncendiaryGrenade"_hash:
		case "C_DecoyGrenade"_hash:
		case "C_C4"_hash:
		case "C_WeaponTaser"_hash:
		case "C_Item_Healthshot"_hash:
		case "C_Knife"_hash:
			return 5;

		default:
			return UINT32_MAX;
		}
	}

}
