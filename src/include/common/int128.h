#ifndef VCC_COMMON_INT128_H
#define VCC_COMMON_INT128_H
/*
 * common::Int128 and common::UInt128: 128-bit integers for constant folding and
 * the evaluators.  The compiler's __int128 where the host has it, a class
 * with the same operators where it does not (MSVC): code written against
 * these two names, the usual operators, static_cast to and from the built-in
 * integers and popcount128 builds with every host compiler.
 */
#include <host/int128.h>
#endif
