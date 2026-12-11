// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// fixed_turn.h: turns, Q2.62 sine and cosine, the radian conversions and the integer square
// roots, against an offline oracle and against Patrick Doane's code they came from.
//
// 1. The reference table (test/turn_reference.h, written by test/turn_reference.py in 300-bit
//    integers): every Q2.62 cosine and sine within FIX_TURN_TEST_BOUND_62 unit of the correctly rounded truth,
//    the Q32 and Q16 results within half a unit plus that, the radian conversions within a unit.
//    The table holds every octant boundary of the turn with offsets -8..8, +-2^20 and +-2^40.
// 2. Quadrant boundaries, exhaustively near each: the quarter-turn identities hold bit for bit,
//    and a step of 2^-64 turn moves a result by no more than the slope and the bounds allow.
// 3. Square roots: exact floors, over edges and a pseudo-random sweep, 64 and 128 bits.
// 4. Patrick's originals, transcribed below: his integer square root and Q32 square root agree
//    bit for bit; his Q32 sine and cosine (series to x^13) differ from fixTurnCosSin32 by at most
//    one unit, and on the reference rows the new one is never further from the truth.
// 5. A pinned FNV hash of a sweep of every function, the cross-platform check: the same on every
//    CI arm, native and emulated 128-bit.
//
// Negative control: built a second time with -DFIXED_NEGATIVE_CONTROL, which adds 3 units to
// every Q2.62 sine before it is checked and hashed. That build MUST fail (ctest WILL_FAIL).

#include "fixed/fixed_turn.h"

#include <stdint.h>
#include <stdio.h>

// distance from the correctly rounded value (the table holds the oracle rounded to 2^-62)
#define FIX_TURN_TEST_BOUND_62 1

static int fails = 0;
#define CHECK( cond, ... )                                                                                                     \
	do                                                                                                                         \
	{                                                                                                                          \
		if ( !( cond ) )                                                                                                       \
		{                                                                                                                      \
			printf( "FAIL %s:%d: ", __FILE__, __LINE__ );                                                                      \
			printf( __VA_ARGS__ );                                                                                             \
			printf( "\n" );                                                                                                    \
			fails++;                                                                                                           \
		}                                                                                                                      \
	} while ( 0 )

static fixCosSin62 cosSin62( fixTurn turn )
{
	fixCosSin62 cs = fixTurnCosSin62( turn );
#ifdef FIXED_NEGATIVE_CONTROL
	cs.sine += 3; // deliberate error: the table, the identities and the hash must catch it
#endif
	return cs;
}

static uint64_t distance( int64_t a, int64_t b )
{
	return a >= b ? (uint64_t)a - (uint64_t)b : (uint64_t)b - (uint64_t)a;
}

static uint64_t fnv = 0xcbf29ce484222325ULL;
static void mix( uint64_t v )
{
	for ( int i = 0; i < 8; i++ )
	{
		fnv ^= ( v >> ( 8 * i ) ) & 0xff;
		fnv *= 0x100000001b3ULL;
	}
}

static uint64_t splitmix( uint64_t* state )
{
	uint64_t z = ( *state += 0x9E3779B97F4A7C15ULL );
	z = ( z ^ ( z >> 30 ) ) * 0xBF58476D1CE4E5B9ULL;
	z = ( z ^ ( z >> 27 ) ) * 0x94D049BB133111EBULL;
	return z ^ ( z >> 31 );
}

// ---------------------------------------------------------------------------------------------
// Patrick Doane's original implementation, transcribed into C with fixed's 128-bit vocabulary,
// unchanged in arithmetic.
// ---------------------------------------------------------------------------------------------

static int64_t patrickMulShift( int64_t a, int64_t b, int shift )
{
	const fixInt128 p = fixInt128Add( fixInt128MulI64( a, b ), fixInt128FromI64( (int64_t)1 << ( shift - 1 ) ) );
	return fixInt128ToI64( fixInt128Shr( p, shift ) );
}

