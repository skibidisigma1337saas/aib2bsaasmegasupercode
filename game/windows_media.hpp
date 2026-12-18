#pragma once

#include <string>
#include <vector>
#include <cstdint>

namespace systems::media {

	struct lyric_line
	{
		float timestamp{ 0.0f };
		std::string text{};
	};

	struct media_info
	{
		std::string title{};
		std::string artist{};
		std::string album{};
		bool is_playing{ false };
		float position{ 0.0f };
		float duration{ 0.0f };
		float volume{ 1.0f };
		std::vector<std::uint8_t> thumbnail_bytes{};
		std::vector<lyric_line> lyrics{};
		bool valid{ false };
	};

	void initialize( );
	void shutdown( );
	void update( );

	[[nodiscard]] media_info get_current_media( );

	void toggle_play_pause( );
	void next_track( );
	void prev_track( );
	void seek( float seconds );
	void set_volume( float volume );

}
