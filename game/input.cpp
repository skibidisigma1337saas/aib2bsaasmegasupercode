#include <core/pch.hpp>
#include <core/memory.hpp>
#include <game/addresses.hpp>
#include <core/diag.hpp>
#include <core/logging.hpp>
#include <game/game_addresses.hpp>
#include <game/systems.hpp>

namespace systems {

	void input::update( )
	{
		const auto local_controller = memory::read<std::uintptr_t>( addresses::globals::local_player_controller );
		if ( !local_controller )
		{
			this->m_current_cmd = nullptr;
			return;
		}

		this->m_current_cmd = this->get_current_cmd( local_controller );
	}

	void input::apply( )
	{
		const auto local = systems::g_local.get ();

		if ( !this->m_current_cmd ) {
			return;
		}

		const auto base = this->m_current_cmd->csgo_user_cmd.mutable_base( );
		if ( !base ) {
			return;
		}

		auto has_move_subticks = [] (proto::base_usercmd_pb* base_cmd) {

			for (size_t i = 0; i < base_cmd->subtick_moves_size (); i++) {
				proto::subtick_move_step* step = base_cmd->mutable_subtick_moves (i);
				if ( step && ( step->m_has_bits.test (0x8) || step->m_has_bits.test (0x10) ) )
					return true;
			}

			return false;
		};

		diag::set_exception_phase( "input apply: subtick movement" );
		if (!has_move_subticks (base)) {
			if (const auto step = systems::g_input.acquire_subtick_step (base->mutable_subtick_moves ())) {

				const auto movement_services = local.pawn ? memory::read<std::uintptr_t> (local.pawn + SCHEMA ("C_BasePlayerPawn", "m_pMovementServices"_hash)) : 0;
				if (movement_services) {
					step->set_button (0);
					step->set_pressed (false);
					step->set_when (0.0f);
					step->set_analog_forward_delta (base->forwardmove () - memory::read<float> (movement_services + SCHEMA ("CPlayer_MovementServices", "m_flCmdForwardMove"_hash)));
					step->set_analog_left_delta (base->leftmove () - memory::read<float> (movement_services + SCHEMA ("CPlayer_MovementServices", "m_flCmdLeftMove"_hash)));
				}
			}
		}

		diag::set_exception_phase( "input apply: buttons" );
		auto buttons = const_cast<proto::in_button_state_pb*>( base->buttons_pb( ) );
		if ( !buttons )
		{
			const auto raw_base =
				reinterpret_cast<std::uintptr_t>( base ) - proto::message_impl_offset;
			const auto arena_bits = memory::read<std::uintptr_t>( raw_base + 0x08 );
			auto arena = arena_bits & ~0x3ull;
			if ( arena_bits & 1 )
			{
				arena = memory::read<std::uintptr_t>( arena );
			}

			const auto raw_buttons =
				memory::call<void*>( PATTERN( patterns::button_state_alloc ), arena );
			if ( raw_buttons )
			{
				base->m_buttons_pb =
					reinterpret_cast<proto::in_button_state_pb*>( raw_buttons );
				buttons = proto::impl_ptr<proto::in_button_state_pb>( raw_buttons );
			}
		}

		if ( buttons )
		{
			base->m_has_bits.set( 0x2u );
			buttons->set_buttonstate1( this->m_current_cmd->buttons.value );
			buttons->set_buttonstate2( this->m_current_cmd->buttons.value_changed );
			buttons->set_buttonstate3( this->m_current_cmd->buttons.value_scroll );
		}

		diag::set_exception_phase( "input apply: sort subticks" );
		this->sort_subticks( base );

		diag::set_exception_phase( "input apply: crc" );
		this->calculate_crc( base );
	}

	input::usercmd* input::get_current_cmd( std::uintptr_t local_controller ) const
	{
		const auto get_usercmd_base = PATTERN (patterns::get_usercmd_base);
		const auto get_usercmd = PATTERN (patterns::get_usercmd);
		if ( !get_usercmd_base || !get_usercmd )
		{
			return nullptr;
		}

		const auto usercmd_base = memory::call<std::uintptr_t>( get_usercmd_base, local_controller );
		if ( !usercmd_base )
		{
			return nullptr;
		}

		const auto sequence = memory::safe_read<int>( usercmd_base + 0x5910 );
		if ( !sequence )
		{
			return nullptr;
		}

		return memory::call<usercmd*>( get_usercmd, local_controller, *sequence );
	}

