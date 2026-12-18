#pragma once

struct ImDrawList;

namespace features::esp::legacy {

	// Old-DLL style ESP: corner boxes, skeleton, health bar, head dot, snaplines, distance text.
	void render( ImDrawList* draw_list );

}
