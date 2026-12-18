#include <core/pch.hpp>
#include <core/security.hpp>

namespace security::regions {

	namespace detail {

		std::vector<region> regions{};

	}

	void add( std::uintptr_t base, std::size_t size )
	{
		detail::regions.push_back( { base, size } );
	}

	void add_module( HMODULE module )
	{
		if ( !module ) return;
		__try {
			const auto base = reinterpret_cast< std::uintptr_t >( module );
			const auto dos = reinterpret_cast< IMAGE_DOS_HEADER* >( base );
			if ( dos->e_magic == IMAGE_DOS_SIGNATURE ) {
				const auto nt = reinterpret_cast< IMAGE_NT_HEADERS64* >( base + dos->e_lfanew );
				if ( nt->Signature == IMAGE_NT_SIGNATURE ) {
					add( base, nt->OptionalHeader.SizeOfImage );
					return;
				}
			}
		} __except ( EXCEPTION_EXECUTE_HANDLER ) {}

		MEMORY_BASIC_INFORMATION mbi{};
		if ( VirtualQuery( module, &mbi, sizeof( mbi ) ) ) {
			add( reinterpret_cast< std::uintptr_t >( mbi.AllocationBase ), mbi.RegionSize );
		}
	}

	bool is_protected( const void* address, std::size_t size )
	{
		const auto addr = reinterpret_cast< std::uintptr_t >( address );
		const auto end = addr + size;

		for ( const auto& region : detail::regions )
		{
			const auto region_end = region.base + region.size;

			if ( addr < region_end && end > region.base )
			{
				return true;
			}
		}

		return false;
	}

}
