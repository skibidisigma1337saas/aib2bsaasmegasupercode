#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/logging.hpp>
#include <core/settings.hpp>
#include <features/features.hpp>
#include <game/game_addresses.hpp>

namespace features::misc {

	void c_ui_engine::run_script (c_ui_panel*, const char*) {
	}

	c_ui_engine* c_panorama_ui_engine::get_ui_engine () {
		return nullptr;
	}

	c_ui_panel* scoreboard_weapons::find_hud_panel () const {
		return nullptr;
	}

	void scoreboard_weapons::on_level_change () {
		m_script_injected = false;
		m_cache.clear ();
		m_scoreboard_open = false;
		m_throttle = 0;
		m_init_throttle = 0;
		m_ui_engine = nullptr;
		m_script_panel = nullptr;
	}

	void scoreboard_weapons::on_frame_stage_notify () {
	}

	void scoreboard_weapons::try_initialize () {
	}

	bool scoreboard_weapons::run_script (const std::string&) {
		return false;
	}

	void scoreboard_weapons::send_player_weapons (
		std::uintptr_t,
		std::span<const systems::entities::cached>) {
	}

	bool scoreboard_weapons::send_clear (std::uint64_t) {
		return false;
	}

	void scoreboard_weapons::clear_all () {
		m_cache.clear ();
	}

}
