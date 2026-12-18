#pragma once

#include <core/tls.hpp>

namespace logging {

	namespace console {

		bool initialize( );

		void print_raw( const char* text );

		template <typename... args_t>
		void print( std::string_view fmt, args_t&&... args )
		{
			print_raw( std::vformat( fmt, std::make_format_args( args... ) ).c_str( ) );
		}

		inline TLS_VAR( bool ) emitting{};

	}

	namespace popup {

		bool initialize( );
		void show( const char* title, const char* message );

	}

	namespace chat {

		void print( const char* text );
		void print_html( const char* text );
		inline void print( const std::string& text ) { print( text.c_str( ) ); }
		inline void print( std::string_view text ) { print( std::string( text ).c_str( ) ); }

		template <typename... args_t>
		void print_fmt( std::string_view fmt, args_t&&... args )
		{
			print( std::vformat( fmt, std::make_format_args( args... ) ).c_str( ) );
		}

	}

}
