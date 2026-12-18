#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <game/game_addresses.hpp>
#include <core/settings.hpp>
#include <core/debug_dump.hpp>
#include <safetyhook.hpp>

#include <features/misc/utility_core.hpp>

namespace features::misc {

	namespace {
		safetyhook::MidHook g_override_bobbing_hook{};

		void hkCalcViewModel_OverrideBobbing( safetyhook::Context& ctx )
		{
			const auto& cfg = settings::g_misc.m_removals;
			if ( !cfg.bobbing.value )
				return;

			const auto modifier = cfg.bobbing_modifier.value;
			ctx.xmm3.f32[ 0 ] *= modifier;
			ctx.xmm8.f32[ 0 ] *= modifier;
		}
	}

	bool removals::initialize( )
	{
		const auto target = PATTERN( patterns::calc_viewmodel_override_bobbing );
		if ( !target )
		{
			logging::console::print( xs( "[error] failed to resolve calc_viewmodel_override_bobbing pattern" ) );
			return false;
		}

		auto hook_res = safetyhook::create_mid( reinterpret_cast<void*>( target ), hkCalcViewModel_OverrideBobbing );
		if ( !hook_res )
		{
			logging::console::print( xs( "[error] failed to hook calc_viewmodel_override_bobbing with safetyhook" ) );
			return false;
		}

		g_override_bobbing_hook = std::move( hook_res );
		return true;
	}

	void removals::shutdown( )
	{
		g_override_bobbing_hook.reset( );
	}

	void removals::on_prepare_scene_material( std::uintptr_t material ) const
	{
		if ( !settings::g_misc.m_removals.skybox_fog.value )
		{
			return;
		}

		const auto parameters = memory::read<std::uintptr_t>( material + 0x20 );
		if ( !parameters )
		{
			return;
		}

		const auto count = memory::read<std::uint32_t>( material + 0x18 );

		for ( auto i = 0u; i < count; i++ )
		{
			const auto parameter = parameters + ( static_cast< std::size_t >( i ) * 0x40 );
			const auto name_ptr = memory::read<const char*>( parameter + 0x28 );

			if ( !name_ptr )
			{
				continue;
			}

			const auto param_hash = fnv1a::runtime_hash( name_ptr );
			if ( param_hash == "g_flBrightnessExposureBias"_hash || param_hash == "g_flRenderOnlyExposureBias"_hash )
			{
				memory::write<float>( parameter, -6.0f );
			}
		}
	}

	void removals::on_override_view( std::uintptr_t view_setup ) const
	{
		const auto input_angles = systems::g_input.get_view_angles( );
		debug_dump::capture( memory::read<math::vector3>( view_setup + 0x4b8 ), input_angles, settings::g_misc.m_removals.recoil.value );

		if ( !settings::g_misc.m_removals.recoil.value )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.is_alive || systems::g_local.is_in_cinematic( ) || local.team < 2 )
		{
			return;
		}

		memory::write<math::vector3>( view_setup + 0x4b8, input_angles );

		const auto services = memory::read<std::uintptr_t>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_pAimPunchServices"_hash ) );
		if ( services && memory::is_valid_address( services ) )
		{
			const auto zero = math::vector3{};
			const auto clear_field = [ & ]( const char* , int offset )
			{
				if ( offset > 0 )
				{
					memory::write<math::vector3>( services + offset, zero );
				}
			};

			clear_field( "m_predictableBaseAngle", SCHEMA( "CCSPlayer_AimPunchServices", "m_predictableBaseAngle"_hash ) );
			clear_field( "m_predictableBaseAngleVel", SCHEMA( "CCSPlayer_AimPunchServices", "m_predictableBaseAngleVel"_hash ) );
			clear_field( "m_unpredictableBaseAngle", SCHEMA( "CCSPlayer_AimPunchServices", "m_unpredictableBaseAngle"_hash ) );
		}
	}

	void removals::on_set_postprocess_vec( __m128i*& value, std::uint32_t hash ) const
	{
		if ( !settings::g_misc.m_removals.post_processing.value )
		{
			return;
		}

		static __m128 zero_vec = _mm_setzero_ps( );

		if ( hash == 0x565EAF76 || hash == 0xB692902E || hash == 0x1313A424 || hash == 0x6E0FAD7E || hash == 0x2ACAB07C )
		{
			value = reinterpret_cast<__m128i*>( &zero_vec );
		}
	}

	void removals::on_frame( ) const
	{
		const auto& rem = settings::g_misc.m_removals;

		if ( addresses::globals::cvar )
		{
			static bool shadows_disabled = false;
			if ( rem.shadows.value )
			{
				if ( const auto csm = addresses::globals::cvar->find( fnv1a::runtime_hash( "cl_csm_enabled" ) ) )
				{
					if ( csm->get<bool>( ) )
					{
						csm->set<bool>( false );
						shadows_disabled = true;
					}
				}
				if ( const auto shadows_cvar = addresses::globals::cvar->find( fnv1a::runtime_hash( "r_shadows" ) ) )
				{
					if ( shadows_cvar->get<bool>( ) )
					{
						shadows_cvar->set<bool>( false );
					}
				}
			}
			else if ( shadows_disabled )
			{
				if ( const auto csm = addresses::globals::cvar->find( fnv1a::runtime_hash( "cl_csm_enabled" ) ) )
				{
					csm->set<bool>( true );
				}
				if ( const auto shadows_cvar = addresses::globals::cvar->find( fnv1a::runtime_hash( "r_shadows" ) ) )
				{
					shadows_cvar->set<bool>( true );
				}
				shadows_disabled = false;
			}

			static bool postprocess_disabled = false;
			if ( rem.post_processing.value )
			{
				if ( const auto pp = addresses::globals::cvar->find( fnv1a::runtime_hash( "mat_postprocess_enable" ) ) )
				{
					if ( pp->get<bool>( ) )
					{
						pp->set<bool>( false );
						postprocess_disabled = true;
					}
				}
			}
			else if ( postprocess_disabled )
			{
				if ( const auto pp = addresses::globals::cvar->find( fnv1a::runtime_hash( "mat_postprocess_enable" ) ) )
				{
					pp->set<bool>( true );
				}
				postprocess_disabled = false;
			}
		}
	}

}
