#pragma once

#include <array>
#include <chrono>
#include <limits>

#include <game/systems.hpp>

namespace features::movement {

	class bhop
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool approaching( ) const { return this->m_approaching; }

	private:
		bool m_active_this_tick{ false };
		bool m_approaching{ false };
	};

	class jump_styles
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool mini_jump_active( ) const { return this->m_mini_jump_active; }
		[[nodiscard]] bool long_jump_active( ) const { return this->m_long_jump_active; }
		[[nodiscard]] bool crouch_hop_active( ) const { return this->m_crouch_hop_active; }

	private:
		std::int32_t m_last_command{ -1 };
		int m_ticks_in_air{};
		bool m_was_grounded{ true };
		bool m_long_jump_started{};
		bool m_adaptive_armed{};
		std::uint64_t m_adaptive_key{};
		std::int32_t m_adaptive_tick{};
		bool m_mini_jump_active{ false };
		bool m_long_jump_active{ false };
		bool m_crouch_hop_active{ false };
	};

	class airstrafe
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		void store_angles( );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }

	private:
		void check_button( std::uintptr_t current_buttons, std::uintptr_t button );
		void rotate_movement( proto::base_usercmd_pb* base, float target_yaw, float view_yaw ) const;
		void rotate_to_stop( proto::base_usercmd_pb* base, const math::vector3& velocity ) const;

		std::uintptr_t m_last_buttons{};
		std::uintptr_t m_last_pressed{};
		bool m_side_switch{};
		bool m_active_this_tick{ false };
		math::vector3 m_angles{};
	};

	class jumpbug
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool preparing( ) const { return this->m_preparing; }
		[[nodiscard]] float landing_fraction( ) const { return this->m_landing_fraction; }
		void reset( );

	private:
		[[nodiscard]] float get_impulse_mul( std::uintptr_t local_pawn ) const;

		float m_landing_fraction{ 1.0f };
		bool m_active_this_tick{ false };
		bool m_preparing{ false };
		bool m_notified{ false };
		std::intptr_t m_across_command{ -1 };

		bool m_attempted_this_fall{ false };

		int m_attempt_jump_tick{ -1 };
	};

	class fastladder
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }

	private:
		bool m_active_this_tick{ false };
	};

	class edgejump
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool approaching( ) const { return this->m_approaching; }
		void reset( );

	private:
		bool m_active_this_tick{ false };
		bool m_approaching{ false };
	};

	class ladder_edgejump
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }

	private:
		int m_saved_tick{ 0 };
		bool m_active_this_tick{ false };
	};

	class edgestop
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool approaching( ) const { return this->m_approaching; }
		void reset( );

	private:
		bool m_active_this_tick{ false };
		bool m_approaching{ false };
	};

	class edgebug
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );

		void on_late_move( systems::input::usercmd* cmd );
		void on_render( xdraw::draw_list& draw_list );

		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool approaching( ) const { return this->m_approaching; }
		void reset( );

	private:
		struct route
		{
			bool valid{ false };
			float target_yaw{ 0.0f };
			int ticks_to_edge{ 0 };
			bool need_duck{ false };
			int duck_delay{ 0 };

			float wish_fwd{ 0.0f };
			float wish_side{ 0.0f };
			float wish_until{ 1.0f };
			int planned_ticks{ 0 };
			int path_count{ 0 };
			std::array<math::vector3, 128> path{};
		};

		struct visual
		{
			static constexpr int k_max_path{ 129 };

			bool has{ false };
			int path_count{ 0 };
			std::array<math::vector3, k_max_path> path{};
			math::vector3 edge{};
			int edge_tick{ 0 };
		};

		route m_route{};
		visual m_visual{};

		visual m_scan{};
		bool m_active_this_tick{ false };
		bool m_approaching{ false };
		bool m_notified{ false };

		float m_prev_vz{ 0.0f };

		int m_bonk_grace{ 0 };

		int m_replan_cooldown{ 0 };

		int m_replan_timer{ 0 };

		int m_scan_cursor{ 0 };

		static constexpr int k_edge_dirs{ 16 };
		static constexpr float k_edge_dir_step{ 360.0f / static_cast<float>( k_edge_dirs ) };
		std::array<float, k_edge_dirs> m_edge_dir_yaw{};
		std::array<bool, k_edge_dirs> m_edge_dir_hit{};
		int m_edge_dir_count{ 0 };
		std::chrono::steady_clock::time_point m_edge_scan_time{};

		std::uint32_t m_diag_tick{ 0 };
		std::uint32_t m_diag_render{ 0 };
		int m_diag_prints{ 0 };
		int m_diag_drawn{ 0 };
		bool m_diag_search{ false };

		bool m_diag_late{ false };
		float m_diag_exec_delta{ 0.0f };
		bool m_diag_exec_step{ false };
		int m_diag_exec_tks{ 0 };

		int m_diag_rescan{ 0 };
		int m_diag_sim_fail{ 0 };
		int m_diag_sim_total{ 0 };
		int m_diag_sim_path{ 0 };
		float m_diag_moved{ 0.0f };
		float m_diag_airvz{ 0.0f };

		bool m_diag_sim_first{ false };
		int m_diag_tick0{ 0 };
		float m_diag_velz0{ 0.0f };
		float m_diag_simt0{ 0.0f };
		int m_diag_dtick{ 0 };
		float m_diag_dvz{ 0.0f };
		float m_diag_dsimt{ 0.0f };
		std::intptr_t m_reference_plan_command{ -1 };
		bool m_camera_lock_active{ false };
		float m_camera_lock_yaw{ 0.0f };
		float m_camera_lock_pitch{ 0.0f };
	};

	class slowwalk
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }

	private:
		bool m_active_this_tick{ false };
	};

	class test_strafer
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		[[nodiscard]] bool is_active( ) const;
		[[nodiscard]] bool handled_this_tick( ) const { return this->m_handled_this_tick; }

	private:
		void quantized_path( systems::input::usercmd* cmd );
		[[nodiscard]] bool apply_yaw_subtick( proto::base_usercmd_pb* base, float when, float yaw_delta ) const;
		void check_button( std::uintptr_t current_buttons, std::uintptr_t button );
		[[nodiscard]] static math::vector2 movement_from_buttons( std::uintptr_t pressed );

		std::uintptr_t m_last_buttons{};
		std::uintptr_t m_last_pressed{};
		int m_substep_counter{};
		bool m_handled_this_tick{};
	};

	class pixelsurf
	{
	public:
		void on_create_move( systems::input::usercmd* cmd );
		void reset_detection( );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool surface_detected( ) const { return this->m_surface_detected; }

	private:

		struct candidate
		{
			float target_yaw{ 0.0f };
			float distance{ ( std::numeric_limits<float>::max )( ) };
			bool surface_side{ false };
			bool found{ false };
			math::vector3 normal{};
		};

		struct trace_ctx
		{
			std::uintptr_t pawn{};
			std::uintptr_t movement_services{};
			systems::tracing::player_movement_filter filter{};
			systems::tracing::bbox_collision bbox{};
			bool valid{ false };
		};

		[[nodiscard]] trace_ctx make_trace_ctx( ) const;
		[[nodiscard]] systems::tracing::result trace_hull_ctx( const trace_ctx& ctx, const math::vector3& from, const math::vector3& to ) const;

		void scan_surfaces( const trace_ctx& ctx, const math::vector3& scan_origin, float view_yaw, bool slipping, bool reversed, float turn_angle, candidate* out ) const;

		void run_assist( systems::input::usercmd* cmd, proto::base_usercmd_pb* base, const trace_ctx& ctx, const math::vector3& origin, const math::vector3& velocity, float pitch, float view_yaw );

		void write_view_yaw( systems::input::usercmd* cmd, float pitch, float yaw ) const;

		void write_move( systems::input::usercmd* cmd, proto::base_usercmd_pb* base, float forward, float left );

		bool m_active_this_tick{ false };
		bool m_surface_detected{ false };

		std::int64_t m_last_tick{ -1 };
		int m_surf_ticks{ 0 };
		bool m_notified{ false };
		float m_last_z{ 0.0f };
		candidate m_last{};
		bool m_have_last{ false };
		int m_missed{ 0 };
	};

	struct texturebug_solution
	{
		float target_yaw{ 0.0f };
		float parallel_yaw{ 0.0f };
		float wall_dist{ 0.0f };
		bool wall_left{ false };
		bool valid{ false };
		math::vector3 normal{};
		math::vector3 contact{};
	};

	class texturebug
	{
	public:

		struct trace_ctx
		{
			std::uintptr_t pawn{};
			std::uintptr_t movement_services{};
			systems::tracing::player_movement_filter filter{};
			systems::tracing::bbox_collision bbox{};
			bool valid{ false };
		};

		void on_create_move( systems::input::usercmd* cmd );
		void on_render( xdraw::draw_list& draw_list );
		void reset( );
		[[nodiscard]] bool active_this_tick( ) const { return this->m_active_this_tick; }
		[[nodiscard]] bool surface_detected( ) const { return this->m_current_sol.valid; }
		[[nodiscard]] bool approaching( ) const { return this->m_locked; }

	private:
		void execute( systems::input::usercmd* cmd, unsigned* stage );
		[[nodiscard]] trace_ctx make_trace_ctx( ) const;
		[[nodiscard]] systems::tracing::result trace_hull_ctx( const trace_ctx& ctx, const math::vector3& from, const math::vector3& to ) const;
		[[nodiscard]] bool scan_walls( const trace_ctx& ctx, const math::vector3& scan_origin, float speed, float ref_yaw, float turn_ang, texturebug_solution* out ) const;
		void probe_seam_rows( const trace_ctx& ctx, const texturebug_solution& sol, float player_z );
		void run_catch_trials( systems::input::usercmd* cmd, const systems::local::snapshot& local, const texturebug_solution& wall, float speed, float max_speed );
		void apply_steer( systems::input::usercmd* cmd, const texturebug_solution& sol, float current_pitch ) const;
		[[nodiscard]] static float calc_turn_angle( float speed );

		bool m_active_this_tick{ false };
		bool m_locked{ false };
		float m_locked_parallel{ 0.0f };
		bool m_locked_side_left{ false };
		int m_lock_lost_ticks{ 0 };
		bool m_contact_last_tick{ false };
		bool m_chat_notified{ false };
		int m_horizontal_ticks{ 0 };
		float m_last_live_z_vel{ 0.0f };
		int m_hit_ride{ 0 };
		texturebug_solution m_current_sol{};
		texturebug_solution m_visual_sol{};
		bool m_has_visual{ false };

		float m_float_spacing{ 0.0f };
		float m_hover_target{ 0.0f };
		bool m_seam_imminent{ false };

		bool m_plan_valid{ false };
		float m_plan_row_z{ 0.0f };
		float m_plan_press{ 0.0f };
		float m_plan_gap{ 0.0f };

		static constexpr int k_trial_count{ 9 };
		static constexpr int k_trial_ticks{ 6 };
		static constexpr int k_sweep_interval{ 3 };
		float m_catch_press{ 0.0f };
		int m_catch_hold{ 0 };
		bool m_in_band{ false };

		struct seam_row
		{
			static constexpr int k_max_span = 8;
			float z{ 0.0f };
			int open_count{ 0 };
			int welded_count{ 0 };
			float span_min{ 0.0f };
			float span_max{ 0.0f };
			float along[ k_max_span ]{};
			int along_count{ 0 };
			bool used_this_fall{ false };
		};

		seam_row m_rows[ 16 ]{};
		int m_row_count{ 0 };
		int m_next_row_index{ -1 };
		bool m_has_next_row{ false };
		int m_row_timer{ 0 };
		int m_sweep_timer{ 0 };
		bool m_had_catch{ false };
		int m_sweep_catches{ 0 };
		int m_sweep_touches{ 0 };
		int m_sweep_frees{ 0 };
		float m_sweep_rate_min{ 0.0f };
		float m_sweep_rate_max{ 0.0f };
		float m_sweep_rate_chosen{ 0.0f };
	};

}
