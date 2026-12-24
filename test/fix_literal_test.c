// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// FIX( x ) folds every constant in test/fix_literal_table.h to the pinned raw value, built as C.
// test/fix_literal_test.cpp is the same table built as C++. Each CI arm builds both, so the
// table is shown to be folded identically by gcc, clang, clang-cl, plain MSVC and Emscripten.
//
// Built twice, plain and with FIX_REQUIRE_CONSTANT: the same values.
//
// The table is a file-scope static initializer on purpose: that is where FIX must work in C,
// and it means the compiler, not this program, did every conversion.

#include "fixed/fixed.h"

#include <stdio.h>

typedef struct FixRow
{
	const char* text;
	fixed_t got;
	fixed_t want;
} FixRow;

#define FIX_TABLE_ROW( x, want ) { #x, FIX( x ), want },
static const FixRow fixRows[] = {
#include "fix_literal_table.h"
};
#undef FIX_TABLE_ROW

int main( void )
{
	int fails = 0;
	const int count = (int)( sizeof( fixRows ) / sizeof( fixRows[0] ) );
	for ( int i = 0; i < count; i++ )
	{
		if ( fixRows[i].got != fixRows[i].want )
		{
			printf( "FAIL FIX( %s ) = %lld, pinned %lld\n", fixRows[i].text, (long long)fixRows[i].got, (long long)fixRows[i].want );
			fails++;
		}
	}

	// at block scope too, where nothing but the macro requires a constant
	const fixed_t local[3] = { FIX( 2.5 ), FIX( -0.25f ), FIX( 1.0 / 3.0 ) };
	if ( local[0] != 163840 || local[1] != -16384 || local[2] != 21845 )
	{
		printf( "FAIL block-scope FIX\n" );
		fails++;
	}

#if !defined( FIX_REQUIRE_CONSTANT )
	// plain FIX takes a value the compiler does not know, and rounds it the same way
	const volatile double values[4] = { 2.5, -0.25, 1.0 / 3.0, -1.0 / 3.0 };
	if ( FIX( values[0] ) != 163840 || FIX( values[1] ) != -16384 || FIX( values[2] ) != 21845 || FIX( values[3] ) != -21845 )
	{
		printf( "FAIL run-time FIX\n" );
		fails++;
	}
#endif

	// kept for code outside this library
	if ( (int)FIX_SQRT_SEED( 16.0 ) != 4 )
	{
		printf( "FAIL FIX_SQRT_SEED\n" );
		fails++;
	}

	if ( fails )
	{
		printf( "fix_literal (C): %d of %d rows wrong\n", fails, count );
		return 1;
	}
	printf( "fix_literal (C): %d rows pinned\n", count );
	return 0;
}
