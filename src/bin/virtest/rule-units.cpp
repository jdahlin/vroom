/*
 * virtest --rules: for the simplifier's rules (vir/pass/simplify/rules.cpp, lanes.cpp), functions of a few
 * instructions that they rewrite, each with many constants, conditions, widths and flags.  Written before and after the
 * pass in the form of `v++ -fvir-dump-after=all`: virprove proves each for every argument, and here
 * the interpreter runs it on a few.  A rule looks at its constants, so a proof is for those tried here and for no others: the pools below hold
 * the ends of each range and the values on both sides of a rule's own limits.
 */
#include <algorithm>
#include <array>
#include <setjmp.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "common/buffer.h"
#include "common/fail.h"
#include "common/span.h"
#include "rule-shape.h"
#include "rule-units.h"
#include "vir/build.h"
#include "virtest.h"

import vir;

namespace virtest
{
namespace
{

constexpr uint32_t SEEDS = 64; /* the runs of each before and after */

/* virprove-loops' --unroll: how often a run may be in one block */
constexpr uint32_t UNROLLED = 10;

constexpr const char *CONSTANTS_32 =
    "0|1|2|3|8|31|127|255|256|65535|-1|-2|-8|2147483647|-2147483648";
constexpr const char *CONSTANTS_64 =
    "0|1|2|3|8|63|255|65535|-1|-8|2147483647|2147483648|4294967295|"
    "4294967296|-2147483648|-2147483649|-4294967296|9223372036854775807|"
    "-9223372036854775808";
constexpr const char *COUNTS_32 = "0|1|8|15|16|24|30|31|32|33";
constexpr const char *COUNTS_64 = "0|1|8|31|32|33|56|62|63|64|65";
constexpr const char *EXTENSIONS = "1u|1s|2u|2s|4u|4s";
constexpr const char *LONG_EXTENSIONS = "1u|1s|2u|2s|4u|4s|8u|8s";
constexpr const char *NO_WRAP = "| nsw| nuw| nsw nuw";
constexpr const char *EDGES =
    "0|1|-1|2|100|-100|2147483647|2147483648|-2147483648|-2147483649|"
    "4294967295|4294967296";
constexpr const char *PRODUCT_EDGES =
    "0|1|-1|2|100|-100|2147483647|2147483648|-2147483648|-2147483649|"
    "4294967295|4294967296|6|7|-6|-7|9223372036854775807";
constexpr const char *OPAQUE_LANES =
    "v40:i64x2 = vsplat $a;v41:i64x2 = vinsert v40, $b, 1;v5:i64x2 = not v41";

constexpr auto shapes = std::to_array<Shape>({
    /* constants */
    {.name = "fold",
     .body = "v9:$T = $0 $1:$T, $2;$r v9",
     .pools = {"add|sub|mul|and|or|xor|sdiv|udiv|srem|urem", "$C", "$C"},
     /* (0 / 0 and 0 % 0: undefined before) */
     .rewritten = {3536, 2192},
     .uncompared = {4, 4}},
    {.name = "fold-shift",
     .body = "v9:$T = $0 $1:$T, $2;$r v9",
     .pools = {"shl|lshr|ashr", "$C", "$S"},
     .rewritten = {627, 450}},
    {.name = "fold-unary",
     .body = "v9:$T = $0 $1:$T;$r v9",
     .pools = {"neg|not", "$C"},
     .rewritten = {38, 30}},
    {.name = "fold-compare",
     .body = "v9:i32 = icmp.$0 $1:$T, $2:$T;$r32 v9",
     .pools = {CONDITIONS, "$C", "$C"},
     .rewritten = {3610, 2250}},
    {.name = "fold-ext",
     .body = "v9:$T = ext.$0 $1:$T;$r v9",
     .pools = {EXTENSIONS, "$C"},
     .rewritten = {114, 90}},
    {.name = "fold-ext-wide",
     .body = "v9:i64 = ext.$0 $1:i32;ret v9",
     .pools = {EXTENSIONS, CONSTANTS_32},
     .rewritten = {90}},
    {.name = "fold-trunc",
     .body = "v9:i32 = trunc $0:i64;$r32 v9",
     .pools = {CONSTANTS_64},
     .rewritten = {19}},
    /* x == k ? k : x */
    {.name = "choice-of-equal",
     .body = "v8:i32 = icmp.$0 $x, $1;v9:$T = select v8, $2, $x;$r v9",
     .pools = {"eq|ne", "$C", "$C"},
     .rewritten = {38, 30}},
    {.name = "choice-of-equal-right",
     .body = "v8:i32 = icmp.$0 $x, $1;v9:$T = select v8, $x, $2;$r v9",
     .pools = {"eq|ne", "$C", "$C"},
     .rewritten = {38, 30}},
    /* the extension of an index that a shift or a mask made small */
    {.name = "small-shifted-extended",
     .body = "v7:i64 = lshr v0, $0;v8:i32 = trunc v7;v9:i64 = ext.$1 v8;ret v9",
     .pools = {"31|32|33|34|49|63", "1s|1u|2s|2u|4s|4u"},
     .rewritten = {12}},
    {.name = "small-masked-extended",
     .body = "v7:i64 = and v0, $0;v8:i32 = trunc v7;v9:i64 = ext.$1 v8;ret v9",
     .pools = {"127|128|255|256|32767|65535|2147483647|2147483648|4294967295",
               "1s|1u|2s|2u|4s|4u"},
     .rewritten = {54}},
    /* one constant */
    {.name = "identity",
     .body = "v9:$T = $0 $x, $1;$r v9",
     .pools = {"add|sub|mul|and|or|xor|sdiv|udiv|srem|urem|shl|lshr|ashr",
               "$C"},
     .rewritten = {25, 22}},
    {.name = "identity-left",
     .body = "v9:$T = $0 $1:$T, $x;$r v9",
     .pools = {"add|sub|mul|and|or|xor|shl|lshr|ashr", "$C"},
     .rewritten = {99, 79}},
    {.name = "compare",
     .body = "v9:i32 = icmp.$0 $x, $1;$r32 v9",
     .pools = {CONDITIONS, "$C"},
     .rewritten = {6, 6}},
    {.name = "compare-left",
     .body = "v9:i32 = icmp.$0 $1:$T, $x;$r32 v9",
     .pools = {CONDITIONS, "$C"},
     .rewritten = {190, 150}},
    {.name = "compare-self",
     .body = "v9:i32 = icmp.$0 $x, $x;$r32 v9",
     .pools = {CONDITIONS},
     .rewritten = {10, 10}},
    /* two operations with a constant each */
    {.name = "add-chain",
     .body = "v8:$T = $0 $x, $1;v9:$T = $2 v8, $3;$r v9",
     .pools = {"add|sub", "$C", "add|sub", "$C"},
     .rewritten = {1444, 900}},
    {.name = "add-chain-flags",
     .body = "v8:$T = $0 $x, $1$4;v9:$T = $2 v8, $3$5;$r v9",
     .pools = {"add|sub", "$E", "add|sub", "$E", NO_WRAP, NO_WRAP},
     .rewritten = {1024, 1024},
     .uncompared = {198, 198}},
    {.name = "bitwise-chain",
     .body = "v8:$T = $0 $x, $1;v9:$T = $0 v8, $2;$r v9",
     .pools = {"and|or|xor", "$C", "$C"},
     .rewritten = {1083, 675}},
    {.name = "shift-chain",
     .body = "v8:$T = $0 $x, $1;v9:$T = $2 v8, $3;$r v9",
     .pools = {"shl|lshr|ashr", "$S", "shl|lshr|ashr", "$S"},
     .rewritten = {345, 296}},
    {.name = "shift-chain-flags",
     .body = "v8:$T = $0 $x, $1$3;v9:$T = $0 v8, $2$4;$r v9",
     .pools = {"shl", "1|8|31", "1|8|31", NO_WRAP, NO_WRAP},
     .rewritten = {144, 64}},
    {.name = "shift-chain-exact",
     .body = "v8:$T = $0 $x, $1$3;v9:$T = $0 v8, $2$4;$r v9",
     .pools = {"lshr|ashr", "1|8|31", "1|8|31", "| exact", "| exact"},
     .rewritten = {72, 52}},
    {.name = "shift-sign-bits",
     .body = "v8:$T = ashr $x, $U$0;v9:$T = lshr v8, $U$1;$r v9",
     .pools = {"| exact", "| exact"},
     .rewritten = {4, 4}},
    {.name = "scaled-sum",
     .body = "v8:$T = $0 $x, $1;v9:$T = $2;$r v9",
     .pools = {"add|sub|mul", "$C",
               "mul v8, 3|mul v8, -8|mul v8, 255|shl v8, 1|shl v8, 31|"
               "shl v8, 32"},
     .rewritten = {237, 175}},
    {.name = "scaled-sum-of-product",
     .body = "v7:$T = mul $x, $0;v8:$T = $1 v7, $2;v9:$T = mul v8, $3;$r v9",
     .pools = {"3|-8|65535", "add|sub", "1|-1|255", "3|-8|65535"},
     .rewritten = {54, 54}},
    {.name = "scaled-sum-flags",
     .body = "v8:$T = $0 $x, $1$2;v9:$T = $3$4;$r v9",
     .pools = {"add|sub|mul", "1|-5|7", NO_WRAP,
               "mul v8, 3|mul v8, -8|shl v8, 1", NO_WRAP},
     .rewritten = {352, 352},
     .uncompared = {24, 24}},
    {.name = "scaled-sum-read-twice",
     .body = "v8:$T = $0 $x, $1;v9:$T = $2;v10:$T = xor v8, v9;$r v10",
     .pools = {"add|sub", "1|-5|255", "mul v8, 3|mul v8, -8|shl v8, 1"},
     .rewritten = {0, 0}},
    {.name = "self-difference",
     .body = "v8:$T = $0 $x, $1;v9:$T = sub $x, v8;$r v9",
     .pools = {"add|sub", "$C"},
     .rewritten = {38, 30}},
    /* comparisons of what was computed */
    {.name = "compare-sum",
     .body = "v8:$T = $0 $x, $1$4;v9:i32 = icmp.$2 v8, $3;$r32 v9",
     .pools = {"add|sub", "$E", CONDITIONS, "$C", "| nsw"},
     .rewritten = {704, 576}},
    {.name = "compare-stepped",
     .body = "v8:$T = add $x, $0$1;v9:i32 = icmp.$2 $3;$r32 v9",
     .pools = {"1|-1|2|-2", NO_WRAP, CONDITIONS, "v8, $y|$y, v8"},
     .rewritten = {16, 16}},
    {.name = "compare-stepped-read-twice",
     .body = "v8:$T = add $x, $0 nsw;v9:i32 = icmp.$1 $2;"
             "store.4 @g, v9 align 1;$r v8",
     .pools = {"1|-1", CONDITIONS, "v8, $y|$y, v8"},
     .rewritten = {0, 0}},
    {.name = "compare-extended",
     .body = "v8:i64 = ext.$0 $c;v9:i32 = icmp.$1 v8, $2;$r32 v9",
     .pools = {EXTENSIONS, CONDITIONS, EDGES},
     .rewritten = {374}},
    {.name = "compare-product",
     .body = "v7:i64 = ext.$0 $c;v8:i64 = $1;v9:i32 = icmp.$2 v8, $3;"
             "$r32 v9",
     .pools = {"1s|2u|4u|4s",
               "mul v7, 2|mul v7, 3|mul v7, 2147483648|mul v7, 2147483649|"
               "shl v7, 1|shl v7, 31|shl v7, 32",
               CONDITIONS, PRODUCT_EDGES},
     .rewritten = {3166}},
    {.name = "compare-product-of-long",
     .body = "v7:i64 = ext.$0 $a;v8:i64 = mul v7, $1;v9:i32 = icmp.$2 v8, $3;"
             "$r32 v9",
     .pools = {"4u|4s", "3|2147483648", CONDITIONS, "0|1|7|-7|4294967296"},
     .rewritten = {184}},
    {.name = "compare-negated",
     .body = "v8:i32 = icmp.$0 $x, $y;v9:i32 = $1;$r32 v9",
     .pools = {CONDITIONS, "xor v8, 1|icmp.eq v8, 0|icmp.ne v8, 0|"
                           "icmp.eq v8, 1|icmp.ne v8, 1"},
     .rewritten = {50, 50}},
    {.name = "compare-negated-float",
     .body = "v8:i32 = fcmp.$0 $e, $f;v9:i32 = $1;$r32 v9",
     .pools = {"oeq|une|olt|ole|ogt|oge|uno|one",
               "xor v8, 1|icmp.eq v8, 0|icmp.ne v8, 0|icmp.eq v8, 1"},
     .rewritten = {20}},
    {.name = "compare-boolean",
     .body = "v5:i32 = icmp.slt $x, $y;v6:i32 = icmp.ult $x, $y;v8:i32 = $0;"
             "v9:i32 = icmp.$1 v8, $2;$r32 v9",
     .pools = {"and v5, v6|or v5, v6|xor v5, v6|and v5, $c|or v5, $c|"
               "select $d, v5, v6|select $d, v5, 1|select $d, v5, 2|"
               "ext.1u v5|ext.1s v5|and $c, 1",
               "eq|ne", "0|1"},
     .rewritten = {23, 23}},
    /* a choice of two constants as steps from a boolean, compared again */
    {.name = "compare-boolean-steps",
     .body = "v5:i32 = icmp.slt $x, $y;v6:$T = ext.4u v5;v7:$T = shl v6, $0;"
             "v8:$T = add v7, $1;v9:i32 = icmp.$2 v8, $3;$r32 v9",
     .pools = {"0|1|3", "0|2|-1", CONDITIONS, "0|2|3|10"},
     .rewritten = {360, 360}},
    {.name = "exact-quotient",
     .body = "v8:$T = $0 exact;v9:$T = $1;$r v9",
     .pools = {"sdiv $x, 3|sdiv $x, 8|ashr $x, 3|ashr $x, 1|ashr $x, 30|"
               "ashr $x, 31",
               "mul v8, 3|mul v8, 8|shl v8, 3|shl v8, 1|shl v8, 30|"
               "shl v8, 31"},
     .rewritten = {8, 7}},
    {.name = "exact-quotient-negated",
     .body = "v7:$T = $0 exact;v8:$T = neg v7;v9:$T = $1;$r v9",
     .pools = {"sdiv $x, 3|sdiv $x, 8|ashr $x, 3",
               "mul v8, 3|mul v8, 8|shl v8, 3"},
     .rewritten = {5, 5}},
    {.name = "compare-quotient",
     .body = "v8:$T = $0 exact;v9:i32 = icmp.$1 v8, $2;$r32 v9",
     .pools = {"sdiv $x, 3|ashr $x, 3|ashr $x, 1", CONDITIONS, "0|1|-1"},
     .rewritten = {36, 36}},
    {.name = "compare-quotients",
     .body = "v7:$T = $0 $x, $1 exact;v8:$T = $0 $y, $2 exact;"
             "v9:i32 = icmp.$3 v7, v8;$r32 v9",
     .pools = {"sdiv|ashr", "3|8", "8", CONDITIONS},
     .rewritten = {20, 20}},
    /* (of i64 only eq and ne: Z3 does not finish with the order of two 64-bit quotients by 3) */
    {.name = "compare-quotients-by-3",
     .body = "v7:i32 = sdiv $c, 3 exact;v8:i32 = sdiv $d, 3 exact;"
             "v9:i32 = icmp.$0 v7, v8;$r32 v9",
     .pools = {CONDITIONS},
     .rewritten = {10}},
    {.name = "same-long-quotients-by-3",
     .body = "v7:i64 = sdiv $a, 3 exact;v8:i64 = sdiv $b, 3 exact;"
             "v9:i32 = icmp.$0 v7, v8;$r32 v9",
     .pools = {"eq|ne"},
     .rewritten = {2}},
    /* what branches say */
    {.name = "branch-compare",
     .body = "v8:i32 = icmp.$0 $x, $1;brif v8, b1, b2;b1:;"
             "v9:i32 = icmp.$2 $x, $3;$r32 v9;b2:;v10:i32 = icmp.$2 $x, $3;"
             "$r32 v10",
     .pools = {CONDITIONS, "0|5|-1|-5", CONDITIONS, "0|4|5|6|-1|-5"},
     .rewritten = {2312, 2312}},
    {.name = "branch-value",
     .body = "brif $x, b1, b2;b1:;v9:i32 = icmp.$0 $x, $1;$r32 v9;"
             "b2:;v10:i32 = icmp.$0 $x, $1;$r32 v10",
     .pools = {CONDITIONS, "0|1|-1"},
     .rewritten = {30, 30}},
    {.name = "branch-same",
     .body = "v8:i32 = icmp.$0 $x, $y;brif v8, b1, b2;b1:;"
             "v9:i32 = icmp.$1;$r32 v9;b2:;v10:i32 = icmp.$1;$r32 v10",
     .pools = {CONDITIONS,
               "eq $x, $y|ne $x, $y|slt $x, $y|sle $x, $y|sgt $x, $y|"
               "sge $x, $y|ult $x, $y|ule $x, $y|ugt $x, $y|uge $x, $y|"
               "slt $y, $x|sle $y, $x|ult $y, $x|ule $y, $x|ugt $y, $x|"
               "sge $y, $x"},
     .rewritten = {104, 104}},
    {.name = "branch-same-nested",
     .body = "v7:i32 = icmp.ne $x, 7;brif v7, b1, b2;b1:;"
             "v8:i32 = icmp.$0 $x, $y;brif v8, b2, b3;b2:;ret 5:i64;b3:;"
             "v6:i32 = icmp.eq $y, 9;brif v6, b4, b5;b4:;ret 6:i64;b5:;"
             "v9:i32 = icmp.$1 $x, $y;$r32 v9",
     .pools = {CONDITIONS, CONDITIONS},
     .rewritten = {44, 44}},
    {.name = "branch-address",
     .body = "v7:ptr = param 3.0;v8:i32 = icmp.$0 v7, 0:ptr;"
             "brif v8, b1, b2;b1:;v9:i32 = icmp.$1 v7, 0:ptr;$r32 v9;b2:;"
             "v10:i32 = icmp.$1 v7, 0:ptr;$r32 v10",
     .pools = {"eq|ne|ugt", "eq|ne|ule|ugt"},
     .rewritten = {12}},
    {.name = "compare-joined-boolean",
     .body = "v7:i32 = icmp.slt $x, $y;brif $d, b1, b2;b1:;br b3(v7);b2:;"
             "br b3($0);b3(v8:i32):;v9:i32 = icmp.$1 v8, $2;$r32 v9",
     .pools = {"0|1|2|$c", "eq|ne", "0|1"},
     .rewritten = {4, 4}},
    /* select */
    {.name = "select-boolean",
     .body = "v7:i32 = icmp.slt $x, $y;v9:i32 = select $0, $1;$r32 v9",
     .pools = {"$c|v7|$a", "1, 0|0, 1|1, 1|2, 1|-1, 0"},
     .rewritten = {7, 7}},
    {.name = "cancelling-pair",
     .body = "v8:$T = $0 $x, $y;v9:$T = $1 $2;$r v9",
     .pools = {"add|sub|and|or|xor", "add|sub|and|or|xor",
               "v8, $x|v8, $y|$x, v8|$y, v8"},
     .rewritten = {25, 25}},
    {.name = "order-greater-first",
     .body = "v7:i32 = icmp.$0 $x, $y;v8:i32 = icmp.$1 $2;"
             "v6:i32 = select v8, $3, $4;v9:i32 = select v7, 1, v6;$r32 v9",
     .pools = {CONDITIONS, CONDITIONS, "$x, $y|$y, $x", "-1|-2", "0|1"},
     .rewritten = {84, 84}},
    {.name = "order-less-first",
     .body = "v7:i32 = icmp.$0 $x, $y;v8:i32 = icmp.$1 $2;"
             "v9:i32 = select v7, $3, v8;$r32 v9",
     .pools = {CONDITIONS, CONDITIONS, "$x, $y|$y, $x", "-1|1|2"},
     .rewritten = {74, 74}},
    /* extensions and truncations */
    {.name = "ext",
     .body = "v9:i32 = ext.$0 $c;$r32 v9",
     .pools = {EXTENSIONS},
     .rewritten = {2}},
    {.name = "ext-whole",
     .body = "v9:i64 = ext.$0 $a;ret v9",
     .pools = {"8u|8s"},
     .rewritten = {2}},
    {.name = "ext-of-ext",
     .body = "v8:$T = ext.$0 $x;v9:$T = ext.$1 v8;$r v9",
     .pools = {EXTENSIONS, EXTENSIONS},
     .rewritten = {33, 35}},
    {.name = "ext-of-ext-wide",
     .body = "v8:i32 = ext.$0 $1;v9:i64 = ext.$2 v8;ret v9",
     .pools = {EXTENSIONS, "$c|$a", EXTENSIONS},
     .rewritten = {64}},
    {.name = "ext-of-ext-of-int",
     .body = "v8:i64 = ext.$0 $c;v9:$1 v8;$r32 v9",
     .pools = {EXTENSIONS, "i32 = ext.1u|i32 = ext.1s|i32 = ext.2u|"
                           "i32 = ext.2s|i32 = ext.4u|i32 = ext.4s|"
                           "i32 = trunc"},
     .rewritten = {42}},
    {.name = "ext-of-ext-to-long",
     .body = "v8:i64 = ext.$0 $c;v9:i64 = ext.$1 v8;ret v9",
     .pools = {EXTENSIONS, LONG_EXTENSIONS},
     .rewritten = {45}},
    {.name = "trunc-of-ext",
     .body = "v8:i64 = ext.$0 $a;v9:i32 = trunc v8;$r32 v9",
     .pools = {LONG_EXTENSIONS},
     .rewritten = {4}},
    {.name = "ext-of-small",
     .body = "v7:i32 = icmp.ult $x, $y;v8:$T = $0;v9:$T = ext.$1 v8;$r v9",
     .pools = {"and $x, 1|and $x, 127|and $x, 255|and $x, 256|and $x, -1|"
               "and $x, 65535|and $x, 2147483647|"
               "lshr $x, 24|ashr $x, 24|select v7, 1, 0|select v7, 1, 256",
               EXTENSIONS},
     .rewritten = {40, 47}},
    /* the sign copies of both operands are the result's */
    {.name = "ext-of-bitwise",
     .body = "v7:$T = ext.$0 $x;v8:$T = ext.$1 $y;v9:$T = $2;"
             "v10:$T = ext.$3 v9;$r v10",
     .pools = {"1s|2s|1u", "1s|2s|1u",
               "or v7, 1|or v7, 200|and v7, v8|xor v8, v7|add v7, v8",
               "1s|2s|1u"},
     .rewritten = {41, 41}},
    {.name = "trunc-high-half",
     .body = "v7:i64 = and $a, $0;v8:i64 = $1;v9:i32 = trunc v8;$r32 v9",
     .pools = {"-4294967296|-4294967295|-9223372036854775808|255",
               "or v7, $b|or $b, v7|xor v7, $b|add v7, $b|add $b, v7|"
               "sub $b, v7|sub v7, $b|and v7, $b"},
     .rewritten = {14}},
    {.name = "trunc-high-constant",
     .body = "v8:i64 = $0 $a, $1;v9:i32 = trunc v8;$r32 v9",
     .pools = {"or|xor|add|sub", "4294967296|4294967297"},
     .rewritten = {4}},
    {.name = "mask",
     .body = "v8:$T = $0;v9:$T = and v8, $1;$r v9",
     .pools = {"ext.1u $x|ext.1s $x|ext.2u $x|ext.4u $x|ext.4s $x|"
               "load.1u @g align 1|load.1s @g align 1|load.2u @g align 2",
               "1|127|255|256|65535|-1|2147483647"},
     .rewritten = {18, 30}},
    /* divisions of small numbers */
    {.name = "small-dividend",
     .body = "v8:$T = $0;v9:$T = $1 v8, $2;$r v9",
     .pools = {"and $x, 7|and $x, 8|and $x, -1|urem $x, 8|urem $x, 9|"
               "srem $x, 8|and $x, 2147483647",
               "sdiv|udiv|srem|urem", "7|8|9|2147483647"},
     .rewritten = {68, 68}},
    {.name = "small-dividend-extended",
     .body = "v7:i32 = and $c, $0;v8:$1 v7;v9:$2, $3;$4 v9",
     .pools = {"7|200|255|2147483647|-2147483648",
               "i64 = ext.1u|i64 = ext.1s|i64 = ext.2s|i64 = ext.4s|"
               "i64 = ext.4u",
               "i64 = sdiv v8|i64 = udiv v8|i64 = srem v8|i64 = urem v8",
               "8|201|256|2147483647|2147483648", "ret"},
     .rewritten = {376}},
    {.name = "small-dividend-truncated",
     .body = "v7:i64 = and $a, $0;v8:i32 = trunc v7;v9:i32 = $1 v8, $2;"
             "$r32 v9",
     .pools = {"7|2147483647|4294967295|4294967296", "sdiv|udiv|srem|urem",
               "8|2147483647"},
     .rewritten = {32}},
    {.name = "small-dividend-loaded",
     .body = "v8:$T = load.$0 @g align 1;v9:$T = $1 v8, $2;$r v9",
     .pools = {"1u|1s|2u|2s", "sdiv|udiv|srem|urem", "255|256|65535|65536"},
     .rewritten = {26, 26}},
    {.name = "small-shifted-out",
     .body = "v8:$T = $0;v9:$T = $1 v8, $2;$r v9",
     .pools = {"and $x, 255|and $x, 256|and $x, -1|urem $x, 256|urem $x, 257|"
               "load.1u @g align 1|load.1s @g align 1|load.2u @g align 1",
               "lshr|ashr", "7|8|9|15|16"},
     .rewritten = {52, 52}},
    {.name = "masked-field-shifted",
     .body = "v8:$T = and $x, $0;v9:$T = $1 v8, $2;$r v9",
     .pools = {"65280|64768|256|-256|2147483392|65281", "lshr|ashr", "8|7|9"},
     .rewritten = {9, 11}},
    {.name = "small-shifted-out-extended",
     .body = "v7:i32 = and $c, $0;v8:i64 = ext.$1 v7;v9:i64 = $2 v8, $3;ret v9",
     .pools = {"127|255|256", "1u|1s|2s|4u|4s", "lshr|ashr", "7|8"},
     .rewritten = {48}},
    {.name = "halved-counter",
     .body = "v6:$T = ext.$0 $x;v7:$T = $1;v8:$T = lshr v7, $U;"
             "v9:$T = add v7, v8;$r v9",
     .pools = {"1u|2u|4u|1s|4s",
               "mul v6, v6 nsw|mul v6, v6|add v6, 5 nsw|add v6, -5 nsw|"
               "add v6, v6 nuw|ext.1s v6|ext.4u v6|ext.1u v6"},
     .rewritten = {21, 29}},
    {.name = "halved-widened-counter",
     .body = "v6:i32 = ext.$0 $c;v5:i32 = add v6, $1;v7:i64 = ext.$2 v5;"
             "v8:i64 = mul v7, 3 nsw;v9:i64 = lshr v8, 63;ret v9",
     .pools = {"1u|2u|1s", "1|1 nsw|-1 nsw", "1s|2s|4s|4u"},
     .rewritten = {11}},
    {.name = "halved-loop-counter",
     .body = "br b1($0);b1(v6:$T):;v7:$T = lshr v6, $U;v8:$T = add v6, 1$1;"
             "v9:i32 = icmp.eq v8, 3;brif v9, b2, b3;b2:;$r v7;b3:;br b1(v8)",
     .pools = {"0|1|-2", "| nsw"},
     .rewritten = {6, 6}},
    /* memory */
    {.name = "store-of-ext",
     .body = "v9:$T = ext.$0 $x;store.$1 @g, v9 align $1;ret 0:i64",
     .pools = {EXTENSIONS, "1|2|4"},
     .rewritten = {12, 12}},
    {.name = "store-of-trunc",
     .body = "v9:i32 = trunc $a;store.$0 @g, v9 align $0;ret 0:i64",
     .pools = {"1|2|4"},
     .rewritten = {3}},
    {.name = "store-of-mask",
     .body = "v9:$T = and $x, $0;store.$1 @g, v9 align $1;ret 0:i64",
     .pools = {"127|255|256|511|65535|65536|-1|-256", "1|2|4"},
     .rewritten = {7, 7}},
    {.name = "ext-of-load",
     .body = "v8:$0 @g align 1;v9:$1 v8;$2 v9",
     .pools = {"i32 = load.1u|i32 = load.1s|i32 = load.2u|i32 = load.2s|"
               "i32 = load.4u",
               "i64 = ext.1u|i64 = ext.1s|i64 = ext.2u|i64 = ext.2s|"
               "i64 = ext.4u|i64 = ext.4s",
               "ret"},
     .rewritten = {19}},
    {.name = "ext-of-long-load",
     .body = "v8:i64 = load.$0 @g align 1;v9:$1 v8;$r32 v9",
     .pools = {"1u|1s|2u|2s|4u|4s|8u",
               "i32 = trunc|i32 = ext.1u|i32 = ext.1s|i32 = ext.2u|"
               "i32 = ext.2s|i32 = ext.4s"},
     .rewritten = {33}},
    {.name = "ext-of-load-read-twice",
     .body = "v8:i32 = load.$0 @g align 1;v9:i64 = ext.$1 v8;"
             "v7:i64 = ext.4u v8;v10:i64 = shl v7, 1;v11:i64 = xor v9, v10;"
             "ret v11",
     .pools = {"1u|1s|2u|4u", "1u|1s|2u|2s|4u|4s"},
     .rewritten = {4}},
    {.name = "ext-of-long-load-read-twice",
     .body = "v8:i64 = load.$0 @g align 1;v9:$1 v8;v7:i64 = ext.4u v9;"
             "v10:i64 = shl v7, 1;v11:i64 = xor v8, v10;ret v11",
     .pools = {"1s|2u|4s|8u",
               "i32 = trunc|i32 = ext.1u|i32 = ext.1s|i32 = ext.2u"},
     .rewritten = {9}},
    {.name = "ext-of-volatile-load",
     .body = "v8:i64 = load.$0 @g volatile align 1;v9:$1 v8;$r32 v9",
     .pools = {"1u|1s|2u|4s",
               "i32 = trunc|i32 = ext.1u|i32 = ext.1s|i32 = ext.2u"},
     .rewritten = {10}},
    /* addresses */
    {.name = "address-chain",
     .body = "v7:ptr = param 3.0;v8:ptr = ptradd v7, $0;v9:ptr = ptradd v8, $1;"
             "v10:i64 = p2i v9;ret v10",
     .pools = {"$C64", "$C64"},
     .rewritten = {361}},
    {.name = "slot-address",
     .body = "store.4 $s0, $c align 4;store.4 $s0+4, $d align 4;"
             "v8:ptr = ptradd $s0, $0;v9:$T = load.4u v8 align 4;$r v9",
     .pools = {"0|4"},
     .rewritten = {2, 2}},
    {.name = "slot-not-null",
     .body = "v9:i32 = icmp.$0 $1;$r32 v9",
     .pools = {"eq|ne", "$s0, 0:ptr|$s0+4, 0:ptr|$s0+8, 0:ptr"},
     .rewritten = {6}},
    {.name = "address-as-number",
     .body = "v7:ptr = param 3.0;v8:i64 = p2i v7;v9:ptr = i2p v8;"
             "store.4 v9, $c align 1;ret 0:i64",
     .rewritten = {1}},
    {.name = "address-of-object-as-number",
     .body = "store.4 $s0, 1:i32 align 4;v8:i64 = p2i $0:ptr;"
             "v9:ptr = i2p v8;v10:ptr = ptradd v9, $a;"
             "store.4 v10, $c align 1;v11:i64 = load.4u $1 align 1;ret v11",
     .pools = {"@g|$s0|$s0+4", "@g|$s0"},
     .rewritten = {6}},
    /* the number computed on, to what is the address whatever $a holds (SPEC-vir 6.7) */
    {.name = "address-of-object-computed",
     .body = "store.4 $s0, 1:i32 align 4;v7:i64 = p2i $0:ptr;$1;"
             "v9:ptr = i2p v8;store.4 v9, $c align 1;"
             "v11:i64 = load.4u $s0 align 1;ret v11",
     .pools = {"@g|$s0|$s0+4",
               "v8:i64 = add v7, 0|v8:i64 = mul v7, 1|v8:i64 = shl v7, 0|"
               "v8:i64 = and v7, -1|v8:i64 = or v7, 0|v8:i64 = xor v7, 0|"
               "v8:i64 = ext.8u v7|v6:i64 = add v7, 16;v8:i64 = sub v6, 16|"
               "v6:i64 = sdiv v7, 4 exact;v8:i64 = mul v6, 4|"
               "v6:i64 = lshr v7, 2 exact;v8:i64 = shl v6, 2|"
               "v6:i64 = add v7, $a;v8:i64 = sub v6, $a|"
               "v6:i64 = sub v7, $a;v8:i64 = add v6, $a"},
     .rewritten = {36}},
    {.name = "number-as-address",
     .body = "v8:ptr = i2p $a;v9:i64 = p2i v8;ret v9",
     .rewritten = {1}},
    /* floats */
    {.name = "small-to-float",
     .body = "v8:i32 = ext.$0 $c;v9:$1 v8;$2",
     .pools = {"1u|2u|1s", "f64 = u2f", "v10:i64 = bitcast v9;ret v10"},
     .rewritten = {2}},
    {.name = "fold-to-float",
     .body = "v9:f64 = $0 $1:$T;v10:i64 = bitcast v9;ret v10",
     .pools = {"s2f|u2f", "$C"},
     .rewritten = {38, 30}},
    {.name = "fold-to-single",
     .body = "v9:f32 = $0 $1:$T;v10:i32 = bitcast v9;$r32 v10",
     .pools = {"s2f|u2f", "$C"},
     .rewritten = {38, 30}},
    {.name = "fold-from-float",
     .body = "v9:$T = $0 $1:f64;$r v9",
     .pools = {"f2s|f2u",
               "0x0p+0|0x1.8p+0|-0x1.8p+0|-0x1.8p-1|0x1.fffffffcp+30|"
               "0x1p+31|-0x1p+31|0x1.fffffffep+31|0x1p+32|"
               "0x1.fffffffffffffp+62|-0x1p+63|"
               "0x1.fffffffffffffp+63|-0x1.00000001p+31|-0x1.00000002p+31|"
               "-0x1.0000000000001p+63|bits:0x7ff0000000000000|"
               "bits:0xfff0000000000000|bits:0x7ff8000000000000"},
     .rewritten = {22, 13}},
    {.name = "fold-float",
     .body = "v9:f64 = $0 $1:f64, $2;v10:i64 = bitcast v9;ret v10",
     .pools = {"fadd|fsub|fmul|fdiv",
               "0x0p+0|-0x0p+0|0x1p+0|0x1.999999999999ap-4|"
               "0x1.fffffffffffffp+1023|0x0.0000000000001p-1022|-0x1.8p+1|"
               "bits:0x7ff0000000000000|bits:0x7ff8000000000000",
               "0x0p+0|-0x0p+0|0x1p+0|0x1.999999999999ap-4|"
               "0x1.fffffffffffffp+1023|0x0.0000000000001p-1022|-0x1.8p+1|"
               "bits:0x7ff0000000000000|bits:0x7ff8000000000000"},
     .rewritten = {250}},
    {.name = "fold-float-in-fenv",
     .body = "v9:f64 = $0 $1:f64, $2;v10:i64 = bitcast v9;ret v10",
     .pools = {"fadd|fsub|fmul|fdiv", "0x1p+0|0x1.999999999999ap-4",
               "0x1p+0|0x1.8p+1"},
     .rewritten = {2},
     .flags = " fenv"},
    {.name = "fold-to-single-in-fenv",
     .body = "v9:f32 = $0 $1:$T;v10:i32 = bitcast v9;$r32 v10",
     .pools = {"s2f|u2f", "1|16777217"},
     .rewritten = {0, 0},
     .flags = " fenv"},
    {.name = "fold-single",
     .body = "v9:f32 = $0 $1:f32, $2;v10:i32 = bitcast v9;$r32 v10",
     .pools = {"fadd|fsub|fmul|fdiv",
               "0x0p+0|-0x0p+0|0x1p+0|0x1.99999ap-4|0x1.fffffep+127|0x1p-149|"
               "-0x1.8p+1",
               "0x0p+0|-0x0p+0|0x1p+0|0x1.99999ap-4|0x1.fffffep+127|0x1p-149|"
               "-0x1.8p+1"},
     .rewritten = {192}},
    {.name = "fold-single-negation",
     .body = "v9:f32 = fneg $0:f32;v10:i32 = bitcast v9;$r32 v10",
     .pools = {"0x0p+0|-0x0p+0|0x1p+0"},
     .rewritten = {3}},
    {.name = "fold-from-single",
     .body = "v9:$T = $0 $1:f32;$r v9",
     .pools = {"f2s|f2u", "0x1.8p+0|-0x1.8p-1|0x1.fffffep+30|0x1p+31|"
                          "-0x1p+31|0x1.fffffep+62"},
     .rewritten = {11, 8}},
    {.name = "fold-float-negation",
     .body = "v9:f64 = fneg $0:f64;v10:i64 = bitcast v9;ret v10",
     .pools = {"0x0p+0|-0x0p+0|0x1p+0"},
     .rewritten = {3}},
    {.name = "fold-float-width",
     .body = "v8:f32 = ftrunc $0:f64;v9:f64 = fext v8;v10:i64 = bitcast v9;"
             "ret v10",
     .pools = {"0x0p+0|-0x0p+0|0x1.999999999999ap-4|0x1.fffffffffffffp+1023|"
               "0x1p-149|0x1p-150|0x1.000001p+0|0x1.0000010000001p+0"},
     .rewritten = {8}},
    /* vectors */
    {.name = "lane-of-splat",
     .body = "v7:$0 = vsplat $1;v9:$2 = vextract v7, $3;$4",
     .pools = {"i32x4", "$c", "i32", "0|3", "$r32 v9"},
     .rewritten = {2}},
    {.name = "lane-inserted",
     .body = "v6:$0;v7:$1 = vinsert v6, $2;v9:$3 = vextract v7, $4;$r32 v9",
     .pools = {"i32x4 = vsplat $d", "i32x4", "$c, 1", "i32", "0|1|2|3"},
     .rewritten = {4}},
    {.name = "lane-moved",
     .body = "v5:i32x4 = vsplat $c;v6:i32x4 = vinsert v5, $d, $0;"
             "v7:i32 = vextract v6, $1;v8:i32x4 = vinsert v5, v7, $2;"
             "v9:i32 = vextract v8, $3;$r32 v9",
     .pools = {"0|2", "0|2", "1|3", "0|1|2|3"},
     .rewritten = {32}},
    {.name = "lane-of-halves",
     .body = "v5:i32x4 = vsplat $c;v6:i32x4 = vinsert v5, $d, $0;"
             "v7:i64x2 = bitcast v6;v8:i64 = vextract v7, $1;"
             "v10:i64x2 = vsplat $b;v11:i64x2 = vinsert v10, v8, $2;"
             "v12:i32x4 = bitcast v11;v9:i32 = vextract v12, $3;$r32 v9",
     .pools = {"0|1|2|3", "0|1", "0|1", "0|1|2|3"},
     .rewritten = {32}},
    {.name = "lanes-rebuilt",
     .body = "v5:i32x4 = vsplat $c;v6:i32x4 = vinsert v5, $d, 1;"
             "v7:i32 = vextract v6, $0;v8:i32 = vextract v6, $1;"
             "v10:i32x4 = vsplat $2;v11:i32x4 = vinsert v10, v7, 0;"
             "v12:i32x4 = vinsert v11, v8, 1;v13:i64x2 = bitcast v12;"
             "v9:i64 = vextract v13, $3;ret v9",
     .pools = {"0|1|2", "0|1|2", "0|$c", "0|1"},
     .rewritten = {36}},
    /* (v5: 128 bits that no rule looks into; both halves of the result are checked) */
    {.name = "lanes-all-rebuilt",
     .body = "$o;v7:i64 = vextract v5, $0;v8:i64 = vextract v5, 1;"
             "v10:i64x2 = vsplat 0;v11:i64x2 = vinsert v10, v7, 0;"
             "v12:i64x2 = vinsert v11, v8, 1;v9:i64 = vextract v12, $1;ret v9",
     .pools = {"0|1", "0|1"},
     .rewritten = {4}},
    {.name = "lanes-put-back",
     .body = "$o;v6:i32x4 = bitcast v5;v7:i32 = vextract v6, $0;"
             "v8:i32x4 = vinsert v6, v7, $1;v10:i64x2 = bitcast v8;"
             "v9:i64 = vextract v10, $2;ret v9",
     .pools = {"0|2", "0|1|2", "0|1"},
     .rewritten = {8}},
    {.name = "lanes-recast",
     .body = "$o;v6:$0 = bitcast v5;v7:$1 = bitcast v6;"
             "v8:i64x2 = add v7, v5;v9:i64 = vextract v8, $2;ret v9",
     .pools = {"i32x4|f64x2|f32x4", "i64x2", "0|1"},
     .rewritten = {6}},
    {.name = "lanes-recast-twice",
     .body = "$o;v6:f64x2 = bitcast v5;v7:i32x4 = bitcast v6;"
             "v8:i32x4 = add v7, v7;v10:i64x2 = bitcast v8;"
             "v9:i64 = vextract v10, $0;ret v9",
     .pools = {"0|1"},
     .rewritten = {2}},
    {.name = "lanes-put-back-recast",
     .body = "$o;v6:i32x4 = bitcast v5;v7:i32 = vextract v6, $0;"
             "v8:i32x4 = vinsert v6, v7, $1;v10:f32x4 = bitcast v8;"
             "v13:f32x4 = bitcast v5;v11:f32 = vextract v13, $2;"
             "v12:f32x4 = vinsert v10, v11, $3;v14:i64x2 = bitcast v12;"
             "v9:i64 = vextract v14, $4;ret v9",
     .pools = {"0|1", "0|1", "2|3", "2|3", "0|1"},
     .rewritten = {20}},
    {.name = "lane-moved-wide",
     .body = "v14:i32x4 = vsplat $c;v5:i32x4 = vinsert v14, $d, 1;"
             "v6:i32x4 = not v5;v13:i64x2 = bitcast v6;"
             "v7:i64 = vextract v13, $0;v10:i64x2 = vsplat 0;"
             "v11:i64x2 = vinsert v10, v7, $1;v12:i32x4 = bitcast v11;"
             "v9:i32 = vextract v12, $2;$r32 v9",
     .pools = {"0|1", "0|1", "0|1|2|3"},
     .rewritten = {16}},
    {.name = "lanes-joined-wide",
     .body = "$o;v6:i32x4 = bitcast v5;v7:i32 = vextract v6, $0;"
             "v8:i32 = vextract v6, $1;v10:i32x4 = vsplat 0;"
             "v11:i32x4 = vinsert v10, v7, 0;v12:i32x4 = vinsert v11, v8, 1;"
             "v13:i64x2 = bitcast v12;v9:i64 = vextract v13, $2;"
             "ret v9",
     .pools = {"0|1", "0|1", "0|1"},
     .rewritten = {7}},
    {.name = "lanes-joined-wide-read-twice",
     .body = "$o;v6:i32x4 = bitcast v5;v7:i32 = vextract v6, $0;"
             "v8:i32 = vextract v6, $1;v10:i32x4 = vsplat 0;"
             "v11:i32x4 = vinsert v10, v7, 0;v12:i32x4 = vinsert v11, v8, 1;"
             "v13:i64x2 = bitcast v12;v9:i64 = vextract v13, 0;"
             "v14:i64 = vextract v13, 1;v15:i64 = sub v9, v14;ret v15",
     .pools = {"0|1", "0|1"},
     .rewritten = {4}},
    {.name = "shorts-as-words",
     .body = "v5:i16x8 = vsplat $c;v6:i32x4 = bitcast v5;"
             "v7:i32x4 = vinsert v6, $d, 1;v9:i32 = vextract v7, $0;$r32 v9",
     .pools = {"0|1|2"},
     .rewritten = {3}},
    {.name = "shorts-mask-trivial",
     .body = "v5:i16x8 = vsplat $c;v6:i16x8 = vsplat $0;v7:i16x8 = $1;"
             "v8:i64x2 = bitcast v7;v9:i64 = vextract v8, 1;ret v9",
     .pools = {"0|-1|1", "and v5, v6|and v6, v5|or v5, v6|or v6, v5"},
     .rewritten = {6}},
    {.name = "shorts-mask-choice",
     .body = "v5:i16x8 = vsplat $c;v6:i16x8 = vsplat $d;"
             "v7:i16x8 = vsplat -1;v8:i16x8 = xor v5, v7;"
             "v10:i16x8 = and v5, v6;v11:i16x8 = add v6, v5;"
             "v12:i16x8 = and v8, v11;v13:i16x8 = $0 v10, v12;"
             "v14:i64x2 = bitcast v13;v9:i64 = vextract v14, 0;ret v9",
     .pools = {"or|xor"},
     .rewritten = {0}},
    {.name = "lanes-joined-as-float",
     .body = "$o;v6:i32x4 = bitcast v5;v7:i32 = vextract v6, $0;"
             "v8:i32 = vextract v6, $1;v10:i32x4 = vsplat 0;"
             "v11:i32x4 = vinsert v10, v7, 0;v12:i32x4 = vinsert v11, v8, 1;"
             "v13:f64x2 = bitcast v12;v14:f64 = vextract v13, $2;"
             "v9:i64 = bitcast v14;ret v9",
     .pools = {"0|1", "0|1", "0|1"},
     .rewritten = {7}},
    {.name = "halves",
     .body = "v5:i64x2 = vsplat $a;v6:i64x2 = vsplat $b;"
             "v7:i64x4 = vjoin v5, v6;v8:i64x2 = vhalf v7, $0;"
             "v9:i64 = vextract v8, 0;ret v9",
     .pools = {"0|1"},
     .rewritten = {2}},
    {.name = "halves-joined",
     .body = "v5:i64x4 = load.8 @g align 1;v6:i64x2 = vhalf v5, $0;"
             "v7:i64x2 = vhalf v5, $1;v8:i64x4 = vjoin v6, v7;"
             "v10:i64x2 = vhalf v8, $2;v9:i64 = vextract v10, $3;ret v9",
     .pools = {"0|1", "0|1", "0|1", "0|1"},
     .rewritten = {16}},
    {.name = "mask-choice",
     .body = "v5:i32x4 = vsplat $c;v6:i32x4 = vsplat $d;"
             "v7:i32x4 = vinsert v5, 5, 1;v15:i32x4 = vsplat -1;v8:i32x4 = $4;"
             "v10:i32x4 = vinsert v6, 9, 2;v11:i32x4 = and $0;"
             "v12:i32x4 = and $1;v13:i32x4 = $2 v11, v12;"
             "v14:i64x2 = bitcast v13;v9:i64 = vextract v14, $3;ret v9",
     .pools = {"v7, v6|v6, v7|v8, v6", "v8, v10|v10, v8|v7, v10", "or|xor|add",
               "0|1", "not v7|xor v7, v15|xor v15, v7"},
     .rewritten = {30}},
    {.name = "mask-trivial",
     .body = "v5:i32x4 = vsplat $c;v6:i32x4 = vinsert v5, $d, 1;"
             "v7:i32x4 = vsplat $0;v8:i32x4 = $1;v9:i32 = vextract v8, 1;"
             "$r32 v9",
     .pools = {"0|-1|1", "and v6, v7|and v7, v6|or v6, v7|or v7, v6"},
     .rewritten = {6}},
    {.name = "bits-of-bits",
     .body = "v7:$0 = bitcast $1;v9:$2 = bitcast v7;ret v9",
     .pools = {"f64", "$a", "i64"},
     .rewritten = {1}},
    {.name = "fold-bits",
     .body = "v7:$0;v8:$1;ret v8",
     .pools = {"f64 = bitcast 4607182418800017408:i64|f64 = bitcast -1:i64",
               "i64 = bitcast v7"},
     .rewritten = {2}},
    {.name = "fold-bits-single",
     .body = "v7:f32 = bitcast $0:i32;v9:i32 = bitcast v7;$r32 v9",
     .pools = {"1065353216|-1"},
     .rewritten = {2}},
    {.name = "zero-lanes",
     .body = "v6:i32x4 = vsplat 0;v7:i32x4 = vsplat $c;v5:i32x4 = vinsert v7, "
             "$d, 1;v8:i32x4 = $0;v9:i32 = vextract v8, $1;$r32 v9",
     .pools = {"add v5, v6|add v6, v5|sub v5, v6|sub v6, v5|or v5, v6|"
               "xor v6, v5",
               "0|1"},
     .rewritten = {10}},
});

/* one width's meaning of the letters */
struct Width {
    const char *type, *bytes, *highest, *x, *y, *constants, *edges, *counts;
};
constexpr std::array widths = {
    Width{.type = "i64",
          .bytes = "8",
          .highest = "63",
          .x = "v0",
          .y = "v1",
          .constants = CONSTANTS_64,
          .edges = "1|-5|9223372036854775807|-9223372036854775808",
          .counts = COUNTS_64},
    Width{.type = "i32",
          .bytes = "4",
          .highest = "31",
          .x = "v2",
          .y = "v3",
          .constants = CONSTANTS_32,
          .edges = "1|-5|2147483647|-2147483648",
          .counts = COUNTS_32},
};

using Choices = std::array<uint32_t, 6>;

/* the pool a shape's text names */
const char *pool_of(const char *pool, const Width &width)
{
    if (!strcmp(pool, "$C"))
        return width.constants;
    if (!strcmp(pool, "$C64"))
        return CONSTANTS_64;
    if (!strcmp(pool, "$E"))
        return width.edges;
    if (!strcmp(pool, "$S"))
        return width.counts;
    return pool;
}

uint32_t pool_size(const char *pool)
{
    uint32_t count = 1;
    for (; *pool; pool++)
        count += *pool == '|';
    return count;
}

/* the fragment that text begins with the name of, or null */
const Fragment *fragment_at(const char *text)
{
    if (*text != '{')
        return nullptr;
    for (uint32_t i = 0; i < loop_fragment_count; i++) {
        const Fragment *part = &loop_fragments[i];
        if (!strncmp(text, part->name, strlen(part->name)))
            return part;
    }
    return nullptr;
}

/* body (length bytes, or to its NUL) with each letter replaced; a choice may hold letters itself */
void body_append(common::Buffer *out, const char *body, size_t length,
                 const Shape &shape, const Choices &choices, const Width &width)
{
    struct Letter {
        const char *name, *text;
    };
    const std::array letters = {
        Letter{.name = "$T", .text = width.type},
        Letter{.name = "$W", .text = width.bytes},
        Letter{.name = "$U", .text = width.highest},
        Letter{.name = "$x", .text = width.x},
        Letter{.name = "$y", .text = width.y},
        Letter{.name = "$a", .text = "v0"}, Letter{.name = "$b", .text = "v1"},
        Letter{.name = "$c", .text = "v2"}, Letter{.name = "$d", .text = "v3"},
        Letter{.name = "$e", .text = "v4"},
        /* (a float argument more than the shapes need would be another signature) */
        Letter{.name = "$f", .text = "0x1p+0"},
        Letter{.name = "$o", .text = OPAQUE_LANES},
        Letter{.name = "$s0", .text = "$0"}};
    const char *end = body + length;

    while (body < end) {
        if (*body == ';') {
            common::buffer_string_append(out, "\n");
            body++;
            continue;
        }
        if (const Fragment *part = fragment_at(body)) {
            body_append(out, part->text, strlen(part->text), shape, choices,
                        width);
            body += strlen(part->name);
            continue;
        }
        if (*body != '$') {
            common::buffer_append(out, body++, 1);
            continue;
        }
        const auto k = static_cast<uint32_t>(body[1] - '0');
        if (k < choices.size() && shape.pools[k]) {
            const char *choice = pool_of(shape.pools[k], width);
            for (uint32_t skip = choices[k]; skip; choice++)
                skip -= *choice == '|';
            body_append(out, choice, strcspn(choice, "|"), shape, choices,
                        width);
            body += 2;
            continue;
        }
        if (body[1] == 'r') { /* `$r vN` or `$r32 vN`, to the line's end */
            const bool is_word = body[2] == '3';
            body += 3;
            if (is_word)
                body += 2;
            const auto name = static_cast<int>(strcspn(body, ";"));
            if (is_word || width.bytes[0] == '4')
                common::buffer_format_append(
                    out, "%.*s0:i64 = ext.4u %.*s\nret %.*s0", name, body, name,
                    body, name, body);
            else
                common::buffer_format_append(out, "ret %.*s", name, body);
            body += name;
            continue;
        }
        bool found = false;
        for (const Letter &letter : letters) {
            const size_t size = strlen(letter.name);
            if (strncmp(body, letter.name, size) != 0)
                continue;
            if (letter.text == OPAQUE_LANES)
                body_append(out, letter.text, strlen(letter.text), shape,
                            choices, width);
            else
                common::buffer_string_append(out, letter.text);
            body += size;
            found = true;
            break;
        }
        if (!found) /* (a shape's mistake: its text does not parse) */
            common::buffer_append(out, body++, 1);
    }
}

/* whether a letter is in the shape's text or its pools */
bool text_names(const char *text, const char *letter)
{
    if (strstr(text, letter))
        return true;
    for (; *text; text++)
        if (const Fragment *part = fragment_at(text))
            if (text_names(part->text, letter))
                return true;
    return false;
}

bool names_letter(const Shape &shape, const char *letter)
{
    bool found = text_names(shape.body, letter);
    for (const char *pool : shape.pools)
        found = found || (pool && strstr(pool, letter));
    return found;
}

bool uses_slot(const Shape &shape)
{
    return names_letter(shape, "$s0");
}

void unit_append(common::Buffer *out, const Shape &shape,
                 const Choices &choices, const Width &width)
{
    common::buffer_string_append(
        out, "vir 1\ntarget x86_64-linux\nextern @g\n"
             "sig %s = (int, int, f64, int) -> int\nfunc @f %s");
    common::buffer_string_append(out, shape.flags);
    common::buffer_string_append(out, " {\n");
    if (uses_slot(shape))
        common::buffer_format_append(out, "slot $0 %s\n", shape.slot);
    common::buffer_string_append(
        out, "b0:\nv0:i64 = param 0.0\n"
             "v1:i64 = param 1.0\nv2:i32 = trunc v0\nv3:i32 = trunc v1\n"
             "v4:f64 = param 2.0\n");
    body_append(out, shape.body, strlen(shape.body), shape, choices, width);
    common::buffer_string_append(out, "\n}\n");
}

/* how often a run is in the block it is in most: the least and the most of all runs */
struct Rounds {
    uint32_t least = UINT32_MAX, most = 0;
};

/* f's, of runs with arguments made of seeds, and with the same small number for each.  One that is undefined counts for
   nothing. */
Rounds rounds_run(const vir::Function *f, const vir::Unit *unit)
{
    constexpr uint32_t SMALL = 24;
    common::Buffer log = {.p = nullptr};
    auto *visits =
        static_cast<uint32_t *>(malloc(f->block_count * sizeof(uint32_t)));
    Rounds rounds;

    if (!visits)
        abort();
    for (uint32_t run = 0; run < SEEDS + SMALL; run++) {
        std::array<uint64_t, 4> arguments = {};
        vir::RunOptions options = {
            .seed = run + 1, .steps = 5000, .block_visits = visits};
        if (run >= SEEDS) {
            arguments.fill(uint64_t{run} - SEEDS - 8); /* from -8 on */
            options.args = arguments.data();
            options.arg_count = arguments.size();
        }
        memset(visits, 0, f->block_count * sizeof(uint32_t));
        log.n = 0;
        const vir::RunStatus status = vir::run(f, unit, options, &log).status;
        if (status != vir::RunStatus::Ok && status != vir::RunStatus::Timeout)
            continue;
        uint32_t most = 0;
        for (uint32_t b = 0; b < f->block_count; b++)
            most = std::max(most, visits[b]);
        rounds.least = std::min(rounds.least, most);
        rounds.most = std::max(rounds.most, most);
    }
    free(log.p);
    free(visits);
    return rounds;
}

/* what a shape's functions came to */
struct Counts {
    uint32_t functions = 0, changed = 0, invalid = 0;
    /* functions the pass changed that some arguments keep in a loop longer than virprove unrolls it, before the pass and
       after it.  (It unrolls twice as far while no run returns: a constant count is covered.) */
    uint32_t long_before = 0, long_after = 0;
    common::Buffer first_long = {.p = nullptr}; /* one of them, before */
    common::Buffer dump = {.p = nullptr}; /* the changed ones, as printed */
};

/* the function of these choices, on the dump before and after the pass if that changed it */
void function_write(FILE *err, const Shape &shape, const Choices &choices,
                    const Width &width, bool counts_rounds, Counts *counts)
{
    common::Buffer text = {.p = nullptr}, before = {.p = nullptr},
                   after = {.p = nullptr}, report = {.p = nullptr};
    vir::Unit unit = {.version = 0};
    vir::ParseError error{};
    vir::Function f{};

    counts->functions++;
    unit_append(&text, shape, choices, width);
    vir::unit_init(&unit);
    bool valid = vir::parse(&unit, text.p, text.n, &error);
    if (valid) {
        vir::function_load(&f, &unit, 0);
        valid = vir::canon(&f);
        vir::dead_values_remove(&f);
        vir::function_store(&unit, 0, &f);
        valid = valid && !vir::verify(&f, &unit, &report, 5);
    }
    if (valid) {
        std::array<char, 200> message{};
        vir::PassContext context = {.unit = &unit,
                                    .budget = vir::VirPassBudget,
                                    .checked = true,
                                    .vector_bytes = 32,
                                    .simplifies_after = true};
        vir::print_unit(&before, &unit);
        vir::function_load(&f, &unit, 0); /* (the printer loaded it too) */
        Rounds rounds;
        if (counts_rounds)
            rounds = rounds_run(&f, &unit);
        const bool changed =
            vir::pass_run(&f, vir::pass_find(shape.pass, strlen(shape.pass)),
                          &context, message.data(), message.size());
        vir::function_store(&unit, 0, &f);
        valid = !message[0] && !vir::verify(&f, &unit, &report, 5);
        if (valid && changed) {
            vir::print_unit(&after, &unit);
            const uint32_t number = counts->changed++;
            if (counts_rounds) {
                uint32_t unrolled = UNROLLED;
                while (unrolled < rounds.least && unrolled < 64)
                    unrolled *= 2;
                if (rounds.most > unrolled && !counts->long_before++)
                    common::buffer_append(&counts->first_long, before.p,
                                          before.n);
                counts->long_after += rounds_run(&f, &unit).most > unrolled;
            }
            common::Buffer slots = {.p = nullptr};
            common::buffer_string_append(&slots, "; slots");
            for (uint32_t k = 1; k <= f.slot_count; k++)
                common::buffer_format_append(&slots, " %u", k);
            const char *slots_before = "; slots";
            if (uses_slot(shape))
                slots_before = "; slots 1";
            common::buffer_format_append(
                &counts->dump,
                "; function %s.%s.%u after canon\n%s\n%s"
                "; function %s.%s.%u after %s\n%s\n%s",
                shape.name, width.type, number, slots_before, before.p,
                shape.name, width.type, number, shape.pass, slots.p, after.p);
            free(slots.p);
        }
    }
    if (!valid && !counts->invalid++) {
        fprintf(err, "virtest: %s: ", shape.name);
        if (error.message[0])
            fprintf(err, "%u:%u: %s", error.line, error.col, error.message);
        fprintf(err, "\n%s%.*s", text.p, static_cast<int>(report.n), report.p);
    }
    vir::unit_free(&unit);
    free(text.p);
    free(before.p);
    free(after.p);
    free(report.p);
}

bool depends_on_width(const Shape &shape)
{
    return names_letter(shape, "$T") || names_letter(shape, "$U") ||
           names_letter(shape, "$x") || names_letter(shape, "$y");
}

} // namespace

static int shapes_write(FILE *out, FILE *err, const Shape *table,
                        uint32_t count, bool counts_rounds)
{
    int bad = 0;

    for (const Shape &shape : common::vspan(table, count)) {
        const bool has_type = depends_on_width(shape);
        for (uint32_t i = 0; i < widths.size(); i++) {
            const Width &width = widths[i];
            Counts counts;
            Choices choices = {};
            uint32_t k = 0;
            while (k < choices.size()) {
                function_write(err, shape, choices, width, counts_rounds,
                               &counts);
                for (k = 0; k < choices.size(); k++) {
                    if (shape.pools[k] &&
                        ++choices[k] <
                            pool_size(pool_of(shape.pools[k], width)))
                        break;
                    choices[k] = 0;
                }
            }
            PassResults results = {};
            if (counts.changed) {
                fwrite(counts.dump.p, 1, counts.dump.n, out);
                equiv_dump(counts.dump.p, counts.dump.n, SEEDS, &results, err);
            }
            uint32_t uncompared = 0, failed = 0;
            for (const auto &pass :
                 common::vspan(results.pass.data(), results.count)) {
                failed += pass.failed;
                uncompared += pass.changed -
                              std::min(pass.changed, pass.equal + pass.failed);
            }
            free(counts.dump.p);
            const uint32_t expected = shape.rewritten[i];
            if (counts.changed != expected)
                fprintf(err,
                        "virtest: %s.%s: %u rewritten, not %u "
                        "(its shape)\n",
                        shape.name, width.type, counts.changed, expected);
            if (uncompared != shape.uncompared[i])
                fprintf(err,
                        "virtest: %s.%s: %u not compared, not %u "
                        "(its shape)\n",
                        shape.name, width.type, uncompared,
                        shape.uncompared[i]);
            if (counts.long_before || counts.long_after)
                fprintf(err,
                        "virtest: %s.%s: %u before and %u after the pass run "
                        "more rounds than virprove unrolls\n%.*s",
                        shape.name, width.type, counts.long_before,
                        counts.long_after,
                        static_cast<int>(counts.first_long.n),
                        counts.first_long.p);
            free(counts.first_long.p);
            bad += counts.invalid || failed || counts.long_before ||
                   counts.long_after || counts.changed != expected ||
                   uncompared != shape.uncompared[i];
            fprintf(err,
                    "%-28s %s %6u functions %6u rewritten %6u not compared\n",
                    shape.name, width.type, counts.functions, counts.changed,
                    uncompared);
            if (!has_type)
                break;
        }
    }
    return bad;
}

/* whether making the word of an immediate ends in an internal error */
static bool immediate_refused(int64_t immediate)
{
    jmp_buf jump;
    if (setjmp(jump)) {
        common::job_jb = nullptr;
        common::job_fail_fd = 2;
        return common::job_failure_status() == common::internal_error_status;
    }
    common::job_jb = &jump;
    common::job_fail_fd = -1; /* (the expected error, unprinted) */
    (void)vir::detail::operand_word(immediate);
    common::job_jb = nullptr;
    common::job_fail_fd = 2;
    return false;
}

/* an immediate has 32 bits, read signed or not: a wider one is refused, never cut */
static int immediates_check(FILE *err)
{
    struct Row {
        int64_t immediate;
        bool refused;
    };
    static constexpr std::array<Row, 8> rows = {{
        {.immediate = 0, .refused = false},
        {.immediate = -1, .refused = false},
        {.immediate = INT32_MIN, .refused = false},
        {.immediate = UINT32_MAX, .refused = false},
        {.immediate = int64_t{INT32_MIN} - 1, .refused = true},
        {.immediate = int64_t{UINT32_MAX} + 1, .refused = true},
        {.immediate = INT64_MIN, .refused = true},
        {.immediate = INT64_MAX, .refused = true},
    }};
    int bad = 0;
    for (const Row &row : rows)
        if (immediate_refused(row.immediate) != row.refused) {
            fprintf(err, "virtest: the immediate %lld: wrongly %s\n",
                    static_cast<long long>(row.immediate),
                    row.refused ? "accepted" : "refused");
            bad++;
        }
    return bad;
}

int rule_units_write(FILE *out, FILE *err)
{
    return immediates_check(err) +
           shapes_write(out, err, shapes.data(), shapes.size(), false);
}

int loop_units_write(FILE *out, FILE *err)
{
    return shapes_write(out, err, loop_shapes, loop_shape_count, true);
}

} // namespace virtest
