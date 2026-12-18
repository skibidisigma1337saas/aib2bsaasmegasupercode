#pragma once

#include <features/combat/aim_core.hpp>
#include <features/combat/our_aim.hpp>
#include <features/visuals/overlay_core.hpp>
#include <features/misc/utility_core.hpp>
#include <features/movement/locomotion.hpp>
#include <features/world/atmosphere.hpp>
#include <features/inventory/loadout.hpp>

namespace features {

	namespace combat {

		inline shared g_shared{};
		inline misc g_misc{};
		inline rage g_rage{};
		inline legit g_legit{};
		inline our_aim g_our_aim{};

	}

	namespace esp {

		namespace player {

			inline glow g_glow{};
			inline chams g_chams{};
			inline overlay g_overlay{};

		}

		namespace item {

			inline glow g_glow{};
			inline chams g_chams{};
			inline overlay g_overlay{};

		}

		namespace projectile {

			inline overlay g_overlay{};
			inline tracers g_tracers{};

		}

		namespace other {

			inline overlay g_overlay{};

		}

	}

	namespace misc {

		inline projectile_trajectory g_projectile_trajectory{};
		inline dlight g_dlight{};
		inline impacts g_impacts{};
		inline removals g_removals{};
		inline camera g_camera{};
		inline hud g_hud{};
		inline other g_other{};
		inline scoreboard_weapons g_scoreboard_weapons{};
		inline music_player g_music_player{};

	}

	namespace movement {

		inline bhop g_bhop{};
		inline airstrafe g_airstrafe{};
		inline test_strafer g_test_strafer{};
		inline jumpbug g_jumpbug{};
		inline jump_styles g_jump_styles{};
		inline fastladder g_fastladder{};
		inline edgejump g_edgejump{};
		inline ladder_edgejump g_ladder_edgejump{};
		inline edgestop g_edgestop{};
		inline edgebug g_edgebug{};
		inline slowwalk g_slowwalk{};
		inline pixelsurf g_pixelsurf{};
		inline texturebug g_texturebug{};

	}

	namespace world {

		inline weather g_weather{};
		inline scene g_scene{};
		inline smoke g_smoke{};

	}

	namespace changer {

		inline econ_item_system g_econ_item_system{};
		inline agents g_agents{};
		inline gloves g_gloves{};
		inline guns g_guns{};
		inline knives g_knives{};
		inline inventory_changer& g_inventory_changer = inventory_changer::get( );

	}

}
