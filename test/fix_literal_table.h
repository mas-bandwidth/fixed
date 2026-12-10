// SPDX-FileCopyrightText: 2026 Más Bandwidth LLC
// SPDX-License-Identifier: MIT
//
// The pinned table of FIX( x ) values, shared by test/fix_literal_test.c (built as C) and
// test/fix_literal_test.cpp (built as C++). Each row is a constant and the raw fixed_t every
// compiler must fold it to: x * 2^16 + 0.5 (or - 0.5 below zero) in IEEE double, truncated toward
// zero. The expected values were computed from that rule in IEEE double arithmetic, apart from
// any compiler (Python floats), and every CI arm (gcc, clang, clang-cl, plain MSVC, Emscripten)
// must agree with them.
//
// Rows worth a second look:
// - 7.629394531249999e-06 is (0.5 - 2^-54) / 2^16, so x * 2^16 is just under one half. The
//   + 0.5 rounds to 1.0 in double (ties to even), so FIX gives 1 where exact rounding gives 0.
//   A compiler folding in a wider format would give 0; the row pins the double behaviour.
// - 68719476736.0000152587890625 is (2^52 + 1) / 2^16. The + 0.5 lands on a tie at 2^52 and
//   rounds to even, 2^52 + 2, not 2^52 + 1. Same reason.
// - 65535.99999237060546875 is 2^16 - 2^-17: x * 2^16 is 2^32 - 0.5 exactly, a true half,
//   rounded away from zero.
// - The f rows go through float first: 16777217.0f is 2^24 as a float.
// - 140737488355327.0 is 2^47 - 1, the largest whole number in range, and 70368744177663.0 is
//   2^46 - 1. They have no negative rows: plain MSVC reports C4056 (overflow in floating-point
//   constant arithmetic) for FIX of -( 2^47 - 1 ) and of -( 2^46 - 1 ), though both fold exactly
//   in IEEE double and the positive mirrors are accepted, as is -( 2^52 + 1 ) / 2^16 above. The
//   expression is the one FIX always had, so this is MSVC's behaviour, not this macro's; under /WX
//   it is a build error.

FIX_TABLE_ROW( 0.0, 0LL )
FIX_TABLE_ROW( -0.0, 0LL )
FIX_TABLE_ROW( 1.0, 65536LL )
FIX_TABLE_ROW( -1.0, -65536LL )
FIX_TABLE_ROW( 0.5, 32768LL )
FIX_TABLE_ROW( 1.5, 98304LL )
FIX_TABLE_ROW( -1.5, -98304LL )
FIX_TABLE_ROW( 2.5, 163840LL )
FIX_TABLE_ROW( -0.25, -16384LL )
FIX_TABLE_ROW( 0.1, 6554LL )
FIX_TABLE_ROW( -0.1, -6554LL )
FIX_TABLE_ROW( 0.1f, 6554LL )
FIX_TABLE_ROW( -0.1f, -6554LL )
FIX_TABLE_ROW( 0.3f, 19661LL )
FIX_TABLE_ROW( 1e-5f, 1LL )
FIX_TABLE_ROW( 1.0 / 3.0, 21845LL )
FIX_TABLE_ROW( -1.0 / 3.0, -21845LL )
FIX_TABLE_ROW( 2.0 / 3.0, 43691LL )
FIX_TABLE_ROW( 3.14159265358979323846, 205887LL )
FIX_TABLE_ROW( 6.28318530718, 411775LL )
FIX_TABLE_ROW( 0.70710678, 46341LL )
FIX_TABLE_ROW( 1e-10, 0LL )
FIX_TABLE_ROW( 123456.789, 8090864124LL )
FIX_TABLE_ROW( -99999.99999, -6553599999LL )
FIX_TABLE_ROW( 1.0e14, 6553600000000000000LL )
FIX_TABLE_ROW( 7.62939453125e-06, 1LL )
FIX_TABLE_ROW( -7.62939453125e-06, -1LL )
FIX_TABLE_ROW( 2.288818359375e-05, 2LL )
FIX_TABLE_ROW( -2.288818359375e-05, -2LL )
FIX_TABLE_ROW( 3.814697265625e-05, 3LL )
FIX_TABLE_ROW( -3.814697265625e-05, -3LL )
FIX_TABLE_ROW( 7.629394531249999e-06, 1LL )
FIX_TABLE_ROW( -7.629394531249999e-06, -1LL )
FIX_TABLE_ROW( 68719476736.0000152587890625, 4503599627370498LL )
FIX_TABLE_ROW( -68719476736.0000152587890625, -4503599627370498LL )
FIX_TABLE_ROW( 65535.99999237060546875, 4294967296LL )
FIX_TABLE_ROW( -65535.99999237060546875, -4294967296LL )
FIX_TABLE_ROW( 140737488355327.0, 9223372036854710272LL )
FIX_TABLE_ROW( 70368744177663.0, 4611686018427322368LL )
FIX_TABLE_ROW( 1e8f, 6553600000000LL )
FIX_TABLE_ROW( 4e9f, 262144000000000LL )
FIX_TABLE_ROW( 16777217.0f, 1099511627776LL )
FIX_TABLE_ROW( -16777217.0f, -1099511627776LL )
