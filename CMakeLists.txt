cmake_minimum_required(VERSION 3.16)
project(fixed C)

# C11, and it is load-bearing on MSVC rather than a preference: the vector headers
# return compound literals (FIX_LITERAL), which MSVC's C compiler only accepts under
# /std:c11 or later. The plain-MSVC arm of the CI matrix is the one that needs it.
set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
if (MSVC)
    add_compile_options($<$<COMPILE_LANGUAGE:C>:/std:c11>)
endif()

# C++ is used by the tests only (test/fix_literal_test.cpp and the C++ reject cases: FIX has a C++
# form). The library itself is C. Where no C++ compiler is found those tests are skipped. Only a
# top-level build turns C++ on by default: a parent project that adds this directory chooses its
# own languages (enable_language from a subdirectory leaves the parent half configured), and sets
# FIX_CXX_TESTS to have them.
if (CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(FIX_CXX_TESTS_DEFAULT ON)
else()
    set(FIX_CXX_TESTS_DEFAULT OFF)
endif()
option(FIX_CXX_TESTS "Build FIX's C++ tests (needs a C++ compiler)" ${FIX_CXX_TESTS_DEFAULT})
include(CheckLanguage)
if (FIX_CXX_TESTS)
    check_language(CXX)
endif()
if (FIX_CXX_TESTS AND CMAKE_CXX_COMPILER)
    enable_language(CXX)
    set(CMAKE_CXX_STANDARD 11)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)
    set(CMAKE_CXX_EXTENSIONS OFF)
endif()

# ZERO WARNINGS, AS ERRORS, BY DEFAULT. Every target here -- the library, both 128-bit
# arms, every test and the benchmark -- builds under the strict set, and any warning
# fails the build. A consumer that vendors this file and needs its own policy turns
# FIX_WARNINGS_AS_ERRORS off; it keeps the warnings and loses only the -Werror / /WX.
# ClangCL takes the MSVC spelling (MSVC is true there) and maps /W4 to clang's own set.
# FIX_MSVC_WARNINGS_AS_ERRORS, the earlier plain-MSVC switch, still forces /WX on plain
# MSVC when FIX_WARNINGS_AS_ERRORS is off: consumers compile these headers at /W4 /WX, and
# a warning here (C4146, unary minus on an unsigned value) reached them before CI held the line.
option(FIX_WARNINGS_AS_ERRORS "Fail the build on any compiler warning" ON)
option(FIX_MSVC_WARNINGS_AS_ERRORS "Compile everything at /W4 /WX on plain MSVC" OFF)
if (MSVC)
    add_compile_options(/W4)
    if (FIX_WARNINGS_AS_ERRORS OR (FIX_MSVC_WARNINGS_AS_ERRORS AND CMAKE_C_COMPILER_ID STREQUAL "MSVC"))
        add_compile_options(/WX)
    endif()
else()
    add_compile_options(-Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wsign-conversion
        -Wcast-qual -Wformat=2 -Wundef -Wdouble-promotion)
    if (FIX_WARNINGS_AS_ERRORS)
        add_compile_options(-Werror)
    endif()
endif()

# Determinism: forbid fused multiply-add. Core ops are pure integer; this keeps
# the few float conversion helpers from fusing across platforms.
if (NOT MSVC)
    add_compile_options(-ffp-contract=off)
endif()

