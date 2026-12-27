#ifndef VCC_BIN_VIRTEST_RULE_SHAPE_H
#define VCC_BIN_VIRTEST_RULE_SHAPE_H

/* what virtest --rules and --loops make their functions of */
#include <array>
#include <stdint.h>

namespace virtest
{
/* Lines end with `;`.  A function is made for every choice of $0 to $5 from their pools, `|` between the choices, and
   for both widths where $T is used.
     $T $W $U  i32 4 31, i64 8 63: the type, its bytes, its highest shift count
     $x $y     two arguments of type T; $a $b as i64, $c $d as i32, $e $f as f64
     $C $E $S  (a pool) constants of type T, few of them, and shift counts
     $r        returns the T or i32 that follows
     $o        v5, 128 bits that no rule looks into
     $s0       the slot's address, in a function that names it
     {NAME}    a fragment of loop_fragments
   Block 0 begins with the arguments. */
struct Shape {
    const char *name;
    const char *body;
    std::array<const char *, 6> pools = {};
    /* how many of its functions the pass rewrites, of i64 (or of all) and of i32: another number is a rule that
       stopped or began to fire, to be looked at and written here */
    std::array<uint32_t, 2> rewritten = {};
    /* how many of those no seed compares: flags that promise what none of the seeds' arguments keeps */
    std::array<uint32_t, 2> uncompared = {};
    const char *flags = ""; /* the function's */
    const char *pass = "simplify";
    const char *slot = "size 8 align 8";
};

constexpr const char *CONDITIONS = "eq|ne|slt|sle|sgt|sge|ult|ule|ugt|uge";

/* the loops of --loops (loop-shapes.cpp) */
struct Fragment {
    const char *name, *text;
};
extern const Fragment *const loop_fragments;
extern const uint32_t loop_fragment_count;
extern const Shape *const loop_shapes;
extern const uint32_t loop_shape_count;
} // namespace virtest

#endif
