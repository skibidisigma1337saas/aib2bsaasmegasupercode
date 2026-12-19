#pragma once

#include <core/tls.hpp>

namespace diag {

	enum class level
	{
		debug,
		info,
		warning,
		error,
		fatal
	};

	inline wchar_t g_log_path[ MAX_PATH ]{};
	inline wchar_t g_previous_log_path[ MAX_PATH ]{};
	inline wchar_t g_dump_path[ MAX_PATH ]{};
	inline wchar_t g_previous_dump_path[ MAX_PATH ]{};
	inline wchar_t g_crash_txt_path[ MAX_PATH ]{};
	inline wchar_t g_event_log_path[ MAX_PATH ]{};
	inline HANDLE g_log_file{};
	inline HANDLE g_event_log_file{};
	inline HMODULE g_module{};
	inline std::uintptr_t g_module_end{};
	inline constexpr std::size_t g_event_ring_size = 256;
	inline constexpr std::size_t g_event_ring_line_size = 512;
	inline char g_event_ring[ g_event_ring_size ][ g_event_ring_line_size ]{};
	inline volatile LONG g_event_ring_index = -1;
	inline volatile LONG g_event_ring_count{};
	inline TLS_VAR( std::uint32_t ) g_exception_scope_depth{};
	inline TLS_VAR( std::uint32_t ) g_probe_scope_depth{};
	inline TLS_VAR( const char* ) g_exception_phase{};

#if defined( DEV )

#pragma pack( push, 4 )
	struct minidump_exception_information
	{
		DWORD thread_id;
		EXCEPTION_POINTERS* exception_pointers;
		BOOL client_pointers;
	};
#pragma pack( pop )
	static_assert( sizeof( minidump_exception_information ) == 16 );

	using minidump_write_fn = BOOL( WINAPI* )(
		HANDLE,
		DWORD,
		HANDLE,
		unsigned long,
		minidump_exception_information*,
		void*,
		void* );

	inline minidump_write_fn g_minidump_write{};
	inline volatile LONG g_crash_claimed{};
	inline TLS_VAR( bool ) g_writing_minidump{};

	struct crash_report_request
	{
		EXCEPTION_RECORD record{};
		CONTEXT context{};
		EXCEPTION_POINTERS pointers{};
		char stage[ 128 ]{};
		DWORD fault_thread_id{};
	};

	inline crash_report_request g_crash_request{};

	inline constexpr unsigned long minidump_with_unloaded_modules = 0x20;
	inline constexpr unsigned long minidump_with_indirectly_referenced_memory = 0x40;
	inline constexpr unsigned long minidump_with_thread_info = 0x1000;
	inline constexpr DWORD diagnostic_snapshot_code = 0xE0560001;
#endif

	inline const char* level_name( level value )
	{
		switch ( value )
		{
		case level::debug:
			return "DEBUG";
		case level::info:
			return "INFO ";
		case level::warning:
			return "WARN ";
		case level::error:
			return "ERROR";
		case level::fatal:
			return "FATAL";
		}

		return "?????";
	}

	inline void append_path( wchar_t* path, std::size_t capacity, const wchar_t* file_name )
	{
		std::size_t length{};
		while ( length < capacity && path[ length ] )
		{
			++length;
		}

		for ( std::size_t i{}; length + i + 1 < capacity; ++i )
		{
			path[ length + i ] = file_name[ i ];
			if ( !file_name[ i ] )
			{
				return;
			}
		}

		path[ capacity - 1 ] = L'\0';
	}

	inline void make_artifact_path(
		wchar_t* destination,
		std::size_t capacity,
		const wchar_t* directory,
		const wchar_t* file_name )
	{
		std::size_t i{};
		for ( ; i + 1 < capacity && directory[ i ]; ++i )
		{
			destination[ i ] = directory[ i ];
		}
		destination[ i ] = L'\0';
		append_path( destination, capacity, file_name );
	}

