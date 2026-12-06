/* vcc code generator, x86-64: the Microsoft x64 calling convention (PLAN-win64.md WIN2), for
 * Windows x64 and for ms_abi functions on every x86-64 OS.  abi.c's entry points (the walker's
 * WALK_LOWER(classify), WALK_LOWER(call), ...) come here when e->msabi says the call, function or va_list is
 * Microsoft's; abi.c has System V's.
 *
 * Every argument is one 8-byte position: rcx, rdx, r8, r9 (xmm0-xmm3 for float and double) by
 * position, the rest on the stack above 32 bytes of shadow space the caller always reserves.
 * Records of 1, 2, 4 or 8 bytes travel as an integer; everything else (other records, empty ones,
 * long double, __int128, __float128, vectors) by reference to a copy the caller makes.  Results in
 * rax or xmm0; __int128 and vectors in xmm0; the rest through a hidden pointer (the first argument,
 * returned in rax).  Varargs: a floating-point argument goes in both its xmm register and the
 * integer one; the callee homes rcx..r9 to the shadow space, so va_list is a char * walking 8-byte
 * slots, reading a pointer for a by-reference type.  As clang (WinX86_64ABIInfo).
 *
 * The callee-saved set (rbx rbp rdi rsi r12-r15 xmm6-xmm15) is print.c's: its prologue saves those
 * the body writes.
 */
#include <array>
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

static std::array<const uint8_t, 4> x64w_gpr = {RCX, RDX, R8, R9};

VPRIV int x64w_argreg(int i)
{
    return x64w_gpr[static_cast<size_t>(i)];
}

/* the classes: n 1 one 8-byte word in a register (cls WALK_ARGUMENT_INTEGER or WALK_ARGUMENT_SSE); up: returned in xmm0
   (16 bytes), passed by reference; is_in_memory: by reference both ways; n 0 and not is_in_memory: nothing */
VPRIV void x64w_classify(codegen_context *e, cc::ast_qualified_type t,
                         walk_argument *a, bool unnamed)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    int k = KIND(c, t);

    *a = VCC_LITERAL(walk_argument, .is_vector = codegen_type_is_vector(c, t),
                     .is_unnamed = unnamed,
                     .align = codegen_type_alignment(c, t) > 8
                                  ? codegen_type_alignment(c, t)
                                  : 8,
                     .size = size);
    if (codegen_type_is_record(c, t) || codegen_type_is_array(c, t)) {
        /* "Any argument that doesn't fit in 8 bytes, or is not 1, 2, 4, or 8 bytes, must be
		   passed by reference" (an empty record too) */
        if (size == 1 || size == 2 || size == 4 || size == 8)
            a->eightbyte_count = 1, a->classes[0] = WALK_ARGUMENT_INTEGER;
        else
            a->is_in_memory = true;
        return;
    }
    if (codegen_type_is_vector(c, t) && T(c, t)->n == 1 &&
        !codegen_type_is_bool_vector(c, t) && size <= 8) {
        /* one lane: LLVM scalarizes it, so the element's register (v1hi in rax, v1sf in xmm0) */
        a->eightbyte_count = 1;
        if (codegen_type_is_float(c, T(c, t)->base)) {
            a->classes[0] = WALK_ARGUMENT_SSE;
        } else {
            a->classes[0] = WALK_ARGUMENT_INTEGER;
        }
        return;
    }
    if (codegen_type_is_vector(c, t)) {
        if (size <=
            16) /* by reference, returned in xmm0; LLVM widens a short one to 16 bytes, and
				   reads it with an aligned 16-byte load */
            a->eightbyte_count = 1, a->classes[0] = WALK_ARGUMENT_SSE,
            a->is_sse_up = true, a->align = 16;
        else if (size % 16 == 0 && size <= 64)
            a->is_in_memory = a->is_sse_up =
                true; /* (LLVM without AVX: a pointer per 16 bytes, returned in xmm0..) */
        else
            a->is_in_memory = true;
        return;
    }
    if (codegen_type_is_bitint_big(c, t)) {
        a->is_in_memory = true;
        return;
    }
    if ((k == cc::AST_TYPE_INT128 || k == cc::AST_TYPE_UINT128) &&
        !codegen_type_is_bitint(
            c, t)) { /* (_BitInt(65..128): by reference both ways) */
        a->eightbyte_count = 1, a->classes[0] = WALK_ARGUMENT_SSE,
        a->is_sse_up = true; /* MinGW: returned in xmm0 */
        return;
    }
    if (k == cc::AST_TYPE_LONG_DOUBLE && !CODEGEN_IS_WIN64(c)) {
        a->is_in_memory = a->is_x87 =
            true; /* ms_abi elsewhere (no MinGW rule): by reference, returned in st(0) */
        return;
    }
    if (k == cc::AST_TYPE_LONG_DOUBLE || k == cc::AST_TYPE_FLOAT128 ||
        size > 8) {
        a->is_in_memory = true;
        return;
    }
    a->eightbyte_count = 1;
    if (codegen_type_is_float(c, t)) {
        a->classes[0] = WALK_ARGUMENT_SSE;
    } else {
        a->classes[0] = WALK_ARGUMENT_INTEGER;
    }
    if (x64_target_has_no_simd(e) && a->classes[0] == WALK_ARGUMENT_SSE)
        x64_nofp(e);
}
