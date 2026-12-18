#pragma once

#include <game/systems.hpp>

#include <algorithm>
#include <cmath>
#include <functional>

namespace features::movement::edgebug_sim
{
	using trace_fn = std::function<bool( const math::vector3&, const math::vector3&, const math::vector3&, const math::vector3&, systems::tracing::result& )>;

	struct body
	{
		math::vector3 origin{};
		math::vector3 velocity{};
		math::vector3 mins{};
		math::vector3 maxs{};
		bool crouched{};
		bool duck_held{};
		float duck_speed{ 8.0f };
		float last_duck_time{ -1000.0f };
		float time{};
	};

	struct world
	{
		float gravity{ 800.0f };
		float standable_normal{ 0.7f };
		float stand_height{ 72.0f };
		float crouch_height{ 54.0f };
		float duck_offset{ 9.0f };
		float dt{ cstypes::tick_interval };
		float air_accelerate{ 12.0f };
		float air_cap{ 30.0f };
		float max_speed{ 250.0f };
		float time_between_ducks{ 0.4f };
		bool floor_known{};
		float floor_z{};
	};

	struct input
	{
		bool duck{};
		float duck_at{};
		math::vector3 wish{};
		float wish_until{ 1.0f };
	};

	struct tick_result
	{
		bool on_ground{};
		bool touched_floor{};
		bool touched_up{};
		bool stuck{};
		bool crouch_changed{};
		bool crouch_blocked{};
		float vz_before{};
	};

	inline constexpr float duck_speed_min = 1.5f;
	inline constexpr float duck_speed_change = 2.0f;
	inline constexpr float duck_speed_recover = 3.0f;
	inline constexpr float crouched_speed = 0.34f;

	inline float approach( float target, float value, float speed )
	{
		return value < target ? std::min( target, value + speed ) : std::max( target, value - speed );
	}

	inline void accelerate( math::vector3& velocity, const math::vector3& wish, float max_speed, const world& w, float dt, float friction, math::vector3& later )
	{
		const float wish_speed = wish.length_2d( );
		if ( wish_speed < 0.001f ) return;
		const auto dir = math::vector3{ wish.x / wish_speed, wish.y / wish_speed, 0.0f };
		const float speed = std::min( wish_speed, max_speed );
		const float add = std::min( speed, w.air_cap ) - velocity.dot( dir );
		if ( add <= 0.0f ) return;
		const float accel = w.air_accelerate * speed * friction * dt;
		const float half = accel * 0.5f;
		float now = half, rest = half;
		if ( half > add )
		{
			now = add;
			rest = 0.0f;
		}
		else if ( accel > add )
		{
			rest = add - half;
		}
		velocity += dir * now;
		later += dir * rest;
	}

	inline math::vector3 clip_velocity( const math::vector3& velocity, const math::vector3& normal )
	{
		const float backoff = velocity.dot( normal );
		auto clipped = velocity - normal * backoff;
		const float adjust = clipped.dot( normal );
		if ( adjust < 0.0f ) clipped -= normal * adjust;
		return clipped;
	}

