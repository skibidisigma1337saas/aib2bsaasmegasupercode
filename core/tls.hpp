#pragma once

#include <Windows.h>

#define TLS_VAR( T ) tls::var<T, __COUNTER__>

namespace tls {

	namespace detail {

		template <typename T>
		struct storage
		{

			static DWORD slot( )
			{

				static volatile LONG slot_state = TLS_OUT_OF_INDEXES;

				auto current = static_cast<DWORD>( slot_state );
				if ( current != TLS_OUT_OF_INDEXES )
					return current;

				const DWORD allocated = TlsAlloc( );
				const auto prev = static_cast<DWORD>( InterlockedCompareExchange(
					&slot_state, static_cast<LONG>( allocated ), static_cast<LONG>( TLS_OUT_OF_INDEXES ) ) );
				if ( prev != TLS_OUT_OF_INDEXES ) {

					TlsFree( allocated );
					return prev;
				}
				return allocated;
			}

			static T& get( T init )
			{
				auto* storage = static_cast<T*>( TlsGetValue( slot( ) ) );
				if ( !storage ) {
					storage = new T{ init };
					TlsSetValue( slot( ), storage );
				}
				return *storage;
			}
		};

	}

	template <typename T, unsigned long long id>
	class var {
	public:
		var( ) = default;

		var& operator=( T value )
		{
			get( ) = value;
			return *this;
		}

		operator T&( ) { return get( ); }
		operator const T&( ) const { return get( ); }

		T* operator->( ) { return &get( ); }
		T* operator&( ) { return &get( ); }

	private:
		static T& get( )
		{
			return detail::storage<T>::get( T{} );
		}
	};

}
