#pragma once

#include <config.hpp>

namespace settings {

	// ESP settings for the old-DLL style renderer (boxes / skeleton / health bar).
	struct legacy_esp_cfg
	{
		xui::setting enabled{ true, {}, "esp", "legacy esp" };
		xui::setting box{ true, {}, "box", "legacy esp" };
		xui::setting skeleton{ true, {}, "skeleton", "legacy esp" };
		xui::setting health_bar{ true, {}, "health bar", "legacy esp" };
		xui::setting head_dot{ true, {}, "head dot", "legacy esp" };
		xui::setting snaplines{ false, {}, "snaplines", "legacy esp" };
		xui::setting distance_text{ true, {}, "distance & hp", "legacy esp" };
		xui::setting debug_bone_ids{ false, {}, "bone ids", "legacy esp" };

		config::val<float> render_distance{ 120.0f, "legacy esp", "render distance" };
		config::val<float> skeleton_thickness{ 1.5f, "legacy esp", "skeleton thickness" };

		config::col box_color{ { 200, 205, 220, 255 }, "legacy esp", "box color" };
		config::col skeleton_color{ { 240, 240, 245, 255 }, "legacy esp", "skeleton color" };
		config::col head_dot_color{ { 240, 240, 245, 255 }, "legacy esp", "head dot color" };
		config::col snapline_color{ { 240, 240, 245, 255 }, "legacy esp", "snapline color" };
		config::col fov_color{ { 255, 255, 255, 150 }, "legacy esp", "fov color" };
	};

	inline legacy_esp_cfg g_legacy_esp{};

}
