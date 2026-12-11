// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// The differential sweep and timing for the integer square-root seed. NOT a CTest entry: it
// reads a clock in its bench mode, and its sweeps run longer than a unit test should.
//
// The reference is the earlier fixISqrt128High, which seeded its repair loops with a hardware
// double square root, kept here verbatim but for its name as the test-only oracle. Every mode
// compares it with the integer-only fixISqrt128High of include/fixed/fixed.h, bit for bit.
//
//   isqrt_sweep random <count> <seed>       inputs with a bit length uniform over 1..128
//   isqrt_sweep range <hi> <lo> <count>     count consecutive inputs from hi * 2^64 + lo
//   isqrt_sweep edges                       edge words, squares and their neighbours
//   isqrt_sweep fixsqrt <count> <seed>      fixSqrt over fixed_t, against the seeded root
//   isqrt_sweep bench <count> <seed>        ns per call, seeded against integer, per width
//
// Build (gcc or clang; -lm for the reference's libm fallback):
//   cc -O2 -DNDEBUG -ffp-contract=off -I include test/isqrt_sweep.c -lm -o isqrt_sweep
// Exit status: 0 when every input agrees, 1 at the first disagreement (printed), 2 for usage.

#include "fixed/fixed.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#if defined( _MSC_VER ) && !defined( __clang__ )
	#include <math.h>
	#define FIX_SQRT_SEED( x ) sqrt( x )
#else
	#define FIX_SQRT_SEED( x ) __builtin_sqrt( x )
#endif

// The earlier implementation, verbatim but for its name: a double seed repaired to the floor.
FIX_ALWAYS_INLINE uint64_t fixISqrt128HighSeeded( uint64_t hi, uint64_t lo )
{
	// Up to 104 input bits the double seed has at most a few raw units of
	// error and fits uint64_t. Repair against the full integer input, exactly
	// as in the 64-bit arm. Lifted vector/quaternion norms land in this range.
	if ( hi != 0 && hi < ( UINT64_C( 1 ) << 40 ) )
	{
		fixUInt128 n = fixUInt128Make( hi, lo );
		uint64_t r = (uint64_t)FIX_SQRT_SEED( (double)hi * 18446744073709551616.0 + (double)lo );
		while ( fixUInt128Gt( fixUInt128MulU64( r, r ), n ) ) { --r; }
		while ( fixUInt128Le( fixUInt128MulU64( r + 1, r + 1 ), n ) ) { ++r; }
		return r;
	}

	if ( hi == 0 )
	{
		// Common case: 64 bit input. Seed with the hardware double sqrt (an exact,
		// correctly rounded IEEE operation) and repair to the exact integer floor.
		// The result is exact on every platform, so determinism is preserved.
		if ( lo == 0 )
		{
			return 0;
		}

		uint64_t r = (uint64_t)FIX_SQRT_SEED( (double)lo );
		if ( r > 0xFFFFFFFFu )
		{
			r = 0xFFFFFFFFu;
		}
		// r <= UINT32_MAX, so its square fits uint64_t. After the downward
		// repair, lo-r*r is nonnegative. The next square is <= lo exactly
		// when that remainder exceeds 2*r; this avoids forming (r+1)^2,
		// which would overflow at r == UINT32_MAX. At that endpoint the
		// remainder is at most 2*r, so the upward repair cannot overflow r.
		while ( r * r > lo )
		{
			r -= 1;
		}
		while ( lo - r * r > 2 * r )
		{
			r += 1;
		}
		return r;
	}

	// Rare 128 bit case: restoring shift-subtract square root
	fixUInt128 n = fixUInt128Make( hi, lo );
	fixUInt128 x = n;
	fixUInt128 c = FIX_UINT128_ZERO;
	fixUInt128 d = fixUInt128Shl( fixUInt128FromU64( 1 ), 126 );
	while ( fixUInt128Gt( d, n ) )
	{
		d = fixUInt128Shr( d, 2 );
	}

	while ( !fixUInt128Eq( d, FIX_UINT128_ZERO ) )
	{
		fixUInt128 cd = fixUInt128Add( c, d );
		if ( fixUInt128Ge( x, cd ) )
		{
			x = fixUInt128Sub( x, cd );
			c = fixUInt128Add( fixUInt128Shr( c, 1 ), d );
		}
		else
		{
			c = fixUInt128Shr( c, 1 );
		}
		d = fixUInt128Shr( d, 2 );
	}

	return fixUInt128Lo( c );
}


