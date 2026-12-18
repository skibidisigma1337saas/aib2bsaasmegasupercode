#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/systems.hpp>
#include <core/settings.hpp>

#include <features/world/atmosphere.hpp>

namespace features::world {

	void smoke::on_map( std::uintptr_t token, std::size_t size, std::uintptr_t buf_ptr )
	{
		if ( size != 2480 || !token || !buf_ptr )
		{
			return;
		}

		this->m_token = token;
		this->m_buf = buf_ptr;
	}

	void smoke::on_unmap( std::uintptr_t token )
	{
		const auto buf = this->m_buf;
		if ( !buf || token != this->m_token )
		{
			return;
		}

		if ( settings::g_misc.m_removals.smoke.value )
		{
			const auto count_slot = reinterpret_cast< std::uint32_t* >( buf + 2464 );
			const auto count = *count_slot;

			*count_slot = 0;
			(void) count;
		}

		this->m_buf = 0;
		this->m_token = 0;
	}

}