static fixCosSin32 patrickSinCosTurn( uint64_t turn )
{
	const int64_t PiHalfQ62 = INT64_C( 7244019458077122842 );
	const uint64_t shifted = turn + ( 1ULL << 61 );
	const int quadrant = (int)( shifted >> 62 );
	const int64_t rest = (int64_t)( shifted & ( ( 1ULL << 62 ) - 1 ) ) - ( 1LL << 61 );
	const int64_t x = patrickMulShift( rest, PiHalfQ62, 62 );
	const int64_t x2 = patrickMulShift( x, x, 62 );
	const int64_t one = 1LL << 62;
	int64_t s = one;
	int64_t c = one;
	static const int64_t SinDivisors[6] = { 156, 110, 72, 42, 20, 6 };
	static const int64_t CosDivisors[7] = { 182, 132, 90, 56, 30, 12, 2 };
	for ( int k = 0; k < 6; k++ )
		s = one - patrickMulShift( x2, s, 62 ) / SinDivisors[k];
	for ( int k = 0; k < 7; k++ )
		c = one - patrickMulShift( x2, c, 62 ) / CosDivisors[k];
	s = patrickMulShift( x, s, 62 );
	const int64_t sq = ( s + ( 1LL << 29 ) ) >> 30;
	const int64_t cq = ( c + ( 1LL << 29 ) ) >> 30;
	fixCosSin32 r;
	switch ( quadrant )
	{
		case 0: r.cosine = cq; r.sine = sq; break;
		case 1: r.cosine = -sq; r.sine = cq; break;
		case 2: r.cosine = -cq; r.sine = -sq; break;
		default: r.cosine = sq; r.sine = -cq; break;
	}
	return r;
}

static uint64_t patrickISqrt( uint64_t v )
{
	uint64_t result = 0;
	uint64_t bit = 1ULL << 62;
	while ( bit > v )
		bit >>= 2;
	while ( bit )
	{
		if ( v >= result + bit )
		{
			v -= result + bit;
			result = ( result >> 1 ) + bit;
		}
		else
			result >>= 1;
		bit >>= 2;
	}
	return result;
}

static int64_t patrickSqrtQ32( int64_t v )
{
	const int64_t OneQ32 = 1LL << 32;
	if ( v <= 0 )
		return 0;
	if ( v >= OneQ32 )
		return OneQ32;
	return (int64_t)patrickISqrt( (uint64_t)v << 32 );
}

static uint64_t patrickTurnFraction( uint64_t num, uint64_t den )
{
	const uint64_t q = UINT64_MAX / den;
	const uint64_t r = UINT64_MAX % den + 1;
	return num * q + ( num * r ) / den;
}

// ---------------------------------------------------------------------------------------------

typedef struct TurnRow
{
	uint64_t turn;
	int64_t cosine, sine, radians32, radians16;
} TurnRow;

typedef struct RadiansRow
{
	int64_t radians;
	uint64_t turn;
} RadiansRow;

#define TURN_ROW( t, c, s, r32, r16 ) { t, c, s, r32, r16 },
#define RADIANS32_ROW( r, t )
#define RADIANS16_ROW( r, t )
static const TurnRow turnRows[] = {
#include "turn_reference.h"
};
#undef TURN_ROW
#undef RADIANS32_ROW
#undef RADIANS16_ROW

#define TURN_ROW( t, c, s, r32, r16 )
#define RADIANS32_ROW( r, t ) { r, t },
#define RADIANS16_ROW( r, t )
static const RadiansRow radians32Rows[] = {
#include "turn_reference.h"
};
#undef RADIANS32_ROW
#undef RADIANS16_ROW

#define RADIANS32_ROW( r, t )
#define RADIANS16_ROW( r, t ) { r, t },
static const RadiansRow radians16Rows[] = {
#include "turn_reference.h"
};
#undef TURN_ROW
#undef RADIANS32_ROW
#undef RADIANS16_ROW

#define COUNT( a ) ( (int)( sizeof( a ) / sizeof( ( a )[0] ) ) )