add_library(fixed STATIC src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
# For the library's own code only: a program that links it chooses for itself (fixed.h, FIX).
target_compile_definitions(fixed PRIVATE FIX_REQUIRE_CONSTANT)

# THE SAME LIBRARY, FORCED ONTO THE EMULATED 128-BIT PATH.
#
# Plain MSVC has no __int128, so fixed_int128.h emulates the pair. That arm needs to be
# exercised somewhere other than one CI runner: this target compiles the whole library
# with FIX_FORCE_EMULATED_INT128, and every test below is built a second time against it
# and asserts THE SAME FROZEN HASHES. So the emulated arithmetic is held to bit-identity
# with native by the entire test suite, on every operating system in the matrix, rather
# than by one dedicated test on one platform.
#
# ON A COMPILER WITHOUT __int128 THE DUPLICATE IS SKIPPED, because there the plain library
# IS the emulated one: FIX_FORCE_EMULATED_INT128 changes nothing, so the second set of
# targets would compile and run the same code twice and prove nothing. Not a time
# optimization dressed up as a principle, though it is also that -- building the suite
# twice under MSBuild was most of the plain-MSVC arm's CI time.
include(CheckCSourceCompiles)
check_c_source_compiles("int main(void){ __int128 x = 1; return (int)x; }" FIX_COMPILER_HAS_INT128)

if (FIX_COMPILER_HAS_INT128)
    add_library(fixed_emulated STATIC src/fixed_math.c src/fixed_vec.c)
    target_include_directories(fixed_emulated PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(fixed_emulated PUBLIC FIX_FORCE_EMULATED_INT128 PRIVATE FIX_REQUIRE_CONSTANT)
endif()

# The library itself calls nothing in libm. Several tests use it as an accuracy oracle,
# and PUBLIC propagates it to them; harmless on macOS.
if (NOT WIN32)
    target_link_libraries(fixed PUBLIC m)
    if (TARGET fixed_emulated)
        target_link_libraries(fixed_emulated PUBLIC m)
    endif()
endif()

enable_testing()

add_executable(fixed_determinism_test test/determinism_test.c)
target_link_libraries(fixed_determinism_test PRIVATE fixed)
add_test(NAME determinism COMMAND fixed_determinism_test)

add_executable(fixed_transcendental_test test/transcendental_test.c)
target_link_libraries(fixed_transcendental_test PRIVATE fixed)
if (NOT WIN32)
    target_link_libraries(fixed_transcendental_test PRIVATE m)
endif()
add_test(NAME transcendental COMMAND fixed_transcendental_test)

add_executable(fixed_wide_time_test test/wide_time_test.c)
target_link_libraries(fixed_wide_time_test PRIVATE fixed)
add_test(NAME wide_time COMMAND fixed_wide_time_test)

add_executable(fixed_exhaustive_test test/exhaustive_test.c)
target_link_libraries(fixed_exhaustive_test PRIVATE fixed)
add_test(NAME exhaustive COMMAND fixed_exhaustive_test)

add_executable(fixed_aabb_test test/aabb_test.c)
target_link_libraries(fixed_aabb_test PRIVATE fixed)
add_test(NAME aabb COMMAND fixed_aabb_test)

# fixed_turn.h: turns, Q2.62 sine and cosine, radians, integer square roots. Against the 300-bit
# oracle of test/turn_reference.py (its output is test/turn_reference.h), Patrick Doane's
# originals, the quadrant boundaries, and a frozen hash. Its negative control adds 3 units to
# every sine and MUST fail.
add_executable(fixed_turn_test test/turn_test.c)
target_link_libraries(fixed_turn_test PRIVATE fixed)
add_test(NAME turn COMMAND fixed_turn_test)

add_executable(fixed_turn_negative_control test/turn_test.c)
target_link_libraries(fixed_turn_negative_control PRIVATE fixed)
target_compile_definitions(fixed_turn_negative_control PRIVATE FIXED_NEGATIVE_CONTROL)
add_test(NAME turn_negative_control COMMAND fixed_turn_negative_control)
set_tests_properties(turn_negative_control PROPERTIES WILL_FAIL TRUE)

# fixISqrt128High, the integer square root under fixSqrt and every length: the exact floor,
# against fixed_turn.h's bit-by-bit root and a hash frozen from the earlier double-seeded
# implementation. Its negative control adds one to every root of an input at or above 2^96
# and MUST fail.
add_executable(fixed_isqrt_test test/isqrt_test.c)
target_link_libraries(fixed_isqrt_test PRIVATE fixed)
add_test(NAME isqrt COMMAND fixed_isqrt_test)

add_executable(fixed_isqrt_negative_control test/isqrt_test.c)
target_link_libraries(fixed_isqrt_negative_control PRIVATE fixed)
target_compile_definitions(fixed_isqrt_negative_control PRIVATE FIXED_NEGATIVE_CONTROL)
add_test(NAME isqrt_negative_control COMMAND fixed_isqrt_negative_control)
set_tests_properties(isqrt_negative_control PROPERTIES WILL_FAIL TRUE)

# FIX( x ) FOLDS EVERY CONSTANT THE SAME WAY ON EVERY COMPILER WITH FLT_EVAL_METHOD == 0, plain and
# with FIX_REQUIRE_CONSTANT (fixed.h then refuses the others): the pinned table of test/fix_literal_table.h, as a C static initializer and
# as C++ static_asserts.
add_executable(fixed_fix_literal_test test/fix_literal_test.c)
target_link_libraries(fixed_fix_literal_test PRIVATE fixed)
add_test(NAME fix_literal COMMAND fixed_fix_literal_test)
add_executable(fixed_fix_literal_required_test test/fix_literal_test.c)
target_link_libraries(fixed_fix_literal_required_test PRIVATE fixed)
target_compile_definitions(fixed_fix_literal_required_test PRIVATE FIX_REQUIRE_CONSTANT)
add_test(NAME fix_literal_required COMMAND fixed_fix_literal_required_test)
if (FIX_CXX_TESTS AND CMAKE_CXX_COMPILER)
    add_executable(fixed_fix_literal_cpp_test test/fix_literal_test.cpp)
    target_link_libraries(fixed_fix_literal_cpp_test PRIVATE fixed)
    add_test(NAME fix_literal_cpp COMMAND fixed_fix_literal_cpp_test)
    add_executable(fixed_fix_literal_required_cpp_test test/fix_literal_test.cpp)
    target_link_libraries(fixed_fix_literal_required_cpp_test PRIVATE fixed)
    target_compile_definitions(fixed_fix_literal_required_cpp_test PRIVATE FIX_REQUIRE_CONSTANT)
    add_test(NAME fix_literal_required_cpp COMMAND fixed_fix_literal_required_cpp_test)
endif()

# FIX REFUSES A NON-CONSTANT WHEN FIX_REQUIRE_CONSTANT IS DEFINED. Each case of test/fix_literal_reject.c is an object library left
# out of the default build; its test builds it and passes only when the build fails with the
# compiler's constant-expression error, matched below, so an unrelated breakage does not pass.
# The file with no case defined is the control and is part of the default build.
#   C on gcc, clang, clang-cl: FIX's _Static_asserts (gcc at -O1 and up words it "not constant")
#   C on plain MSVC:           C2057, expected constant expression; C2118, negative subscript
#   C++:                       the template argument is not a constant expression (C2975 on MSVC),
#                              or fixConstantArg_'s static_assert on long double
# The range cases (1e30, -2^47, infinity, NaN) and long double are refused as well.
# Without the define the variables and the long double are part of the default build: they compile.
set(FIX_REJECT_REGEX_C "needs a compile-time constant|expression in static assertion is not constant|is out of range|not long double|C2057|C2118")
set(FIX_REJECT_REGEX_CXX "not a constant expression|not usable in a constant expression|fixConstantOutOfRange_|not long double|C2975|C2131|C2057")
set(FIX_REJECT_LANGUAGES C)
if (FIX_CXX_TESTS AND CMAKE_CXX_COMPILER)
    list(APPEND FIX_REJECT_LANGUAGES CXX)
endif()
foreach(language ${FIX_REJECT_LANGUAGES})
    if (language STREQUAL "C")
        set(reject_source test/fix_literal_reject.c)
        # plain MSVC's C long double is a double, so nothing there tells it apart
        if (CMAKE_C_COMPILER_ID STREQUAL "MSVC")
            set(reject_cases GLOBAL PARAMETER LOCAL RANGE NEGATIVE_RANGE INFINITY NAN)
        else()
            set(reject_cases GLOBAL PARAMETER LOCAL RANGE NEGATIVE_RANGE INFINITY NAN LONG_DOUBLE)
        endif()
    else()
        set(reject_source test/fix_literal_reject.cpp)
        # C++ refuses a const double as well, except plain MSVC, which treats a const double with a
        # constant initializer as a constant expression (still folded: it is the template argument).
        # C on gcc and clang may fold one too (fixed.h)
        if (CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
            set(reject_cases GLOBAL PARAMETER LOCAL RANGE NEGATIVE_RANGE INFINITY NAN LONG_DOUBLE)
        else()
            set(reject_cases GLOBAL PARAMETER LOCAL CONST RANGE NEGATIVE_RANGE INFINITY NAN LONG_DOUBLE)
        endif()
    endif()
    string(TOLOWER ${language} suffix)
    add_library(fixed_fix_reject_control_${suffix} OBJECT ${reject_source})
    target_include_directories(fixed_fix_reject_control_${suffix} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(fixed_fix_reject_control_${suffix} PRIVATE FIX_REQUIRE_CONSTANT)
    foreach(case GLOBAL PARAMETER LOCAL CONST LONG_DOUBLE)
        string(TOLOWER ${case} name)
        add_library(fixed_fix_accept_${name}_${suffix} OBJECT ${reject_source})
        target_include_directories(fixed_fix_accept_${name}_${suffix} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_compile_definitions(fixed_fix_accept_${name}_${suffix} PRIVATE FIX_REJECT_${case})
    endforeach()
    foreach(case ${reject_cases})
        string(TOLOWER ${case} name)
        set(target fixed_fix_reject_${name}_${suffix})
        add_library(${target} OBJECT EXCLUDE_FROM_ALL ${reject_source})
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
        target_compile_definitions(${target} PRIVATE FIX_REJECT_${case} FIX_REQUIRE_CONSTANT)
        add_test(NAME fix_reject_${name}_${suffix}
            COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target ${target} --config $<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,Debug>)
        set_tests_properties(fix_reject_${name}_${suffix} PROPERTIES
            PASS_REGULAR_EXPRESSION "${FIX_REJECT_REGEX_${language}}"
            RESOURCE_LOCK fix_reject_build)
    endforeach()
endforeach()

# With FIX_REQUIRE_CONSTANT fixed.h refuses FLT_EVAL_METHOD != 0, where FIX's double rounding (and its pins) would differ.
# clang can set it per build with -ffp-eval-method; this control builds the reject file's control
# case that way and requires fixed.h's #error.
if (CMAKE_C_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    add_library(fixed_fix_reject_eval_method_c OBJECT EXCLUDE_FROM_ALL test/fix_literal_reject.c)
    target_include_directories(fixed_fix_reject_eval_method_c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
    target_compile_definitions(fixed_fix_reject_eval_method_c PRIVATE FIX_REQUIRE_CONSTANT)
    target_compile_options(fixed_fix_reject_eval_method_c PRIVATE -ffp-eval-method=extended)
    add_test(NAME fix_reject_eval_method_c
        COMMAND ${CMAKE_COMMAND} --build ${CMAKE_BINARY_DIR} --target fixed_fix_reject_eval_method_c --config $<IF:$<BOOL:$<CONFIG>>,$<CONFIG>,Debug>)
    set_tests_properties(fix_reject_eval_method_c PROPERTIES
        PASS_REGULAR_EXPRESSION "fixed needs FLT_EVAL_METHOD == 0"
        RESOURCE_LOCK fix_reject_build)
endif()

# A consumer that overrides only FIX_API. Guards the per-macro guarding in base.h --
# nothing else in this build overrides anything, so that whole path is dark code from in
# here and a regression would only surface in someone else's repo.
add_executable(fixed_override_api_test test/override_api_test.c)
target_link_libraries(fixed_override_api_test PRIVATE fixed)
add_test(NAME override_api COMMAND fixed_override_api_test)

# Bit-equality against the fixed3d implementations these functions were ported from,
# for the whole ported set. Carries its own always-on negative controls (each sweep is
# also run against a reference perturbed by one quantum and must detect it), plus a
# frozen cross-platform hash over its structured sweeps.
add_executable(fixed_port_equality_test test/port_equality_test.c)
target_link_libraries(fixed_port_equality_test PRIVATE fixed)
add_test(NAME port_equality COMMAND fixed_port_equality_test)

# Negative control: the SAME exhaustive suite with a deliberate 1-ulp error
# injected into multiply. This build MUST fail (WILL_FAIL) — a test of the
# tests, proving the suite actually detects breakage rather than silently
# passing. If this test ever "passes", the suite has gone blind.
add_executable(fixed_negative_control test/exhaustive_test.c)
target_link_libraries(fixed_negative_control PRIVATE fixed)
target_compile_definitions(fixed_negative_control PRIVATE FIXED_NEGATIVE_CONTROL)
add_test(NAME negative_control COMMAND fixed_negative_control)
set_tests_properties(negative_control PROPERTIES WILL_FAIL TRUE)

# The same control for the port suite, injecting the error on the LIBRARY side rather
# than the reference side. The in-test controls prove the sweeps can see a difference;
# this proves they catch a regression in the shipped code. MUST fail.
add_executable(fixed_port_negative_control test/port_equality_test.c)
target_link_libraries(fixed_port_negative_control PRIVATE fixed)
target_compile_definitions(fixed_port_negative_control PRIVATE PORT_NEGATIVE_CONTROL)
add_test(NAME port_negative_control COMMAND fixed_port_negative_control)
set_tests_properties(port_negative_control PROPERTIES WILL_FAIL TRUE)

# The emulated 128-bit pair against the compiler's native __int128, operation by
# operation, plus a frozen hash that pins the same values on the compiler that has no
# native to compare against. Built against the plain library: this test names the fixEmu*
# types directly, which exist on every build regardless of which arm fixInt128 selects.
add_executable(fixed_int128_test test/int128_test.c)
target_link_libraries(fixed_int128_test PRIVATE fixed)
add_test(NAME int128 COMMAND fixed_int128_test)

# The geometric layer -- vectors, quaternions, matrices, transforms, world positions and
# the validity predicates. Most of that surface had no test at all before this target
# existed: it compiled, so CI was green, which says nothing about a header-only function
# nobody calls. Exact identities and hand values where fixed point gives them, measured
# tolerances where it rounds, and a frozen cross-platform hash over the whole sweep.
add_executable(fixed_geometry_test test/geometry_test.c)
target_link_libraries(fixed_geometry_test PRIVATE fixed)
add_test(NAME geometry COMMAND fixed_geometry_test)

# Its control: a one-ulp error injected into fixMul, which nearly everything in that layer
# runs through. A suite carrying this many tolerances is exactly the kind that can go blind
# without saying so. MUST fail.
add_executable(fixed_geometry_negative_control test/geometry_test.c)
target_link_libraries(fixed_geometry_negative_control PRIVATE fixed)
target_compile_definitions(fixed_geometry_negative_control PRIVATE GEOMETRY_NEGATIVE_CONTROL)
add_test(NAME geometry_negative_control COMMAND fixed_geometry_negative_control)
set_tests_properties(geometry_negative_control PROPERTIES WILL_FAIL TRUE)

# Bit-equality against the delta bodies this family was ported from, since delta is about
# to depend on this library and delete its own copies. Carries its own always-on negative
# controls, a frozen cross-platform hash, and the check that the general family really is
# the general form of the pinned Q48.16 and Q2.30 converters.
add_executable(fixed_quantize_test test/quantize_test.c)
target_link_libraries(fixed_quantize_test PRIVATE fixed)
add_test(NAME quantize COMMAND fixed_quantize_test)

# The control for it, injecting the error on the LIBRARY side. MUST fail.
add_executable(fixed_quantize_negative_control test/quantize_test.c)
target_link_libraries(fixed_quantize_negative_control PRIVATE fixed)
target_compile_definitions(fixed_quantize_negative_control PRIVATE QUANTIZE_NEGATIVE_CONTROL)
add_test(NAME quantize_negative_control COMMAND fixed_quantize_negative_control)
set_tests_properties(quantize_negative_control PROPERTIES WILL_FAIL TRUE)

# THE 256-BIT DIVISION, against the shift-subtract implementation it replaced. That old
# implementation is kept inside the test as the oracle: known-correct, already shipped, and
# sharing no code with the limb algorithm that replaced it.
add_executable(fixed_int256_division_test test/int256_division_test.c)
target_link_libraries(fixed_int256_division_test PRIVATE fixed)
add_test(NAME int256_division COMMAND fixed_int256_division_test)

# Its control removes the ADD-BACK, deliberately rather than perturbing something generic:
# that branch fires for about one input in 2^63, and the first version of the test reached
# it zero times while looking thorough. MUST fail.
add_executable(fixed_int256_division_negative_control test/int256_division_test.c)
target_link_libraries(fixed_int256_division_negative_control PRIVATE fixed)
target_compile_definitions(fixed_int256_division_negative_control PRIVATE FIX_INT256_NO_ADDBACK)
add_test(NAME int256_division_negative_control COMMAND fixed_int256_division_negative_control)
set_tests_properties(int256_division_negative_control PROPERTIES WILL_FAIL TRUE)

# THE 64-BIT PATHS that WebAssembly takes for small operands, against the 128-bit formulas.
add_executable(fixed_narrow_path_test test/narrow_path_test.c)
target_link_libraries(fixed_narrow_path_test PRIVATE fixed)
add_test(NAME narrow_path COMMAND fixed_narrow_path_test)
add_executable(fixed_narrow_path_saturated_test test/narrow_path_test.c src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed_narrow_path_saturated_test PRIVATE include)
target_compile_definitions(fixed_narrow_path_saturated_test PRIVATE FIX_SATURATE)
if (NOT WIN32)
    target_link_libraries(fixed_narrow_path_saturated_test PRIVATE m)
endif()
add_test(NAME narrow_path_saturated COMMAND fixed_narrow_path_saturated_test)
add_executable(fixed_narrow_path_negative_control test/narrow_path_test.c)
target_link_libraries(fixed_narrow_path_negative_control PRIVATE fixed)
target_compile_definitions(fixed_narrow_path_negative_control PRIVATE NARROW_PATH_NEGATIVE_CONTROL)
add_test(NAME narrow_path_negative_control COMMAND fixed_narrow_path_negative_control)
set_tests_properties(narrow_path_negative_control PROPERTIES WILL_FAIL TRUE)

# THE SCALE ENVELOPE of the 3x3 inverse and solve. Every other suite here asks whether a
# function is right; this one asks over what range of inputs it is right, because the
# inverse is the one operation whose correctness is a function of magnitude. Its oracle is
# the exact integer 2^32/d, which shares no arithmetic with the implementation.
add_executable(fixed_inverse_envelope_test test/inverse_envelope_test.c)
target_link_libraries(fixed_inverse_envelope_test PRIVATE fixed)
add_test(NAME inverse_envelope COMMAND fixed_inverse_envelope_test)

# Its control is the historical bug rather than an invented perturbation: the wide arm as
# it was, reducing cofactors by 16 bits and accumulating the determinant through an int64
# cast. So this proves the suite catches the specific thing it was written for. MUST fail.
add_executable(fixed_inverse_envelope_negative_control test/inverse_envelope_test.c)
target_link_libraries(fixed_inverse_envelope_negative_control PRIVATE fixed)
target_compile_definitions(fixed_inverse_envelope_negative_control PRIVATE INVERSE_NEGATIVE_CONTROL)
add_test(NAME inverse_envelope_negative_control COMMAND fixed_inverse_envelope_negative_control)
set_tests_properties(inverse_envelope_negative_control PROPERTIES WILL_FAIL TRUE)

# USAGE.md, asserted. Every number, rounding rule and boundary value the guide states that
# can be written as an expression is written as one, so the document cannot drift away from
# the code without CI saying so.
add_executable(fixed_usage_test test/usage_test.c)
target_link_libraries(fixed_usage_test PRIVATE fixed)
add_test(NAME usage COMMAND fixed_usage_test)

# Unsigned negation at INT64_MIN, INT64_MAX and their neighbours: hand vectors and hashes
# frozen from the unary minus spelling the library replaced with 0 - x.
add_executable(fixed_unsigned_negation_test test/unsigned_negation_test.c)
target_link_libraries(fixed_unsigned_negation_test PRIVATE fixed)
add_test(NAME unsigned_negation COMMAND fixed_unsigned_negation_test)

add_executable(fixed_numerical_regression_test test/numerical_regression_test.c)
target_link_libraries(fixed_numerical_regression_test PRIVATE fixed)
add_test(NAME numerical_regression COMMAND fixed_numerical_regression_test)

# Validators and bounds must also be safe with the optional saturation policy.
add_executable(fixed_numerical_saturated_test test/numerical_regression_test.c src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed_numerical_saturated_test PRIVATE include)
target_compile_definitions(fixed_numerical_saturated_test PRIVATE FIX_SATURATE)
if (NOT WIN32)
    target_link_libraries(fixed_numerical_saturated_test PRIVATE m)
endif()
add_test(NAME numerical_saturated COMMAND fixed_numerical_saturated_test)

# THE SATURATING POLICY AT THE TOP OF THE RANGE: each saturating operation at the edge, and
# densely below it against the code it replaced, kept in the test as the oracle.
add_executable(fixed_saturate_test test/saturate_test.c src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed_saturate_test PRIVATE include)
target_compile_definitions(fixed_saturate_test PRIVATE FIX_SATURATE)
if (NOT WIN32)
    target_link_libraries(fixed_saturate_test PRIVATE m)
endif()
add_test(NAME saturate COMMAND fixed_saturate_test)

# THE WIDE AND TIME OVERFLOW RULE against an exact 256-bit reference written on 64-bit limbs:
# the default build wraps add, subtract, negate and multiply and saturates division and
# narrowing; FIX_SATURATE saturates all of them. One frozen hash per policy, and the
# emulated arm of each (below) is held to the same hash.
add_executable(fixed_wide_arith_test test/wide_arith_test.c)
target_link_libraries(fixed_wide_arith_test PRIVATE fixed)
add_test(NAME wide_arith COMMAND fixed_wide_arith_test)

add_executable(fixed_wide_arith_saturated_test test/wide_arith_test.c src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed_wide_arith_saturated_test PRIVATE include)
target_compile_definitions(fixed_wide_arith_saturated_test PRIVATE FIX_SATURATE)
if (NOT WIN32)
    target_link_libraries(fixed_wide_arith_saturated_test PRIVATE m)
endif()
add_test(NAME wide_arith_saturated COMMAND fixed_wide_arith_saturated_test)

# Its control plants the wrap fixWideAddSaturate removes (FIX_WIDE_NEGATIVE_CONTROL). MUST
# fail: if it passes, no case reaches a wide sum past the edge.
add_executable(fixed_wide_arith_negative_control test/wide_arith_test.c src/fixed_math.c src/fixed_vec.c)
target_include_directories(fixed_wide_arith_negative_control PRIVATE include)
target_compile_definitions(fixed_wide_arith_negative_control PRIVATE FIX_SATURATE FIX_WIDE_NEGATIVE_CONTROL)
if (NOT WIN32)
    target_link_libraries(fixed_wide_arith_negative_control PRIVATE m)
endif()
add_test(NAME wide_arith_negative_control COMMAND fixed_wide_arith_negative_control)
set_tests_properties(wide_arith_negative_control PROPERTIES WILL_FAIL TRUE)

option(FIX_BUILD_BENCHMARKS "Build the numerical public-API microbenchmarks" OFF)
if (FIX_BUILD_BENCHMARKS)
    add_executable(fixed_numerical_bench benchmark/numerical_bench.c)
    target_link_libraries(fixed_numerical_bench PRIVATE fixed)
    # The square-root sweep and timing against the earlier double-seeded root (test-only
    # reference); not a CTest entry. See test/isqrt_sweep.c.
    add_executable(fixed_isqrt_sweep test/isqrt_sweep.c)
    target_link_libraries(fixed_isqrt_sweep PRIVATE fixed)
endif()

# THE EMULATED ARM OF THE WHOLE SUITE. Same sources, same frozen hashes, 128-bit
# arithmetic done in software. If the emulation and the compiler's __int128 ever disagree
# by one bit, these go red on every platform at once instead of only on Windows.
if (TARGET fixed_emulated)
    # quantize is deliberately absent from this list: fixNarrow, fixWiden and the
    # arbitrary-scale family are pure 64-bit arithmetic with no 128-bit intermediate, so an
    # emulated build of that suite would compile and run identical code.
    # inverse_envelope is in this list for a specific reason: the 256-bit layer the wide
    # arm runs on is written entirely in the fixUInt128 vocabulary, so an emulated build
    # is the only thing that checks the emulated 256-bit arithmetic at all.
    foreach(suite determinism transcendental wide_time wide_arith exhaustive aabb port_equality int128 geometry inverse_envelope int256_division numerical_regression unsigned_negation turn isqrt narrow_path)
        add_executable(fixed_${suite}_emulated_test test/${suite}_test.c)
        target_link_libraries(fixed_${suite}_emulated_test PRIVATE fixed_emulated)
        if (NOT WIN32)
            target_link_libraries(fixed_${suite}_emulated_test PRIVATE m)
        endif()
        add_test(NAME ${suite}_emulated COMMAND fixed_${suite}_emulated_test)
    endforeach()

    add_executable(fixed_numerical_saturated_emulated_test test/numerical_regression_test.c src/fixed_math.c src/fixed_vec.c)
    target_include_directories(fixed_numerical_saturated_emulated_test PRIVATE include)
    target_compile_definitions(fixed_numerical_saturated_emulated_test PRIVATE FIX_SATURATE FIX_FORCE_EMULATED_INT128)
    if (NOT WIN32)
        target_link_libraries(fixed_numerical_saturated_emulated_test PRIVATE m)
    endif()
    add_test(NAME numerical_saturated_emulated COMMAND fixed_numerical_saturated_emulated_test)

    add_executable(fixed_saturate_emulated_test test/saturate_test.c src/fixed_math.c src/fixed_vec.c)
    target_include_directories(fixed_saturate_emulated_test PRIVATE include)
    target_compile_definitions(fixed_saturate_emulated_test PRIVATE FIX_SATURATE FIX_FORCE_EMULATED_INT128)
    if (NOT WIN32)
        target_link_libraries(fixed_saturate_emulated_test PRIVATE m)
    endif()
    add_test(NAME saturate_emulated COMMAND fixed_saturate_emulated_test)

    add_executable(fixed_wide_arith_saturated_emulated_test test/wide_arith_test.c src/fixed_math.c src/fixed_vec.c)
    target_include_directories(fixed_wide_arith_saturated_emulated_test PRIVATE include)
    target_compile_definitions(fixed_wide_arith_saturated_emulated_test PRIVATE FIX_SATURATE FIX_FORCE_EMULATED_INT128)
    if (NOT WIN32)
        target_link_libraries(fixed_wide_arith_saturated_emulated_test PRIVATE m)
    endif()
    add_test(NAME wide_arith_saturated_emulated COMMAND fixed_wide_arith_saturated_emulated_test)

    # And the control for the emulated arm: the exhaustive suite with the same deliberate
    # 1-ulp error, compiled against the emulated library. Without this, an emulated build
    # whose sweeps had gone blind would pass exactly as it does now. MUST fail.
    add_executable(fixed_emulated_negative_control test/exhaustive_test.c)
    target_link_libraries(fixed_emulated_negative_control PRIVATE fixed_emulated)
    target_compile_definitions(fixed_emulated_negative_control PRIVATE FIXED_NEGATIVE_CONTROL)
    add_test(NAME emulated_negative_control COMMAND fixed_emulated_negative_control)
    set_tests_properties(emulated_negative_control PROPERTIES WILL_FAIL TRUE)
endif()