	inline void write( level severity, const char* message )
	{
		if ( !message )
		{
			return;
		}

		std::size_t message_length{};
		while ( message[ message_length ] )
		{
			++message_length;
		}
		while ( message_length &&
			( message[ message_length - 1 ] == '\r' ||
				message[ message_length - 1 ] == '\n' ) )
		{
			--message_length;
		}

		SYSTEMTIME time{};
		GetLocalTime( &time );

		char line[ 4096 ]{};
		const int length = _snprintf_s(
			line,
			sizeof( line ),
			_TRUNCATE,
			"[%04u-%02u-%02u %02u:%02u:%02u.%03u] [%s] [P%lu:T%lu] %.*s\r\n",
			time.wYear,
			time.wMonth,
			time.wDay,
			time.wHour,
			time.wMinute,
			time.wSecond,
			time.wMilliseconds,
			level_name( severity ),
			GetCurrentProcessId( ),
			GetCurrentThreadId( ),
			static_cast<int>( message_length ),
			message );

		DWORD bytes{};
		while ( bytes + 1 < sizeof( line ) && line[ bytes ] )
		{
			++bytes;
		}

		if ( g_log_file )
		{
			DWORD written{};
			WriteFile( g_log_file, line, bytes, &written, nullptr );
			if ( severity == level::error || severity == level::fatal )
			{
				FlushFileBuffers( g_log_file );
			}
		}

		if ( g_event_log_file )
		{
			DWORD written{};
			WriteFile( g_event_log_file, line, bytes, &written, nullptr );
			FlushFileBuffers( g_event_log_file );
		}

		const auto ring_slot =
			static_cast< std::size_t >( InterlockedIncrement( &g_event_ring_index ) ) %
			g_event_ring_size;
		const auto copy_length = std::min(
			static_cast< std::size_t >( bytes ),
			g_event_ring_line_size - 1 );
		memcpy( g_event_ring[ ring_slot ], line, copy_length );
		g_event_ring[ ring_slot ][ copy_length ] = '\0';

		for ( ;; )
		{
			const auto count = static_cast< std::size_t >( g_event_ring_count );
			if ( count >= g_event_ring_size )
			{
				break;
			}

			if ( InterlockedCompareExchange(
					&g_event_ring_count,
					static_cast< LONG >( count + 1 ),
					static_cast< LONG >( count ) ) == static_cast< LONG >( count ) )
			{
				break;
			}
		}

		OutputDebugStringA( line );
	}

	inline wchar_t* recent_events_path( wchar_t* destination, std::size_t capacity )
	{
		wchar_t* separator = nullptr;
		for ( wchar_t* current = g_crash_txt_path; *current; ++current )
		{
			if ( *current == L'\\' || *current == L'/' )
			{
				separator = current;
			}
		}

		if ( !separator )
		{
			return nullptr;
		}

		const auto prefix_length = static_cast< std::size_t >( separator - g_crash_txt_path + 1 );
		if ( prefix_length >= capacity )
		{
			return nullptr;
		}

		memcpy( destination, g_crash_txt_path, prefix_length * sizeof( wchar_t ) );
		static constexpr wchar_t file_name[] = L"estra_crash.events.log";
		if ( prefix_length + ( sizeof( file_name ) / sizeof( wchar_t ) ) > capacity )
		{
			return nullptr;
		}

		memcpy(
			destination + prefix_length,
			file_name,
			sizeof( file_name ) );
		return destination;
	}

	inline void write_recent_events()
	{
		wchar_t path[ MAX_PATH ]{};
		if ( !g_crash_txt_path[ 0 ] || !recent_events_path( path, MAX_PATH ) )
		{
			return;
		}

		const HANDLE file = CreateFileW(
			path,
			GENERIC_WRITE,
			FILE_SHARE_READ,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr );
		if ( file == INVALID_HANDLE_VALUE )
		{
			return;
		}

		const auto count = std::min(
			static_cast< std::size_t >( g_event_ring_count ),
			g_event_ring_size );
		const auto latest = static_cast< std::size_t >( g_event_ring_index );
		const auto oldest = count < g_event_ring_size
			? 0
			: ( ( latest + 1 ) % g_event_ring_size );

		char heading[] = "==================== RECENT EVENTS ====================\r\n";
		DWORD written{};
		WriteFile( file, heading, static_cast<DWORD>( sizeof( heading ) - 1 ), &written, nullptr );

		for ( std::size_t i = 0; i < count; ++i )
		{
			const auto slot = ( oldest + i ) % g_event_ring_size;
			const auto* line = g_event_ring[ slot ];
			if ( !line[ 0 ] )
			{
				continue;
			}

			std::size_t line_length{};
			while ( line_length < g_event_ring_line_size && line[ line_length ] )
			{
				++line_length;
			}
			WriteFile( file, line, static_cast<DWORD>( line_length ), &written, nullptr );
		}

		CloseHandle( file );
	}

