// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// With FIX_REQUIRE_CONSTANT, FIX( x ) must not compile unless x is a compile-time constant, in range, and not a long
// double; without it the variables and the long double must compile. Each FIX_REJECT_* case below is
// built by CTest as its own target, and the test passes only when that build fails with the
// compiler's constant-expression error (CMakeLists.txt, "FIX refuses a non-constant"). With no
// case defined, this file is the control: the same shapes with constants, built with the
// library, so a reject case cannot pass just because this file is broken.
// test/fix_literal_reject.cpp builds the same cases as C++.

#include "fixed/fixed.h"

#include <math.h>

#if defined( FIX_REJECT_GLOBAL )
static double fixRejectGlobal = 1.5;
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	fixRejectGlobal += x;
	return FIX( fixRejectGlobal );
}
#elif defined( FIX_REJECT_PARAMETER )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	return FIX( x );
}
#elif defined( FIX_REJECT_LOCAL )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	double y = x * 2.0;
	return FIX( y );
}
#elif defined( FIX_REJECT_CONST )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	const double c = 1.5;
	(void)x;
	return FIX( c );
}
#elif defined( FIX_REJECT_RANGE )
static const fixed_t fixRejectRange = FIX( 1e30 );
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return fixRejectRange;
}
#elif defined( FIX_REJECT_NEGATIVE_RANGE )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( -140737488355328.0 );
}
#elif defined( FIX_REJECT_INFINITY )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( HUGE_VAL );
}
#elif defined( FIX_REJECT_NAN )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( NAN );
}
#elif defined( FIX_REJECT_LONG_DOUBLE )
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( 1.5L );
}
#else
// the top of the range, and the most negative row the pinned table has (plain MSVC warns C4056
// on FIX of -( 2^47 - 1 ): test/fix_literal_table.h)
static const fixed_t fixRejectEdges[2] = { FIX( 140737488355327.0 ), FIX( -68719476736.0000152587890625 ) };
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( 1.5 ) + FIX( -0.25f ) + FIX( 1.0 / 3.0 ) + FIX( 3 ) + ( fixRejectEdges[0] ^ FIX( 140737488355327.0 ) ) + fixRejectEdges[1] / 4;
}
#endif
