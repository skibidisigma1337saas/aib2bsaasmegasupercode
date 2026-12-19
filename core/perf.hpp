#pragma once

#include <core/diag.hpp>

// always-on stage timing for the game-thread hooks: one QPC pair plus three relaxed
// atomics per scope, folded into estra_init.log once a second. a freeze or a crash
// therefore always leaves the last numbers on disk.
namespace perf
{

	enum slot : unsigned
	{
		present = 0,
		frame_stage,
		create_move,
		rage_tick,
		lagcomp,
		slot_count
	};

	[[nodiscard]] inline const char* slot_name( unsigned slot_index ) noexcept
	{
		switch ( slot_index )
		{
		case present: return "present";
		case frame_stage: return "frame_stage";
		case create_move: return "create_move";
		case rage_tick: return "rage_tick";
		case lagcomp: return "lagcomp";
		default: return "unknown";
		}
	}

	struct counter
	{
		std::atomic<std::uint64_t> total{};
		std::atomic<std::uint64_t> calls{};
		std::atomic<std::uint64_t> worst{};
	};

	inline counter g_counters[ slot_count ]{};
	inline std::atomic_bool g_running{ false };
	inline HANDLE g_flush_thread{};

	[[nodiscard]] inline std::int64_t now( ) noexcept
	{
		LARGE_INTEGER value{};
		QueryPerformanceCounter( &value );
		return value.QuadPart;
	}

	[[nodiscard]] inline std::int64_t frequency( ) noexcept
	{
		static const auto value = [ ]
			{
				LARGE_INTEGER ticks{};
				QueryPerformanceFrequency( &ticks );
				return ticks.QuadPart ? ticks.QuadPart : 1ll;
			}( );

		return value;
	}

	class scope
	{
	public:
		explicit scope( unsigned slot_index ) noexcept
			: m_counter( g_running.load( std::memory_order_relaxed )
				? &g_counters[ slot_index < slot_count ? slot_index : 0 ]
				: nullptr )
		{
			if ( this->m_counter )
			{
				this->m_start = now( );
			}
		}

		~scope( )
		{
			if ( !this->m_counter )
			{
				return;
			}

			const auto elapsed = static_cast< std::uint64_t >( now( ) - this->m_start );
			this->m_counter->total.fetch_add( elapsed, std::memory_order_relaxed );
			this->m_counter->calls.fetch_add( 1, std::memory_order_relaxed );

			auto worst = this->m_counter->worst.load( std::memory_order_relaxed );
			while ( elapsed > worst &&
				!this->m_counter->worst.compare_exchange_weak( worst, elapsed, std::memory_order_relaxed ) )
			{
			}
		}

		scope( const scope& ) = delete;
		scope& operator=( const scope& ) = delete;

	private:
		counter* m_counter;
		std::int64_t m_start{};
	};

	inline DWORD WINAPI flush_thread( void* )
	{
		std::uint64_t reported_total[ slot_count ]{};
		std::uint64_t reported_calls[ slot_count ]{};

		while ( g_running.load( std::memory_order_relaxed ) )
		{
			Sleep( 1000 );

			const auto hz = static_cast< double >( frequency( ) );

			for ( unsigned i = 0; i < slot_count; ++i )
			{
				auto& entry = g_counters[ i ];
				const auto total = entry.total.load( std::memory_order_relaxed );
				const auto calls = entry.calls.load( std::memory_order_relaxed );

				if ( calls == reported_calls[ i ] )
				{
					continue;
				}

				const auto delta_ticks = total - reported_total[ i ];
				const auto delta_calls = calls - reported_calls[ i ];
				reported_total[ i ] = total;
				reported_calls[ i ] = calls;

				const auto worst = entry.worst.exchange( 0, std::memory_order_relaxed );

				diag::writef(
					diag::level::info,
					"[perf] %s calls/s=%.0f avg=%.3f ms max=%.3f ms",
					slot_name( i ),
					static_cast< double >( delta_calls ),
					delta_calls ? ( static_cast< double >( delta_ticks ) / hz ) * 1000.0 / static_cast< double >( delta_calls ) : 0.0,
					( static_cast< double >( worst ) / hz ) * 1000.0 );
			}
		}

		return 0;
	}

	inline void start( )
	{
		if ( g_flush_thread )
		{
			return;
		}

		g_running.store( true, std::memory_order_relaxed );
		g_flush_thread = CreateThread( nullptr, 0, flush_thread, nullptr, 0, nullptr );
		if ( !g_flush_thread )
		{
			g_running.store( false, std::memory_order_relaxed );
			diag::write( diag::level::warning, "[perf] flush thread unavailable" );
			return;
		}

		diag::write( diag::level::info, "[perf] stage timing enabled (1s flush)" );
	}

	inline void stop( )
	{
		if ( !g_flush_thread )
		{
			return;
		}

		g_running.store( false, std::memory_order_relaxed );
		WaitForSingleObject( g_flush_thread, 2000 );
		CloseHandle( g_flush_thread );
		g_flush_thread = nullptr;
	}

}