static uint64_t xorshiftState;

static uint64_t xorshift64( void )
{
	uint64_t x = xorshiftState;
	x ^= x << 13;
	x ^= x >> 7;
	x ^= x << 17;
	xorshiftState = x;
	return x;
}

// An input with a bit length uniform over 1..128, its top bit set.
static void randomInput( uint64_t* hi, uint64_t* lo )
{
	const int bits = 1 + (int)( xorshift64() % 128 );
	uint64_t h = xorshift64();
	uint64_t l = xorshift64();
	if ( bits <= 64 )
	{
		h = 0;
		l = ( l >> ( 64 - bits ) ) | ( UINT64_C( 1 ) << ( bits - 1 ) );
	}
	else
	{
		h = ( h >> ( 128 - bits ) ) | ( UINT64_C( 1 ) << ( bits - 65 ) );
	}
	*hi = h;
	*lo = l;
}

// The seeded implementation's three branches: 64-bit input, up to 104 bits, wider.
static uint64_t branchCount[3];
static uint64_t checkedCount;

static int branchOf( uint64_t hi )
{
	return hi == 0 ? 0 : ( hi < ( UINT64_C( 1 ) << 40 ) ? 1 : 2 );
}

static int check( uint64_t hi, uint64_t lo )
{
	const uint64_t seeded = fixISqrt128HighSeeded( hi, lo );
	const uint64_t integer = fixISqrt128High( hi, lo );
	branchCount[branchOf( hi )] += 1;
	checkedCount += 1;
	if ( seeded != integer )
	{
		printf( "MISMATCH: n = 0x%016llx_%016llx seeded %llu integer %llu\n", (unsigned long long)hi,
				(unsigned long long)lo, (unsigned long long)seeded, (unsigned long long)integer );
		return 1;
	}
	return 0;
}

static int checkAroundSquare( uint64_t k )
{
	const fixUInt128 square = fixUInt128MulU64( k, k );
	const fixUInt128 one = fixUInt128FromU64( 1 );
	const fixUInt128 twoK = fixUInt128Shl( fixUInt128FromU64( k ), 1 );
	const fixUInt128 top = fixUInt128Add( square, twoK );
	int bad = 0;
	if ( !fixUInt128Eq( square, FIX_UINT128_ZERO ) )
	{
		const fixUInt128 below = fixUInt128Sub( square, one );
		bad |= check( fixUInt128Hi( below ), fixUInt128Lo( below ) );
	}
	const fixUInt128 above = fixUInt128Add( square, one );
	bad |= check( fixUInt128Hi( square ), fixUInt128Lo( square ) );
	bad |= check( fixUInt128Hi( above ), fixUInt128Lo( above ) );
	bad |= check( fixUInt128Hi( top ), fixUInt128Lo( top ) );
	if ( k != UINT64_MAX )
	{
		const fixUInt128 next = fixUInt128Add( top, one );
		bad |= check( fixUInt128Hi( next ), fixUInt128Lo( next ) );
	}
	return bad;
}