	proto::subtick_move_step* input::acquire_subtick_step( proto::repeated_ptr_field<proto::subtick_move_step>* subtick_moves ) const
	{
		if ( !subtick_moves )
		{
			return nullptr;
		}

		if ( subtick_moves->m_rep )
		{
			if ( subtick_moves->m_current_size >= 0 && subtick_moves->m_current_size < subtick_moves->m_rep->allocated_size )
			{
				const auto element = subtick_moves->m_rep->elements[ subtick_moves->m_current_size ];
				if ( element )
				{
					subtick_moves->m_current_size++;
					const auto step = proto::impl_ptr<proto::subtick_move_step>( element );
					if ( step )
					{
						*step = {};
					}
					return step;
				}
			}
		}

		const auto move_step = memory::call<void*>(PATTERN (patterns::subtick_move_alloc), subtick_moves->m_arena );
		if ( move_step )
		{
			memory::call<std::uintptr_t>(PATTERN (patterns::utl_vector_push), reinterpret_cast< std::uintptr_t >( subtick_moves ), reinterpret_cast< std::uintptr_t >( move_step ) );
			const auto step = proto::impl_ptr<proto::subtick_move_step>( move_step );
			if ( step )
			{
				*step = {};
			}
			return step;
		}

		return nullptr;
	}

	bool input::subtick_replace( proto::repeated_ptr_field<proto::subtick_move_step>* moves, const subtick_step_spec* specs, std::size_t count ) const
	{
		if ( !moves || ( count != 0 && !specs ) || count > 512 )
		{
			return false;
		}

		const int n = moves->m_current_size;
		if ( n < 0 || n > 512 )
		{
			return false;
		}

		bool identity = count == static_cast< std::size_t >( n );
		for ( std::size_t i = 0; identity && i < count; ++i )
		{
			identity = specs[ i ].source == static_cast< int >( i );
		}
		if ( identity )
		{
			return true;
		}

		std::vector<char> used( static_cast< std::size_t >( n ), 0 );
		std::size_t fresh_needed = 0;
		for ( std::size_t i = 0; i < count; ++i )
		{
			const int s = specs[ i ].source;
			if ( s < 0 )
			{
				++fresh_needed;
			}
			else if ( s >= n || used[ static_cast< std::size_t >( s ) ] )
			{
				return false;
			}
			else
			{
				used[ static_cast< std::size_t >( s ) ] = 1;
			}
		}

		std::vector<proto::subtick_move_step*> fresh;
		fresh.reserve( fresh_needed );
		for ( std::size_t i = 0; i < fresh_needed; ++i )
		{
			auto* e = this->acquire_subtick_step( moves );
			if ( !e )
			{
				moves->m_current_size = n;
				return false;
			}
			fresh.push_back( e );
		}

		if ( !moves->m_rep )
		{
			moves->m_current_size = n;
			return false;
		}

		auto** elems = reinterpret_cast<void**>( &moves->m_rep->elements[ 0 ] );
		const int total = n + static_cast< int >( fresh_needed );
		if ( moves->m_current_size != total )
		{
			moves->m_current_size = n;
			return false;
		}

		std::vector<void*> all( elems, elems + total );
		std::vector<void*> active;
		active.reserve( count );
		std::vector<char> in_active( static_cast< std::size_t >( total ), 0 );
		std::size_t next_fresh = 0;

		for ( std::size_t i = 0; i < count; ++i )
		{
			const int s = specs[ i ].source;
			const int index = s >= 0 ? s : n + static_cast< int >( next_fresh++ );
			in_active[ static_cast< std::size_t >( index ) ] = 1;
			active.push_back( all[ static_cast< std::size_t >( index ) ] );
		}

		std::size_t w = 0;
		for ( void* p : active )
		{
			elems[ w++ ] = p;
		}
		for ( int i = 0; i < total; ++i )
		{
			if ( !in_active[ static_cast< std::size_t >( i ) ] )
			{
				elems[ w++ ] = all[ static_cast< std::size_t >( i ) ];
			}
		}

		moves->m_current_size = static_cast< int >( count );

		next_fresh = 0;
		for ( std::size_t i = 0; i < count; ++i )
		{
			if ( specs[ i ].source >= 0 )
			{
				continue;
			}
			auto* step = fresh[ next_fresh++ ];
			if ( !step )
			{
				continue;
			}
			*step = {};
			step->set_button( specs[ i ].button );
			step->set_pressed( specs[ i ].pressed );
			step->set_when( std::clamp( specs[ i ].when, 0.0f, 0.9999f ) );
		}

		return true;
	}