static void testReferenceTable( void )
{
	uint64_t worst62 = 0, worst32 = 0, worst16 = 0, worstRadians = 0;
	int patrickDiffers = 0;
	for ( int i = 0; i < COUNT( turnRows ); i++ )
	{
		const TurnRow* row = &turnRows[i];
		const fixCosSin62 cs = cosSin62( row->turn );
		const uint64_t ec = distance( cs.cosine, row->cosine );
		const uint64_t es = distance( cs.sine, row->sine );
		CHECK( ec <= FIX_TURN_TEST_BOUND_62 && es <= FIX_TURN_TEST_BOUND_62, "turn 0x%016llx: cosine off %llu, sine off %llu units of 2^-62",
			   (unsigned long long)row->turn, (unsigned long long)ec, (unsigned long long)es );
		worst62 = ec > worst62 ? ec : worst62;
		worst62 = es > worst62 ? es : worst62;

		// Q32 and Q16: half a unit of their own format, plus the Q62 bound, measured in 2^-62
		const fixCosSin32 cs32 = fixTurnCosSin32( row->turn );
		const uint64_t e32 = distance( cs32.cosine * ( (int64_t)1 << 30 ), row->cosine ) > distance( cs32.sine * ( (int64_t)1 << 30 ), row->sine )
								 ? distance( cs32.cosine * ( (int64_t)1 << 30 ), row->cosine )
								 : distance( cs32.sine * ( (int64_t)1 << 30 ), row->sine );
		CHECK( e32 <= ( (uint64_t)1 << 29 ) + FIX_TURN_TEST_BOUND_62, "turn 0x%016llx: Q32 off by %llu units of 2^-62", (unsigned long long)row->turn,
			   (unsigned long long)e32 );
		worst32 = e32 > worst32 ? e32 : worst32;

		const fixCosSin cs16 = fixTurnCosSin( row->turn );
		const uint64_t e16c = distance( cs16.cosine * ( (int64_t)1 << 46 ), row->cosine );
		const uint64_t e16s = distance( cs16.sine * ( (int64_t)1 << 46 ), row->sine );
		const uint64_t e16 = e16c > e16s ? e16c : e16s;
		CHECK( e16 <= ( (uint64_t)1 << 45 ) + FIX_TURN_TEST_BOUND_62, "turn 0x%016llx: Q16 off by %llu units of 2^-62", (unsigned long long)row->turn,
			   (unsigned long long)e16 );
		worst16 = e16 > worst16 ? e16 : worst16;

		// Patrick's Q32 result is never closer to the truth than this one
		const fixCosSin32 p = patrickSinCosTurn( row->turn );
		if ( p.cosine != cs32.cosine || p.sine != cs32.sine )
		{
			patrickDiffers++;
		}
		CHECK( distance( p.cosine * ( (int64_t)1 << 30 ), row->cosine ) >= distance( cs32.cosine * ( (int64_t)1 << 30 ), row->cosine ) &&
				   distance( p.sine * ( (int64_t)1 << 30 ), row->sine ) >= distance( cs32.sine * ( (int64_t)1 << 30 ), row->sine ),
			   "turn 0x%016llx: Patrick's Q32 is closer to the truth", (unsigned long long)row->turn );

		const uint64_t er32 = distance( fixTurnToRadians32( row->turn ), row->radians32 );
		const uint64_t er16 = distance( fixTurnToRadians( row->turn ), row->radians16 );
		CHECK( er32 <= 1 && er16 <= 1, "turn 0x%016llx: radians off by %llu (Q32), %llu (Q16)", (unsigned long long)row->turn, (unsigned long long)er32,
			   (unsigned long long)er16 );
		worstRadians = er32 > worstRadians ? er32 : worstRadians;
		worstRadians = er16 > worstRadians ? er16 : worstRadians;
	}
	for ( int i = 0; i < COUNT( radians32Rows ); i++ )
	{
		const uint64_t e = distance( (int64_t)( fixTurnFromRadians32( radians32Rows[i].radians ) - radians32Rows[i].turn ), 0 );
		CHECK( e <= 1, "radians Q32 %lld: turn off by %llu", (long long)radians32Rows[i].radians, (unsigned long long)e );
		worstRadians = e > worstRadians ? e : worstRadians;
	}
	for ( int i = 0; i < COUNT( radians16Rows ); i++ )
	{
		const uint64_t e = distance( (int64_t)( fixTurnFromRadians( radians16Rows[i].radians ) - radians16Rows[i].turn ), 0 );
		CHECK( e <= 1, "radians Q16 %lld: turn off by %llu", (long long)radians16Rows[i].radians, (unsigned long long)e );
		worstRadians = e > worstRadians ? e : worstRadians;
	}
	printf( "reference: %d turns, %d + %d radians; worst Q62 %llu units, Q32 %llu and Q16 %llu (in 2^-62), radians %llu; Patrick's Q32 differs on %d rows\n",
			COUNT( turnRows ), COUNT( radians32Rows ), COUNT( radians16Rows ), (unsigned long long)worst62, (unsigned long long)worst32,
			(unsigned long long)worst16, (unsigned long long)worstRadians, patrickDiffers );
}