static int sweepEdges( void )
{
	uint64_t edges[400];
	int count = 0;
	edges[count++] = 0;
	edges[count++] = UINT64_MAX;
	for ( int bit = 0; bit < 64; ++bit )
	{
		const uint64_t p = UINT64_C( 1 ) << bit;
		edges[count++] = p - 1;
		edges[count++] = p;
		edges[count++] = p + 1;
		edges[count++] = UINT64_MAX - p;
		edges[count++] = p | ( p >> 1 );
		edges[count++] = p + ( p >> 1 ) + 1;
	}
	for ( int i = 0; i < count; ++i )
	{
		for ( int j = 0; j < count; ++j )
		{
			if ( check( edges[i], edges[j] ) )
			{
				return 1;
			}
		}
	}
	for ( uint64_t k = 0; k <= ( UINT64_C( 1 ) << 20 ); ++k )
	{
		if ( checkAroundSquare( k ) )
		{
			return 1;
		}
	}
	for ( int bit = 0; bit < 64; ++bit )
	{
		const uint64_t p = UINT64_C( 1 ) << bit;
		for ( uint64_t d = 0; d <= 1024; ++d )
		{
			if ( checkAroundSquare( p + d ) || ( p > d && checkAroundSquare( p - d ) ) )
			{
				return 1;
			}
		}
	}
	for ( uint64_t d = 0; d <= 1024; ++d )
	{
		if ( checkAroundSquare( UINT64_MAX - d ) || checkAroundSquare( ( UINT64_C( 1 ) << 52 ) * 3 - d ) )
		{
			return 1;
		}
	}
	return 0;
}

static double nowSeconds( void )
{
	struct timespec ts;
	timespec_get( &ts, TIME_UTC );
	return (double)ts.tv_sec + (double)ts.tv_nsec * 1e-9;
}

// Five alternating trials per width class; median ns per call; checksums must agree.
static int bench( uint64_t count, uint64_t seed )
{
	static const char* names[4] = { "64-bit input", "65..104 bits", "105..128 bits", "fixSqrt (fixed_t)" };
	uint64_t* his = (uint64_t*)malloc( (size_t)count * sizeof( uint64_t ) );
	uint64_t* los = (uint64_t*)malloc( (size_t)count * sizeof( uint64_t ) );
	if ( his == NULL || los == NULL )
	{
		return 2;
	}
	for ( int cls = 0; cls < 4; ++cls )
	{
		xorshiftState = seed;
		uint64_t made = 0;
		while ( made < count )
		{
			uint64_t hi;
			uint64_t lo;
			randomInput( &hi, &lo );
			if ( cls == 3 )
			{
				// fixSqrt's inputs: a positive fixed_t of magnitude up to 2^40 units, lifted by 16 bits.
				const uint64_t a = ( lo >> ( xorshift64() % 64 ) ) & ( ( UINT64_C( 1 ) << 56 ) - 1 );
				hi = a >> 48;
				lo = a << 16;
			}
			else if ( branchOf( hi ) != cls )
			{
				continue;
			}
			his[made] = hi;
			los[made] = lo;
			made += 1;
		}
		double seededNs[5];
		double integerNs[5];
		uint64_t seededSum = 0;
		uint64_t integerSum = 0;
		for ( int trial = 0; trial < 5; ++trial )
		{
			uint64_t sum = 0;
			double start = nowSeconds();
			for ( uint64_t i = 0; i < count; ++i )
			{
				sum += fixISqrt128HighSeeded( his[i], los[i] );
			}
			seededNs[trial] = ( nowSeconds() - start ) * 1e9 / (double)count;
			seededSum = sum;
			sum = 0;
			start = nowSeconds();
			for ( uint64_t i = 0; i < count; ++i )
			{
				sum += fixISqrt128High( his[i], los[i] );
			}
			integerNs[trial] = ( nowSeconds() - start ) * 1e9 / (double)count;
			integerSum = sum;
		}
		for ( int i = 0; i < 5; ++i )
		{
			for ( int j = i + 1; j < 5; ++j )
			{
				if ( seededNs[j] < seededNs[i] ) { double t = seededNs[i]; seededNs[i] = seededNs[j]; seededNs[j] = t; }
				if ( integerNs[j] < integerNs[i] ) { double t = integerNs[i]; integerNs[i] = integerNs[j]; integerNs[j] = t; }
			}
		}
		printf( "%-18s seeded %7.3f ns (%.3f..%.3f)  integer %7.3f ns (%.3f..%.3f)  checksum %s 0x%016llx\n",
				names[cls], seededNs[2], seededNs[0], seededNs[4], integerNs[2], integerNs[0], integerNs[4],
				seededSum == integerSum ? "equal" : "DIFFER", (unsigned long long)integerSum );
		if ( seededSum != integerSum )
		{
			return 1;
		}
	}
	free( his );
	free( los );
	return 0;
}