	template <typename... args_t>
	inline void writef( level severity, const char* format, args_t... args )
	{
		char message[ 2048 ]{};
		_snprintf_s(
			message,
			sizeof( message ),
			_TRUNCATE,
			format,
			args... );
		write( severity, message );
	}

	inline void set_module( HMODULE module_handle )
	{
		g_module = module_handle;

		wchar_t directory[ MAX_PATH ]{};
		DWORD path_length = GetModuleFileNameW( module_handle, directory, MAX_PATH );
		if ( !path_length || path_length >= MAX_PATH )
		{

			path_length = GetModuleFileNameW( nullptr, directory, MAX_PATH );
			if ( !path_length || path_length >= MAX_PATH )
			{
				return;
			}
		}

		for ( DWORD i = path_length; i > 0; --i )
		{
			if ( directory[ i - 1 ] == L'\\' || directory[ i - 1 ] == L'/' )
			{
				directory[ i ] = L'\0';
				break;
			}
		}

		make_artifact_path(
			g_log_path,
			MAX_PATH,
			directory,
			L"estra_init.log" );
		make_artifact_path(
			g_previous_log_path,
			MAX_PATH,
			directory,
			L"estra_init.previous.log" );

		MoveFileExW(
			g_log_path,
			g_previous_log_path,
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );

		g_log_file = CreateFileW(
			g_log_path,
			FILE_APPEND_DATA,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr );
		if ( g_log_file == INVALID_HANDLE_VALUE )
		{
			wchar_t temp_directory[ MAX_PATH ]{};
			const auto temp_length = GetTempPathW(
				MAX_PATH,
				temp_directory );
			if ( temp_length && temp_length < MAX_PATH )
			{
				make_artifact_path(
					g_log_path,
					MAX_PATH,
					temp_directory,
					L"estra_init.log" );
				g_log_file = CreateFileW(
					g_log_path,
					FILE_APPEND_DATA,
					FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
					nullptr,
					CREATE_ALWAYS,
					FILE_ATTRIBUTE_NORMAL,
					nullptr );
			}
			if ( g_log_file == INVALID_HANDLE_VALUE )
			{
				g_log_file = nullptr;
			}
		}

		make_artifact_path(
			g_event_log_path,
			MAX_PATH,
			directory,
			L"cv_debug.log" );
		g_event_log_file = CreateFileW(
			g_event_log_path,
			GENERIC_WRITE,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
			nullptr );
		if ( g_event_log_file == INVALID_HANDLE_VALUE )
		{
			wchar_t working_directory[ MAX_PATH ]{};
			const auto working_length = GetCurrentDirectoryW(
				MAX_PATH,
				working_directory );
			if ( working_length && working_length < MAX_PATH )
			{
				if ( working_directory[ working_length - 1 ] != L'\\' &&
					working_directory[ working_length - 1 ] != L'/' )
				{
					if ( working_length + 1 < MAX_PATH )
					{
						working_directory[ working_length ] = L'\\';
						working_directory[ working_length + 1 ] = L'\0';
					}
				}

				make_artifact_path(
					g_event_log_path,
					MAX_PATH,
					working_directory,
					L"cv_debug.log" );
				g_event_log_file = CreateFileW(
					g_event_log_path,
					GENERIC_WRITE,
					FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
					nullptr,
					CREATE_ALWAYS,
					FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
					nullptr );
			}
		}

		if ( g_event_log_file == INVALID_HANDLE_VALUE )
		{
			wchar_t temp_directory[ MAX_PATH ]{};
			const auto temp_length = GetTempPathW(
				MAX_PATH,
				temp_directory );
			if ( temp_length && temp_length < MAX_PATH )
			{
				make_artifact_path(
					g_event_log_path,
					MAX_PATH,
					temp_directory,
					L"cv_debug.log" );
				g_event_log_file = CreateFileW(
					g_event_log_path,
					GENERIC_WRITE,
					FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
					nullptr,
					CREATE_ALWAYS,
					FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
					nullptr );
			}
			if ( g_event_log_file == INVALID_HANDLE_VALUE )
			{
				g_event_log_file = nullptr;
			}
		}

		const auto* dos_header =
			reinterpret_cast<const IMAGE_DOS_HEADER*>( module_handle );
		if ( dos_header->e_magic == IMAGE_DOS_SIGNATURE )
		{
			const auto* nt_headers =
				reinterpret_cast<const IMAGE_NT_HEADERS*>(
					reinterpret_cast<std::uintptr_t>( module_handle ) +
					dos_header->e_lfanew );
			if ( nt_headers->Signature == IMAGE_NT_SIGNATURE )
			{
				g_module_end =
					reinterpret_cast<std::uintptr_t>( module_handle ) +
					nt_headers->OptionalHeader.SizeOfImage;
			}
		}

		make_artifact_path(
			g_dump_path,
			MAX_PATH,
			directory,
			L"estra_crash.dmp" );
		make_artifact_path(
			g_previous_dump_path,
			MAX_PATH,
			directory,
			L"estra_crash.previous.dmp" );
		MoveFileExW(
			g_dump_path,
			g_previous_dump_path,
			MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH );
		make_artifact_path(
			g_crash_txt_path,
			MAX_PATH,
			directory,
			L"estra_crash.txt" );

		const HANDLE crash_path_probe = CreateFileW(
			g_crash_txt_path,
			GENERIC_WRITE,
			FILE_SHARE_READ,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL,
			nullptr );
		if ( crash_path_probe == INVALID_HANDLE_VALUE )
		{
			wchar_t temp_directory[ MAX_PATH ]{};
			const auto temp_length = GetTempPathW(
				MAX_PATH,
				temp_directory );
			if ( temp_length && temp_length < MAX_PATH )
			{
				make_artifact_path(
					g_crash_txt_path,
					MAX_PATH,
					temp_directory,
					L"estra_crash.txt" );
			}
		}
		else
		{
			CloseHandle( crash_path_probe );
		}

		writef(
			level::info,
			"diagnostics initialized; module=0x%p size=0x%llX",
			module_handle,
			g_module_end
				? static_cast<unsigned long long>(
					g_module_end -
					reinterpret_cast<std::uintptr_t>( module_handle ) )
				: 0ull );
	}

