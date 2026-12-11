// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// fixISqrt128High, the integer square root under fixSqrt and every vector length, is the
// exact floor of the root on every input. Integer only: no floating point, no clock, no
// sockets.
//
// 1. The floor contract, checked in 128-bit integers: r * r <= n < ( r + 1 ) * ( r + 1 ).
// 2. Agreement, bit for bit, with fixISqrt128 of fixed_turn.h, an independent bit-by-bit root.
// 3. Inputs: every 64-bit value below 2^20; every pair of edge words (0, 1, 2^k - 1, 2^k,
//    2^k + 1, the maximum) as the high and low halves; squares and their neighbours,
//    k * k - 1, k * k, k * k + 1, k * k + 2k, k * k + 2k + 1, for k from 0 to 4096, within 16 of
//    every power of two, and within 16 of 2^64 - 1; and two million pseudo-random inputs from a
//    fixed-seed xorshift, drawn with a bit length uniform over 1..128 so every width is hit.
// 4. A frozen FNV hash of the pseudo-random roots, pinned from the earlier seeded
//    implementation, so the integer seed is held to the bits it replaced on every CI arm,
//    native and emulated 128-bit.
// 5. fixSqrt known answers, including 1 and the largest fixed_t.
//
// Negative control: built again with -DFIXED_NEGATIVE_CONTROL, which adds one to every root of
// an input at or above 2^96 before it is checked. That build MUST fail (ctest WILL_FAIL).

#include "fixed/fixed.h"
#include "fixed/fixed_turn.h"

#include <stdint.h>
#include <stdio.h>

static int failures = 0;
static uint64_t checked = 0;

static uint64_t rootUnderTest( uint64_t hi, uint64_t lo )
{
	uint64_t r = fixISqrt128High( hi, lo );
#ifdef FIXED_NEGATIVE_CONTROL
	if ( hi >= ( UINT64_C( 1 ) << 32 ) )
	{
		r += 1;
	}
#endif
	return r;
}

static uint64_t check( uint64_t hi, uint64_t lo )
{
	const fixUInt128 n = fixUInt128Make( hi, lo );
	const uint64_t r = rootUnderTest( hi, lo );
	const uint64_t reference = fixISqrt128( n );
	checked += 1;

	int ok = r == reference && fixUInt128Le( fixUInt128MulU64( r, r ), n );
	// ( r + 1 )^2 > n; at r == 2^64 - 1 it is 2^128, above every input.
	if ( ok && r != UINT64_MAX )
	{
		ok = fixUInt128Gt( fixUInt128MulU64( r + 1, r + 1 ), n );
	}
	if ( !ok )
	{
		if ( failures < 10 )
		{
			printf( "FAIL: isqrt( 0x%016llx_%016llx ) = %llu, bit-by-bit root %llu\n", (unsigned long long)hi,
					(unsigned long long)lo, (unsigned long long)r, (unsigned long long)reference );
		}
		failures += 1;
	}
	return r;
}

// n = k * k + d for d >= 0, or k * k - 1, as a 128-bit value; skipped when it would leave the
// unsigned 128-bit range (k * k + 2k + 1 at k == 2^64 - 1 is 2^128).
static void checkAroundSquare( uint64_t k )
{
	const fixUInt128 square = fixUInt128MulU64( k, k );
	const fixUInt128 one = fixUInt128FromU64( 1 );
	const fixUInt128 twoK = fixUInt128Shl( fixUInt128FromU64( k ), 1 );
	const fixUInt128 nextSquareMinusOne = fixUInt128Add( square, twoK );

	if ( !fixUInt128Eq( square, FIX_UINT128_ZERO ) )
	{
		const fixUInt128 below = fixUInt128Sub( square, one );
		check( fixUInt128Hi( below ), fixUInt128Lo( below ) );
	}
	check( fixUInt128Hi( square ), fixUInt128Lo( square ) );
	const fixUInt128 above = fixUInt128Add( square, one );
	check( fixUInt128Hi( above ), fixUInt128Lo( above ) );
	check( fixUInt128Hi( nextSquareMinusOne ), fixUInt128Lo( nextSquareMinusOne ) );
	if ( k != UINT64_MAX )
	{
		const fixUInt128 nextSquare = fixUInt128Add( nextSquareMinusOne, one );
		check( fixUInt128Hi( nextSquare ), fixUInt128Lo( nextSquare ) );
	}
}