static void testQuadrantBoundaries( void )
{
	// exact at the cardinal points
	const fixCosSin62 c0 = cosSin62( 0 ), c1 = cosSin62( FIX_TURN_QUARTER ), c2 = cosSin62( FIX_TURN_HALF ), c3 = cosSin62( FIX_TURN_THREE_QUARTERS );
	CHECK( c0.cosine == FIX_Q62_ONE && c0.sine == 0, "turn 0" );
	CHECK( c1.cosine == 0 && c1.sine == FIX_Q62_ONE, "quarter turn" );
	CHECK( c2.cosine == -FIX_Q62_ONE && c2.sine == 0, "half turn" );
	CHECK( c3.cosine == 0 && c3.sine == -FIX_Q62_ONE, "three quarter turn" );

	// near every octant boundary: the quarter-turn identities bit for bit, and a step of 2^-64 of
	// a turn moves cosine and sine by at most the slope (2 pi 2^-64 turn = pi/2 units of 2^-62)
	// plus the error on each side
	const uint64_t step = 2 + 2 * FIX_TURN_TEST_BOUND_62;
	int checked = 0;
	for ( uint64_t k = 0; k < 8; k++ )
	{
		const fixTurn boundary = k << 61;
		for ( int64_t d = -4096; d <= 4096; d++ )
		{
			const fixTurn t = boundary + (uint64_t)d;
			const fixCosSin62 a = cosSin62( t );
			const fixCosSin62 b = cosSin62( t + 1 );
			const fixCosSin62 q = fixTurnCosSin62( t + FIX_TURN_QUARTER );
			const fixCosSin62 h = fixTurnCosSin62( t + FIX_TURN_HALF );
			const fixCosSin62 tq = fixTurnCosSin62( t + FIX_TURN_THREE_QUARTERS );
			const fixCosSin62 raw = fixTurnCosSin62( t );
			CHECK( q.cosine == -raw.sine && q.sine == raw.cosine, "t + quarter at 0x%016llx", (unsigned long long)t );
			CHECK( h.cosine == -raw.cosine && h.sine == -raw.sine, "t + half at 0x%016llx", (unsigned long long)t );
			CHECK( tq.cosine == raw.sine && tq.sine == -raw.cosine, "t + three quarters at 0x%016llx", (unsigned long long)t );
			CHECK( distance( a.cosine, b.cosine ) <= step && distance( a.sine, b.sine ) <= step, "step at 0x%016llx: %llu, %llu", (unsigned long long)t,
				   (unsigned long long)distance( a.cosine, b.cosine ), (unsigned long long)distance( a.sine, b.sine ) );
			CHECK( a.cosine >= -FIX_Q62_ONE && a.cosine <= FIX_Q62_ONE && a.sine >= -FIX_Q62_ONE && a.sine <= FIX_Q62_ONE, "range at 0x%016llx",
				   (unsigned long long)t );
			checked++;
		}
	}
	printf( "quadrant boundaries: %d turns about the 8 octant boundaries\n", checked );
}