	inline void initialize_crash_dumps( )
	{
#if defined( DEV )

		if ( const auto dbghelp = LoadLibraryW( L"dbghelp.dll" ) )
		{
			g_minidump_write = reinterpret_cast<minidump_write_fn>(
				GetProcAddress( dbghelp, "MiniDumpWriteDump" ) );
		}

		writef(
			g_minidump_write ? level::info : level::warning,
			"crash dumps %s; path=%ls",
			g_minidump_write ? "enabled" : "unavailable",
			g_dump_path );
#endif
	}

	inline bool is_module_address( const void* address )
	{
		const auto value = reinterpret_cast<std::uintptr_t>( address );
		return g_module && value >= reinterpret_cast<std::uintptr_t>( g_module ) &&
			value < g_module_end;
	}

	class exception_scope
	{
	public:
		explicit exception_scope( const char* phase = "feature pipeline" )
			: m_previous_phase( g_exception_phase )
		{
			++g_exception_scope_depth;
			g_exception_phase = phase;
		}

		~exception_scope( )
		{
			g_exception_phase = m_previous_phase;
			--g_exception_scope_depth;
		}

		exception_scope( const exception_scope& ) = delete;
		exception_scope& operator=( const exception_scope& ) = delete;

	private:
		const char* m_previous_phase;
	};

	class probe_scope
	{
	public:
		probe_scope( )
		{
			++g_probe_scope_depth;
		}

		~probe_scope( )
		{
			--g_probe_scope_depth;
		}

		probe_scope( const probe_scope& ) = delete;
		probe_scope& operator=( const probe_scope& ) = delete;
	};

	inline bool probe_active( )
	{
		return g_probe_scope_depth != 0;
	}

	inline void set_exception_phase( const char* phase )
	{
		g_exception_phase = phase;
	}

#if defined( DEV )
	inline const char* exception_name( DWORD code )
	{
		switch ( code )
		{
		case EXCEPTION_ACCESS_VIOLATION:
			return "ACCESS_VIOLATION";
		case EXCEPTION_IN_PAGE_ERROR:
			return "IN_PAGE_ERROR";
		case EXCEPTION_ILLEGAL_INSTRUCTION:
			return "ILLEGAL_INSTRUCTION";
		case EXCEPTION_STACK_OVERFLOW:
			return "STACK_OVERFLOW";
		case EXCEPTION_INT_DIVIDE_BY_ZERO:
			return "INT_DIVIDE_BY_ZERO";
		case EXCEPTION_PRIV_INSTRUCTION:
			return "PRIV_INSTRUCTION";
		case 0xC0000409:
			return "STACK_BUFFER_OVERRUN";
		case diagnostic_snapshot_code:
			return "DIAGNOSTIC_SNAPSHOT";
		default:
			return "UNKNOWN";
		}
	}