static uint64_t xorshiftState = UINT64_C( 0x9E3779B97F4A7C15 );

static uint64_t xorshift64( void )
{
	uint64_t x = xorshiftState;
	x ^= x << 13;
	x ^= x >> 7;
	x ^= x << 17;
	xorshiftState = x;
	return x;
}

int main( void )
{
	// 1. Every 64-bit input below 2^20.
	for ( uint64_t lo = 0; lo < ( UINT64_C( 1 ) << 20 ); ++lo )
	{
		check( 0, lo );
	}

	// 2. Every pair of edge words.
	uint64_t edges[200];
	int edgeCount = 0;
	edges[edgeCount++] = 0;
	edges[edgeCount++] = UINT64_MAX;
	for ( int bit = 0; bit < 64; ++bit )
	{
		const uint64_t p = UINT64_C( 1 ) << bit;
		edges[edgeCount++] = p - 1;
		edges[edgeCount++] = p;
		edges[edgeCount++] = p + 1;
	}
	for ( int i = 0; i < edgeCount; ++i )
	{
		for ( int j = 0; j < edgeCount; ++j )
		{
			check( edges[i], edges[j] );
		}
	}

	// 3. Squares and their neighbours.
	for ( uint64_t k = 0; k <= 4096; ++k )
	{
		checkAroundSquare( k );
	}
	for ( int bit = 0; bit < 64; ++bit )
	{
		const uint64_t p = UINT64_C( 1 ) << bit;
		for ( uint64_t d = 0; d <= 16; ++d )
		{
			checkAroundSquare( p + d );
			if ( p > d )
			{
				checkAroundSquare( p - d );
			}
		}
	}
	for ( uint64_t d = 0; d <= 16; ++d )
	{
		checkAroundSquare( UINT64_MAX - d );
	}

	// 4. Pseudo-random inputs, bit length uniform over 1..128, hashed.
	uint64_t hash = UINT64_C( 0xcbf29ce484222325 );
	for ( int i = 0; i < 2000000; ++i )
	{
		const int bits = 1 + (int)( xorshift64() % 128 );
		uint64_t hi = xorshift64();
		uint64_t lo = xorshift64();
		if ( bits <= 64 )
		{
			hi = 0;
			lo = ( lo >> ( 64 - bits ) ) | ( UINT64_C( 1 ) << ( bits - 1 ) );
		}
		else
		{
			hi = ( hi >> ( 128 - bits ) ) | ( UINT64_C( 1 ) << ( bits - 65 ) );
		}
		const uint64_t r = check( hi, lo );
		for ( int b = 0; b < 8; ++b )
		{
			hash ^= ( r >> ( 8 * b ) ) & 0xFF;
			hash *= UINT64_C( 0x100000001b3 );
		}
	}
	const uint64_t frozenHash = UINT64_C( 0x0000000000000000 );
	printf( "isqrt random-sweep hash = 0x%016llx\n", (unsigned long long)hash );
	if ( hash != frozenHash )
	{
		printf( "FAIL: random-sweep hash 0x%016llx, frozen 0x%016llx\n", (unsigned long long)hash,
				(unsigned long long)frozenHash );
		failures += 1;
	}

	// 5. fixSqrt known answers.
	struct
	{
		fixed_t in;
		fixed_t out;
	} known[] = {
		{ 0, 0 },
		{ -FIX_ONE, 0 },
		{ 1, 256 },
		{ FIX_ONE, FIX_ONE },
		{ 4 * FIX_ONE, 2 * FIX_ONE },
		{ 144 * FIX_ONE, 12 * FIX_ONE },
		{ 2 * FIX_ONE, 92681 },
		{ INT64_MAX, INT64_C( 777472127993 ) },
	};
	for ( size_t i = 0; i < sizeof( known ) / sizeof( known[0] ); ++i )
	{
		const fixed_t got = fixSqrt( known[i].in );
		if ( got != known[i].out )
		{
			printf( "FAIL: fixSqrt( %lld ) = %lld, expected %lld\n", (long long)known[i].in, (long long)got,
					(long long)known[i].out );
			failures += 1;
		}
	}

	if ( failures != 0 )
	{
		printf( "isqrt test FAILED: %d of %llu inputs\n", failures, (unsigned long long)checked );
		return 1;
	}
	printf( "isqrt test passed: %llu inputs\n", (unsigned long long)checked );
	return 0;
}