	bool input::subtick_add_button( proto::repeated_ptr_field<proto::subtick_move_step>* moves, std::uint64_t button, bool pressed, float when ) const
	{
		if ( !moves )
		{
			return false;
		}
		auto* step = this->acquire_subtick_step( moves );
		if ( !step )
		{
			return false;
		}
		*step = {};
		step->set_button( button );
		step->set_pressed( pressed );
		step->set_when( std::clamp( when, 0.0f, 1.0625f ) );
		return true;
	}

	bool input::subtick_add_analog( proto::repeated_ptr_field<proto::subtick_move_step>* moves, float when, float d_forward, float d_left ) const
	{
		if ( !moves )
		{
			return false;
		}
		auto* step = this->acquire_subtick_step( moves );
		if ( !step )
		{
			return false;
		}
		*step = {};
		step->set_when( std::clamp( when, 0.0f, 0.9999f ) );
		if ( d_forward != 0.0f )
		{
			step->set_analog_forward_delta( d_forward );
		}
		if ( d_left != 0.0f )
		{
			step->set_analog_left_delta( d_left );
		}
		return true;
	}

	void input::subtick_strip_yaw( proto::base_usercmd_pb* base ) const
	{
		if ( !base )
		{
			return;
		}
		auto* moves = base->mutable_subtick_moves( );
		if ( !moves || !moves->m_rep )
		{
			return;
		}
		const int n = moves->m_current_size;
		for ( int i = 0; i < n; ++i )
		{
			auto* step = proto::impl_ptr<proto::subtick_move_step>( moves->m_rep->elements[ i ] );
			if ( !step )
			{
				continue;
			}
			step->m_has_bits.clear( 0x40u );
			step->m_yaw_delta = 0.0f;
		}
	}

	math::vector3 input::get_view_angles( ) const
	{
		const auto get_va = PATTERN( patterns::get_view_angles );
		const auto input_ptr = addresses::globals::csgo_input ? memory::safe_read<std::uintptr_t>( addresses::globals::csgo_input ).value_or( 0 ) : 0;
		if ( get_va && input_ptr )
		{
			const auto angles_ptr = memory::call<math::vector3*>( get_va, input_ptr, 0 );
			if ( angles_ptr )
			{
				return *angles_ptr;
			}
		}
		return {};
	}

