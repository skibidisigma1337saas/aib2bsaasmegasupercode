#pragma once

#include <game/systems.hpp>

namespace features::combat {

	// Our original aimbot (ported from the legacy Dll1 implementation) living on top of estra internals.
	struct our_aim_settings
	{
		enum class bone : int
		{
			head,
			neck,
			chest,
			stomach
		};

		xui::setting enabled{ true, {}, "enabled", "legitbot" };
		config::val<int> key{ VK_XBUTTON2, "legitbot", "aim key" };
		config::enm<bone> aim_bone{ bone::head, "legitbot", "aim bone" };
		config::val<float> fov{ 8.0f, "legitbot", "aim fov" };
		config::val<float> smooth{ 6.0f, "legitbot", "aim smooth" };
		config::val<float> max_distance{ 120.0f, "legitbot", "aim max distance" };

		xui::setting triggerbot{ false, {}, "triggerbot", "legitbot" };
		config::val<int> trigger_key{ VK_MENU, "legitbot", "trigger key" };
		config::val<float> trigger_fov{ 1.5f, "legitbot", "trigger fov" };
		config::val<int> trigger_delay{ 20, "legitbot", "trigger delay" };

		xui::setting draw_fov{ true, {}, "draw aim fov", "legitbot" };
		config::col fov_color{ { 255, 255, 255, 150 }, "legitbot", "aim fov color" };
	};

	class our_aim
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		void on_render( xdraw::draw_list& draw_list );

		[[nodiscard]] our_aim_settings& cfg( ) noexcept { return this->m_cfg; }
		[[nodiscard]] const our_aim_settings& cfg( ) const noexcept { return this->m_cfg; }

	private:
		struct target
		{
			std::uintptr_t pawn{};
			math::vector3 position{};
			math::vector3 angle{};
			float fov{ 999.0f };
			bool valid{};
		};

		[[nodiscard]] target find_target( const math::vector3& eye, const math::vector3& view_angles, float max_fov, float max_distance_units, const systems::local::snapshot& local ) const;

		[[nodiscard]] static float smooth_step( float smooth_value, float dt );
		[[nodiscard]] static bool key_down( int vk );
		[[nodiscard]] static std::uint32_t bone_id( our_aim_settings::bone b );

		void run_triggerbot( systems::input::usercmd* cmd, const math::vector3& view_angles, const math::vector3& aim_punch, const systems::local::snapshot& local );

		our_aim_settings m_cfg{};

		float m_last_time{};
		float m_trigger_start{ -1.0f };
		std::uintptr_t m_trigger_pawn{};
	};

}
