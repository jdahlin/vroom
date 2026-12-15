/*
 * Random programs of inline asm constraint shapes (asm-shapes.cpp): `vtest gen asm-shapes` prints
 * one, `vtest suite asm-random` builds and runs many (doc/PLAN-invariants.md IV4).
 */
#ifndef VCC_BIN_VTEST_ASM_SHAPES_H
#define VCC_BIN_VTEST_ASM_SHAPES_H

#include <stdint.h>
#include "suite.h"

namespace vtest_suite
{

enum class AsmTarget { X64, Arm64 };

/* the program of SEED: C, self-checking; main returns 0, or the number (from 1) of the first
   function whose result is not the generator's.  malloc'ed. */
char *asm_shapes_program(AsmTarget target, uint64_t seed);

} // namespace vtest_suite

#endif
