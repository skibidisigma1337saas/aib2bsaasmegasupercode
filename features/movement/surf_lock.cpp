#include <core/pch.hpp>
#include <core/memory.hpp>
#include <core/logging.hpp>
#include <game/systems.hpp>
#include <features/features.hpp>
#include <core/settings.hpp>
#include <features/movement/locomotion.hpp>
#include <game/game_addresses.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <limits>

namespace features::movement {
namespace {

constexpr float k_rad_to_deg { 180.0f / std::numbers::pi_v<float> };
constexpr float k_deg_to_rad { std::numbers::pi_v<float> / 180.0f };
constexpr float k_max_surface_normal_z { 0.7f };
constexpr float k_player_radius { 16.0f };
constexpr float k_ground_trace_length { 2048.0f };
constexpr float k_ground_offset { 8.0f };
constexpr float k_retry_offset { 32.0f };

constexpr float k_notify_fall_speed { 7.0f };
constexpr float k_notify_rearm_speed { 20.0f };
constexpr float k_notify_horizontal_z { 0.5f };
constexpr int   k_notify_surf_ticks { 2 };

namespace world_trace {
	constexpr std::uint64_t MASK_SOLID = 0x2014003;

	struct CTraceInfo {
		float    start_frac;
		float    end_frac;
		float    damage;
		int      max_secondary_traces;
		std::uint16_t surf_start;
		std::uint16_t m_nHandle;
		std::uint8_t  flags;
		std::uint8_t  pad[3];
	};

	struct alignas(16) trace_data_t {
		char        pad0[0x8];
		void*       m_pArrayPtr;
		char        pad10[0x1C10];
		int         m_nCurrentSurface;
		char        pad1C24[0x4];
		CTraceInfo* m_pTraceInfo;
		int         m_nTotalSurfaces;
		char        pad_rest[0x12C];
	};

	struct alignas(16) trace_filter_t { char data[164]; };

	struct alignas(16) c_game_trace_t {
		void* surface;
		void* hit_entity;
		void* hitbox_data;
		char  pad1[0x38];
		std::uint32_t contents;
		char  pad2[0x24];
		math::vector3 start_pos;
		math::vector3 end_pos;
		math::vector3 normal;
		char  pad3[0x10];
		float fraction;
		char  pad4[0x0B];
		bool  m_all_solid;
		char  pad5[0x4];
	};

	using fn_init_data   = void(__fastcall*)(trace_data_t*);
	using fn_init_info   = void(__fastcall*)(c_game_trace_t*);
	using fn_init_filter = void*(__fastcall*)(trace_filter_t*, std::uintptr_t, std::uint64_t, int, int);
	using fn_create      = bool(__fastcall*)(trace_data_t*, math::vector3, math::vector3, trace_filter_t*, int, bool);
	using fn_get_info    = void(__fastcall*)(trace_data_t*, c_game_trace_t*, float, void*);

	struct fns_t {
		fn_init_data   init_data   = nullptr;
		fn_init_info   init_info   = nullptr;
		fn_init_filter init_filter = nullptr;
		fn_create      create      = nullptr;
		fn_get_info    get_info    = nullptr;
		bool           tried       = false;
	};

	inline fns_t& get() {
		static fns_t f;
		if (f.tried) return f;
		f.tried = true;
		f.init_data   = reinterpret_cast<fn_init_data>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 48 8D 79 ? 33 F6 C7 47"));
		f.init_info   = reinterpret_cast<fn_init_info>(memory::resolve_pattern("client.dll:40 55 41 55 41 57 48 83 EC 30"));
		f.init_filter = reinterpret_cast<fn_init_filter>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 74 24 ? 57 48 83 EC ? 0F B6 41 ? 33 FF 24"));
		f.create      = reinterpret_cast<fn_create>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 41 56 41 57 48 83 EC ? F2 0F 10 02 4D 8D 71 08"));
		f.get_info    = reinterpret_cast<fn_get_info>(memory::resolve_pattern("client.dll:48 89 5C 24 ? 48 89 6C 24 ? 48 89 74 24 ? 57 48 81 EC ? ? ? ? 48 8B E9 0F 29 74 24"));
		return f;
	}