	inline bool try_move( body& b, float dt, const trace_fn& trace, bool& floor_hit, bool& up_hit )
	{
		math::vector3 planes[ 5 ]{};
		int plane_count = 0;
		const auto primal = b.velocity;
		auto original = b.velocity;
		float time_left = dt;
		float total_fraction = 0.0f;
		for ( int bump = 0; bump < 4; ++bump )
		{
			if ( b.velocity.length( ) == 0.0f ) break;
			const auto end = b.origin + b.velocity * time_left;
			systems::tracing::result tr{};
			if ( !trace( b.origin, end, b.mins, b.maxs, tr ) ) return false;
			total_fraction += tr.fraction;
			if ( tr.all_solid ) { b.velocity = {}; return false; }
			if ( tr.fraction > 0.0f )
			{
				b.origin = tr.fraction >= 1.0f ? end : tr.end_pos;
				original = b.velocity;
				plane_count = 0;
			}
			if ( tr.fraction >= 1.0f ) break;
			floor_hit |= tr.normal.z > 0.7f;
			up_hit |= tr.normal.z > 0.01f;
			time_left -= time_left * tr.fraction;
			if ( plane_count >= 5 ) { b.velocity = {}; break; }
			planes[ plane_count++ ] = tr.normal;
			if ( plane_count == 1 )
			{
				b.velocity = clip_velocity( original, planes[ 0 ] );
				original = b.velocity;
			}
			else
			{
				int i = 0;
				for ( ; i < plane_count; ++i )
				{
					b.velocity = clip_velocity( original, planes[ i ] );
					int j = 0;
					for ( ; j < plane_count; ++j )
						if ( j != i && b.velocity.dot( planes[ j ] ) < 0.0f ) break;
					if ( j == plane_count ) break;
				}
				if ( i == plane_count )
				{
					if ( plane_count != 2 ) { b.velocity = {}; break; }
					auto dir = planes[ 0 ].cross( planes[ 1 ] ).normalized( );
					b.velocity = dir * dir.dot( b.velocity );
				}
				if ( b.velocity.dot( primal ) <= 0.0f ) { b.velocity = {}; break; }
			}
		}
		if ( total_fraction == 0.0f ) b.velocity = {};
		return true;
	}

	inline bool ground_check( const body& b, const world& w, const trace_fn& trace, bool& failed )
	{
		if ( b.velocity.z > 140.0f ) return false;
		systems::tracing::result tr{};
		const math::vector3 end{ b.origin.x, b.origin.y, b.origin.z - 2.0f };
		if ( !trace( b.origin, end, b.mins, b.maxs, tr ) ) { failed = true; return false; }
		if ( tr.fraction >= 1.0f && !tr.all_solid ) return false;
		if ( tr.fraction < 1.0f && tr.normal.z >= w.standable_normal ) return true;
		const auto lo = b.mins;
		const auto hi = b.maxs;
		const math::vector3 qmins[ 4 ] = {
			lo,
			{ std::max( 0.0f, lo.x ), std::max( 0.0f, lo.y ), lo.z },
			{ lo.x, std::max( 0.0f, lo.y ), lo.z },
			{ std::max( 0.0f, lo.x ), lo.y, lo.z }
		};
		const math::vector3 qmaxs[ 4 ] = {
			{ std::min( 0.0f, hi.x ), std::min( 0.0f, hi.y ), hi.z },
			hi,
			{ std::min( 0.0f, hi.x ), hi.y, hi.z },
			{ hi.x, std::min( 0.0f, hi.y ), hi.z }
		};
		for ( int i = 0; i < 4; ++i )
		{
			systems::tracing::result quarter{};
			if ( !trace( b.origin, end, qmins[ i ], qmaxs[ i ], quarter ) ) { failed = true; return false; }
			if ( quarter.fraction < 1.0f && quarter.normal.z >= w.standable_normal ) return true;
		}
		return false;
	}