int main( int argc, char** argv )
{
	if ( argc < 2 )
	{
		printf( "usage: isqrt_sweep random|range|edges|fixsqrt|bench ...\n" );
		return 2;
	}
	int bad = 0;
	if ( strcmp( argv[1], "random" ) == 0 && argc == 4 )
	{
		const uint64_t count = strtoull( argv[2], NULL, 0 );
		xorshiftState = strtoull( argv[3], NULL, 0 );
		for ( uint64_t i = 0; i < count && !bad; ++i )
		{
			uint64_t hi;
			uint64_t lo;
			randomInput( &hi, &lo );
			bad = check( hi, lo );
		}
	}
	else if ( strcmp( argv[1], "range" ) == 0 && argc == 5 )
	{
		uint64_t hi = strtoull( argv[2], NULL, 0 );
		uint64_t lo = strtoull( argv[3], NULL, 0 );
		const uint64_t count = strtoull( argv[4], NULL, 0 );
		for ( uint64_t i = 0; i < count && !bad; ++i )
		{
			bad = check( hi, lo );
			lo += 1;
			if ( lo == 0 )
			{
				hi += 1;
			}
		}
	}
	else if ( strcmp( argv[1], "edges" ) == 0 && argc == 2 )
	{
		bad = sweepEdges();
	}
	else if ( strcmp( argv[1], "fixsqrt" ) == 0 && argc == 4 )
	{
		const uint64_t count = strtoull( argv[2], NULL, 0 );
		xorshiftState = strtoull( argv[3], NULL, 0 );
		for ( uint64_t i = 0; i < count && !bad; ++i )
		{
			const fixed_t a = (fixed_t)( xorshift64() >> ( 1 + xorshift64() % 63 ) );
			const fixed_t integer = fixSqrt( a );
			const fixed_t seeded = a <= 0 ? 0
										  : (fixed_t)fixISqrt128HighSeeded( (uint64_t)a >> ( 64 - FIX_FRACTION_BITS ),
																			(uint64_t)a << FIX_FRACTION_BITS );
			checkedCount += 1;
			if ( integer != seeded )
			{
				printf( "MISMATCH: fixSqrt( %lld ) seeded %lld integer %lld\n", (long long)a, (long long)seeded,
						(long long)integer );
				bad = 1;
			}
		}
		const fixed_t extremes[] = { 1, 2, FIX_ONE, INT64_MAX, INT64_MAX - 1, ( (fixed_t)1 << 47 ) - 1 };
		for ( size_t i = 0; i < sizeof( extremes ) / sizeof( extremes[0] ) && !bad; ++i )
		{
			const uint64_t a = (uint64_t)extremes[i];
			bad = check( a >> ( 64 - FIX_FRACTION_BITS ), a << FIX_FRACTION_BITS );
		}
	}
	else if ( strcmp( argv[1], "bench" ) == 0 && argc == 4 )
	{
		return bench( strtoull( argv[2], NULL, 0 ), strtoull( argv[3], NULL, 0 ) );
	}
	else
	{
		printf( "usage: isqrt_sweep random|range|edges|fixsqrt|bench ...\n" );
		return 2;
	}
	printf( "%s: %llu inputs, %s (64-bit %llu, 65..104-bit %llu, wider %llu)\n", argv[1],
			(unsigned long long)checkedCount, bad ? "MISMATCH" : "all bit-identical",
			(unsigned long long)branchCount[0], (unsigned long long)branchCount[1],
			(unsigned long long)branchCount[2] );
	return bad;
}