	proto::input_history_entry* input::push_input_history( usercmd* cmd, const input_history_params& params ) const
	{
		auto history_field = cmd->csgo_user_cmd.mutable_input_history( );
		if ( !history_field )
		{
			return nullptr;
		}

		proto::input_history_entry* entry{ nullptr };

		if ( history_field->m_rep )
		{
			if ( history_field->m_current_size < history_field->m_rep->allocated_size )
			{
				auto element = history_field->m_rep->elements[ history_field->m_current_size ];
				if ( element )
				{
					history_field->m_current_size++;
					entry = proto::impl_ptr<proto::input_history_entry>( element );
				}
			}
		}

		if ( !entry )
		{
			auto raw = memory::call<void*>(PATTERN (patterns::history_field_alloc), history_field->m_arena );
			if ( !raw )
			{
				return nullptr;
			}

			memory::call<std::uintptr_t>(PATTERN (patterns::utl_vector_push), reinterpret_cast< std::uintptr_t >( history_field ), reinterpret_cast< std::uintptr_t >( raw ) );

			entry = proto::impl_ptr<proto::input_history_entry>( raw );
		}

		if ( !entry )
		{
			return nullptr;
		}

		entry->set_render_tick_count( params.render_tick );
		entry->set_render_tick_fraction( params.render_frac );
		entry->set_player_tick_count( params.player_tick );
		entry->set_player_tick_fraction( params.player_frac );
		entry->set_frame_number( params.frame_number );
		entry->set_target_ent_index( params.target_ent_index );

		if ( auto va = entry->mutable_view_angles( ) )
		{
			va->set_x( params.view_angles.x );
			va->set_y( params.view_angles.y );
			va->set_z( params.view_angles.z );
		}

		if ( auto sp = entry->mutable_shoot_position( ) )
		{
			sp->set_x( params.shoot_position.x );
			sp->set_y( params.shoot_position.y );
			sp->set_z( params.shoot_position.z );
		}

		if ( auto ci = entry->mutable_cl_interp( ) )
		{
			ci->set_frac( params.cl_interp_frac );
		}

		if ( auto si0 = entry->mutable_sv_interp0( ) )
		{
			si0->set_src_tick( params.sv_interp0_src );
			si0->set_dst_tick( params.sv_interp0_dst );
			si0->set_frac( params.sv_interp0_frac );
		}

		if ( auto si1 = entry->mutable_sv_interp1( ) )
		{
			si1->set_src_tick( params.sv_interp1_src );
			si1->set_dst_tick( params.sv_interp1_dst );
			si1->set_frac( params.sv_interp1_frac );
		}

		if ( auto pi = entry->mutable_player_interp( ) )
		{
			pi->set_src_tick( params.player_interp_src );
			pi->set_dst_tick( params.player_interp_dst );
			pi->set_frac( params.player_interp_frac );
		}

		if ( params.fill_cheat_check_data )
		{
			if ( auto head = entry->mutable_target_head_pos_check( ) )
			{
				head->set_x( params.target_head_pos.x );
				head->set_y( params.target_head_pos.y );
				head->set_z( params.target_head_pos.z );
			}

			if ( auto abs_pos = entry->mutable_target_abs_pos_check( ) )
			{
				abs_pos->set_x( params.target_abs_pos.x );
				abs_pos->set_y( params.target_abs_pos.y );
				abs_pos->set_z( params.target_abs_pos.z );
			}

			if ( auto abs_ang = entry->mutable_target_abs_ang_check( ) )
			{
				abs_ang->set_x( params.target_abs_ang.x );
				abs_ang->set_y( params.target_abs_ang.y );
				abs_ang->set_z( params.target_abs_ang.z );
			}
		}

		return entry;
	}

	void input::set_view_angles( const math::vector3& angles ) const
	{
		const auto fn = PATTERN( patterns::set_view_angles );
		const auto input_ptr = addresses::globals::csgo_input ? memory::safe_read<std::uintptr_t>( addresses::globals::csgo_input ).value_or( 0 ) : 0;
		if ( fn && input_ptr )
		{
			memory::call<void>( fn, input_ptr, 0, &angles );
		}
	}

	void input::desubtick( usercmd* cmd ) const
	{
		if ( !cmd )
		{
			return;
		}

		const auto base = cmd->csgo_user_cmd.mutable_base( );
		if ( !base )
		{
			return;
		}

		const auto moves = base->mutable_subtick_moves( );
		if ( moves )
		{
			moves->clear( );
		}
	}

	void input::sort_subticks( proto::base_usercmd_pb* base ) const
	{
		if ( !base ) return;
		auto* moves = base->mutable_subtick_moves( );
		if ( !moves || !moves->m_rep ) return;
		const int n = moves->m_current_size;
		if ( n < 2 || n > 512 ) return;
		std::stable_sort( moves->m_rep->elements, moves->m_rep->elements + n, []( void* a, void* b ) {
			const auto* sa = proto::impl_ptr<proto::subtick_move_step>( a );
			const auto* sb = proto::impl_ptr<proto::subtick_move_step>( b );
			const float wa = ( sa && sa->m_has_bits.test( 0x4u ) ) ? sa->when( ) : 0.0f;
			const float wb = ( sb && sb->m_has_bits.test( 0x4u ) ) ? sb->when( ) : 0.0f;
			return wa < wb;
		} );
	}

	void input::set_weapon_select( usercmd* cmd, std::uintptr_t csgo_input ) const
	{
		if ( !cmd || !csgo_input )
		{
			return;
		}

		const auto frame_data = csgo_input + 552;
		const auto weapon_handle = memory::safe_read<std::uint32_t>( frame_data + 1132 ).value_or( 0 );

		if ( !weapon_handle )
		{
			return;
		}

		const auto weapon = systems::g_entities.lookup( weapon_handle );
		if ( !weapon )
		{
			return;
		}

		const auto fn = PATTERN( patterns::weapon_get_entity_index );
		if ( !fn )
		{
			return;
		}

		auto entity_index{ -1 };
		__try
		{
			memory::call<int*>( fn, weapon, &entity_index );
		}
		__except ( EXCEPTION_EXECUTE_HANDLER )
		{
			return;
		}

		if ( entity_index == -1 )
		{
			return;
		}

		const auto base = cmd->csgo_user_cmd.mutable_base( );
		if ( base )
		{
			base->set_weaponselect( entity_index );
		}
	}