	inline tick_result tick( body& b, const world& w, const trace_fn& trace, const input& in )
	{
		tick_result out{};
		out.vz_before = b.velocity.z;
		const float now = b.time;
		const bool duck_split = in.duck != b.duck_held && in.duck_at > 0.0f && in.duck_at < 1.0f;
		const bool has_wish = in.wish.x != 0.0f || in.wish.y != 0.0f;
		const bool wish_split = has_wish && in.wish_until > 0.0f && in.wish_until < 1.0f;
		float cuts[ 3 ]{};
		int count = 0;
		if ( duck_split ) cuts[ count++ ] = in.duck_at;
		if ( wish_split && !( duck_split && in.wish_until == in.duck_at ) ) cuts[ count++ ] = in.wish_until;
		if ( count == 2 && cuts[ 0 ] > cuts[ 1] ) std::swap( cuts[ 0 ], cuts[ 1 ] );
		cuts[ count++ ] = 1.0f;
		const bool duck_held_at_start = b.duck_held;
		float from = 0.0f;
		for ( int i = 0; i < count && !out.stuck && !out.on_ground; ++i )
		{
			const float to = cuts[ i ];
			const bool held = duck_split && from < in.duck_at ? duck_held_at_start : in.duck;
			if ( held != b.duck_held )
				b.duck_speed = std::max( 0.0f, b.duck_speed - duck_speed_change );
			b.duck_held = held;
			const float dt = w.dt * ( to - from );
			const bool can_duck = held && b.duck_speed >= duck_speed_min && ( b.crouched || now + from * w.dt >= b.last_duck_time + w.time_between_ducks );
			b.duck_speed = approach( 8.0f, b.duck_speed, duck_speed_recover * dt );
			if ( can_duck && !b.crouched )
			{
				const auto old_origin = b.origin;
				b.origin.z += w.duck_offset;
				b.maxs.z = w.crouch_height;
				b.crouched = true;
				b.last_duck_time = now + from * w.dt;
				out.crouch_changed = true;
				systems::tracing::result duck_trace{};
				if ( !trace( b.origin, b.origin, b.mins, b.maxs, duck_trace ) ) { out.stuck = true; break; }
				if ( duck_trace.all_solid )
				{
					int up = 0;
					for ( ; up < 36; ++up )
					{
						b.origin.z += 1.0f;
						systems::tracing::result recovery{};
						if ( !trace( b.origin, b.origin, b.mins, b.maxs, recovery ) ) { out.stuck = true; break; }
						if ( !recovery.all_solid ) break;
					}
					if ( out.stuck ) break;
					if ( up == 36 ) b.origin = { old_origin.x, old_origin.y, old_origin.z + w.duck_offset };
				}
			}
			else if ( held && !b.crouched )
			{
				out.crouch_blocked = true;
			}
			else if ( !held && b.crouched )
			{
				auto standing_maxs = b.maxs;
				standing_maxs.z = w.stand_height;
				systems::tracing::result stand_trace{};
				const math::vector3 end{ b.origin.x, b.origin.y, b.origin.z - w.duck_offset };
				if ( !trace( b.origin, end, b.mins, standing_maxs, stand_trace ) ) { out.stuck = true; break; }
				if ( !stand_trace.all_solid && stand_trace.fraction >= 1.0f )
				{
					b.origin.z -= w.duck_offset;
					b.maxs.z = w.stand_height;
					b.crouched = false;
					out.crouch_changed = true;
				}
				else out.crouch_blocked = true;
			}

			const float crouch_scale = b.crouched ? crouched_speed : 1.0f;
			const float gravity_friction = b.velocity.z > 0.0f ? 0.25f : 1.0f;
			b.velocity.z -= w.gravity * 0.5f * dt;
			math::vector3 later{};
			const bool pushing = has_wish && ( in.wish_until >= 1.0f || from < in.wish_until );
			accelerate( b.velocity, pushing ? in.wish * crouch_scale : math::vector3{}, w.max_speed * crouch_scale, w, dt, gravity_friction, later );
			bool floor_hit = false, up_hit = false;
			if ( !try_move( b, dt, trace, floor_hit, up_hit ) ) { out.stuck = true; break; }
			out.touched_floor |= floor_hit;
			out.touched_up |= up_hit;
			b.velocity += later;
			b.velocity.z -= w.gravity * 0.5f * dt;
			bool ground_trace_failed = false;
			out.on_ground = !( w.floor_known && !out.touched_floor && b.origin.z > w.floor_z + 2.5f ) && ground_check( b, w, trace, ground_trace_failed );
			if ( ground_trace_failed ) { out.stuck = true; break; }
			if ( out.on_ground ) b.velocity.z = 0.0f;
			from = to;
		}
		b.time = now + w.dt;
		return out;
	}

	inline bool is_edgebug( const tick_result& r, const body& after, const world& w )
	{
		return !r.stuck && !r.on_ground && r.touched_floor && r.vz_before < -w.gravity * w.dt && after.velocity.z > -w.gravity * w.dt;
	}

	inline bool fall_slowed( const tick_result& r, const body& after )
	{
		return !r.stuck && !r.on_ground && r.vz_before < 0.0f && after.velocity.z > r.vz_before;
	}

	inline bool crouch_ready( const body& b, const world& w, float now )
	{
		return b.duck_speed >= duck_speed_min && ( b.crouched || now >= b.last_duck_time + w.time_between_ducks );
	}