static void testSquareRoots( void )
{
	// 64-bit: edges, every square and its neighbours at powers of two, then a sweep
	static const uint64_t edges[] = { 0, 1, 2, 3, 4, 5, 8, 9, 15, 16, 17, UINT64_MAX, UINT64_MAX - 1, 0xFFFFFFFE00000001ULL, 0xFFFFFFFE00000000ULL,
									  0xFFFFFFFE00000002ULL, 1ULL << 62, ( 1ULL << 62 ) - 1, 1ULL << 63 };
	for ( int i = 0; i < COUNT( edges ); i++ )
	{
		const uint64_t v = edges[i];
		const uint64_t r = fixISqrt64( v );
		const fixUInt128 r2 = fixUInt128MulU64( r, r );
		const fixUInt128 next = fixUInt128MulU64( r + 1, r + 1 );
		CHECK( fixUInt128Le( r2, fixUInt128FromU64( v ) ) && fixUInt128Gt( next, fixUInt128FromU64( v ) ), "isqrt64( %llu ) = %llu", (unsigned long long)v,
			   (unsigned long long)r );
		CHECK( r == patrickISqrt( v ), "isqrt64( %llu ) differs from Patrick's", (unsigned long long)v );
	}
	uint64_t state = 4;
	for ( int i = 0; i < 200000; i++ )
	{
		const uint64_t v = splitmix( &state ) >> ( i % 64 );
		const uint64_t r = fixISqrt64( v );
		CHECK( fixUInt128Le( fixUInt128MulU64( r, r ), fixUInt128FromU64( v ) ) && fixUInt128Gt( fixUInt128MulU64( r + 1, r + 1 ), fixUInt128FromU64( v ) ),
			   "isqrt64( %llu )", (unsigned long long)v );
		CHECK( r == patrickISqrt( v ), "isqrt64( %llu ) differs from Patrick's", (unsigned long long)v );
	}

	// 128-bit: r^2 <= v < (r + 1)^2, with (r + 1)^2 = r^2 + 2r + 1 kept from overflowing
	for ( int i = 0; i < 200000; i++ )
	{
		const uint64_t hi = splitmix( &state ) >> ( i % 64 );
		const uint64_t lo = splitmix( &state );
		const fixUInt128 v = fixUInt128Make( hi, lo );
		const uint64_t r = fixISqrt128( v );
		const fixUInt128 r2 = fixUInt128MulU64( r, r );
		const fixUInt128 gap = fixUInt128Sub( v, r2 );
		CHECK( fixUInt128Le( r2, v ) && fixUInt128Le( gap, fixUInt128Shl( fixUInt128FromU64( r ), 1 ) ),
			   "isqrt128( 0x%016llx%016llx ) = %llu", (unsigned long long)hi, (unsigned long long)lo, (unsigned long long)r );
	}
	CHECK( fixISqrt128( fixUInt128Make( UINT64_MAX, UINT64_MAX ) ) == UINT64_MAX, "isqrt128 of the top" );
	CHECK( fixISqrt128( fixUInt128Make( 1, 0 ) ) == ( 1ULL << 32 ), "isqrt128 of 2^64" );
	CHECK( fixISqrt128( fixUInt128Make( 0xFFFFFFFFFFFFFFFEULL, 1 ) ) == UINT64_MAX, "isqrt128 of (2^64 - 1)^2" );
	CHECK( fixISqrt128( fixUInt128Make( 0xFFFFFFFFFFFFFFFEULL, 0 ) ) == UINT64_MAX - 1, "isqrt128 of (2^64 - 1)^2 - 1" );

	// Q32 agrees with Patrick's on [0, 1], and Q62 is the floor of the true root
	for ( int64_t v = -3; v <= ( (int64_t)1 << 32 ) + 3; v += ( v < 70000 || v > ( (int64_t)1 << 32 ) - 70000 ) ? 1 : 65521 )
	{
		if ( v <= ( (int64_t)1 << 32 ) )
		{
			CHECK( fixSqrtQ32( v ) == patrickSqrtQ32( v ), "sqrtQ32( %lld ) differs from Patrick's", (long long)v );
		}
	}
	CHECK( fixSqrtQ32( (int64_t)4 << 32 ) == ( (int64_t)2 << 32 ), "sqrtQ32( 4 )" );
	CHECK( fixSqrtQ62( FIX_Q62_ONE ) == FIX_Q62_ONE, "sqrtQ62( 1 )" );
	CHECK( fixSqrtQ62( FIX_Q62_ONE / 4 ) == FIX_Q62_ONE / 2, "sqrtQ62( 1/4 )" );
	CHECK( fixSqrtQ62( 0 ) == 0 && fixSqrtQ62( -5 ) == 0 && fixSqrtQ32( -5 ) == 0, "square roots of zero and below" );
	CHECK( fixSqrtQ62( INT64_MAX ) == INT64_C( 6521908912666391105 ), "sqrtQ62 of the top: %lld", (long long)fixSqrtQ62( INT64_MAX ) );
	printf( "square roots: exact floors over edges and 400000 samples; Q32 and the 64-bit root agree with Patrick's\n" );
}

