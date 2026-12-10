// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// FIX( x ) must not compile unless x is a compile-time constant. Each FIX_REJECT_* case below is
// built by CTest as its own target, and the test passes only when that build fails with the
// compiler's constant-expression error (CMakeLists.txt, "FIX refuses a non-constant"). With no
// case defined, this file is the control: the same shapes with constants, built with the
// library, so a reject case cannot pass just because this file is broken.
// test/fix_literal_reject.cpp builds the same cases as C++.

#include "fixed/fixed.h"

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
#else
fixed_t fixRejectProbe( double x );
fixed_t fixRejectProbe( double x )
{
	(void)x;
	return FIX( 1.5 ) + FIX( -0.25f ) + FIX( 1.0 / 3.0 );
}
#endif