	inline bool can_stand( const body& b, const world& w, const trace_fn& trace, bool* failed = nullptr )
	{
		auto hi = b.maxs;
		hi.z = w.stand_height;
		const math::vector3 to{ b.origin.x, b.origin.y, b.origin.z - w.duck_offset };
		systems::tracing::result t{};
		if ( !trace( b.origin, to, b.mins, hi, t ) )
		{
			if ( failed ) *failed = true;
			return false;
		}
		return !t.all_solid && t.fraction >= 1.0f;
	}

	inline bool caught( const tick_result& r, const body& after, const world& w, bool strict )
	{
		return strict ? is_edgebug( r, after, w ) : fall_slowed( r, after );
	}

	struct plan
	{
		bool found{};
		float yaw{};
		float forward{};
		float side{};
		float wish_until{ 1.0f };
		int ticks{};
		bool duck{};
		int duck_change_tick{ -1 };
		float score{ -1.0e30f };
		int path_count{};
		math::vector3 path[ 128 ]{};
		math::vector3 edge{};
	};

	inline plan search( const body& seed, const world& w, const trace_fn& trace, float view_yaw,
		int horizon, bool strict, int preferred_direction = -1, int trace_budget = 1100 )
	{
		constexpr float deg_to_rad = 0.017453292519943295f;
		constexpr float combos[ 8 ][ 2 ] = { { 1,0 }, { 1,1 }, { 0,1 }, { -1,1 }, { -1,0 }, { -1,-1 }, { 0,-1 }, { 1,-1 } };

		constexpr float strengths[] = { 1.0f, 0.5f, 0.25f, 0.125f, 0.0625f, 0.0f };
		plan best{};
		int traces = 0;
		const trace_fn budget_trace = [ & ]( const math::vector3& a, const math::vector3& b, const math::vector3& mins, const math::vector3& maxs, systems::tracing::result& out )
		{
			if ( ++traces > trace_budget ) return false;
			return trace( a, b, mins, maxs, out );
		};
		const int flight = std::clamp( horizon, 1, 128 );

		world search_world = w;
		body plain = seed;
		math::vector3 plain_path[ 128 ]{};
		int plain_count = 0;
		bool plain_landed = false;
		for ( ; plain_count < flight && traces < trace_budget; ++plain_count )
		{
			input neutral{};
			neutral.duck = seed.duck_held;
			const auto r = tick( plain, search_world, budget_trace, neutral );
			plain_path[ plain_count ] = plain.origin;
			if ( r.stuck ) return best;
			if ( r.on_ground ) { plain_landed = true; ++plain_count; break; }
		}
		float highest_floor = -1.0e30f;
		const int probe_count = plain_landed ? plain_count : plain_count;
		const float plain_end_z = probe_count > 0 ? plain_path[ probe_count - 1 ].z : seed.origin.z;
		for ( int i = 0; i < probe_count && traces < trace_budget; i += 2 )
		{
			const auto& at = plain_path[ i ];
			const math::vector3 below{ at.x, at.y, at.z - 160.0f };
			systems::tracing::result floor{};
			if ( budget_trace( at, below, seed.mins, seed.maxs, floor ) && !floor.all_solid &&
				floor.fraction < 1.0f && floor.normal.z >= w.standable_normal &&
				floor.end_pos.z > plain_end_z + 2.5f && floor.end_pos.z > highest_floor )
				highest_floor = floor.end_pos.z;
		}
		if ( highest_floor <= -1.0e29f && plain_landed && plain_count > 0 && traces < trace_budget )
		{
			const auto& at = plain_path[ plain_count - 1 ];
			const math::vector3 below{ at.x, at.y, at.z - 4.0f };
			systems::tracing::result floor{};
			if ( budget_trace( at, below, seed.mins, seed.maxs, floor ) && !floor.all_solid && floor.fraction < 1.0f )
				highest_floor = floor.end_pos.z;
		}
		if ( highest_floor > -1.0e29f )
		{
			search_world.floor_known = true;
			search_world.floor_z = highest_floor;
		}
		int order[ 8 ]{ 0,1,2,3,4,5,6,7 };
		const float speed = seed.velocity.length_2d( );
		if ( speed > 1.0f )
		{
			const float view_rad = view_yaw * deg_to_rad;
			const float vx = seed.velocity.x / speed, vy = seed.velocity.y / speed;
			float braking_score[ 8 ]{};
			for ( int i = 0; i < 8; ++i )
			{
				const float len = std::sqrt( combos[ i ][ 0 ] * combos[ i ][ 0 ] + combos[ i ][ 1 ] * combos[ i ][ 1 ] );
				const float f = combos[ i ][ 0 ] / len, s = combos[ i ][ 1 ] / len;
				const float wx = f * std::cos( view_rad ) - s * std::sin( view_rad );
				const float wy = f * std::sin( view_rad ) + s * std::cos( view_rad );
				braking_score[ i ] = -( wx * vx + wy * vy );
			}
			std::sort( std::begin( order ), std::end( order ), [ & ]( int a, int b ) { return braking_score[ a ] > braking_score[ b ]; } );
		}
		if ( preferred_direction >= 0 && preferred_direction < 8 )
		{
			int at = 0;
			while ( at < 8 && order[ at ] != preferred_direction ) ++at;
			if ( at < 8 )
			{
				for ( int i = at; i > 0; --i ) order[ i ] = order[ i - 1 ];
				order[ 0 ] = preferred_direction;
			}
		}
		static thread_local int next_candidate = 0;
		int duck_schedule[ 16 ]{};
		int per_direction = 0;
		const auto add_duck_tick = [ & ]( int value )
		{
			if ( value < -1 || value >= flight ) return;
			for ( int i = 0; i < per_direction; ++i ) if ( duck_schedule[ i ] == value ) return;
			duck_schedule[ per_direction++ ] = value;
		};
		add_duck_tick( -1 );
		for ( int i = 0; i <= 4; ++i ) add_duck_tick( i );
		if ( search_world.floor_known )
		{
			int contact = -1;
			for ( int i = 0; i < plain_count; ++i )
				if ( plain_path[ i ].z < search_world.floor_z + 9.5f ) { contact = i; break; }
			if ( contact >= 0 )
				for ( int d = -4; d <= 1; ++d ) add_duck_tick( contact + d );
		}
		constexpr int strength_count = static_cast<int>( sizeof( strengths ) / sizeof( strengths[ 0 ] ) );
		const int candidate_count = 8 * per_direction * strength_count;
		for ( int offset = 0; offset < candidate_count && traces < trace_budget; ++offset )
		{
			const int candidate_index = ( next_candidate + offset ) % candidate_count;
			const int oi = candidate_index / ( per_direction * strength_count );
			const int dir = order[ oi ];
			const int strength_index = ( candidate_index / per_direction ) % strength_count;
			const float strength = strengths[ strength_index ];
			const int schedule = duck_schedule[ candidate_index % per_direction ];
			const int duck_change_tick = schedule < 0 ? -1 : schedule;
			const bool duck = duck_change_tick < 0 ? seed.duck_held : !seed.duck_held;
			const float local_len = std::sqrt( combos[ dir ][ 0 ] * combos[ dir ][ 0 ] + combos[ dir ][ 1 ] * combos[ dir ][ 1 ] );
			const float f = combos[ dir ][ 0 ] / local_len;
			const float s = combos[ dir ][ 1 ] / local_len;
			const float yaw = view_yaw;
			const float rad = yaw * deg_to_rad;
			const math::vector3 wish_dir{ f * std::cos( rad ) - s * std::sin( rad ), f * std::sin( rad ) + s * std::cos( rad ), 0.0f };
			body b = seed;
			math::vector3 candidate_path[ 128 ]{};
			for ( int tick_index = 0; tick_index < flight && traces < trace_budget; ++tick_index )
					{
						input in{};
						in.duck = duck_change_tick >= 0 && tick_index >= duck_change_tick ? duck : seed.duck_held;
						in.wish = wish_dir * w.max_speed;
						in.wish_until = strength;
						const auto result = tick( b, search_world, budget_trace, in );
						candidate_path[ tick_index ] = b.origin;
						if ( result.stuck || result.on_ground || ( search_world.floor_known && b.origin.z < search_world.floor_z - 1.0f ) ) break;
						if ( caught( result, b, search_world, strict ) )
						{
							const float score = -std::fabs( std::atan2( std::sin( ( yaw - view_yaw ) * deg_to_rad ), std::cos( ( yaw - view_yaw ) * deg_to_rad ) ) / deg_to_rad )
								- ( duck != seed.duck_held ? 8.0f : 0.0f ) - static_cast<float>( duck_change_tick < 0 ? 0 : duck_change_tick ) * 0.1f
								- static_cast<float>( tick_index ) * 0.05f;
							if ( !best.found || score > best.score )
							{
								best.found = true;
								best.yaw = yaw;
								best.forward = strength > 0.0f ? f : 0.0f;
								best.side = strength > 0.0f ? s : 0.0f;
								best.wish_until = strength > 0.0f ? strength : 1.0f;
								best.ticks = tick_index + 1;
								best.duck = duck;
								best.duck_change_tick = duck_change_tick;
								best.score = score;
								best.path_count = tick_index + 1;
								best.edge = b.origin;
								std::copy_n( candidate_path, best.path_count, best.path );
							}
							break;
						}
					}
			next_candidate = ( candidate_index + 1 ) % candidate_count;
		}

		if ( best.found && ( std::fabs( best.forward ) > 0.001f || std::fabs( best.side ) > 0.001f ) && traces < trace_budget - 160 )
		{
			const float yaw_rad = best.yaw * deg_to_rad;
			const math::vector3 wish_dir{
				best.forward * std::cos( yaw_rad ) - best.side * std::sin( yaw_rad ),
				best.forward * std::sin( yaw_rad ) + best.side * std::cos( yaw_rad ), 0.0f };
			const auto run_width = [ & ]( float width, math::vector3* out_path, int& out_count, math::vector3& out_edge )
			{
				body trial = seed;
				out_count = 0;
				for ( int k = 0; k < flight && traces < trace_budget; ++k )
				{
					input in{};
					in.duck = best.duck_change_tick >= 0 && k >= best.duck_change_tick ? best.duck : seed.duck_held;
					in.wish = wish_dir * w.max_speed;
					in.wish_until = width;
					const auto r = tick( trial, search_world, budget_trace, in );
					if ( out_path ) out_path[ k ] = trial.origin;
					out_count = k + 1;
					if ( r.stuck || r.on_ground || ( search_world.floor_known && trial.origin.z < search_world.floor_z - 1.0f ) ) return false;
					if ( caught( r, trial, search_world, strict ) )
					{
						out_edge = trial.origin;
						return true;
					}
				}
				return false;
			};
			float low = 0.0f, high = 1.0f;
			if ( run_width( low, nullptr, plain_count, plain.origin ) ) low = 0.0f;
			else
			{
				float a = low, b = best.wish_until;
				for ( int i = 0; i < 7 && traces < trace_budget - 80; ++i )
				{
					const float mid = ( a + b ) * 0.5f;
					if ( run_width( mid, nullptr, plain_count, plain.origin ) ) b = mid; else a = mid;
				}
				low = b;
			}
			if ( run_width( high, nullptr, plain_count, plain.origin ) ) high = 1.0f;
			else
			{
				float a = best.wish_until, b = high;
				for ( int i = 0; i < 7 && traces < trace_budget - 80; ++i )
				{
					const float mid = ( a + b ) * 0.5f;
					if ( run_width( mid, nullptr, plain_count, plain.origin ) ) a = mid; else b = mid;
				}
				high = a;
			}
			const float centered = std::clamp( ( low + high ) * 0.5f, 0.0f, 1.0f );
			int centered_count = 0;
			math::vector3 centered_edge{};
			if ( run_width( centered, best.path, centered_count, centered_edge ) )
			{
				best.wish_until = centered;
				best.path_count = centered_count;
				best.edge = centered_edge;
				best.ticks = centered_count;
			}
		}
		return best;
	}
}
