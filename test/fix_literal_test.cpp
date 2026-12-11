// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// The pinned FIX( x ) table of test/fix_literal_table.h, built as C++: each row is a static_assert,
// so a wrong fold does not compile, and the same rows are checked again at run time.
//
// The header is included inside extern "C", as C++ consumers of C headers often do, because FIX's
// C++ form is a template and must be declared extern "C++" to survive that.

extern "C"
{
#include "fixed/fixed.h"
}

#include <stdio.h>

#define FIX_TABLE_ROW( x, want ) static_assert( FIX( x ) == ( want ), "FIX( " #x " )" );
#include "fix_literal_table.h"
#undef FIX_TABLE_ROW

struct FixRow
{
	const char* text;
	fixed_t got;
	fixed_t want;
};

#define FIX_TABLE_ROW( x, want ) { #x, FIX( x ), want },
static const FixRow fixRows[] = {
#include "fix_literal_table.h"
};
#undef FIX_TABLE_ROW

// a constexpr variable is a constant expression, so C++ accepts it
static constexpr double fixHalf = 0.5;
static_assert( FIX( fixHalf ) == 32768, "FIX( constexpr )" );

int main()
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
	if ( fails )
	{
		printf( "fix_literal (C++): %d of %d rows wrong\n", fails, count );
		return 1;
	}
	printf( "fix_literal (C++): %d rows pinned\n", count );
	return 0;
}