static void testTurnArithmetic( void )
{
	uint64_t state = 5;
	// fractions: exact, and Patrick's where his fits (den below 2^32)
	for ( int i = 0; i < 100000; i++ )
	{
		uint64_t den = splitmix( &state ) >> ( i % 63 );
		if ( den == 0 )
		{
			den = 1;
		}
		const uint64_t num = splitmix( &state ) % den;
		const fixTurn f = fixTurnFraction( num, den );
		// num * 2^64 - f * den is in [0, den)
		const fixUInt128 exact = fixUInt128Make( num, 0 );
		const fixUInt128 back = fixUInt128MulU64( f, den );
		CHECK( fixUInt128Le( back, exact ) && fixUInt128Lt( fixUInt128Sub( exact, back ), fixUInt128FromU64( den ) ), "fraction %llu / %llu",
			   (unsigned long long)num, (unsigned long long)den );
		if ( den < ( 1ULL << 32 ) )
		{
			CHECK( f == patrickTurnFraction( num, den ), "fraction %llu / %llu differs from Patrick's", (unsigned long long)num, (unsigned long long)den );
		}
	}
	CHECK( fixTurnFraction( 1, 4 ) == FIX_TURN_QUARTER && fixTurnFraction( 1, 2 ) == FIX_TURN_HALF && fixTurnFraction( 3, 4 ) == FIX_TURN_THREE_QUARTERS,
		   "quarters" );
	CHECK( fixTurnFraction( 0, 7 ) == 0 && fixTurnFraction( 1, 3 ) == 0x5555555555555555ULL, "thirds" );
	// total: num reduces modulo den, and a zero den gives zero (no trap, no assert)
	CHECK( fixTurnFraction( 1, 1 ) == 0 && fixTurnFraction( 5, 3 ) == fixTurnFraction( 2, 3 ) && fixTurnFraction( 7, 4 ) == FIX_TURN_THREE_QUARTERS,
		   "num at or past den reduces modulo den" );
	CHECK( fixTurnFraction( UINT64_MAX, 2 ) == FIX_TURN_HALF && fixTurnFraction( UINT64_MAX, UINT64_MAX ) == 0, "the largest num" );
	CHECK( fixTurnFraction( 1, 0 ) == 0 && fixTurnFraction( 0, 0 ) == 0 && fixTurnFraction( UINT64_MAX, 0 ) == 0, "a zero den gives zero" );

	// advance: against the same product taken the other way, the rate read as signed and the
	// 2^64 put back
	for ( int i = 0; i < 100000; i++ )
	{
		const fixTurn rate = splitmix( &state );
		const fixTime t = (fixTime)splitmix( &state ) >> ( i % 64 );
		const uint64_t other = (uint64_t)fixMulShiftFloor( (int64_t)rate, t, 32 ) + ( ( rate >> 63 ) ? (uint64_t)t << 32 : 0 );
		CHECK( fixTurnAdvance( rate, t ) == other, "advance %llu over %lld", (unsigned long long)rate, (long long)t );
	}
	CHECK( fixTurnAdvance( FIX_TURN_QUARTER, FIX_TIME_ONE ) == FIX_TURN_QUARTER, "a quarter turn a second for a second" );
	CHECK( fixTurnAdvance( FIX_TURN_QUARTER, 4 * FIX_TIME_ONE ) == 0, "a quarter turn a second for four seconds" );
	CHECK( fixTurnAdvance( FIX_TURN_QUARTER, -FIX_TIME_ONE ) == FIX_TURN_THREE_QUARTERS, "a second back" );
	CHECK( fixTurnAdvance( 1, 1 ) == 0 && fixTurnAdvance( 1, -1 ) == UINT64_MAX, "floored, either side of zero" );

	// rounding of the multiply-shifts
	CHECK( fixMulShiftRound( 3, 1, 1 ) == 2 && fixMulShiftRound( -3, 1, 1 ) == -1 && fixMulShiftRound( 5, 1, 2 ) == 1, "round half up" );
	CHECK( fixMulShiftFloor( -1, 1, 1 ) == -1 && fixMulShiftFloor( 3, 1, 1 ) == 1, "floor" );
	printf( "turn arithmetic: fractions exact (Patrick's where it fits), advance exact modulo a turn\n" );
}

