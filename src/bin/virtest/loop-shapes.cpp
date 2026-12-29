/*
 * virtest --loops: small loops the loop passes rewrite, as --rules' functions of the simplifier (rule-shape.h).  Each runs
 * a number of rounds that is a constant, or a few bits of an argument, no more than virprove unrolls: --loops runs each and
 * fails otherwise (rule-units.cpp, rounds_run), so a loop whose count wraps for some argument has no place here.  The
 * pools hold the counts on both sides of a pass's own limits, and the distances on both sides of two accesses that meet.
 */
#include "rule-shape.h"

namespace virtest
{
namespace
{

/* A loop that tests first: v10 counts from 0 to $0, v11 is what it returns; and one that tests last. */
constexpr const char *FILLED = "size 48 align 16";
constexpr const char *STEPS =
    "add v11, v10|sub v11, v10|xor v11, v10|mul v11, 3|or v11, v10";

/* what a body names in braces */
constexpr auto fragments = std::to_array<Fragment>({
    {.name = "{TOP}",
     .text = "br b1(0, $a);b1(v10:i64, v11:i64):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;"},
    {.name = "{TOP_END}",
     .text = "v13:i64 = add v10, 1 nsw;br b1(v13, v19);b3:;ret v11"},
    {.name = "{BOTTOM}", .text = "br b1(0, $a);b1(v10:i64, v11:i64):;"},
    {.name = "{BOTTOM_END}",
     .text = "v13:i64 = add v10, 1 nsw;v12:i32 = icmp.slt v13, $0;"
             "brif v12, b2, b3;b2:;br b1(v13, v19);b3:;ret v19"},
    /* A loop over the slot, whose bytes are made of the arguments first, and in the end any element of 4 bytes, by the
       last argument.  (Of memory behind a pointer Z3 decides two rounds in more than a minute, of a slot nine in
       seconds.) */
    {.name = "{FILL}",
     .text = "v50:i64 = param 3.0;v51:i64 = not $a;v52:i64 = xor $b, 255;"
             "v53:i64 = add $a, $b;v54:i64 = sub $a, $b;store.8 $s0, $a;"
             "store.8 $s0+8, $b;store.8 $s0+16, v51;store.8 $s0+24, v52;"
             "store.8 $s0+32, v53;store.8 $s0+40, v54;"},
    {.name = "{READ}",
     .text = "v55:i64 = and v50, 44;v56:ptr = ptradd $s0, v55;"
             "v57:i64 = load.4u v56 align 4;ret v57"},
    {.name = "{WALK}",
     .text = "{FILL}br b1(0);b1(v10:i64):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;"},
    /* ... v15 the address of the round's element */
    {.name = "{WALK_WORDS}",
     .text = "{WALK}v14:i64 = mul v10, 4;v15:ptr = ptradd $s0, v14;"},
    {.name = "{WALK_BYTES}", .text = "{WALK}v15:ptr = ptradd $s0, v10;"},
    {.name = "{WALK_END}",
     .text = "v13:i64 = add v10, 1 nsw;br b1(v13);b3:;{READ}"},
    /* loops that several shapes share: the conditions that would make a count wrap have a shape of their own */
    {.name = "{COUNTED}",
     .text = "v8:i64 = and $a, 7;v9:i64 = add v8, $0;br b1($0, $b);"
             "b1(v10:i64, v11:i64):;v12:i32 = icmp.$1 v10, v9;brif v12, b2, b3;"
             "b2:;v19:i64 = xor v11, v10;v13:i64 = add v10, 1;br b1(v13, v19);"
             "b3:;ret v11"},
    {.name = "{COUNTED_DOWN}",
     .text = "v8:i64 = and $a, 7;v9:i64 = and $b, 7;br b1(v8, $b);"
             "b1(v10:i64, v11:i64):;v12:i32 = icmp.$0 v10, $1;brif v12, b2, b3;"
             "b2:;v19:i64 = xor v11, v10;v13:i64 = add v10, $2;br b1(v13, v19);"
             "b3:;ret v11"},
    {.name = "{FINAL}",
     .text = "v8:i64 = and $a, 3;br b1($3, $b);b1(v10:i64, v11:i64):;"
             "v12:i32 = icmp.$0 v10, v8;brif v12, b2, b3;b2:;v19:i64 = $1;"
             "v13:i64 = add v10, 1 nsw;br b1(v13, v19);b3:;ret $2"},
    {.name = "{DOWN}",
     .text = "v8:$T = and $x, 7;v9:$T = add v8, $0;v6:i32 = icmp.$1;"
             "brif v6, b5, b3;b5:;br b1($2, $b);b1(v10:$T, v11:i64):;"
             "v19:i64 = mul v11, 3;v13:$T = add v10, $3;"
             "v12:i32 = icmp.$4 v13, v9;brif v12, b2, b4;b2:;br b1(v13, v19);"
             "b4:;ret v19;b3:;ret $a"},
    {.name = "{DOWN_CONSTANTS}",
     .text = "br b1($0, $b);b1(v10:$T, v11:i64):;v19:i64 = mul v11, 3;"
             "v13:$T = add v10, $1;v12:i32 = icmp.ne v13, $2;brif v12, b2, b3;"
             "b2:;br b1(v13, v19);b3:;ret v19"},
});

constexpr auto shapes = std::to_array<Shape>({
    /* unroll: the whole loop */
    {.name = "unroll-top",
     .body = "{TOP}"
             "v19:i64 = $1;"
             "{TOP_END}",
     .pools = {"0|1|2|3|5", STEPS},
     .rewritten = {25},
     .pass = "unroll"},
    {.name = "unroll-bottom",
     .body = "{BOTTOM}"
             "v19:i64 = $1;"
             "{BOTTOM_END}",
     .pools = {"0|1|2|3|5", STEPS},
     .rewritten = {25},
     .pass = "unroll"},
    {.name = "unroll-condition",
     .body = "br b1($1, $a);b1(v10:$T, v11:i64):;v12:i32 = icmp.$0 v10, $3;"
             "brif v12, b2, b3;b2:;v19:i64 = mul v11, 3;v13:$T = add v10, $2;"
             "br b1(v13, v19);b3:;ret v11",
     .pools = {"slt|sle|sgt|sge|ult|ule|ugt|uge|ne", "0|-1|5", "1|-1|2|3",
               "0|3|4|-3"},
     .rewritten = {305, 305},
     .pass = "unroll"},
    {.name = "unroll-leaves",
     .body = "br b1(0);b1(v10:i64):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i32 = icmp.$1 $a, v10;brif v14, b4, b5;"
             "b5:;v13:i64 = add v10, 1;br b1(v13);b4:;v15:i64 = add v10, $b;"
             "ret v15;b3:;ret $b",
     .pools = {"1|2|3|5", "eq|slt|ugt"},
     .rewritten = {12},
     .pass = "unroll"},
    {.name = "unroll-memory",
     .body = "{WALK_WORDS}"
             "v16:ptr = ptradd v15, $1;"
             "v17:i32 = load.4u v16 align 4;"
             "store.4 v15, v17 align 4;"
             "{WALK_END}",
     .pools = {"1|2|3|4", "4|16"},
     .rewritten = {8},
     .pass = "unroll",
     .slot = FILLED},
    /* unroll-branches */
    {.name = "unroll-branches",
     .body = "br b1($a, 0, $0);b1(v10:i64, v11:i64, v12:i64):;"
             "v13:i64 = and v10, 1;v14:i32 = icmp.ne v13, 0;brif v14, b2, b3;"
             "b2:;v15:i64 = add v11, v12;br b4(v15);b3:;"
             "v16:i64 = xor v11, v12;br b4(v16);b4(v17:i64):;"
             "v18:i64 = lshr v10, 1;v19:i64 = add v12, $1;"
             "v20:i32 = icmp.eq v18, 0;brif v20, b7, b5;b5:;"
             "v21:i32 = icmp.$2 v19, 15;brif v21, b6, b8;b6:;"
             "br b1(v18, v17, v19);b7:;br b9;b8:;br b9;b9:;"
             "v22:i64 = add v17, v19;ret v22",
     .pools = {"0|1|15", "5|7|8", "slt|sle|ult|ne"},
     .rewritten = {29},
     .pass = "unroll-branches"},
    /* loop-entry-fold */
    {.name = "entry-fold",
     .body = "br b1($0, $a);b1(v10:i64, v11:i64):;v12:i32 = icmp.$1 v10, $2;"
             "brif v12, b2, b3;b2:;v19:i64 = mul v11, 3;v13:i64 = add v10, 1;"
             "br b1(v13, v19);b3:;ret v11",
     .pools = {"0|1|3|-1", "slt|sle|ult|ne|eq|sgt", "0|1|3"},
     .rewritten = {39},
     .pass = "loop-entry-fold"},
    /* unroll-counted: rounds in a row while that many are left */
    {.name = "unroll-counted",
     .body = "{COUNTED}",
     .pools = {"0|-3|-4|9223372036854775803|-9223372036854775808",
               "slt|ult|ne"},
     .rewritten = {15},
     .pass = "unroll-counted"},
    {.name = "unroll-counted-through",
     .body = "{COUNTED}",
     .pools = {"0|-9|9223372036854775799|-9223372036854775808", "sle|ule"},
     .rewritten = {8},
     .pass = "unroll-counted"},
    {.name = "unroll-counted-down",
     .body = "{COUNTED_DOWN}",
     .pools = {"sgt|sge", "v9|0", "-1|-2"},
     .rewritten = {8},
     .pass = "unroll-counted"},
    {.name = "unroll-counted-down-unsigned",
     .body = "{COUNTED_DOWN}",
     .pools = {"ugt", "v9|0", "-1"},
     .rewritten = {2},
     .pass = "unroll-counted"},
    {.name = "unroll-counted-down-equal",
     .body = "{COUNTED_DOWN}",
     .pools = {"ne", "0|-2", "-1"},
     .rewritten = {2},
     .pass = "unroll-counted"},
    /* unroll-two: vector rounds */
    {.name = "unroll-two",
     .body = "v8:i64x2 = vsplat $a;br b1($0, v8);b1(v10:i64, v11:i64x2):;"
             "v12:i32 = icmp.$1 v10, $2;brif v12, b2, b3;b2:;"
             "v14:i64x2 = vsplat v10;v19:i64x2 = $3 v11, v14;"
             "v13:i64 = add v10, 1;br b1(v13, v19);b3:;v15:i64 = vreduce v11;"
             "ret v15",
     .pools = {"0|-1|-2", "slt|sle|ult|ule", "7|8|9", "add|xor"},
     .rewritten = {24},
     .pass = "unroll-two"},
    /* rotate-loops, delete-loops */
    {.name = "rotate",
     .body = "v8:i64 = and $a, 3;br b1(0, $b);b1(v10:i64, v11:i64):;"
             "v12:i32 = icmp.$0 v10, $1;brif v12, b2, b3;b2:;"
             "v19:i64 = xor v11, v10;v13:i64 = add v10, 1;"
             "br b1(v13, v19);b3:;ret $2",
     .pools = {"slt|sle|ult|ne", "v8|3|0", "v11|v10|$b"},
     .rewritten = {36},
     .pass = "rotate-loops"},
    {.name = "delete-unread",
     .body = "v8:i64 = and $a, 3;br b1(0, $b);b1(v10:i64, v11:i64):;"
             "v12:i32 = icmp.$0 v10, v8;brif v12, b2, b3;b2:;"
             "v19:i64 = xor v11, v10;v13:i64 = add v10, 1;"
             "br b1(v13, v19);b3:;ret $a",
     .pools = {"slt|sle|ult|ne"},
     .rewritten = {3},
     .pass = "delete-loops"},
    {.name = "delete-final",
     .body = "{FINAL}",
     .pools = {"slt|sle|ult", "add v11, 3|sub v11, 3|add v11, $b", "v11|v10",
               "0|1|2"},
     .rewritten = {36},
     .pass = "delete-loops"},
    {.name = "delete-final-equal",
     .body = "{FINAL}",
     .pools = {"ne", "add v11, 3|sub v11, 3|add v11, $b", "v11|v10", "0"},
     .rewritten = {6},
     .pass = "delete-loops"},
    /* what a loop does not change goes in front */
    {.name = "hoist-value",
     .body = "{BOTTOM}"
             "v14:i64 = $1;v19:i64 = xor v11, v14;"
             "{BOTTOM_END}",
     .pools = {"1|2|3", "mul $a, $b|sdiv $a, 3|udiv $a, $b|add $a, $b nsw|"
                        "shl $a, $b|sub $b, $a"},
     .rewritten = {18},
     .pass = "hoist-loop-values"},
    {.name = "hoist-value-top",
     .body = "{TOP}"
             "v14:i64 = $1;v19:i64 = xor v11, v14;"
             "{TOP_END}",
     .pools = {"0|1|3", "mul $a, $b|sdiv $a, 3|udiv $a, $b|"
                        "mul $a, $b nsw|add $a, $b nsw"},
     .rewritten = {13},
     .pass = "hoist-loop-values"},
    {.name = "hoist-constant",
     .body = "{TOP}"
             "v19:i64 = $1 v11, $2;"
             "{TOP_END}",
     .pools = {"0|1|3", "add|xor|mul", "4294967297|74565|-4294967298"},
     .rewritten = {18},
     .pass = "hoist-loop-constants"},
    {.name = "hoist-load",
     .body = "{FILL}"
             "br b1(0, 0);b1(v10:i64, v11:i64):;"
             "v14:ptr = ptradd $s0, 8;v15:i64 = load.4u v14 align 4;"
             "v19:i64 = add v11, v15;v16:ptr = ptradd $s0, $1;"
             "store.$2 v16, v11 align 1;v13:i64 = add v10, 1;"
             "v12:i32 = icmp.slt v13, $0;brif v12, b2, b3;b2:;"
             "br b1(v13, v19);b3:;ret v19",
     .pools = {"1|2|3", "0|3|4|5|8|11|12|16", "1|4|8"},
     .rewritten = {42},
     .pass = "hoist-loop-loads",
     .slot = FILLED},
    {.name = "carry-load",
     .body = "{FILL}"
             "br b1(0);b1(v10:i64):;v14:ptr = ptradd $s0, 8;"
             "v15:i32 = load.4u v14 align 4;v17:i32 = add v15, $c;"
             "store.4 v14, v17 align 4;v16:ptr = ptradd $s0, $1;"
             "store.$2 v16, $d align 1;v13:i64 = add v10, 1;"
             "v12:i32 = icmp.slt v13, $0;brif v12, b2, b3;b2:;br b1(v13);"
             "b3:;"
             "{READ}",
     .pools = {"1|2|3", "0|4|5|7|8|11|12", "1|4"},
     .rewritten = {27},
     .pass = "loop-carried-loads",
     .slot = FILLED},
    {.name = "hoist-address",
     .body = "{FILL}"
             "v8:i32 = and $c, 1;br b1(0, 0);b1(v10:i64, v11:i64):;"
             "v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i64 = ext.4s v8;v15:i64 = mul v14, $1;"
             "v16:ptr = ptradd $s0, v15;v17:ptr = ptradd v16, v10;"
             "v18:i64 = load.1u v17;v19:i64 = add v11, v18;"
             "v13:i64 = add v10, 1;br b1(v13, v19);b3:;ret v11",
     .pools = {"0|1|3", "1|4|24"},
     .rewritten = {9},
     .pass = "hoist-loop-addresses",
     .slot = FILLED},
    /* the counter and the addresses made of it */
    {.name = "loop-base",
     .body = "{FILL}"
             "v7:ptr = ptradd $s0, 16;v8:i32 = and $c, 3;"
             "br b1(0, 0);b1(v10:i32, v11:i64):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i32 = $1 nsw;v15:i64 = ext.4s v14;"
             "v16:i64 = mul v15, $2;v17:ptr = ptradd v7, v16;"
             "v18:i64 = load.1u v17;v19:i64 = add v11, v18;"
             "v13:i32 = add v10, 1 nsw;br b1(v13, v19);b3:;ret v11",
     .pools = {"1|3", "add v10, v8|sub v10, v8|add v10, 1|sub v8, v10", "1|4"},
     .rewritten = {12},
     .pass = "loop-bases",
     .slot = FILLED},
    /* a stride of either sign; a counter that goes up or down, by one or two; terms and a constant */
    {.name = "strided-index",
     .body = "v7:i32 = and $c, 7;v8:i32 = sub v7, 3;v9:i32 = and $d, 1023;"
             "br b1(0, $1, 0);b1(v20:i32, v10:i32, v11:i64):;"
             "v12:i32 = icmp.slt v20, $0;brif v12, b2, b3;b2:;"
             "v14:i32 = mul v10, v8 nsw;v15:i32 = $2 nsw;"
             "v16:i32 = add v15, $3 nsw;v17:i64 = ext.4s v16;"
             "v18:i64 = mul v11, 3;v19:i64 = xor v18, v17;"
             "v13:i32 = $4 nsw;v21:i32 = add v20, 1;br b1(v21, v13, v19);"
             "b3:;ret v11",
     .pools = {"1|3", "0|5|-1", "add v14, v9|sub v14, v9|add v9, v14", "0|1|-2",
               "add v10, 1|add v10, -2|sub v10, 1"},
     .rewritten = {162},
     .pass = "strided-indexes"},
    {.name = "strided-index-wide",
     .body = "v8:i64 = $1;br b1(0, 0, 0);b1(v20:i64, v10:$T, v11:i64):;"
             "v12:i32 = icmp.slt v20, $0;brif v12, b2, b3;b2:;"
             "v14:i64 = $2;v17:i64 = mul v14, v8;v19:i64 = xor v11, v17;"
             "v13:$T = add v10, 1 nsw;v21:i64 = add v20, 1;"
             "br b1(v21, v13, v19);b3:;ret v11",
     .pools = {"1|3", "add $a, $b|not $a", "ext.4s v10"},
     .rewritten = {0, 4},
     .pass = "strided-indexes"},
    {.name = "induction-offset",
     .body = "v8:i32 = and $c, 3;br b1($0, 0);b1(v10:i32, v11:i64):;"
             "v12:i32 = icmp.$1 v10, $2;"
             "brif v12, b2, b3;b2:;v14:i64 = ext.$3 v10;v15:i64 = mul v14, $4;"
             "v19:i64 = xor v11, v15;v13:i32 = add v10, $5;br b1(v13, v19);"
             "b3:;ret v11",
     .pools = {"0|2", "slt|ult|ule", "3|4|v8", "4u|4s", "4|12|32", "1|1 nsw|2"},
     .rewritten = {128},
     .pass = "induction-offsets"},
    /* near the end of the counter's range; the second counter ends a loop that wraps */
    {.name = "induction-offset-wraps",
     .body = "br b1($0, 0, 0);b1(v10:i32, v11:i64, v20:i64):;"
             "v12:i32 = icmp.$1, $2;brif v12, b2, b3;b2:;"
             "v14:i64 = ext.$3 v10;v15:i64 = mul v14, 12;"
             "v19:i64 = xor v11, v15;v22:i32 = icmp.slt v20, 4;"
             "brif v22, b4, b5;b4:;v21:i64 = add v20, 1;"
             "v13:i32 = add v10, $4;br b1(v13, v19, v21);b5:;ret v19;b3:;"
             "ret v11",
     .pools = {"2147483640|-6", "slt v10|ult v10|ule v10",
               "2147483647|2147483645|-1|-3", "4u|4s", "1|3|7"},
     .rewritten = {50},
     .pass = "induction-offsets"},
    {.name = "induction-offset-any",
     .body = "v8:i32 = and $c, 3;v9:i32 = $0;br b1(0, 0);"
             "b1(v10:i32, v11:i64):;v12:i32 = icmp.slt v10, v9;"
             "brif v12, b2, b3;b2:;v14:i64 = ext.4s v10;v15:i64 = mul v14, $1;"
             "v19:i64 = xor v11, v15;v13:i32 = add v10, 1;br b1(v13, v19);"
             "b3:;ret v11",
     .pools = {"add v8, 0|sub v8, 2|xor v8, -2147483648", "4|12|32"},
     .rewritten = {9},
     .pass = "induction-offsets"},
    {.name = "pointer-induction",
     .body = "{FILL}"
             "v7:ptr = ptradd $s0, 24;br b1($2, v7, 0);b1(v10:$T, v20:ptr, "
             "v11:i64):;"
             "v12:i32 = icmp.slt v10, $0;brif v12, b2, b3;b2:;"
             "v18:i64 = load.1u v20;v19:i64 = add v11, v18;"
             "v21:ptr = ptradd v20, $1;v13:$T = add v10, 1 nsw;"
             "br b1(v13, v21, v19);b3:;ret v11",
     .pools = {"0|1|3", "1|4|-4|10", "0|1"},
     .rewritten = {12, 12},
     .pass = "pointer-inductions",
     .slot = FILLED},
    {.name = "increment-sink",
     .body = "v14:$T = $0 $x, $1;v15:$T = xor $x, $y;v16:$T = mul $x, 3;"
             "v17:$T = xor v15, v16;v18:$T = xor v17, v14;$r v18",
     .pools = {"add|sub", "1|-1|8"},
     .rewritten = {6, 6},
     .pass = "increment-sink"},
    /* the products that wrap around too, whose loops stay */
    {.name = "scaled-test",
     .body = "br b1($0, 0, 0);b1(v10:$T, v11:$T, v20:i32):;v12:$T = $1;"
             "v13:i32 = icmp.$2 v12, $3;brif v13, b2, b3;b2:;"
             "v14:$T = add v11, v10;v22:i32 = icmp.slt v20, 4;"
             "brif v22, b4, b5;b4:;v21:i32 = add v20, 1;"
             "v15:$T = add v10, $4;br b1(v15, v14, v21);b5:;$r v14;"
             "b3:;$r v11",
     .pools = {"0|1|5", "shl v10, 2|mul v10, 3|mul v10, 1000000000",
               "slt|sle|ult|ule", "1|8|13|1000000001|2147483646", "1|3"},
     .rewritten = {360, 271},
     .pass = "scaled-tests"},
    {.name = "step-compare",
     .body = "v14:i32 = icmp.$0 $x, $1;v15:$T = $2;"
             "brif v14, b1, b2;b1:;$r v15;b2:;v16:$T = xor v15, 1;$r v16",
     .pools = {CONDITIONS, "0|-1|1|-5|2147483647|-2147483648",
               "add $x, 1|sub $x, 1|add $x, 1 nsw|sub $x, 1 nsw"},
     .rewritten = {96, 44},
     .pass = "step-compare"},
    /* the counter is read by the test alone; behind a first test, or without one */
    {.name = "count-down",
     .body = "{DOWN}",
     .pools = {"0|-3",
               "slt $2, v9|ult $2, v9|sle $2, v9|"
               "ne $2, v9|eq $a, $a|slt 0, v9|sle 1, v9|slt -1, v9",
               "0|1|-3", "1|2", "slt|sle"},
     .rewritten = {16, 16},
     .pass = "count-down"},
    {.name = "count-down-unsigned",
     .body = "{DOWN}",
     .pools = {"0",
               "slt $2, v9|ult $2, v9|sle $2, v9|"
               "ne $2, v9|eq $a, $a|slt 0, v9|sle 1, v9|slt -1, v9",
               "0|1|-3", "1|2", "ult"},
     .rewritten = {4, 4},
     .pass = "count-down"},
    {.name = "count-down-not-equal",
     .body = "{DOWN}",
     .pools = {"0|-3", "slt $2, v9", "0|1|-3", "1", "ne"},
     .rewritten = {6, 6},
     .pass = "count-down"},
    {.name = "count-down-not-equal-unsigned",
     .body = "{DOWN}",
     .pools = {"0", "ult $2, v9", "0|1|-3", "1", "ne"},
     .rewritten = {3, 3},
     .pass = "count-down"},
    {.name = "count-down-constants",
     .body = "br b1($0, $b);b1(v10:$T, v11:i64):;v19:i64 = mul v11, 3;"
             "v13:$T = add v10, $1;v12:i32 = icmp.$2 v13, $3;"
             "brif v12, b2, b3;b2:;br b1(v13, v19);b3:;ret v19",
     .pools = {"0|1|6|-3", "1|-1|2|-3", "slt|sle|ult|sgt|sge", "0|3|6"},
     .rewritten = {24, 24},
     .pass = "count-down"},
    {.name = "count-down-equal",
     .body = "{DOWN_CONSTANTS}",
     .pools = {"0|1|-3", "1|3", "6"},
     .rewritten = {5, 5},
     .pass = "count-down"},
    {.name = "count-down-equal-below",
     .body = "{DOWN_CONSTANTS}",
     .pools = {"6|7", "-1|-2|-3", "0|-2"},
     .rewritten = {4, 4},
     .pass = "count-down"},
    {.name = "narrow-parameter",
     .body = "v8:i64 = ext.$1 $c;br b1(0, v8);b1(v10:i64, v11:i64):;"
             "v14:i32 = trunc v11;v15:i32 = mul v14, 3;v19:i64 = ext.$1 v15;"
             "v13:i64 = add v10, 1;v12:i32 = icmp.slt v13, $0;"
             "brif v12, b2, b3;b2:;br b1(v13, v19);b3:;ret v19",
     .pools = {"1|2|3", "4u|4s"},
     .rewritten = {6},
     .pass = "narrow-parameters"},
    {.name = "dead-parameter",
     .body = "br b1(0, $a, $b, 2);"
             "b1(v10:i64, v11:i64, v20:i64, v21:i64):;v19:i64 = $1 v11, v10;"
             "v13:i64 = add v10, 1;v12:i32 = icmp.slt v13, $0;"
             "brif v12, b2, b3;b2:;br b1(v13, v19, v21, v20);b3:;ret v19",
     .pools = {"1|2|3", "add|mul"},
     .rewritten = {6},
     .pass = "dead-params"},
    /* the vectorizer: four rounds at a time, or eight of bytes */
    {.name = "vector-element",
     .body = "{WALK_WORDS}"
             "v17:i32 = load.4u v15 align 4;v18:i32 = $1;"
             "store.4 v15, v18 align 4;"
             "{WALK_END}",
     .pools = {"3|4|5|8|9", "add v17, $c|sub $c, v17|mul v17, 3|xor v17, $c|"
                            "shl v17, 5|ashr v17, 3|lshr v17, 3"},
     .rewritten = {35},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-distance",
     .body = "{WALK}"
             "v14:i64 = mul v10, 4;v7:ptr = ptradd $s0, 16;"
             "v15:ptr = ptradd v7, v14;v16:ptr = ptradd v15, $1;"
             "v17:i32 = load.4u v16 align 4;v18:i32 = add v17, $c;"
             "store.4 v15, v18 align 4;"
             "{WALK_END}",
     .pools = {"4|5|8", "-16|-12|-8|-4|0"},
     .rewritten = {6},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-distance-up",
     .body = "{WALK_WORDS}"
             "v16:ptr = ptradd v15, $1;"
             "v17:i32 = load.4u v16 align 4;v18:i32 = add v17, $c;"
             "store.4 v15, v18 align 4;"
             "{WALK_END}",
     .pools = {"4|5|8", "4|8|12|16"},
     .rewritten = {12},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-store-first",
     .body = "{FILL}"
             "v7:ptr = ptradd $s0, 16;br b1(0, $c);"
             "b1(v10:i64, v11:i32):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i64 = mul v10, 4;"
             "v15:ptr = ptradd v7, v14;v16:ptr = ptradd v15, $1;"
             "v20:i32 = trunc v10;v21:i32 = add v20, $d;"
             "store.4 v15, v21 align 4;v17:i32 = load.4u v16 align 4;"
             "v19:i32 = add v11, v17;v13:i64 = add v10, 1 nsw;"
             "br b1(v13, v19);b3:;$r32 v11",
     .pools = {"4|8", "-16|-12|-8|-4|0|4"},
     .rewritten = {6},
     .pass = "vectorize",
     .slot = FILLED},
    /* compared at run time: the pass does not see that the distance is a constant, which Z3 needs */
    {.name = "vector-distance-any",
     .body = "{FILL}"
             "v6:i64 = and $b, 0;v8:i64 = add v6, $1;v7:ptr = ptradd $s0, $2;"
             "v9:ptr = ptradd $s0, v8;"
             "br b1(0);b1(v10:i64):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i64 = mul v10, 4;"
             "v15:ptr = ptradd v7, v14;v16:ptr = ptradd v9, v14;"
             "v17:i32 = load.4u v16 align 1;"
             "store.4 v15, v17 align 4;"
             "v13:i64 = add v10, 1 nsw;br b1(v13);b3:;"
             "v57:i64 = load.8u $s0+$3;ret v57",
     .pools = {"8", "0|8|12|13", "0|4|12", "16|24"},
     .rewritten = {24},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-counter",
     .body = "{FILL}"
             "v7:ptr = ptradd $s0, 8;br b1($1);b1(v10:i32):;"
             "v12:i32 = icmp.$2 v10, $0;"
             "brif v12, b2, b3;b2:;v20:i64 = ext.4s v10;v14:i64 = mul v20, 4;"
             "v15:ptr = ptradd v7, v14;v18:i32 = $3;"
             "store.4 v15, v18 align 4;v13:i32 = add v10, 1 nsw;"
             "br b1(v13);b3:;"
             "{READ}",
     .pools = {"4|5|7", "0|1|-2", "slt|sle|ne",
               "add v10, $c|mul v10, 3|xor v10, $c"},
     .rewritten = {81},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-down",
     .body = "{FILL}"
             "br b1($0);b1(v10:i64):;v12:i32 = icmp.$1 v10, $2;"
             "brif v12, b2, b3;b2:;v14:i64 = mul v10, 4;"
             "v15:ptr = ptradd $s0, v14;v17:i32 = load.4u v15 align 4;"
             "v18:i32 = sub $c, v17;store.4 v15, v18 align 4;"
             "v13:i64 = add v10, -1 nsw;br b1(v13);b3:;"
             "{READ}",
     .pools = {"3|4|8", "sgt|sge|ne", "0|1"},
     .rewritten = {18},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-sum",
     .body = "{FILL}"
             "br b1(0, $c);b1(v10:i64, v11:i32):;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v14:i64 = mul v10, 4;"
             "v15:ptr = ptradd $s0, v14;v17:i32 = load.4u v15 align 4;"
             "v18:i32 = $1;v19:i32 = $2 v11, v18;v13:i64 = add v10, 1 nsw;"
             "br b1(v13, v19);b3:;$r32 v11",
     .pools = {"3|4|5|8", "or v17, 0|xor v17, $d|add v17, 1",
               "add|xor|or|and|sub"},
     .rewritten = {60},
     .pass = "vectorize",
     .slot = FILLED},
    /* an address made of a pointer's number, in sums that keep it and sums that wrap (SPEC-vir 6.3) */
    {.name = "vector-integer-address",
     .body = "{FILL}"
             "v8:i64 = p2i $s0:ptr;v9:i64 = add v8, 44;br b1(0);"
             "b1(v10:i64):;v12:i32 = icmp.slt v10, $0;brif v12, b2, b3;b2:;"
             "v14:i64 = $1;v20:i64 = $2;v15:ptr = i2p v20;"
             "v17:i32 = load.4u v15 align 4;v18:i32 = add v17, $c;"
             "store.4 v15, v18 align 4;"
             "{WALK_END}",
     .pools = {"4|5|8", "mul v10, 4|shl v10, 2",
               "add v8, v14|add v14, v8|sub v9, v14"},
     .rewritten = {18},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-bytes",
     .body = "{WALK_BYTES}"
             "v17:i32 = load.1u v15;v18:i32 = $1;store.1 v15, v18;"
             "{WALK_END}",
     .pools = {"8|9|16", "add v17, $c|xor v17, $c|and v17, $c|sub v17, 1"},
     .rewritten = {12},
     .pass = "vectorize",
     .slot = FILLED},
    {.name = "vector-rest",
     .body = "{FILL}"
             "br b1(0);b1(v10:i64) short:;v12:i32 = icmp.slt v10, $0;"
             "brif v12, b2, b3;b2:;v15:ptr = ptradd $s0, v10;"
             "v17:i32 = load.1u v15;v18:i32 = $1;store.1 v15, v18;"
             "v13:i64 = add v10, 1 nsw;br b1(v13);b3:;v55:i64 = load.8u $s0;"
             "v56:i64 = load.8u $s0+8;v57:i64 = xor v55, v56;ret v57",
     .pools = {"4|5|8", "add v17, $c|xor v17, $c|and v17, $c|sub v17, 1"},
     .rewritten = {12},
     .pass = "vectorize-rest",
     .slot = FILLED},
});

} // namespace

const Fragment *const loop_fragments = fragments.data();
const uint32_t loop_fragment_count = fragments.size();
const Shape *const loop_shapes = shapes.data();
const uint32_t loop_shape_count = shapes.size();

} // namespace virtest