	inline bool is_serious_exception( DWORD code )
	{
		switch ( code )
		{
		case EXCEPTION_ACCESS_VIOLATION:
		case EXCEPTION_IN_PAGE_ERROR:
		case EXCEPTION_ILLEGAL_INSTRUCTION:
		case EXCEPTION_STACK_OVERFLOW:
		case EXCEPTION_INT_DIVIDE_BY_ZERO:
		case EXCEPTION_PRIV_INSTRUCTION:
		case 0xC0000409:
			return true;
		default:
			return false;
		}
	}

	inline void format_module_address(
		char* destination,
		std::size_t capacity,
		const void* address )
	{
		HMODULE owner{};
		if ( address &&
			GetModuleHandleExA(
				GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
					GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
				reinterpret_cast<LPCSTR>( address ),
				&owner ) )
		{
			char path[ MAX_PATH ]{};
			GetModuleFileNameA( owner, path, MAX_PATH );
			const char* name = path;
			for ( const char* current = path; *current; ++current )
			{
				if ( *current == '\\' || *current == '/' )
				{
					name = current + 1;
				}
			}

			_snprintf_s(
				destination,
				capacity,
				_TRUNCATE,
				"%s+0x%llX",
				name,
				static_cast<unsigned long long>(
					reinterpret_cast<std::uintptr_t>( address ) -
					reinterpret_cast<std::uintptr_t>( owner ) ) );
			return;
		}

		_snprintf_s(
			destination,
			capacity,
			_TRUNCATE,
			"0x%p",
			address );
	}

	inline bool write_minidump(
		EXCEPTION_POINTERS* info,
		DWORD fault_thread_id )
	{
		if ( !g_minidump_write || !g_dump_path[ 0 ] )
		{
			write( level::error, "minidump unavailable: dbghelp export not resolved" );
			return false;
		}

		const HANDLE file = CreateFileW(
			g_dump_path,
			GENERIC_WRITE,
			FILE_SHARE_READ,
			nullptr,
			CREATE_ALWAYS,
			FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH,
			nullptr );
		if ( file == INVALID_HANDLE_VALUE )
		{
			writef(
				level::error,
				"failed to create minidump; win32_error=%lu",
				GetLastError( ) );
			return false;
		}

		minidump_exception_information exception{};
		exception.thread_id = fault_thread_id;
		exception.exception_pointers = info;
		exception.client_pointers = FALSE;

		constexpr unsigned long rich_dump_type =
			minidump_with_indirectly_referenced_memory |
			minidump_with_thread_info |
			minidump_with_unloaded_modules;
		constexpr unsigned long safe_dump_type =
			minidump_with_thread_info |
			minidump_with_unloaded_modules;

		auto write_attempt = [&]( unsigned long dump_type, DWORD& error )
		{
			BOOL result{};
			g_writing_minidump = true;
			__try
			{
				result = g_minidump_write(
					GetCurrentProcess( ),
					GetCurrentProcessId( ),
					file,
					dump_type,
					&exception,
					nullptr,
					nullptr );
				if ( !result )
				{
					error = GetLastError( );
				}
			}
			__except ( EXCEPTION_EXECUTE_HANDLER )
			{
				error = GetExceptionCode( );
			}
			g_writing_minidump = false;
			return result != FALSE;
		};

		DWORD error{};
		bool result = write_attempt( rich_dump_type, error );
		if ( !result )
		{
			writef(
				level::warning,
				"rich minidump failed; error=0x%08lX, retrying safe minidump",
				error );

			LARGE_INTEGER beginning{};
			SetFilePointerEx( file, beginning, nullptr, FILE_BEGIN );
			SetEndOfFile( file );
			error = 0;
			result = write_attempt( safe_dump_type, error );
		}

		if ( !result )
		{
			writef(
				level::warning,
				"safe minidump failed; error=0x%08lX, retrying minimal minidump",
				error );

			LARGE_INTEGER beginning{};
			SetFilePointerEx( file, beginning, nullptr, FILE_BEGIN );
			SetEndOfFile( file );
			error = 0;
			result = write_attempt( 0, error );
		}

		FlushFileBuffers( file );
		CloseHandle( file );

		if ( !result )
		{
			writef(
				level::error,
				"MiniDumpWriteDump failed; error=0x%08lX",
				error );
			DeleteFileW( g_dump_path );
			return false;
		}

		char path[ MAX_PATH ]{};
		WideCharToMultiByte(
			CP_UTF8,
			0,
			g_dump_path,
			-1,
			path,
			MAX_PATH,
			nullptr,
			nullptr );
		writef( level::fatal, "minidump written: %s", path );
		return true;
	}