static void testReflections( void )
{
	// sin( -t ) == -sin( t ), cos( -t ) == cos( t ) and sin( quarter - t ) == cos( t ), bit for
	// bit, around every multiple of 2^60 (the sixteenths of a turn, where the series argument
	// meets a rounding tie) and over random turns
	uint64_t state = 7;
	int checked = 0;
	for ( int i = 0; i < 16 + 100000; i++ )
	{
		for ( int64_t d = -2048; d <= 2048; d++ )
		{
			fixTurn t;
			if ( i < 16 )
			{
				t = ( (fixTurn)i << 60 ) + (fixTurn)d;
			}
			else if ( d == 0 )
			{
				t = splitmix( &state );
			}
			else
			{
				continue;
			}
			const fixCosSin62 a = cosSin62( t );
			const fixCosSin62 n = cosSin62( (fixTurn)0 - t );
			const fixCosSin62 q = cosSin62( FIX_TURN_QUARTER - t );
			CHECK( n.sine == -a.sine && n.cosine == a.cosine, "negation at 0x%016llx: sin %lld %lld, cos %lld %lld", (unsigned long long)t,
				   (long long)a.sine, (long long)n.sine, (long long)a.cosine, (long long)n.cosine );
			CHECK( q.sine == a.cosine && q.cosine == a.sine, "complement at 0x%016llx", (unsigned long long)t );
			checked++;
		}
	}
	const fixCosSin62 eighth = cosSin62( (fixTurn)1 << 61 );
	CHECK( eighth.sine == eighth.cosine, "sin 45 %lld != cos 45 %lld", (long long)eighth.sine, (long long)eighth.cosine );
	printf( "reflections: negation and complement bit for bit on %d turns; sin 45 == cos 45\n", checked );
}

static void testHash( void )
{
	// Every function over a fixed sweep. Its size is fixed: the hash moves only if a result does.
	uint64_t state = 6;
	int patrickDiffers = 0;
	for ( int i = 0; i < 65536; i++ )
	{
		const fixTurn t = (fixTurn)i * (fixTurn)0x9E3779B97F4A7C15ULL;
		const fixCosSin62 cs = cosSin62( t );
		const fixCosSin32 cs32 = fixTurnCosSin32( t );
		const fixCosSin32 p = patrickSinCosTurn( t );
		CHECK( distance( p.cosine, cs32.cosine ) <= 1 && distance( p.sine, cs32.sine ) <= 1, "Patrick's Q32 at 0x%016llx is more than a unit away",
			   (unsigned long long)t );
		patrickDiffers += ( p.cosine != cs32.cosine || p.sine != cs32.sine ) ? 1 : 0;
		const fixCosSin cs16 = fixTurnCosSin( t );
		mix( (uint64_t)cs.cosine );
		mix( (uint64_t)cs.sine );
		mix( (uint64_t)cs32.cosine );
		mix( (uint64_t)cs32.sine );
		mix( (uint64_t)cs16.cosine );
		mix( (uint64_t)cs16.sine );
		mix( (uint64_t)fixTurnToRadians32( t ) );
		mix( (uint64_t)fixTurnToRadians( t ) );
		const uint64_t r = splitmix( &state );
		mix( fixTurnFromRadians32( (int64_t)r ) );
		mix( fixTurnFromRadians( (int64_t)r >> ( i % 48 ) ) );
		mix( fixTurnAdvance( t, (fixTime)r >> ( i % 64 ) ) );
		mix( fixISqrt64( r ) );
		mix( fixISqrt128( fixUInt128Make( r >> ( i % 64 ), t ) ) );
		mix( (uint64_t)fixSqrtQ32( (int64_t)( r >> 1 ) ) );
		mix( (uint64_t)fixSqrtQ62( (int64_t)( r >> 1 ) ) );
		mix( fixTurnFraction( r % ( (uint64_t)i + 1 ), (uint64_t)i + 1 ) );
	}
	printf( "sweep: Patrick's Q32 (series to x^13) differs from fixTurnCosSin32 by one unit on %d of 65536 turns\n", patrickDiffers );
	printf( "fixed_turn determinism hash = 0x%016llx\n", (unsigned long long)fnv );
	// FROZEN 2026-12-10: gcc 15 and clang 21 on x86-64, native and emulated 128-bit
	CHECK( fnv == 0xee96ff984d0ad9c9ULL, "the frozen hash moved: some result changed" );
}

int main( void )
{
	testReferenceTable();
	testQuadrantBoundaries();
	testSquareRoots();
	testTurnArithmetic();
	testReflections();
	testHash();
	if ( fails )
	{
		printf( "turn: %d checks failed\n", fails );
		return 1;
	}
	printf( "turn: all checks passed\n" );
	return 0;
}
