#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>
#include <game/game_addresses.hpp>
namespace features::misc {
	namespace {

		[[nodiscard]] std::string controller_name( std::uintptr_t controller )
		{
			if ( !controller )
			{
				return {};
			}

			const auto name_ptr = memory::safe_read<std::uintptr_t>(
				controller + SCHEMA( "CCSPlayerController", "m_sSanitizedPlayerName"_hash ) ).value_or( 0 );
			return memory::read_string( name_ptr, 127 );
		}

		void submit_name_change( const std::string& display_name )
		{
			if ( display_name.empty( ) )
			{
				return;
			}

			other::s_display_name = display_name;
			other::s_name_change_pending = true;
			memory::call<void>( PATTERN( patterns::engine_client_cmd ), addresses::globals::source2engine_to_client, 0, xs( "setinfo name x" ), 0x7ffef001 );
			other::s_name_change_pending = false;
		}

	}

	void other::on_round_start( )
	{
		this->do_autobuy( );
	}

	void other::on_player_death( std::uintptr_t event )
	{
		if ( !event )
		{
			return;
		}

		const auto attacker_key = cstypes::event_hash{ 0, "attacker" };
		const auto attacker = memory::call<std::uintptr_t>( PATTERN (patterns::game_event_get_controller), event, &attacker_key );
	}

	void other::on_frame_stage_notify( )
	{
		this->do_player_alpha_changing( );
		this->do_reveal_radar( );
		this->do_unlock_spectating( );
		this->do_name_changing( );
		this->do_viewmodel_adjust( );
		this->do_auto_accept( );
	}

	void other::do_unlock_spectating( ) const
	{
		if ( !settings::g_misc.unlock_spectating.value )
		{
			return;
		}

		if ( const auto cvar = CONVAR( "mp_forcecamera" ) )
		{
			cvar->m_value.i32 = 0;
		}

		if ( const auto cvar = CONVAR( "spec_show_xray" ) )
		{
			cvar->m_value.i1 = true;
		}

		if ( const auto cvar = CONVAR( "cl_radar_show_all_players_when_spectating" ) )
		{
			cvar->m_value.i1 = true;
		}

		const auto local_player_controller = memory::read<std::uintptr_t>( addresses::globals::local_player_controller );
		if ( !local_player_controller )
		{
			return;
		}

		const auto pawn_handle = memory::read<std::uint32_t>( local_player_controller + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) );
		if ( pawn_handle )
		{
			const auto pawn = systems::g_entities.lookup( pawn_handle );
			if ( pawn )
			{
				const auto obs_services = memory::read<std::uintptr_t>( pawn + SCHEMA( "C_BasePlayerPawn", "m_pObserverServices"_hash ) );
				if ( obs_services )
				{
					memory::write<bool>( obs_services + SCHEMA( "CPlayer_ObserverServices", "m_bForcedObserverMode"_hash ), false );
				}
			}
		}