	inline void record_crash_impl(
		EXCEPTION_POINTERS* info,
		const char* stage,
		DWORD fault_thread_id )
	{
		const auto* record = info->ExceptionRecord;
		char location[ MAX_PATH + 32 ]{};
		format_module_address(
			location,
			sizeof( location ),
			record->ExceptionAddress );

		const char* explanation = "Неизвестная ошибка";
		if ( record->ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record->NumberParameters > 1 )
		{
			const auto op = record->ExceptionInformation[ 0 ];
			const auto target = record->ExceptionInformation[ 1 ];
			if ( target < 0x1000 )
			{
				if ( op == 0 )
					explanation = "Разыменование нулевого указателя (чтение nullptr + смещение)";
				else if ( op == 1 )
					explanation = "Запись в нулевой указатель (запись nullptr + смещение)";
				else
					explanation = "Попытка вызова функции по нулевому адресу (вызов nullptr)";
			}
			else if ( target <= 0x10000 )
			{
				explanation = "Недопустимый указатель (обращение к защищенной памяти / битый указатель)";
			}
			else
			{
				if ( op == 0 )
					explanation = "Чтение из недопустимого адреса памяти (Access Violation - Read)";
				else if ( op == 1 )
					explanation = "Запись по недопустимому адресу памяти (Access Violation - Write)";
				else
					explanation = "Попытка выполнения кода в области данных (DEP Execution Violation)";
			}
		}
		else if ( record->ExceptionCode == EXCEPTION_INT_DIVIDE_BY_ZERO )
		{
			explanation = "Деление на ноль (Integer Divide By Zero)";
		}
		else if ( record->ExceptionCode == EXCEPTION_ILLEGAL_INSTRUCTION )
		{
			explanation = "Недопустимая инструкция процессора (Illegal Instruction)";
		}
		else if ( record->ExceptionCode == EXCEPTION_STACK_OVERFLOW )
		{
			explanation = "Переполнение стека (Stack Overflow / бесконечная рекурсия)";
		}

		char report[ 8192 ]{};
		int pos = 0;

		pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
			"==================== ESTRA CS2 CRASH REPORT ====================\r\n"
			"Ошибка / Exception  : %s (0x%08lX)\r\n"
			"Причина / Reason    : %s\r\n"
			"Место / Location    : %s\r\n"
			"Фаза чита / Phase   : %s\r\n"
			"Поток / Fault Thread: %lu\r\n",
			exception_name( record->ExceptionCode ),
			record->ExceptionCode,
			explanation,
			location,
			stage ? stage : "unknown",
			fault_thread_id );

		if ( record->NumberParameters > 1 )
		{
			const auto op = record->ExceptionInformation[ 0 ];
			const auto target = record->ExceptionInformation[ 1 ];
			pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
				"Операция / Access   : %s по адресу 0x%p\r\n",
				op == 1 ? "WRITE" : op == 8 ? "EXECUTE" : "READ",
				reinterpret_cast<void*>( target ) );
		}

