#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/systems.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>

namespace features::esp::player {

	bool glow::on_is_glowing( std::uintptr_t owner_entity, std::uint32_t owner_hash ) const
	{
		if ( owner_hash != "C_CSPlayerPawn"_hash )
		{
			return false;
		}

		const auto local = systems::g_local.get( );
		const auto team = memory::read<int>( owner_entity + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) );
		const auto health = memory::read<int>( owner_entity + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) );

		const auto is_other_team = local.is_this_other_team( team );
		const auto is_local = owner_entity == local.view_pawn( );
		const auto is_dead = health <= 0;

		const auto& chams_cfg = settings::g_esp.m_player.m_chams;
		if ( chams_cfg.damage.enabled.value && is_other_team && !is_dead )
		{
			if ( g_chams.get_hit_factor( owner_entity, chams_cfg.damage.duration.value ) > 0.0f )
			{
				return true;
			}
		}

		const auto& cfg = settings::g_esp.m_player.m_glow;
		if ( !cfg.enemy.enabled.value && !cfg.enemy_ragdoll.enabled.value && !cfg.team.enabled.value && !cfg.team_ragdoll.enabled.value && !cfg.local.enabled.value && !cfg.local_ragdoll.enabled.value )
		{
			return false;
		}

		if ( is_dead )
		{
			if ( is_local )
			{
				return cfg.local_ragdoll.enabled.value;
			}

			if ( is_other_team )
			{
				return cfg.enemy_ragdoll.enabled.value;
			}

			return cfg.team_ragdoll.enabled.value;
		}

		if ( is_local && settings::g_misc.m_camera.thirdperson.value )
		{
			return cfg.local.enabled.value;
		}

		if ( is_other_team )
		{
			return cfg.enemy.enabled.value;
		}

		return cfg.team.enabled.value;
	}

	bool glow::on_get_glow_color( std::uintptr_t owner_entity, std::uint32_t owner_hash, float* color, std::uintptr_t glow_property ) const
	{
		if ( owner_hash != "C_CSPlayerPawn"_hash )
		{
			return false;
		}

		const auto local = systems::g_local.get( );
		const auto team = memory::read<int>( owner_entity + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) );
		const auto health = memory::read<int>( owner_entity + SCHEMA( "C_BaseEntity", "m_iHealth"_hash ) );

		const auto is_other_team = local.is_this_other_team( team );
		const auto is_local = owner_entity == local.view_pawn( );
		const auto is_dead = health <= 0;

		const auto& chams_cfg = settings::g_esp.m_player.m_chams;
		if ( chams_cfg.damage.enabled.value && is_other_team && !is_dead )
		{
			const auto factor = g_chams.get_hit_factor( owner_entity, chams_cfg.damage.duration.value );
			if ( factor > 0.0f )
			{
				if ( glow_property )
				{

					(void)memory::safe_write<int>( glow_property + 0x30, 3 );
					(void)memory::safe_write<int>( glow_property + 0x38, std::clamp( health, 0, 100 ) );
					(void)memory::safe_write<int>( glow_property + 0x3c, 100 );
				}

				const auto& col = chams_cfg.damage.color.value;
				color[ 0 ] = col.r / 255.0f;
				color[ 1 ] = col.g / 255.0f;
				color[ 2 ] = col.b / 255.0f;
				color[ 3 ] = ( col.a / 255.0f ) * factor;
				return true;
			}
		}

		if ( glow_property )
		{
			(void)memory::safe_write<int>( glow_property + 0x30, 0 );
		}

		const auto& cfg = settings::g_esp.m_player.m_glow;
		if ( !cfg.enemy.enabled.value && !cfg.enemy_ragdoll.enabled.value && !cfg.team.enabled.value && !cfg.team_ragdoll.enabled.value && !cfg.local.enabled.value && !cfg.local_ragdoll.enabled.value )
		{
			return false;
		}

		const settings::esp::glow_target* target{ nullptr };

		if ( is_dead )
		{
			if ( is_local )
			{
				target = &cfg.local_ragdoll;
			}
			else if ( is_other_team )
			{
				target = &cfg.enemy_ragdoll;
			}
			else
			{
				target = &cfg.team_ragdoll;
			}
		}
		else
		{
			if ( is_local )
			{
				if ( settings::g_misc.m_camera.thirdperson.value )
				{
					target = &cfg.local;
				}
			}
			else if ( is_other_team )
			{
				target = &cfg.enemy;
			}
			else
			{
				target = &cfg.team;
			}
		}

		if ( !target || !target->enabled.value )
		{
			return false;
		}

		color[ 0 ] = target->color.value.r / 255.0f;
		color[ 1 ] = target->color.value.g / 255.0f;
		color[ 2 ] = target->color.value.b / 255.0f;
		color[ 3 ] = target->color.value.a / 255.0f;

		return true;
	}

}