		const auto observer_pawn_handle = memory::read<std::uint32_t>( local_player_controller + SCHEMA( "CCSPlayerController", "m_hObserverPawn"_hash ) );
		if ( observer_pawn_handle )
		{
			const auto observer_pawn = systems::g_entities.lookup( observer_pawn_handle );
			if ( observer_pawn )
			{
				const auto obs_services = memory::read<std::uintptr_t>( observer_pawn + SCHEMA( "C_BasePlayerPawn", "m_pObserverServices"_hash ) );
				if ( obs_services )
				{
					memory::write<bool>( obs_services + SCHEMA( "CPlayer_ObserverServices", "m_bForcedObserverMode"_hash ), false );
				}
			}
		}
	}

	void other::do_reveal_radar( ) const
	{
		if ( !settings::g_misc.reveal_radar.value )
		{
			return;
		}

		const auto local = systems::g_local.get( );
		if ( !local.is_valid( ) )
		{
			return;
		}

		const auto spotted_state_offset = SCHEMA( "C_CSPlayerPawn", "m_entitySpottedState"_hash );
		const auto spotted_offset = SCHEMA( "EntitySpottedState_t", "m_bSpotted"_hash );

		for ( const auto& player : systems::g_entities.get_by_type( systems::entities::type::player ) )
		{
			const auto controller = player.ptr;
			if ( !controller || !memory::read<bool>( controller + SCHEMA( "CCSPlayerController", "m_bPawnIsAlive"_hash ) ) )
			{
				continue;
			}

			const auto pawn_handle = memory::read<std::uint32_t>( controller + SCHEMA( "CBasePlayerController", "m_hPawn"_hash ) );
			const auto pawn = systems::g_entities.lookup( pawn_handle );
			if ( !pawn || pawn == local.view_pawn( ) )
			{
				continue;
			}

			const auto team = memory::read<int>( pawn + SCHEMA( "C_BaseEntity", "m_iTeamNum"_hash ) );
			if ( !local.is_this_other_team( team ) )
			{
				continue;
			}

			memory::write<bool>( pawn + spotted_state_offset + spotted_offset, true );
		}
	}

	void other::do_autobuy( ) const
	{
		if ( !settings::g_misc.m_autobuy.enabled )
		{
			return;
		}

		std::string cmd {};

		switch ( settings::g_misc.m_autobuy.primary_weapon )
		{
		case 1: cmd += xs( "buy ak47; buy m4a1; " ); break;
		case 2: cmd += xs( "buy sg556; buy aug; " ); break;
		case 3: cmd += xs( "buy ssg08; " ); break;
		case 4: cmd += xs( "buy awp; " ); break;
		case 5: cmd += xs( "buy g3sg1; buy scar20; " ); break;
		}

		if ( settings::g_misc.m_autobuy.armor )
		{
			cmd += xs( "buy vesthelm; buy vest; " );
		}

		if ( settings::g_misc.m_autobuy.taser )
		{
			cmd += xs( "buy taser; " );
		}

		if ( settings::g_misc.m_autobuy.defuser )
		{
			cmd += xs( "buy defuser; " );
		}

		switch ( settings::g_misc.m_autobuy.secondary_weapon )
		{
		case 1: cmd += xs( "buy elite; " ); break;
		case 2: cmd += xs( "buy fiveseven; buy tec9; " ); break;
		case 3: cmd += xs( "buy deagle; " ); break;
		case 4: cmd += xs( "buy revolver; " ); break;
		}

		for ( auto i = 0; i < 5; ++i )
		{
			if ( !settings::g_misc.m_autobuy.grenades[ i ] )
			{
				continue;
			}

			switch ( i )
			{
			case 0: cmd += xs( "buy molotov; buy incgrenade; " ); break;
			case 1: cmd += xs( "buy hegrenade; " ); break;
			case 2: cmd += xs( "buy smokegrenade; " ); break;
			case 3: cmd += xs( "buy flashbang; " ); break;
			case 4: cmd += xs( "buy decoy; " ); break;
			}
		}

		if ( !cmd.empty( ) )
		{
			memory::call<void>(PATTERN (patterns::engine_client_cmd), addresses::globals::source2engine_to_client, 0, cmd.c_str( ), 0x7ffef001 );
		}
	}

	void other::do_player_alpha_changing( )
	{
		const auto local = systems::g_local.get( );

		if ( !local.pawn || !local.is_alive )
		{
			if ( this->m_is_alpha_changed && local.pawn )
			{
				memory::call<void>( PATTERN (patterns::game_event_get_string), local.pawn, 255 );
			}

			this->m_is_alpha_changed = false;
			return;
		}

		if ( !settings::g_esp.m_local_alpha.enabled.value )
		{
			if ( this->m_is_alpha_changed )
			{
				this->m_is_alpha_changed = false;
				memory::call<void>( PATTERN (patterns::game_event_get_string), local.pawn, 255 );
			}

			return;
		}

		const auto is_scoped = memory::read<bool>( local.pawn + SCHEMA( "C_CSPlayerPawn", "m_bIsScoped"_hash ) );
		const auto should_apply = !settings::g_esp.m_local_alpha.only_scoped.value || is_scoped;

		if ( should_apply )
		{
			this->m_is_alpha_changed = true;
			const auto alpha = static_cast< std::uint8_t >( settings::g_esp.m_local_alpha.opacity.value * 255.0f );
			memory::call<void>( PATTERN (patterns::game_event_get_string), local.pawn, alpha );
		}
		else
		{
			if ( this->m_is_alpha_changed )
			{
				this->m_is_alpha_changed = false;
				memory::call<void>( PATTERN (patterns::game_event_get_string), local.pawn, 255 );
			}
		}
	}

	void other::do_name_changing( )
	{
		const auto local = systems::g_local.get( );
		const auto& cfg = settings::g_misc.m_name_changer;
		const auto enabled = cfg.clantag.value || cfg.override_name.value;

		if ( !enabled )
		{
			if ( this->m_name_changer_active && local.controller && !this->m_original_name.empty( ) )
			{
				submit_name_change( this->m_original_name );
			}

			this->m_name_changer_active = false;
			this->m_name_changer_controller = 0;
			this->m_original_name.clear( );
			this->m_last_sent_name.clear( );
			other::s_display_name.clear( );
			return;
		}

		if ( !local.controller )
		{
			return;
		}

		if ( !this->m_name_changer_active )
		{
			this->m_original_name = controller_name( local.controller );
			if ( this->m_original_name.empty( ) )
			{
				this->m_original_name = xs( "Player" );
			}

			this->m_name_changer_active = true;
			this->m_name_changer_controller = local.controller;
			this->m_last_sent_name.clear( );
		}
		else if ( this->m_name_changer_controller != local.controller )
		{

			this->m_name_changer_controller = local.controller;
			this->m_last_sent_name.clear( );
		}

		const auto& configured_name = cfg.name.value;
		const auto& base_name = cfg.override_name.value && !configured_name.empty( )
			? configured_name
			: this->m_original_name;

		std::string display_name = base_name;
		if ( cfg.clantag.value )
		{
			constexpr std::string_view tag{ "estra" };
			constexpr auto ticks_per_step{ 16 };
			constexpr auto phase_count{ static_cast<int>( tag.size( ) * 2 ) };

			const auto global_vars = memory::safe_read<std::uintptr_t>( addresses::globals::global_vars ).value_or( 0 );
			const auto current_tick = global_vars
				? memory::safe_read<int>( global_vars + 0x44 ).value_or( 0 )
				: 0;
			auto phase = current_tick / ticks_per_step % phase_count;
			if ( phase < 0 )
			{
				phase += phase_count;
			}

			const auto reveal_index = phase <= static_cast<int>( tag.size( ) )
				? phase
				: phase_count - phase;
			const auto visible_tag = tag.substr( 0, static_cast<std::size_t>( reveal_index ) );
			if ( !visible_tag.empty( ) )
			{
				display_name.reserve( base_name.size( ) + visible_tag.size( ) + 3 );
				display_name = "[";
				display_name += visible_tag;
				display_name += "] ";
				display_name += base_name;
			}
		}
		if ( display_name == this->m_last_sent_name )
		{
			return;
		}

		submit_name_change( display_name );
		this->m_last_sent_name = std::move( display_name );
	}

	void other::do_kill_feed_preservation( )
	{

	}

	void other::do_viewmodel_adjust( )
	{
		const auto& cfg = settings::g_misc.m_viewmodel_adjust;
		if ( !cfg.enabled.value )
		{
			this->m_cached_vm_fov = std::numeric_limits<float>::quiet_NaN( );
			return;
		}

		if ( cfg.fov.value != this->m_cached_vm_fov )
		{
			if ( const auto cvar = addresses::globals::cvar->find( "viewmodel_fov"_hash ) )
			{
				cvar->m_value.fl = cfg.fov.value;
			}
			this->m_cached_vm_fov = cfg.fov.value;
		}
	}

	void other::do_auto_accept( )
	{
		if ( !settings::g_misc.auto_accept.value )
		{
			return;
		}

		static bool script_injected = false;
		static int throttle = 0;
		if ( ++throttle < 64 )
		{
			return;
		}
		throttle = 0;

		if ( !addresses::globals::panorama )
		{
			return;
		}

		const auto try_root = [ ]( std::uintptr_t global ) -> std::uintptr_t
		{
			if ( !global )
			{
				return 0;
			}
			const auto root = memory::safe_read<std::uintptr_t>( global ).value_or( 0 );
			if ( !root )
			{
				return 0;
			}
			const auto panel = memory::safe_read<std::uintptr_t>( root + 0x8 ).value_or( 0 );
			const auto vtable = panel ? memory::safe_read<std::uintptr_t>( panel ).value_or( 0 ) : 0;
			if ( vtable && memory::safe_read<std::uintptr_t>( vtable ).value_or( 0 ) )
			{
				return panel;
			}
			return 0;
		};

		const auto script_panel = try_root( addresses::globals::main_menu_panel );
		if ( !script_panel )
		{
			return;
		}

		const auto ui_engine = memory::call_vfunc<std::uintptr_t>( addresses::globals::panorama, 13 );
		if ( !ui_engine )
		{
			return;
		}

		static constexpr const char k_auto_accept_script[] = R"PANORAMA(
(function () {
	const panel = $.GetContextPanel();
	if (panel.SAutoAccept) {
		panel.SAutoAccept.enabled = true;
		return;
	}
	const state = panel.SAutoAccept = {
		enabled: true, delay: 0.5, pending: null, ready: false, accepted: false
	};
	state.ready = typeof LobbyAPI !== "undefined" &&
		typeof LobbyAPI.GetReadyTimeRemainingSeconds === 'function' && LobbyAPI.GetReadyTimeRemainingSeconds() > 0;
	const arm = function () {
		if (!state.enabled || !state.ready || state.accepted || state.pending !== null) return;
		state.pending = $.Schedule(state.delay, function () {
			state.pending = null;
			if (!panel.IsValid() || !state.enabled || !state.ready || state.accepted) return;
			if (typeof LobbyAPI !== "undefined" && typeof LobbyAPI.GetReadyTimeRemainingSeconds === 'function' &&
				LobbyAPI.GetReadyTimeRemainingSeconds() > 0) {
				state.accepted = true;
				$.DispatchEvent('MatchAssistedAccept');
			}
		});
	};
	$.RegisterForUnhandledEvent('PanoramaComponent_Lobby_ReadyUpForMatch', function (shouldShow) {
		if (!shouldShow) { state.ready = false; state.accepted = false; return; }
		state.ready = true;
		arm();
	});
	$.RegisterForUnhandledEvent('CloseAcceptPopup', function() { state.ready = false; state.accepted = false; });
	$.RegisterForUnhandledEvent('PanoramaComponent_Lobby_ShowPreMatchInterface', function () { state.ready = false; state.accepted = true; });
	$.RegisterForUnhandledEvent('MatchAssistedAccept', function () { state.accepted = true; });
})();
)PANORAMA";

		if ( !script_injected )
		{
			memory::call_vfunc<void>(
				ui_engine,
				77,
				script_panel,
				k_auto_accept_script,
				"<auto_accept>",
				0,
				0,
				false,
				false
			);
			script_injected = true;
		}
	}

}
