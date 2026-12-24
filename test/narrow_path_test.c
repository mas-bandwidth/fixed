// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// The multiply, the dot products, the quaternion products and the Q2.30 normalization, held against their 128-bit
// formulas. WebAssembly takes a 64-bit path when the operands are small enough, so the operands crowd both sides
// of each limit: 2^30, 2^31 and 2^32, their neighbors, and random values of every size. The other targets have one
// path, and there this checks the formulas themselves. Built a second time with FIX_SATURATE.
//
// NARROW_PATH_NEGATIVE_CONTROL rounds the reference down in place of to nearest. The test must then fail.

#include "fixed/fixed_math.h"
#include "fixed/fixed_vec.h"

#include <stdint.h>
#include <stdio.h>

static uint64_t state = 0x9E3779B97F4A7C15ull;

static uint64_t next( void )
{
	uint64_t z = ( state += 0x9E3779B97F4A7C15ull );
	z = ( z ^ ( z >> 30 ) ) * 0xBF58476D1CE4E5B9ull;
	z = ( z ^ ( z >> 27 ) ) * 0x94D049BB133111EBull;
	return z ^ ( z >> 31 );
}

// Up to 2^limit in magnitude, half of them near a power of two
static int64_t operand( int limit )
{
	uint64_t r = next();
	int bits = (int)( r % (uint64_t)( limit + 1 ) );
	int64_t v;
	if ( r & ( 1ull << 40 ) )
	{
		bits = ( r & ( 1ull << 41 ) ) ? 29 + (int)( ( r >> 42 ) % 4 ) : bits;
		v = ( (int64_t)1 << bits ) + (int64_t)( ( r >> 48 ) % 5 ) - 2;
	}
	else
	{
		v = (int64_t)( next() & ( ( (uint64_t)1 << bits ) - 1 ) );
	}
	return ( r >> 63 ) ? -v : v;
}

static int64_t rounded( fixInt128 raw )
{
#if !defined( NARROW_PATH_NEGATIVE_CONTROL )
	raw = fixInt128Add( raw, fixInt128FromI64( FIX_HALF ) );
#endif
	fixInt128 r = fixInt128Shr( raw, FIX_FRACTION_BITS );
#if defined( FIX_SATURATE )
	r = fixInt128Min( fixInt128Max( r, fixInt128FromI64( -FIX_MAX ) ), fixInt128FromI64( FIX_MAX ) );
#endif
	return fixInt128ToI64( r );
}

static fixInt128 sum4( int64_t a, int64_t b, int64_t c, int64_t d, int64_t e, int64_t f, int64_t g, int64_t h )
{
	return fixInt128Add( fixInt128Add( fixInt128MulI64( a, b ), fixInt128MulI64( c, d ) ),
						 fixInt128Add( fixInt128MulI64( e, f ), fixInt128MulI64( g, h ) ) );
}

static int failures;

static void same( const char* what, int64_t got, int64_t expected )
{
	if ( got != expected && failures++ < 10 )
	{
		printf( "%s: %lld, expected %lld\n", what, (long long)got, (long long)expected );
	}
}

int main( void )
{
	for ( int i = 0; i < 2000000; ++i )
	{
		// Every fourth set may leave the 64-bit range
		const int limit = i % 4 == 0 ? 40 : 30;
		int64_t a = operand( i % 4 == 0 ? 40 : 32 ), b = operand( i % 4 == 0 ? 40 : 32 );
		same( "fixMul", fixMul( a, b ), rounded( fixInt128MulI64( a, b ) ) );

		fixQuat p = { { operand( limit ), operand( limit ), operand( limit ) }, operand( limit ) };
		fixQuat q = { { operand( limit ), operand( limit ), operand( limit ) }, operand( limit ) };
		fixVec3 v = p.v, w = q.v;
		if ( fixInt128Eq( fixDotRaw( v, w ), sum4( v.x, w.x, v.y, w.y, v.z, w.z, 0, 0 ) ) == false && failures++ < 10 )
		{
			printf( "fixDotRaw differs\n" );
		}
		same( "fixDotQuat", fixDotQuat( p, q ), rounded( sum4( v.x, w.x, v.y, w.y, v.z, w.z, p.s, q.s ) ) );

		fixQuat r = fixMulQuat( p, q );
		same( "fixMulQuat x", r.v.x, rounded( sum4( v.y, w.z, -v.z, w.y, p.s, w.x, q.s, v.x ) ) );
		same( "fixMulQuat y", r.v.y, rounded( sum4( v.z, w.x, -v.x, w.z, p.s, w.y, q.s, v.y ) ) );
		same( "fixMulQuat z", r.v.z, rounded( sum4( v.x, w.y, -v.y, w.x, p.s, w.z, q.s, v.z ) ) );
		same( "fixMulQuat s", r.s, rounded( sum4( p.s, q.s, -v.x, w.x, -v.y, w.y, -v.z, w.z ) ) );

		r = fixInvMulQuat( p, q );
		same( "fixInvMulQuat x", r.v.x, rounded( sum4( w.y, v.z, -w.z, v.y, p.s, w.x, -q.s, v.x ) ) );
		same( "fixInvMulQuat y", r.v.y, rounded( sum4( w.z, v.x, -w.x, v.z, p.s, w.y, -q.s, v.y ) ) );
		same( "fixInvMulQuat z", r.v.z, rounded( sum4( w.x, v.y, -w.y, v.x, p.s, w.z, -q.s, v.z ) ) );
		same( "fixInvMulQuat s", r.s, rounded( sum4( p.s, q.s, v.x, w.x, v.y, w.y, v.z, w.z ) ) );

		uint64_t length = next() >> ( next() % 64 );
		int64_t raw = operand( 40 );
		uint64_t magnitude = raw < 0 ? (uint64_t)0 - (uint64_t)raw : (uint64_t)raw;
		// A component is not longer than its vector by more than rounding. A length far too short would
		// give a quotient past 64 bits, which means nothing.
		length = length > ( magnitude >> 8 ) ? length : ( magnitude >> 8 ) + 1;
		fixInt128 numerator = fixInt128Add( fixInt128MulI64( (int64_t)magnitude, (int64_t)1 << FIX30_FRACTION_BITS ),
											fixInt128FromI64( (int64_t)( length >> 1 ) ) );
		int64_t quotient = fixInt128ToI64( fixInt128Div( numerator, fixInt128FromU64( length ) ) );
		quotient = quotient > FIX30_ONE ? FIX30_ONE : quotient;
		same( "fixNormalizeComponent30", fixNormalizeComponent30( raw, length ), raw < 0 ? -quotient : quotient );
	}

	if ( failures > 0 )
	{
		printf( "narrow paths: %d differ\n", failures );
		return 1;
	}
	printf( "narrow paths: all equal\n" );
	return 0;
}
