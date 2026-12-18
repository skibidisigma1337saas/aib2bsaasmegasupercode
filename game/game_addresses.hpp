#pragma once

#include <cstdint>
#include <cstddef>
#include <type_traits>

namespace game::addr {

	constexpr std::uint32_t hash_const( const char* str, std::uint32_t value = 0x811C9DC5u ) noexcept
	{
		return *str ? hash_const( str + 1, ( value ^ static_cast<std::uint32_t>( *str ) ) * 0x01000193u ) : value;
	}

	template <std::size_t N>
	consteval std::uint32_t hash( const char ( &str )[ N ] ) noexcept
	{
		return hash_const( str );
	}

}

#ifndef PATTERN
#define PATTERN(sig) \
	([]() -> std::uintptr_t { \
		static const auto val = memory::resolve_pattern( (sig).ida ); \
		return val; \
	}())
#endif

#ifndef INTERFACE_
#define INTERFACE_(str) \
	[]() -> std::uintptr_t { \
		static const auto val = memory::get_module_interface( str ); \
		return val; \
	}()
#endif

#ifndef CONVAR
#define CONVAR(str) \
	[]() -> c_convar* { \
		static const auto val = addresses::globals::cvar ? addresses::globals::cvar->find( ::game::addr::hash( str ) ) : nullptr; \
		return val; \
	}()
#endif

#ifndef CONVAR_VALUE
#define CONVAR_VALUE(str, fallback) \
	[]() { \
		const auto var = CONVAR( str ); \
		using value_t = std::remove_cv_t< std::remove_reference_t< decltype( fallback ) > >; \
		return var ? var->get< value_t >( ) : static_cast< value_t >( fallback ); \
	}()
#endif

#ifndef MODULE_BASE
#define MODULE_BASE(str) \
	[]() -> std::uintptr_t { \
		static const auto val = memory::get_module_base( str ); \
		return val; \
	}()
#endif

#ifndef MODULE_EXPORT
#define MODULE_EXPORT(str) \
	([]() -> std::uintptr_t { \
		static std::uintptr_t val{}; \
		if ( !val ) { \
			val = memory::get_module_export( str ); \
		} \
		return val; \
	}())
#endif

#include <game/patterns.hpp>
