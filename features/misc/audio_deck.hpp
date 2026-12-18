#pragma once

#include <string>
#include <vector>
#include <filesystem>
#include <mutex>
#include <chrono>
#include <algorithm>
#include <ui/render_mgr.hpp>

namespace features::misc {

	class music_player
	{
	public:
		struct track_info
		{
			std::string file_name{};
			std::string display_name{};
			std::string full_path{};
		};

		void initialize( );
		void shutdown( );
		void update( );
		void on_render_hud( xdraw::draw_list& dl );

		void refresh_playlist( );
		void play( int index );
		void pause( );
		void resume( );
		void toggle_play_pause( );
		void stop( );
		void next_track( );
		void prev_track( );
		void seek( float seconds );
		void set_volume( float vol_0_to_100 );

		[[nodiscard]] bool is_playing( ) const { return m_is_playing; }
		[[nodiscard]] bool is_paused( ) const { return m_is_paused; }
		[[nodiscard]] int current_track_index( ) const { return m_current_track; }
		[[nodiscard]] float position( ) const { return m_position; }
		[[nodiscard]] float duration( ) const { return m_duration; }
		[[nodiscard]] const std::vector<track_info>& playlist( ) const { return m_playlist; }
		[[nodiscard]] std::string current_track_name( ) const;

	private:
		std::vector<track_info> m_playlist{};
		int m_current_track{ -1 };
		bool m_is_playing{ false };
		bool m_is_paused{ false };
		float m_position{ 0.0f };
		float m_duration{ 0.0f };
		float m_last_volume{ -1.0f };
		std::chrono::steady_clock::time_point m_last_status_query{};

		bool m_hotkey_play_down{ false };
		bool m_hotkey_next_down{ false };
		bool m_hotkey_prev_down{ false };

		mutable std::mutex m_mtx{};
	};

}