#if defined( _M_X64 )
		if ( info->ContextRecord )
		{
			const auto* context = info->ContextRecord;
			pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
				"\r\n--- Регистры процессора / Registers ---\r\n"
				"RIP: 0x%p  RSP: 0x%p  RBP: 0x%p\r\n"
				"RAX: 0x%p  RBX: 0x%p  RCX: 0x%p\r\n"
				"RDX: 0x%p  RSI: 0x%p  RDI: 0x%p\r\n"
				"R8 : 0x%p  R9 : 0x%p  R10: 0x%p\r\n",
				reinterpret_cast<void*>( context->Rip ),
				reinterpret_cast<void*>( context->Rsp ),
				reinterpret_cast<void*>( context->Rbp ),
				reinterpret_cast<void*>( context->Rax ),
				reinterpret_cast<void*>( context->Rbx ),
				reinterpret_cast<void*>( context->Rcx ),
				reinterpret_cast<void*>( context->Rdx ),
				reinterpret_cast<void*>( context->Rsi ),
				reinterpret_cast<void*>( context->Rdi ),
				reinterpret_cast<void*>( context->R8 ),
				reinterpret_cast<void*>( context->R9 ),
				reinterpret_cast<void*>( context->R10 ) );

			pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
				"\r\n--- Стек вызовов / Callstack ---\r\n" );

			CONTEXT ctx = *context;
			for ( int frame = 0; frame < 16; ++frame )
			{
				if ( !ctx.Rip )
					break;

				char frame_loc[ MAX_PATH + 32 ]{};
				format_module_address( frame_loc, sizeof( frame_loc ), reinterpret_cast<const void*>( ctx.Rip ) );

				char frame_rva[ 64 ]{};
				const auto mod_base = reinterpret_cast< std::uintptr_t >( g_module );
				if ( mod_base && ctx.Rip >= mod_base && ctx.Rip < g_module_end )
				{
					_snprintf_s( frame_rva, sizeof( frame_rva ), _TRUNCATE,
						" [ours+0x%llX]", ctx.Rip - mod_base );
				}

				pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
					"#%02d %s%s (0x%p) tid=%u\r\n",
					frame,
					frame_loc,
					frame_rva,
					reinterpret_cast<void*>( ctx.Rip ),
					GetCurrentThreadId( ) );

				DWORD64 image_base = 0;
				auto* runtime_function = RtlLookupFunctionEntry( ctx.Rip, &image_base, nullptr );
				if ( !runtime_function )
				{
					if ( !ctx.Rsp )
						break;
					__try
					{
						ctx.Rip = *reinterpret_cast<DWORD64*>( ctx.Rsp );
						ctx.Rsp += 8;
					}
					__except ( EXCEPTION_EXECUTE_HANDLER )
					{
						break;
					}
				}
				else
				{
					PVOID handler_data = nullptr;
					DWORD64 establisher_frame = 0;
					RtlVirtualUnwind( UNW_FLAG_NHANDLER, image_base, ctx.Rip, runtime_function, &ctx, &handler_data, &establisher_frame, nullptr );
				}
			}
		}
#endif

		pos += _snprintf_s( report + pos, sizeof( report ) - pos, _TRUNCATE,
			"====================================================================\r\n" );

		write_recent_events();

		if ( g_crash_txt_path[ 0 ] )
		{
			const HANDLE txt_file = CreateFileW(
				g_crash_txt_path,
				GENERIC_WRITE,
				FILE_SHARE_READ,
				nullptr,
				CREATE_ALWAYS,
				FILE_ATTRIBUTE_NORMAL,
				nullptr );
			if ( txt_file != INVALID_HANDLE_VALUE )
			{
				DWORD written{};
				const unsigned char utf8_bom[] = { 0xEF, 0xBB, 0xBF };
				WriteFile( txt_file, utf8_bom, sizeof( utf8_bom ), &written, nullptr );
				WriteFile( txt_file, report, static_cast<DWORD>( pos ), &written, nullptr );
				CloseHandle( txt_file );
			}
		}

		write( level::fatal, report );

#if defined( DEV )
		char msg_box_text[ 2048 ]{};
		_snprintf_s( msg_box_text, sizeof( msg_box_text ), _TRUNCATE,
			"КРАШ CS2 / ESTRA\r\n\r\n"
			"Причина: %s\r\n"
			"Ошибка: %s (0x%08lX)\r\n"
			"Модуль и адрес: %s\r\n"
			"Фаза чита: %s\r\n\r\n"
			"Подробный отчет записан в:\r\nestra_crash.txt",
			explanation,
			exception_name( record->ExceptionCode ),
			record->ExceptionCode,
			location,
			stage ? stage : "unknown" );

		wchar_t wide_box_text[ 2048 ]{};
		MultiByteToWideChar( CP_UTF8, 0, msg_box_text, -1, wide_box_text, 2048 );
		MessageBoxW( nullptr, wide_box_text, L"Estra CS2 - Crash Diagnosis", MB_OK | MB_ICONERROR | MB_TOPMOST | MB_SETFOREGROUND );