	input::usercmd* input::get_command_by_sequence( std::uintptr_t local_controller, int sequence ) const
	{
		const auto get_usercmd_base = PATTERN (patterns::get_usercmd_base);
		if ( !get_usercmd_base )
		{
			return nullptr;
		}

		const auto usercmd_base = memory::call<std::uintptr_t>( get_usercmd_base, local_controller );
		if ( !usercmd_base )
		{
			return nullptr;
		}

		const auto index = sequence % 150;
		return reinterpret_cast< usercmd* >( usercmd_base + sizeof( usercmd ) * index );
	}

	bool input::is_subtick_overwrite( usercmd* cmd ) const
	{
		return memory::read<int>( reinterpret_cast< std::uintptr_t >( cmd ) + 148 ) == 2;
	}

	bool input::calculate_crc( proto::base_usercmd_pb* base ) const
	{
		if ( !base )
		{
			return false;
		}

		const auto string_copy = PATTERN( patterns::string_copy );
		const auto serialize_move_crc = PATTERN( patterns::serialize_move_crc );
		if ( !string_copy || !serialize_move_crc )
		{
			diag::write( diag::level::error, "input CRC helpers unavailable; capturing a pre-termination diagnostic dump" );
			diag::capture_snapshot( "input CRC helpers unavailable" );
			return false;
		}

		const auto btns = base->buttons_pb( );
		const auto va = base->viewangles( );

		std::uint8_t buf[ 64 ]{};
		std::uint8_t btn_size{ 0 };

		auto p = buf;

		auto bs1 = btns ? btns->buttonstate1( ) : 0;
		auto bs2 = btns ? btns->buttonstate2( ) : 0;
		auto bs3 = btns ? btns->buttonstate3( ) : 0;

		if ( bs1 ) { btn_size += 9; }
		if ( bs2 ) { btn_size += 9; }
		if ( bs3 ) { btn_size += 9; }

		if ( btn_size > 0 )
		{
			*p++ = 0x1a;
			*p++ = btn_size;

			if ( bs1 ) { *p++ = 0x09; std::memcpy( p, &bs1, 8 ); p += 8; }
			if ( bs2 ) { *p++ = 0x11; std::memcpy( p, &bs2, 8 ); p += 8; }
			if ( bs3 ) { *p++ = 0x19; std::memcpy( p, &bs3, 8 ); p += 8; }
		}

		auto pitch = va ? va->x( ) : 0.0f;
		auto yaw = va ? va->y( ) : 0.0f;
		auto roll = va ? va->z( ) : 0.0f;

		std::uint8_t va_size{ 0 };
		if ( pitch != 0.0f ) { va_size += 5; }
		if ( yaw != 0.0f ) { va_size += 5; }
		if ( roll != 0.0f ) { va_size += 5; }

		if ( va_size > 0 )
		{
			*p++ = 0x22;
			*p++ = va_size;

			if ( pitch != 0.0f ) { *p++ = 0x0d; std::memcpy( p, &pitch, 4 ); p += 4; }
			if ( yaw != 0.0f ) { *p++ = 0x15; std::memcpy( p, &yaw, 4 ); p += 4; }
			if ( roll != 0.0f ) { *p++ = 0x1d; std::memcpy( p, &roll, 4 ); p += 4; }
		}

		auto total = static_cast< int >( p - buf );

		base->m_has_bits.set( 0x1u );

		auto raw_msg = reinterpret_cast< std::uintptr_t >( base ) - proto::message_impl_offset;
		auto arena_raw = memory::read<std::uintptr_t>( raw_msg + 0x08 );
		auto arena = arena_raw & ~0x3ull;

		if ( arena_raw & 1 )
		{
			arena = memory::read<std::uintptr_t>( arena );
		}

		std::uint8_t msg[ 0x18 ]{};
		memory::call<void>( string_copy, reinterpret_cast< std::uintptr_t >( msg ), reinterpret_cast< std::uintptr_t >( buf ), total );
		memory::call<void>( serialize_move_crc, &base->m_move_crc, reinterpret_cast< std::uintptr_t >( msg ), arena );

		return true;
	}

}
