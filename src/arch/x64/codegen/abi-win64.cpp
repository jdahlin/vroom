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
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

static std::array<const uint8_t, 4> x64w_gpr = {Rcx, Rdx, R8, R9};

int x64w_argreg(int i)
{
    return x64w_gpr[static_cast<size_t>(i)];
}

/* the classes: n 1 one 8-byte word in a register (cls WALK_ARGUMENT_INTEGER or WALK_ARGUMENT_SSE); up: returned in xmm0
   (16 bytes), passed by reference; is_in_memory: by reference both ways; n 0 and not is_in_memory: nothing */
void x64w_classify(CodegenContext *e, cc::AstQualifiedType t, WalkArgument *a,
                   bool unnamed)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    cc::AstTypeKind k = ast_type_kind(c, t);

    *a = VCC_LITERAL(WalkArgument, .is_vector = codegen_type_is_vector(c, t),
                     .is_unnamed = unnamed,
                     .align = codegen_type_alignment(c, t) > 8
                                  ? codegen_type_alignment(c, t)
                                  : 8,
                     .size = size);
    if (codegen_type_is_record(c, t) || codegen_type_is_array(c, t)) {
        /* "Any argument that doesn't fit in 8 bytes, or is not 1, 2, 4, or 8 bytes, must be
		   passed by reference" (an empty record too) */
        /* ([abi:calls]: a C++ class non-trivial for calls goes by address whatever its size,
		   on the Microsoft ABI as under the Itanium one) */
        bool in_register = !codegen_type_is_in_memory(c, t) &&
                           (size == 1 || size == 2 || size == 4 || size == 8);
        if (in_register)
            a->eightbyte_count = 1, a->classes[0] = WalkArgumentInteger;
        else
            a->is_in_memory = true;
        return;
    }
    if (codegen_type_is_vector(c, t) && ast_type(c, t)->n == 1 &&
        !codegen_type_is_bool_vector(c, t) && size <= 8) {
        /* one lane: LLVM scalarizes it, so the element's register (v1hi in rax, v1sf in xmm0) */
        a->eightbyte_count = 1;
        if (codegen_type_is_float(c, ast_type(c, t)->base)) {
            a->classes[0] = WalkArgumentSse;
        } else {
            a->classes[0] = WalkArgumentInteger;
        }
        return;
    }
    if (codegen_type_is_vector(c, t)) {
        if (size <=
            16) /* by reference, returned in xmm0; LLVM widens a short one to 16 bytes, and
				   reads it with an aligned 16-byte load */
            a->eightbyte_count = 1, a->classes[0] = WalkArgumentSse,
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
    if ((k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128) &&
        !codegen_type_is_bitint(
            c, t)) { /* (_BitInt(65..128): by reference both ways) */
        a->eightbyte_count = 1, a->classes[0] = WalkArgumentSse,
        a->is_sse_up = true; /* MinGW: returned in xmm0 */
        return;
    }
    if (k == cc::AstTypeKind::LongDouble && !target_is_win64(c)) {
        a->is_in_memory = a->is_x87 =
            true; /* ms_abi elsewhere (no MinGW rule): by reference, returned in st(0) */
        return;
    }
    if (k == cc::AstTypeKind::LongDouble || k == cc::AstTypeKind::Float128 ||
        size > 8) {
        a->is_in_memory = true;
        return;
    }
    a->eightbyte_count = 1;
    if (codegen_type_is_float(c, t)) {
        a->classes[0] = WalkArgumentSse;
    } else {
        a->classes[0] = WalkArgumentInteger;
    }
    if (x64_target_has_no_simd(e) && a->classes[0] == WalkArgumentSse)
        x64_nofp(e);
}
} // namespace codegen

} // extern "C++"