#endif

		write_minidump( info, fault_thread_id );
	}

	inline DWORD WINAPI crash_report_thread( void* )
	{
		record_crash_impl(
			&g_crash_request.pointers,
			g_crash_request.stage,
			g_crash_request.fault_thread_id );
		return 0;
	}

	inline void record_crash( EXCEPTION_POINTERS* info, const char* stage )
	{
		if ( !info || !info->ExceptionRecord ||
			InterlockedCompareExchange( &g_crash_claimed, 1, 0 ) != 0 )
		{
			return;
		}

		const DWORD fault_thread_id = GetCurrentThreadId( );
		g_crash_request.record = *info->ExceptionRecord;
		g_crash_request.record.ExceptionRecord = nullptr;
		if ( info->ContextRecord )
		{
			g_crash_request.context = *info->ContextRecord;
		}
		g_crash_request.pointers = {
			&g_crash_request.record,
			info->ContextRecord ? &g_crash_request.context : nullptr
		};
		_snprintf_s(
			g_crash_request.stage,
			sizeof( g_crash_request.stage ),
			_TRUNCATE,
			"%s",
			stage ? stage : "unknown" );
		g_crash_request.fault_thread_id = fault_thread_id;

		if ( const auto thread = CreateThread(
				nullptr,
				0,
				crash_report_thread,
				nullptr,
				0,
				nullptr ) )
		{
			const auto wait_result = WaitForSingleObject( thread, 30000 );
			CloseHandle( thread );
			if ( wait_result == WAIT_OBJECT_0 )
			{
				return;
			}

			writef(
				level::error,
				"minidump worker did not complete; wait_result=0x%08lX",
				wait_result );
			return;
		}

		writef(
			level::error,
			"failed to create minidump worker; win32_error=%lu",
			GetLastError( ) );
		record_crash_impl(
			&g_crash_request.pointers,
			g_crash_request.stage,
			fault_thread_id );
	}

	inline void capture_snapshot( const char* stage )
	{
		CONTEXT context{};
		context.ContextFlags = CONTEXT_FULL;
		RtlCaptureContext( &context );

		EXCEPTION_RECORD record{};
		record.ExceptionCode = diagnostic_snapshot_code;
#if defined( _M_X64 )
		record.ExceptionAddress = reinterpret_cast<void*>( context.Rip );
#else
		record.ExceptionAddress = nullptr;
#endif

		EXCEPTION_POINTERS info{ &record, &context };
		record_crash( &info, stage );
	}
#else
	inline bool is_serious_exception( DWORD code )
	{
		switch ( code )
		{
		case EXCEPTION_ACCESS_VIOLATION:
		case EXCEPTION_IN_PAGE_ERROR:
		case EXCEPTION_ILLEGAL_INSTRUCTION:
		case EXCEPTION_STACK_OVERFLOW:
		case EXCEPTION_INT_DIVIDE_BY_ZERO:
		case EXCEPTION_PRIV_INSTRUCTION:
		case 0xC0000409:
			return true;
		default:
			return false;
		}
	}

	inline void record_crash( EXCEPTION_POINTERS* info, const char* stage )
	{
		if ( !info || !info->ExceptionRecord )
		{
			return;
		}

		const auto* record = info->ExceptionRecord;
		const auto accessed = record->NumberParameters > 1
			? reinterpret_cast<void*>( record->ExceptionInformation[ 1 ] )
			: nullptr;
		writef(
			level::fatal,
			"CRASH stage=%s exception=0x%08lX address=%p accessed=%p thread=%lu",
			stage ? stage : "unknown",
			record->ExceptionCode,
			record->ExceptionAddress,
			accessed,
			GetCurrentThreadId( ) );
	}

	inline void capture_snapshot( const char* )
	{
	}
#endif

	inline void step( const char* message )
	{
		write( level::debug, message );
	}

	inline void shutdown( )
	{
		write( level::info, "diagnostics shutting down" );

		if ( g_log_file )
		{
			FlushFileBuffers( g_log_file );
			CloseHandle( g_log_file );
			g_log_file = nullptr;
		}

		if ( g_event_log_file )
		{
			FlushFileBuffers( g_event_log_file );
			CloseHandle( g_event_log_file );
			g_event_log_file = nullptr;
		}
	}

}