	struct trace_result_t {
		float  fraction = 1.0f;
		math::vector3 normal{ 0.0f, 0.0f, 0.0f };
		math::vector3 end_pos{ 0.0f, 0.0f, 0.0f };
		bool   start_solid = false;
		bool   all_solid = false;
	};

	inline trace_result_t trace(const math::vector3& from, const math::vector3& delta, std::uintptr_t skip_pawn, std::uint64_t mask = MASK_SOLID) {
		trace_result_t result;
		result.end_pos = from + delta;
		auto& f = get();
		if (!f.init_data || !f.init_info || !f.init_filter || !f.create || !f.get_info)
			return result;

		__try {
			trace_data_t   td{};
			trace_filter_t filter{};
			c_game_trace_t tr{};

			f.init_data(&td);
			f.init_filter(&filter, skip_pawn, mask, 4, 7);
			f.create(&td, from, delta, &filter, 4, true);
			f.init_info(&tr);

			if (td.m_nTotalSurfaces > 0 && td.m_pTraceInfo) {
				auto* entry = td.m_pTraceInfo;
				float start_frac = entry->start_frac;
				std::uint16_t surf_idx = entry->m_nHandle & 0x7FFF;
				if (surf_idx < 0x80) {
					void* surf_entry = reinterpret_cast<char*>(td.m_pArrayPtr) + (size_t)surf_idx * 0x38;
					f.get_info(&td, &tr, start_frac, surf_entry);
					result.fraction = tr.fraction;
					result.normal = tr.normal;
					result.all_solid = tr.m_all_solid;
					result.start_solid = (start_frac == 0.0f && tr.fraction == 0.0f) || tr.m_all_solid;
					if (tr.end_pos.length_sqr() > 0.001f)
						result.end_pos = tr.end_pos;
					else
						result.end_pos = from + delta * tr.fraction;
				}
			}

			return result;
		}
		__except (EXCEPTION_EXECUTE_HANDLER) {
			return trace_result_t{};
		}
	}
}

struct surface_candidate {
    float target_yaw {};
    float distance { (std::numeric_limits<float>::max)() };
    bool surface_side {};
    bool found {};
    math::vector3 normal {};
    math::vector3 contact {};
};

[[nodiscard]] inline float normalize_angle(float angle) {
    while (angle > 180.0f) {
        angle -= 360.0f;
    }
    while (angle < -180.0f) {
        angle += 360.0f;
    }
    return angle;
}

[[nodiscard]] inline float turn_angle_for_speed(float speed, bool slipping) {
    if (speed < 60.0f) {
        return 10.0f;
    }
    const auto ratio = (slipping ? 30.006001f : 29.933001f) / speed;
    return std::asinf(std::clamp(ratio, -1.0f, 1.0f)) * k_rad_to_deg;
}

}

void pixelsurf::reset_detection() {
    this->m_surf_ticks = 0;
    this->m_notified = false;
    this->m_active_this_tick = false;
    this->m_surface_detected = false;
    this->m_last_z = 0.0f;
}

void pixelsurf::on_create_move(systems::input::usercmd* cmd) {
    this->m_active_this_tick = false;
    this->m_surface_detected = false;

    if (!cmd || !settings::g_movement.m_pixelsurf.enabled.value) {
        this->reset_detection();
        return;
    }

    const auto local = systems::g_local.get();
    if (!local.pawn || !local.is_alive) {
        this->reset_detection();
        return;
    }

    const auto health = memory::read<int>(local.pawn + SCHEMA("C_BaseEntity", "m_iHealth"_hash));
    const auto flags = memory::read<std::uint32_t>(local.pawn + SCHEMA("C_BaseEntity", "m_fFlags"_hash));
    if (health <= 0 || (flags & cstypes::entity_flags::on_ground)) {
        this->reset_detection();
        return;
    }

    const auto move_type = memory::read<std::uint8_t>(local.pawn + SCHEMA("C_BaseEntity", "m_nActualMoveType"_hash));
    if (move_type == cstypes::move_type::ladder || move_type == cstypes::move_type::noclip) {
        this->reset_detection();
        return;
    }

    const auto scene_node = memory::read<std::uintptr_t>(local.pawn + SCHEMA("C_BaseEntity", "m_pGameSceneNode"_hash));
    if (!scene_node) {
        return;
    }

    const auto base = cmd->csgo_user_cmd.mutable_base();
    if (!base || !base->viewangles()) {
        return;
    }

    const auto origin = memory::read<math::vector3>(scene_node + SCHEMA("CGameSceneNode", "m_vecAbsOrigin"_hash));
    const auto velocity = memory::read<math::vector3>(local.pawn + SCHEMA("C_BaseEntity", "m_vecVelocity"_hash));
    const auto speed = velocity.length_2d();
    const auto current_pitch = base->viewangles()->x();
    const auto current_yaw = normalize_angle(base->viewangles()->y());
    const auto slipping = velocity.z >= -8.293333f && velocity.z <= -5.628950f;
    const auto turn_angle = turn_angle_for_speed(speed, slipping);

    const auto view_radians = current_yaw * k_deg_to_rad;
    const auto velocity_reversed = speed >= 5.0f
        && std::fabsf(normalize_angle(std::atan2f(velocity.y, velocity.x) * k_rad_to_deg - current_yaw)) > 90.0f;

    const auto scan_surfaces = [&](const math::vector3& scan_origin, surface_candidate* output) {
        constexpr std::array<math::vector3, 4> directions {
            math::vector3{  1.0f,  0.0f, 0.0f },
            math::vector3{  0.0f,  1.0f, 0.0f },
            math::vector3{ -1.0f,  0.0f, 0.0f },
            math::vector3{  0.0f, -1.0f, 0.0f }
        };

        constexpr std::array<float, 3> height_offsets { 4.0f, 18.0f, 36.0f };

        *output = {};
        for (const auto& direction : directions) {
            for (float h : height_offsets) {
                const math::vector3 trace_start { scan_origin.x, scan_origin.y, scan_origin.z + h };
                const math::vector3 trace_delta = direction * (k_player_radius + 8.0f);

                const auto trace = world_trace::trace(trace_start, trace_delta, local.pawn);
                if (trace.fraction >= 1.0f || trace.start_solid || std::fabsf(trace.normal.z) >= k_max_surface_normal_z) {
                    continue;
                }

                const auto normal_yaw = normalize_angle(std::atan2f(trace.normal.y, trace.normal.x) * k_rad_to_deg);
                const auto normal_radians = normal_yaw * k_deg_to_rad;
                const auto surface_side = std::sinf(normal_radians) * std::cosf(view_radians)
                    - std::cosf(normal_radians) * std::sinf(view_radians) > 0.0f;
                const auto parallel_yaw = normalize_angle(normal_yaw + (surface_side ? -90.0f : 90.0f));
                const auto add_turn = slipping ^ velocity_reversed ^ surface_side;
                const auto target_yaw = normalize_angle(parallel_yaw + (add_turn ? turn_angle : -turn_angle));
                const auto dx = trace.end_pos.x - scan_origin.x;
                const auto dy = trace.end_pos.y - scan_origin.y;
                const auto distance = std::sqrtf(dx * dx + dy * dy) - k_player_radius;
                if (distance >= output->distance) {
                    continue;
                }

                output->target_yaw = target_yaw;
                output->distance = distance;
                output->surface_side = surface_side;
                output->found = true;
                output->normal = trace.normal;
                output->contact = trace.end_pos;
            }
        }
    };

    surface_candidate best {};
    scan_surfaces(origin, &best);

    if (!best.found) {
        const math::vector3 ground_delta { 0.0f, 0.0f, -k_ground_trace_length };
        const auto ground_trace = world_trace::trace(origin, ground_delta, local.pawn);
        if (ground_trace.fraction < 1.0f && !ground_trace.all_solid) {
            const auto ground_distance = origin.z - ground_trace.end_pos.z;
            const math::vector3 offset_origin {
                origin.x - k_retry_offset,
                origin.y - k_retry_offset,
                origin.z - k_retry_offset
            };
            scan_surfaces(offset_origin, &best);

            if (!best.found) {
                const math::vector3 grounded_origin {
                    origin.x,
                    origin.y,
                    origin.z - ground_distance + k_ground_offset
                };
                scan_surfaces(grounded_origin, &best);
            }
        }
    }

    this->m_surface_detected = best.found;

    auto view_angles = base->mutable_viewangles();
    const auto dropping = velocity.z <= -k_notify_rearm_speed;

    if (!view_angles || !best.found) {
        this->m_surf_ticks = 0;

        if (dropping) {
            this->m_notified = false;
        }

        this->m_last_z = velocity.z;
        return;
    }

    ++this->m_surf_ticks;

    const auto horizontal = std::fabsf(velocity.z) <= k_notify_horizontal_z;
    const auto entered_from_fall = this->m_last_z <= -k_notify_fall_speed;
    if (!this->m_notified && (entered_from_fall || horizontal || this->m_surf_ticks >= k_notify_surf_ticks)) {
        this->m_notified = true;
        logging::console::print(xs("[pixelsurf] pixelsurfed\n"));
    }

    this->m_last_z = velocity.z;

    view_angles->set_x(current_pitch);
    view_angles->set_y(best.target_yaw);
    view_angles->set_z(0.0f);

    for (int i = 0; i < cmd->csgo_user_cmd.input_history_size(); ++i) {
        if (auto entry = cmd->csgo_user_cmd.mutable_input_history(i)) {
            if (auto va = entry->mutable_view_angles()) {
                va->set_x(current_pitch);
                va->set_y(best.target_yaw);
                va->set_z(0.0f);
            }
        }
    }

    const auto move_right = best.surface_side ^ slipping;
    const float left_move = move_right ? -1.0f : 1.0f;
    base->set_forwardmove(0.0f);
    base->set_leftmove(left_move);

    const auto csgo_input = addresses::globals::csgo_input ? memory::safe_read<std::uintptr_t>(addresses::globals::csgo_input).value_or(0) : 0;
    if (csgo_input) {
        static_cast<void>(memory::safe_write<float>(csgo_input + 0x268, 0.0f));
        static_cast<void>(memory::safe_write<float>(csgo_input + 0x26C, left_move));
    }

    constexpr auto mov_mask =
        cstypes::command_buttons::in_forward
        | cstypes::command_buttons::in_back
        | cstypes::command_buttons::in_moveleft
        | cstypes::command_buttons::in_moveright;
    cmd->buttons.value &= ~mov_mask;
    cmd->buttons.value_changed &= ~mov_mask;
    cmd->buttons.value_scroll &= ~mov_mask;

    const auto surf_button = move_right ? cstypes::command_buttons::in_moveright : cstypes::command_buttons::in_moveleft;
    cmd->buttons.value |= surf_button;

    if (base->buttons_pb()) {
        auto* pb = const_cast<proto::in_button_state_pb*>(base->buttons_pb());
        std::uint64_t b = pb->buttonstate1();
        b &= ~mov_mask;
        b |= surf_button;
        pb->set_buttonstate1(b);
    }

    if (const auto step = systems::g_input.acquire_subtick_step(base->mutable_subtick_moves())) {
        step->set_button(surf_button);
        step->set_pressed(true);
        step->set_when(0.0f);
        step->set_analog_left_delta(left_move);
        step->set_analog_forward_delta(0.0f);
    }

    this->m_active_this_tick = true;
}

}
