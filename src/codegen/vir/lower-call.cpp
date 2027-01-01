/* The walker's lowering interface for calls, parameters and returns, and the start and end of a function. */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

/* ---------------- calls ---------------- */

void x64_abi_classify_named(CodegenContext *e, cc::AstQualifiedType t,
                            WalkArgument *a);

/* The largest alignment VIR passes: 64 for a record in memory, else 16. */
namespace
{
/* System V: a variadic function takes a named 32- or 64-byte vector in memory, not in a
   ymm or zmm register (clang); VIR's signatures pass it in the register */
static bool virbuild_variadic_wide_vector(CodegenContext *e,
                                          const WalkArgument *a, int n)
{
    if (!target_is_x64(e->compile_context) || e->msabi)
        return false;
    for (const auto &argument : common::vspan(a, n))
        if (argument.is_vector && !argument.is_in_memory && argument.size > 16)
            return true;
    return false;
}
static uint32_t virbuild_align_limit(const WalkArgument *a)
{
    if (a->is_in_memory || a->piece_bytes >= 32)
        return 65536; /* (a frame slot's limit; a ymm or zmm piece's record as aligned) */
    return 16;
}
} // namespace

namespace
{
/* the widest vector register the function has (System V passes a vector in
   one: zmm with AVX-512F alone, which a move needs, not BW) */
X86Features virbuild_function_features(CodegenContext *e)
{
    uint32_t fn = e->walk_state->function_symbol;
    if (e->walk_state->inline_call)
        fn = e->walk_state->inline_call->function;
    return cc::x86_features_get(e->compile_context, fn);
}

uint64_t virbuild_register_bytes(CodegenContext *e)
{
    X86Features features = virbuild_function_features(e);
    if (x86_feature_has(features, X86_FEATURE_AVX512F))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX))
        return 32;
    return 16;
}

/* System V's classes of a vector or a record of vectors over 16 bytes
   [x86-64 psABI 3.2.3], by the function's widest vector register (as clang):
   a named one that register holds is SSE and SSEUPs, in one register
   (is_sse_up, not in memory); another is MEMORY, and a vector result of it
   comes back in up to four registers of that width (split_register_bytes),
   else through the hidden pointer.  Without SSE2 such a result is in memory
   too. */
void virbuild_sysv_wide_classify(CodegenContext *e, cc::AstQualifiedType t,
                                 WalkArgument *a, bool unnamed)
{
    cc::Unit *c = e->compile_context;
    x64_abi_classify_named(e, t, a);
    a->is_unnamed = unnamed;
    uint64_t width = virbuild_register_bytes(e);
    cc::AstTypeKind element = ast_type_kind(c, ast_type(c, t)->base);
    bool wide_vector = codegen_type_is_vector(c, t) &&
                       !codegen_type_is_bool_vector(c, t) && a->size > 16 &&
                       element != cc::AstTypeKind::Int128 &&
                       element != cc::AstTypeKind::Uint128;
    if (!unnamed && (wide_vector || a->is_wide_record) &&
        (a->size == 32 || a->size == 64) && a->size <= width) {
        a->is_in_memory = false;
        a->is_sse_up = true;
        a->eightbyte_count = 1;
        a->classes[0] = WalkArgumentSse;
        a->align = static_cast<uint32_t>(a->size);
    } else if (wide_vector) {
        uint64_t split = 0;
        if (a->size >= 32 && a->size / width <= 4)
            split = width;
        if (a->size >= 32 && a->size < width)
            split = a->size;
        a->is_sse_up = split != 0;
        a->split_register_bytes = static_cast<uint8_t>(split);
    }
    if (a->is_in_memory && a->is_sse_up &&
        !x86_feature_has(virbuild_function_features(e), X86_FEATURE_SSE2)) {
        a->is_sse_up = false;
        a->split_register_bytes = 0;
    }
}

/* SysV: a record of vectors (AVX's "wide record") the function's registers
   do not hold, in memory both ways as clang (an unnamed one always, as
   clang: va_arg reads it from the overflow area) */
bool virbuild_wide_record_in_memory(CodegenContext *e, cc::AstQualifiedType t)
{
    WalkArgument full{};
    virbuild_sysv_wide_classify(e, t, &full, false);
    return full.is_in_memory && !full.is_sse_up;
}
} // namespace

void virbuild_classify(CodegenContext *e, cc::AstQualifiedType t,
                       WalkArgument *a, bool unnamed)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    cc::AstTypeKind k = ast_type_kind(c, t);

    if (target_is_wasm(c)) {
        wasm_abi_classify(c, t, a, unnamed);
        return;
    }
    /* (a vector of up to 8 bytes: its bytes in one INTEGER or SSE
       eightbyte.  One over 64 bytes is an argument in memory but a result
       in as many ymm or zmm registers as it fills, which VIR's groups do
       not say: not yet) */
    bool sysv_vector_bytes = codegen_type_is_vector(c, t) &&
                             !codegen_type_is_bool_vector(c, t) && size <= 8;
    /* (a packed boolean vector as clang passes it: of up to 64 lanes its
       bits as an integer of their size, or 33 to 64 of them as a double;
       past 128 lanes in memory both ways.  65 to 128 lanes, one argument
       per lane: not yet) */
    if (!e->msabi && codegen_type_is_bool_vector(c, t) &&
        (size <= 8 || ast_type(c, t)->n > 128))
        sysv_vector_bytes = true;
    /* Windows x64: a record of 1, 2, 4 or 8 bytes in one general register, another by reference
       to the caller's copy (a result through a hidden pointer), as the direct emitter's
       x64w_classify.  A vector and __int128 go by reference too, and come back in
       xmm0 (is_sse_up); long double, __float128 and a large _BitInt by reference both ways. */
    bool win64_wide =
        (k == cc::AstTypeKind::LongDouble &&
         size > 8) || /* (MSVC's is a double) */
        k == cc::AstTypeKind::Float128 ||
        codegen_type_is_bitint_big(c, t) || k == cc::AstTypeKind::Int128 ||
        k == cc::AstTypeKind::
                 Uint128; /* (_BitInt(65..128): by reference both ways) */
    /* a vector of one lane: its element's register; one past 64 bytes: by reference both
       ways */
    bool win64_vector =
        codegen_type_is_vector(c, t) && !codegen_type_is_bool_vector(c, t) &&
        ((ast_type(c, t)->n == 1 && size <= 8) ||
         (ast_type(c, t)->n > 1 && (size == 4 || size == 8 || size == 16 ||
                                    size == 32 || size == 64 || size > 64)));
    // TODO: #2136 clang passes each lane in a position of its own
    /* (Windows x64: a packed boolean vector as clang passes it there: not yet) */
    if (target_is_x64(c) && e->msabi && codegen_type_is_bool_vector(c, t)) {
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail,
                 "win64 boolean vector sz=%llu",
                 static_cast<unsigned long long>(size));
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureRecordArgumentOrResult));
    }
    if (target_is_x64(c) && e->msabi && (win64_wide || win64_vector)) {
        x64w_classify(e, t, a, unnamed);
        if (ast_type(c, t)->n == 1 && codegen_type_is_vector(c, t)) {
            /* (one lane: as a record of its size, or the float it holds) */
            a->is_vector = false;
            a->is_record = a->classes[0] == WalkArgumentInteger;
        }
        if (a->is_sse_up && !a->is_in_memory)
            a->is_vector = true; /* (its class: V128, in xmm0 as a result) */
        if (a->is_sse_up && size < 16) {
            /* a vector of 4 or 8 bytes: by reference, returned in xmm0's low bytes (a float's
               or a double's class) */
            a->is_vector = false;
            a->align = 8;
        }
        if (a->is_sse_up && a->is_in_memory) {
            /* a vector of 32 or 64 bytes: by reference, returned in xmm0 and on, 16 bytes each
               (LLVM without AVX) */
            a->is_in_memory = a->is_vector = false;
            a->piece_bytes = 16;
            a->eightbyte_count = static_cast<uint8_t>(size / 16);
            for (auto &piece_class : a->classes)
                piece_class = WalkArgumentSse;
        }
        return;
    }
    if (target_is_x64(c) && e->msabi &&
        (codegen_type_is_record(c, t) || codegen_type_is_array(c, t))) {
        x64w_classify(e, t, a, unnamed);
        a->is_record = true;
        if (a->is_sse_up || a->is_x87) {
            snprintf(e->vir_builder->failure_detail,
                     sizeof e->vir_builder->failure_detail,
                     "win64 record sz=%llu al=%u",
                     static_cast<unsigned long long>(size), a->align);
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        }
        return;
    }
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi &&
        (codegen_type_is_record(c, t) || k == cc::AstTypeKind::Int128 ||
         k == cc::AstTypeKind::Uint128 || codegen_type_is_bitint_big(c, t) ||
         sysv_vector_bytes)) {
        /* (an empty C record, of size 0: no register and no stack, as clang) */
        if (!size) {
            memset(a, 0, sizeof *a);
            a->is_unnamed = unnamed;
            a->is_record = true;
            a->align = 8;
            return;
        }
        x64_abi_classify_named(e, t, a);
        a->is_unnamed = unnamed;
        a->is_record = codegen_type_is_record(c, t) || sysv_vector_bytes;
        a->is_vector = false;
        /* (SSE+SSEUP: a record of one __float128 or 16-byte vector, its
           16 bytes in one xmm register, as AAPCS64's q pieces) */
        if (a->is_sse_up && !a->is_in_memory && a->eightbyte_count == 1 &&
            size == 16) {
            a->is_sse_up = false;
            a->piece_bytes = 16;
        }
        /* (a record of one __m256 or __m512, or of vectors filling one, in
           a ymm or zmm register: one piece of its size) */
        if (a->is_wide_record && !unnamed) {
            WalkArgument full{};
            virbuild_sysv_wide_classify(e, t, &full, false);
            if (!full.is_in_memory && full.is_sse_up &&
                (size == 32 || size == 64)) {
                a->is_in_memory = false;
                a->is_sse_up = false;
                a->is_wide_record = false;
                a->piece_bytes = static_cast<uint8_t>(size);
                a->eightbyte_count = 1;
                /* (its type's alignment stays: the stack's when the registers
                   run out) */
                for (auto &piece_class : a->classes)
                    piece_class = WalkArgumentSse;
            }
        }
        if ((a->is_x87 && !a->is_in_memory) || a->is_sse_up ||
            (a->is_wide_record && !(unnamed && a->is_in_memory) &&
             !virbuild_wide_record_in_memory(e, t)) ||
            a->bool_lane_count || a->align > virbuild_align_limit(a)) {
            snprintf(e->vir_builder->failure_detail,
                     sizeof e->vir_builder->failure_detail,
                     "sz=%llu al=%u mem=%d eb=%d x87=%d up=%d wr=%d",
                     static_cast<unsigned long long>(size), a->align,
                     a->is_in_memory, a->eightbyte_count, a->is_x87,
                     a->is_sse_up, a->is_wide_record);
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        }
        return;
    }
    /* SysV: a vector of 16, 32 or 64 bytes in one vector register, the wider
       ones where the target has registers of that width.  A variadic one
       of 16 bytes too (va_arg reads it from the xmm save area); a wider
       variadic one is in memory, as clang. */
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi &&
        codegen_type_is_vector(c, t) && !codegen_type_is_bool_vector(c, t) &&
        (size == 16 || /* (one common::Int128 lane too: in xmm, as clang) */
         (codegen_type_size(c, ast_type(c, t)->base) <= 8 &&
          (size == 32 || size == 64) && !unnamed &&
          virbuild_register_bytes(e) >= size))) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = static_cast<uint32_t>(size);
        a->is_vector = true;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentSse;
        return;
    }
    /* SysV: a packed boolean vector of 65 to 128 lanes is one integer
       argument per lane (LLVM legalizes <N x i1> so: a general register,
       then an 8-byte stack slot each), a result through the hidden pointer
       (virbuild_lanes_expand) */
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi &&
        codegen_type_is_bool_vector(c, t) && ast_type(c, t)->n > 64 &&
        ast_type(c, t)->n <= 128) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = 8;
        a->is_record = true;
        a->is_in_memory = true;
        a->bool_lane_count = static_cast<uint8_t>(ast_type(c, t)->n);
        return;
    }
    /* SysV: a wider vector (no register of its width) is an argument in
       memory, a result in up to four of the widest registers the function
       has (xmm, ymm or zmm: clang's split), or one too wide for four through
       the hidden pointer */
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi &&
        codegen_type_is_vector(c, t) && !codegen_type_is_bool_vector(c, t) &&
        size > 16) {
        virbuild_sysv_wide_classify(e, t, a, unnamed);
        if (a->is_in_memory) {
            a->is_record = true;
            a->is_vector = false;
            a->is_sse_up = false;
            if (a->align > virbuild_align_limit(a))
                virbuild_fail(
                    e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
            return;
        }
        snprintf(
            e->vir_builder->failure_detail,
            sizeof e->vir_builder->failure_detail, "vector sz=%llu split=%d",
            static_cast<unsigned long long>(size), a->split_register_bytes);
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureRecordArgumentOrResult));
    }
    /* SysV: x87 long double in memory (X87, X87UP: an argument's class is
       MEMORY), a result in st(0) (virbuild_register_result) */
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi &&
        k == cc::AstTypeKind::LongDouble && size == 16) {
        memset(a, 0, sizeof *a);
        a->size = 16;
        a->align = 16;
        a->is_unnamed = unnamed;
        a->is_record = true;
        a->is_in_memory = true;
        a->is_x87 = true;
        return;
    }
    /* AAPCS64: IEEE binary128 (long double on Linux, __float128) in one q
       register, as a 16-byte vector (C.3-C.4): its value is a 16-byte object
       (SPEC-vir.md 7.6).  SysV's __float128 is SSE+SSEUP: one xmm register */
    if (((!target_is_x64(c) && k == cc::AstTypeKind::LongDouble) ||
         (k == cc::AstTypeKind::Float128 && !target_is_win64(c) &&
          !e->msabi)) &&
        size == 16) {
        memset(a, 0, sizeof *a);
        a->size = 16;
        a->is_unnamed = unnamed;
        a->align = 16;
        a->is_vector = true;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentSse;
        return;
    }
    /* AAPCS64 and Apple's (clang): a packed boolean vector argument of up
       to 4 bytes as its bits in a general register (an i32), of 8 or 16
       bytes in a v register (<2 x i32>, <4 x i32>); one of 64 or 128 lanes
       a lane at a time (bool_lane_count: virbuild_lanes_expand).  A result:
       see virbuild_bool_vector_result */
    if (!target_is_x64(c) && codegen_type_is_bool_vector(c, t) &&
        (ast_type(c, t)->n == 64 || ast_type(c, t)->n == 128)) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = 8;
        a->is_record = true;
        a->bool_lane_count = static_cast<uint8_t>(ast_type(c, t)->n);
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        return;
    }
    /* (a larger one: by reference to a copy, as a composite of over 16
       bytes, B.4) */
    if (!target_is_x64(c) && codegen_type_is_bool_vector(c, t) && size > 16) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = 16;
        a->is_record = true;
        a->is_in_memory = true;
        return;
    }
    if (!target_is_x64(c) && codegen_type_is_bool_vector(c, t) && size <= 16) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = 8;
        a->is_record = true;
        a->eightbyte_count = 1;
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        a->is_stacked_as_word = size <= 4 && target_is_darwin(c);
        if (size > 4) {
            a->piece_bytes = static_cast<uint8_t>(size);
            a->classes[0] = a->classes[1] = WalkArgumentSse;
            if (size == 16)
                a->align = 16;
        }
        return;
    }
    /* AAPCS64: a short vector of 8 or 16 bytes in one v register (C.3-C.4;
       an argument of up to 4 bytes, clang's i32 in a general register); a larger one by reference, as a composite of
       over 16 bytes (B.4), and a larger result through x8 */
    if (!target_is_x64(c) && codegen_type_is_vector(c, t) &&
        !codegen_type_is_bool_vector(c, t)) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->is_unnamed = unnamed;
        a->align = 8;
        if (size == 16) {
            a->align = 16;
            a->is_vector = true;
            a->eightbyte_count = 1;
            a->classes[0] = a->classes[1] = WalkArgumentSse;
            return;
        }
        if (size == 8) {
            a->is_record = true; /* (its bytes, as a double) */
            a->piece_bytes = 8;
            a->eightbyte_count = 1;
            a->classes[0] = a->classes[1] = WalkArgumentSse;
            return;
        }
        if (size <= 4) { /* (clang: as an i32, in a general register) */
            a->is_record = true;
            a->eightbyte_count = 1;
            a->classes[0] = a->classes[1] = WalkArgumentInteger;
            a->is_stacked_as_word = target_is_darwin(c);
            return;
        }
        if (size > 16 && codegen_type_alignment(c, t) <= 16) {
            a->is_in_memory = true;
            a->is_record = true;
            a->align = 16;
            return;
        }
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "a64 vector sz=%llu",
                 static_cast<unsigned long long>(size));
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureRecordArgumentOrResult));
    }
    /* AAPCS64 (and Apple's): a homogeneous aggregate of 1 to 4 floats or
       doubles in as many v registers (C.2-C.4); another record of up to 16
       bytes in one or two general registers (B.3, C.10-C.12); a larger one by
       reference to the caller's copy (B.4), a larger result through x8.  (An
       aggregate of vectors or of half or quad precision members: not yet.) */
    if (!target_is_x64(c) && codegen_type_is_record(c, t)) {
        int hfa_count = 0, hfa_member = 0;
        uint32_t al = a64_abi_type_alignment(c, t);

        hfa_member = codegen::a64_abi_hfa_float_classify(c, t, &hfa_count);
        /* (of binary128 members, or of 16-byte vectors: as many q registers) */
        if (!hfa_member && a64_abi_hfa_classify(c, t, &hfa_count) == 16)
            hfa_member = 16;
        /* (of 8-byte vectors: as many d registers, their bits as doubles') */
        if (!hfa_member && a64_abi_hfa_classify(c, t, &hfa_count) == 8)
            hfa_member = 8;
        /* (of halves, _Float16 or __bf16: as many h registers) */
        if (!hfa_member && a64_abi_hfa_classify(c, t, &hfa_count) == 2)
            hfa_member = 2;
        /* (an empty C record, of size 0: no register and no stack, as clang) */
        if (!size) {
            memset(a, 0, sizeof *a);
            a->is_unnamed = unnamed;
            a->is_record = true;
            a->align = 8;
            return;
        }
        /* (a homogeneous aggregate of other members: not yet) */
        if (!hfa_member && a64_abi_hfa_classify(c, t, &hfa_count)) {
            snprintf(e->vir_builder->failure_detail,
                     sizeof e->vir_builder->failure_detail,
                     "a64 record sz=%llu al=%u hfa=%d",
                     static_cast<unsigned long long>(size),
                     codegen_type_alignment(c, t),
                     a64_abi_hfa_classify(c, t, &hfa_count));
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        }
        memset(a, 0, sizeof *a);
        a->is_unnamed = unnamed;
        a->is_record = true;
        a->align = 8;
        if (al > 8)
            a->align = 16;
        /* (aligned to 32 or 64 and not a homogeneous aggregate: over 16
           bytes, by reference to a copy aligned as the type, as clang; a
           homogeneous aggregate keeps its members' alignment on the stack,
           its home is aligned by virbuild_params) */
        if (codegen_type_alignment(c, t) > 16 && !hfa_member)
            a->align = codegen_type_alignment(c, t);
        if (hfa_member) {
            a->size = size;
            a->piece_bytes = static_cast<uint8_t>(hfa_member);
            a->eightbyte_count = static_cast<uint8_t>(hfa_count);
            for (auto &piece_class : a->classes)
                piece_class = WalkArgumentSse;
            return;
        }
        if (size > 16) {
            a->is_in_memory = true;
            a->size = size;
            return;
        }
        a->size = size;
        a->eightbyte_count = static_cast<uint8_t>((size + 7) / 8);
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        return;
    }
    /* AAPCS64: a _BitInt of over 16 bytes by reference to the caller's
       copy, a result through x8, as a composite of over 16 bytes (B.4; clang,
       as SysV's in memory above) */
    if (!target_is_x64(c) && codegen_type_is_bitint_big(c, t) && size > 16) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->align = 8; /* (the copy aligned as the type, as a record's) */
        if (codegen_type_alignment(c, t) > 8)
            a->align = 16;
        if (codegen_type_alignment(c, t) > 16)
            a->align = codegen_type_alignment(c, t);
        a->is_unnamed = unnamed;
        a->is_in_memory = true;
        return;
    }
    /* AAPCS64: an __int128 in an even-numbered pair of x registers, or
       16-aligned on the stack (C.8-C.9); a result in x0:x1.  The pieces are
       those of x86-64's SysV classification, two INTEGER eightbytes. */
    if (!target_is_x64(c) &&
        (k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128)) {
        memset(a, 0, sizeof *a);
        a->size = size;
        a->align = 16;
        a->is_unnamed = unnamed;
        a->eightbyte_count = 2;
        a->classes[0] = a->classes[1] = WalkArgumentInteger;
        return;
    }
    memset(a, 0, sizeof *a);
    a->size = size;
    if (codegen_type_alignment(c, t) > 8) {
        a->align = codegen_type_alignment(c, t);
    } else {
        a->align = 8;
    }
    a->is_unnamed = unnamed;
    if (codegen_type_is_record(c, t) || codegen_type_is_array(c, t) ||
        codegen_type_is_vector(c, t) || codegen_type_is_wide(c, t) ||
        (k == cc::AstTypeKind::LongDouble && size > 8) ||
        k == cc::AstTypeKind::Float128 || size > 8) {
        snprintf(e->vir_builder->failure_detail,
                 sizeof e->vir_builder->failure_detail, "kind=%d sz=%llu",
                 static_cast<int>(k), static_cast<unsigned long long>(size));
        virbuild_fail(e,
                      virbuild_failure(VirbuildFailureRecordArgumentOrResult));
    }
    a->eightbyte_count = 1;
    a->classes[0] = a->classes[1] =
        codegen_type_is_float(c, t) ? WalkArgumentSse : WalkArgumentInteger;
}

void virbuild_variadic_argument(const CodegenContext *e, WalkArgument *a)
{
    if (!target_is_winarm64(e->compile_context) || a->is_in_memory ||
        !a->eightbyte_count || a->bool_lane_count)
        return;
    if (a->classes[0] != WalkArgumentInteger)
        a->is_record = true; /* (its bytes, whatever they are) */
    a->is_vector = false;
    a->piece_bytes = 0;
    a->eightbyte_count = static_cast<uint8_t>((a->size + 7) / 8);
    for (auto &piece_class : a->classes)
        piece_class = WalkArgumentInteger;
    if (a->size > 16) {
        a->is_in_memory = true;
        a->eightbyte_count = 0;
    }
}

/* AAPCS64 (clang): a vector result of up to 4 bytes is in v0 the way LLVM
   legalizes it, each of its n lanes (es bytes) widened to stride = 8 / n
   bytes of d0; a single lane, or halves, in s0 as they are (arch/a64/codegen/abi.cpp).
   Three lanes are in w0 to w2, see virbuild_result_lane_registers */
bool virbuild_small_vector_result(CodegenContext *e, cc::AstQualifiedType t,
                                  uint32_t *n, uint32_t *es, uint32_t *stride)
{
    cc::Unit *c = e->compile_context;
    /* (WebAssembly: such a vector is in memory, arch/wasm/codegen/abi.cpp) */
    if (target_is_x64(c) || target_is_wasm(c) ||
        !codegen_type_is_vector(c, t) || codegen_type_is_bool_vector(c, t) ||
        codegen_type_size(c, t) > 4)
        return false;
    auto size = static_cast<uint32_t>(codegen_type_size(c, t));
    *n = ast_type(c, t)->n;
    *es = size;
    *stride = 0;
    /* (halves are not widened: their bits as one lane's) */
    const auto lane = ast_type_kind(c, ast_type(c, t)->base);
    if (lane == cc::AstTypeKind::Float16 || lane == cc::AstTypeKind::Bfloat16)
        *n = 1;
    if (*n > 1) {
        *es = size / *n;
        *stride = 8 / *n;
        /* (three lanes: a type of four, the last one padding) */
        if (ast_type(c, t)->ext == 3)
            *n = 3;
    }
    return true;
}

/* the value of such a result at [raddr]: an f64 of its widened lanes, or
   an f32 of its one lane's bits */
uint32_t virbuild_small_vector_result_pack(CodegenContext *e, int raddr,
                                           cc::AstQualifiedType t)
{
    uint32_t n = 0, es = 0, stride = 0;
    virbuild_small_vector_result(e, t, &n, &es, &stride);
    int q = virbuild_treg(e);
    if (n <= 1) {
        CodegenLvalue at = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(raddr),
                            .align = 1};
        virbuild_load(e, q, &at, static_cast<int>(es), false);
        uint32_t v = virbuild_insn_append(
            e, vir::Op::Bitcast, vir::Type::F32, 0,
            virbuild_register_read(e, q, vir::Type::I32), 0, 0);
        virbuild_tfree(e, q);
        return v;
    }
    uint32_t acc = virbuild_constant_integer(e, vir::Type::I64, 0);
    for (uint32_t k = 0; k < n; k++) {
        CodegenLvalue at = {.kind = CodegenLvalueRegister,
                            .register_number = static_cast<uint8_t>(raddr),
                            .align = 1,
                            .offset = static_cast<int64_t>(k * es)};
        virbuild_load(e, q, &at, static_cast<int>(es), false);
        uint32_t lane = virbuild_register_read(e, q, vir::Type::I64);
        if (k)
            lane = virbuild_insn_append(
                e, vir::Op::Shl, vir::Type::I64, 0, lane,
                virbuild_constant_integer(e, vir::Type::I64, 8 * stride * k),
                0);
        acc = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, acc, lane,
                                   0);
    }
    virbuild_tfree(e, q);
    return virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F64, 0, acc, 0,
                                0);
}

/* AAPCS64 and Apple's (clang, as LLVM legalizes them): a packed boolean
   vector result of 2, 4 or 8 lanes is in d0, each lane a 0 or 1 widened to
   8 / n bytes (kind 1); one of 3, 5, 6 or 7 lanes in x0 up, a lane each
   (kind 2); one of 16 lanes in q0, a byte each (kind 4); one of more than 8
   lanes otherwise its packed bytes through x8 (kind 3) */
int virbuild_bool_vector_result(CodegenContext *e, cc::AstQualifiedType t,
                                uint32_t *n)
{
    cc::Unit *c = e->compile_context;
    if (target_is_x64(c) || target_is_wasm(c) ||
        !codegen_type_is_bool_vector(c, t))
        return 0;
    *n = ast_type(c, t)->n;
    if (*n == 1) /* (as a record of one byte: in w0) */
        return 0;
    if (*n == 2 || *n == 4 || *n == 8)
        return 1;
    if (*n == 3 || (*n >= 5 && *n <= 7))
        return 2;
    if (*n == 16)
        return 4;
    if (*n > 8)
        return 3;
    return 0;
}

/* AAPCS64 and Apple's (clang): how many lanes of a vector result of type t are
   in a general register each, x0 up; 0 if it is returned another way */
uint32_t virbuild_result_lane_registers(CodegenContext *e,
                                        cc::AstQualifiedType t)
{
    uint32_t n = 0, es = 0, stride = 0;
    if (virbuild_bool_vector_result(e, t, &n) == 2)
        return n;
    if (virbuild_small_vector_result(e, t, &n, &es, &stride) && n == 3)
        return n;
    return 0;
}

/* lane i (0 or 1) of the packed object at [raddr], as an i64 */
uint32_t virbuild_bool_lane_load(CodegenContext *e, int raddr, uint32_t i)
{
    int q = virbuild_treg(e);
    CodegenLvalue at = {.kind = CodegenLvalueRegister,
                        .register_number = static_cast<uint8_t>(raddr),
                        .align = 1,
                        .offset = static_cast<int64_t>(i / 8)};
    virbuild_load(e, q, &at, 1, false);
    uint32_t v = virbuild_register_read(e, q, vir::Type::I64);
    virbuild_tfree(e, q);
    if (i % 8)
        v = virbuild_insn_append(
            e, vir::Op::Lshr, vir::Type::I64, 0, v,
            virbuild_constant_integer(e, vir::Type::I64, i % 8), 0);
    return virbuild_insn_append(e, vir::Op::And, vir::Type::I64, 0, v,
                                virbuild_constant_integer(e, vir::Type::I64, 1),
                                0);
}

/* a d0 result of n lanes, from the packed object at [raddr] */
uint32_t virbuild_bool_vector_result_pack(CodegenContext *e, int raddr,
                                          uint32_t n)
{
    uint32_t acc = virbuild_constant_integer(e, vir::Type::I64, 0);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t lane = virbuild_bool_lane_load(e, raddr, i);
        if (i)
            lane = virbuild_insn_append(
                e, vir::Op::Shl, vir::Type::I64, 0, lane,
                virbuild_constant_integer(e, vir::Type::I64, 64 / n * i), 0);
        acc = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, acc, lane,
                                   0);
    }
    return virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F64, 0, acc, 0,
                                0);
}

/* a q0 result of 16 lanes, a byte each, from the packed object at [raddr] */
uint32_t virbuild_bool_vector_result_pack16(CodegenContext *e, int raddr)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame,
                        .align = 16,
                        .offset = virbuild_walk_slot_temporary(e, 16, 16)};
    int q = virbuild_treg(e);
    for (uint32_t h = 0; h < 2; h++) {
        uint32_t acc = virbuild_constant_integer(e, vir::Type::I64, 0);
        for (uint32_t i = 0; i < 8; i++) {
            uint32_t lane = virbuild_bool_lane_load(e, raddr, 8 * h + i);
            if (i)
                lane = virbuild_insn_append(
                    e, vir::Op::Shl, vir::Type::I64, 0, lane,
                    virbuild_constant_integer(e, vir::Type::I64, 8 * i), 0);
            acc = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, acc,
                                       lane, 0);
        }
        virbuild_register_write(e, q, acc);
        virbuild_store(e, q, &at, 8);
        codegen_lvalue_advance(&at, 8);
    }
    virbuild_tfree(e, q);
    at.offset -= 16;
    int ra = virbuild_laddr(e, &at);
    uint32_t v = virbuild_vector_load(e, vir::Type::I64x2, 8, ra, 0);
    virbuild_tfree(e, ra);
    return v;
}

namespace
{
/* lanes[i] (each an i64 whose low bit is lane i) packed into the slot at off */
void virbuild_bool_lanes_store(CodegenContext *e, const uint32_t *lanes,
                               uint32_t n, int64_t off)
{
    uint32_t acc = virbuild_constant_integer(e, vir::Type::I64, 0);
    for (uint32_t i = 0; i < n; i++) {
        uint32_t lane = virbuild_insn_append(
            e, vir::Op::And, vir::Type::I64, 0, lanes[i],
            virbuild_constant_integer(e, vir::Type::I64, 1), 0);
        if (i)
            lane = virbuild_insn_append(
                e, vir::Op::Shl, vir::Type::I64, 0, lane,
                virbuild_constant_integer(e, vir::Type::I64, i), 0);
        acc = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64, 0, acc, lane,
                                   0);
    }
    int q = virbuild_treg(e);
    virbuild_register_write(e, q, acc);
    CodegenLvalue at = {.kind = CodegenLvalueFrame, .align = 1, .offset = off};
    virbuild_store(e, q, &at, static_cast<int>((n + 7) / 8));
    virbuild_tfree(e, q);
}
} // namespace

namespace
{
/* such a result of a call, v, into its slot at off */
void virbuild_small_vector_result_store(CodegenContext *e, uint32_t v,
                                        cc::AstQualifiedType t, int64_t off)
{
    uint32_t n = 0, es = 0, stride = 0;
    codegen::virbuild_small_vector_result(e, t, &n, &es, &stride);
    int q = virbuild_treg(e);
    if (codegen::virbuild_result_lane_registers(e, t)) {
        /* (the projections follow their call) */
        std::array<uint32_t, 3> lanes;
        for (uint32_t k = 0; k < n; k++)
            lanes[k] = virbuild_insn_append(e, vir::Op::Proj, vir::Type::I64, 0,
                                            v, k, 0);
        for (uint32_t k = 0; k < n; k++) {
            virbuild_register_write(e, q, lanes[k]);
            CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                .align = 1,
                                .offset = off + static_cast<int64_t>(k * es)};
            virbuild_store(e, q, &at, static_cast<int>(es));
        }
        virbuild_tfree(e, q);
        return;
    }
    vir::Type ity = vir::Type::I64;
    if (n <= 1)
        ity = vir::Type::I32;
    uint32_t bits = virbuild_insn_append(e, vir::Op::Bitcast, ity, 0, v, 0, 0);
    if (n <= 1)
        bits = virbuild_insn_append(e, vir::Op::Ext, vir::Type::I64, 2, bits, 0,
                                    0);
    for (uint32_t k = 0; k < n || (!k && n <= 1); k++) {
        uint32_t lane = bits;
        if (k)
            lane = virbuild_insn_append(
                e, vir::Op::Lshr, vir::Type::I64, 0, bits,
                virbuild_constant_integer(e, vir::Type::I64, 8 * stride * k),
                0);
        virbuild_register_write(e, q, lane);
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 1,
                            .offset = off + static_cast<int64_t>(k * es)};
        virbuild_store(e, q, &at, static_cast<int>(es));
    }
    virbuild_tfree(e, q);
}
} // namespace

/* where piece j of a is, from its start: an eightbyte, or a member of a
   homogeneous floating-point aggregate */
int64_t virbuild_piece_offset(const WalkArgument *a, int j)
{
    if (a->piece_bytes)
        return static_cast<int64_t>(a->piece_bytes) * j;
    return a->padding_bytes + 8 * static_cast<int64_t>(j);
}

/* a half member of a homogeneous aggregate (AAPCS64 C.2-C.4: an h register,
   VIR's f32 piece with the half's bits in its low 16): loaded from and
   stored to its 2 bytes through a general register */
uint32_t virbuild_half_piece_load(CodegenContext *e, const CodegenLvalue *at)
{
    int q = virbuild_treg(e);
    virbuild_load(e, q, at, 2, false);
    uint32_t bits = virbuild_register_read(e, q, vir::Type::I32);
    virbuild_tfree(e, q);
    return virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::F32, 0, bits, 0,
                                0);
}

void virbuild_half_piece_store(CodegenContext *e, uint32_t v,
                               const CodegenLvalue *at)
{
    int q = virbuild_treg(e);
    virbuild_register_write(
        e, q,
        virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::I32, 0, v, 0, 0));
    virbuild_store(e, q, at, 2);
    virbuild_tfree(e, q);
}

/* an argument passed as its address: in memory, or Windows x64's vector or __int128 (is_sse_up:
   returned in xmm0, passed by reference) */
namespace
{
/* Windows x64's vector of 32 or 64 bytes: as LLVM, one pointer per 16 bytes (pieces of 16) */
static bool virbuild_argument_split(const WalkArgument *a)
{
    return a->is_sse_up && a->piece_bytes == 16;
}

static bool virbuild_argument_by_reference(const WalkArgument *a)
{
    return (a->is_in_memory || a->is_sse_up) && !virbuild_argument_split(a);
}
} // namespace

static uint32_t virbuild_piece_class(const WalkArgument *a, unsigned piece)
{
    piece = std::min<unsigned int>(
        piece, 3); /* (pieces 4 to 7: piece 3's class, as vir::group_class) */

    if (a->is_externref)
        return vir::VirClassExternref;
    if (a->classes[piece] == WalkArgumentInteger)
        return vir::VirClassInt;
    if (a->piece_bytes == 16)
        return vir::VirClassV128;
    if (a->piece_bytes == 32)
        return vir::VirClassV256;
    if (a->piece_bytes == 64)
        return vir::VirClassV512;
    if (a->piece_bytes == 4 || a->piece_bytes == 2)
        return vir::VirClassF32;
    if (a->piece_bytes == 8)
        return vir::VirClassF64;
    if (a->is_vector && !a->is_record && !a->is_in_memory) {
        if (a->size == 16)
            return vir::VirClassV128;
        if (a->size == 32)
            return vir::VirClassV256;
        return vir::VirClassV512;
    }
    if (a->size <= 4) { /* (a half: its bits in the low 16 of an s register) */
        return vir::VirClassF32;
    }
    return vir::VirClassF64;
}

namespace
{
/* the flags of its group */
static uint32_t virbuild_group_unnamed(const WalkArgument *a)
{
    uint32_t flags = 0;
    if (a->is_simd)
        flags = vir::GROUP_SIMD;
    if (a->is_unnamed)
        return flags | vir::GROUP_UNNAMED;
    if (a->is_x87)
        return vir::GROUP_X87;
    return flags;
}

/* SysV: a result classified in memory that comes back in registers: an x87
   long double (or a record of one, a complex long double) in st(0) (and
   st(1)), a union of one with an integer in its second eightbyte alone in rax
   and rdx, or a vector split into xmm registers */
bool virbuild_result_in_registers(const WalkArgument *r)
{
    return r->is_x87 || r->is_x87_then_integer ||
           (r->is_in_memory && r->split_register_bytes);
}

/* ... as VIR's v128 pieces of 16 bytes each (an x87 value's the lowering
   moves to and from the x87 stack: VIR_GROUP_X87) */
void virbuild_register_result(WalkArgument *r)
{
    /* (a vector over 16 bytes split into xmm registers: as many v128 pieces) */
    if (r->is_in_memory && r->split_register_bytes && !r->is_x87) {
        r->is_in_memory = false;
        r->piece_bytes = r->split_register_bytes;
        r->eightbyte_count =
            static_cast<uint8_t>(r->size / r->split_register_bytes);
        for (auto &piece_class : r->classes)
            piece_class = WalkArgumentSse;
        return;
    }
    if (r->is_x87_then_integer) {
        r->is_in_memory = false;
        r->is_record = true;
        r->eightbyte_count = 2;
        for (auto &piece_class : r->classes)
            piece_class = WalkArgumentInteger;
        return;
    }
    if (!r->is_x87)
        return;
    r->is_in_memory = false;
    r->is_record = true;
    r->piece_bytes = 16;
    r->eightbyte_count = static_cast<uint8_t>(r->size / 16);
    for (auto &piece_class : r->classes)
        piece_class = WalkArgumentSse;
}
} // namespace

static uint32_t virbuild_call_group_pack(const WalkArgument *a, uint32_t *w,
                                         bool result)
{
    uint32_t pc = virbuild_piece_class(a, 0);

    if (a->is_in_memory) {
        /* (a variadic one keeps its flag: Apple's arm64 puts every unnamed argument, a copy's address too, on the stack) */
        uint32_t unnamed = 0;
        if (!result)
            unnamed = virbuild_group_unnamed(a);
        w[0] = vir::group_word0(result ? vir::VirGroupSret : vir::VirGroupMem,
                                0, 0, 0, 0, 0, unnamed);
        w[1] = vir::group_word1(static_cast<uint32_t>(a->size),
                                virbuild_integer_log2(a->align));
        return 0;
    }
    if (!a->is_in_memory && !a->eightbyte_count) {
        w[0] = vir::group_word0(vir::VirGroupReg, 0, 0, 0, 0, 0,
                                virbuild_group_unnamed(a));
        /* (passes nothing: a C++ empty class's byte too, as C's empty record of size 0) */
        w[1] = vir::group_word1(0, virbuild_integer_log2(a->align));
        return 0;
    }
    std::array<uint32_t, 4> piece_classes = {pc, 0, 0, 0};
    for (unsigned j = 1; j < a->eightbyte_count && j < 4; j++)
        piece_classes[j] = virbuild_piece_class(a, j);
    uint32_t second = 0;
    if (a->padding_bytes)
        second = vir::GROUP_SECOND_WORD;
    w[0] = vir::group_word0(
        vir::VirGroupReg, a->eightbyte_count, pc, piece_classes[1],
        piece_classes[2], piece_classes[3], virbuild_group_unnamed(a) | second);
    /* the size: Apple packs scalar stack arguments and homogeneous aggregates;
       another record's is rounded up to its words, which go on the stack
       whole */
    uint64_t size = a->size;
    if (a->is_stacked_as_word)
        size = 4;
    else if (a->is_record && !a->piece_bytes && !a->is_single_element)
        size = (size + 7) & ~static_cast<uint64_t>(7);
    w[1] = vir::group_word1(static_cast<uint32_t>(size),
                            virbuild_integer_log2(a->align));
    return pc;
}

static vir::Type virbuild_pass_class_type(uint32_t pc)
{
    if (pc == vir::VirClassV128) {
        return vir::Type::I64x2;
    }
    if (pc == vir::VirClassV256) {
        return vir::Type::I64x4;
    }
    if (pc == vir::VirClassV512) {
        return vir::Type::I64x8;
    }
    if (pc == vir::VirClassF32) {
        return vir::Type::F32;
    }
    if (pc == vir::VirClassF64) {
        return vir::Type::F64;
    }
    if (pc == vir::VirClassExternref) {
        return vir::Type::Externref;
    }
    return vir::Type::I64;
}

/* a record's piece of 1, 2 or 4 bytes, zero-extended.  Loading the whole word
   would read past what was stored, which the CPU cannot forward from the
   narrower store: a stall on every such call */
static uint32_t virbuild_call_narrow_load(CodegenContext *e, int64_t off,
                                          int bytes)
{
    int64_t rel = 0;
    uint32_t slot =
        virbuild_slot_find(e, off, static_cast<uint64_t>(bytes), &rel);

    uint32_t v = virbuild_insn_append(
        e, vir::Op::Load, vir::Type::I32,
        virbuild_memory_flags_make(bytes, static_cast<uint32_t>(bytes), false),
        virbuild_slot_address(e, slot, rel), 0, 0);

    return virbuild_insn_append(e, vir::Op::Ext, vir::Type::I64, 2, v, 0, 0);
}

/* a slot word's value, loaded (vir/pass/slot-forwarding.cpp gives it the stored value) */
static uint32_t virbuild_call_word_load(CodegenContext *e, int64_t off,
                                        vir::Type ty)
{
    int64_t rel = 0;
    uint64_t bytes = 8;
    if (ty == vir::Type::F32)
        bytes =
            4; /* (a float's 4: the last member of a homogeneous aggregate ends its slot) */
    uint32_t slot = virbuild_slot_find(e, off, bytes, &rel);

    {
        uint32_t v = virbuild_insn_append(
            e, vir::Op::Load, ty,
            virbuild_memory_flags_make(ty == vir::Type::F32 ? 4 : 8, 8, false),
            virbuild_slot_address(e, slot, rel), 0, 0);

        return v;
    }
}

/* the vector at frame offset off, as one value */
static uint32_t virbuild_call_vector_load(CodegenContext *e, int64_t off,
                                          vir::Type ty)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame, .offset = off};
    int q = virbuild_laddr(e, &at);
    uint32_t v = virbuild_vector_load(e, ty, 8, q, 0);
    virbuild_tfree(e, q);
    return v;
}

namespace
{
static constexpr unsigned VIRBUILD_LANE_ARGUMENTS_MAX = 300;
static constexpr uint16_t VIRBUILD_NOT_A_LANE = 0xffff;

/* AAPCS64 and Apple's (clang, as LLVM legalizes <64 x i1> and <128 x i1>):
   a boolean vector argument of 64 or 128 lanes is that many arguments, each
   lane an i32 (a general register, then a stack slot: 8 bytes, Apple's 4).
   a with each such argument a lane at a time in out, lane[i] the lane out[i]
   is (its byte in slot) or VIRBUILD_NOT_A_LANE; the count, 0 if too many */
unsigned virbuild_lanes_expand(CodegenContext *e, const WalkArgument *a, int n,
                               WalkArgument *out, uint16_t *lane)
{
    unsigned m = 0;
    for (int k = 0; k < n; k++) {
        unsigned count = 1;
        if (a[k].bool_lane_count)
            count = a[k].bool_lane_count;
        if (m + count > VIRBUILD_LANE_ARGUMENTS_MAX)
            return 0;
        if (!a[k].bool_lane_count) {
            lane[m] = VIRBUILD_NOT_A_LANE;
            out[m++] = a[k];
            continue;
        }
        if (a[k].is_unnamed)
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        for (unsigned i = 0; i < count; i++) {
            WalkArgument *l = &out[m];
            memset(l, 0, sizeof *l);
            l->size = 4;
            l->align = 4;
            l->eightbyte_count = 1;
            l->classes[0] = l->classes[1] = WalkArgumentInteger;
            l->slot = a[k].slot + static_cast<int64_t>(i / 8);
            lane[m++] = static_cast<uint16_t>(i % 8);
        }
    }
    return m;
}

bool virbuild_has_lanes(const WalkArgument *a, int n)
{
    for (int k = 0; k < n; k++)
        if (a[k].bool_lane_count)
            return true;
    return false;
}
} // namespace

static uint32_t virbuild_call_signature_make(CodegenContext *e,
                                             const WalkArgument *a, int n,
                                             bool variadic,
                                             cc::AstQualifiedType rt,
                                             uint32_t *rpc)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;
    uint32_t o = context->f.extra_count;

    virbuild_extra_append(e, nullptr, 3 + 2 * static_cast<uint32_t>(n));
    context->f.extra[o] =
        vir::signature_header(static_cast<uint32_t>(n), variadic);
    if (target_is_x64(c) && e->msabi)
        context->f.extra[o] |= vir::SIGNATURE_MS;
    if (e->preserves_none)
        context->f.extra[o] |= vir::SIGNATURE_PRESERVE_NONE;
    WalkArgument r{};
    bool none = ast_type_kind(c, rt) == cc::AstTypeKind::Void;
    if (!none) {
        virbuild_classify(e, rt, &r, false);
        /* (an empty record: nothing, as clang; Microsoft's convention returns
           it in memory) */
        none = !codegen_type_size(c, rt) && !r.is_in_memory;
    }
    if (none) {
        context->f.extra[o + 1] =
            vir::group_word0(vir::VirGroupNone, 0, 0, 0, 0, 0, 0),
                             context->f.extra[o + 2] = 0;
        *rpc = 0;
    } else {
        virbuild_register_result(&r);
        uint32_t lanes = 0, es = 0, stride = 0;
        int bool_kind = codegen::virbuild_bool_vector_result(e, rt, &lanes);
        if (bool_kind == 1) { /* (d0) */
            r.is_record = false;
            r.size = 8;
            r.classes[0] = WalkArgumentSse;
        } else if (bool_kind == 3) { /* (through x8) */
            r.is_in_memory = true;
            r.eightbyte_count = 0;
            r.size = codegen_type_size(c, rt);
            r.align = 8;
        } else if (bool_kind == 4) { /* (q0) */
            r.is_record = false;
            r.is_vector = true;
            r.piece_bytes = 0;
            r.size = 16;
            r.classes[0] = WalkArgumentSse;
        } else if (const uint32_t registers =
                       codegen::virbuild_result_lane_registers(e, rt)) {
            r.is_record = false;
            r.size = 8 * registers;
            r.eightbyte_count = static_cast<uint8_t>(registers);
            for (auto &piece_class : r.classes)
                piece_class = WalkArgumentInteger;
        } else if (!target_is_x64(c) && !target_is_wasm(c) &&
                   codegen_type_is_bool_vector(c, rt) &&
                   ast_type(c, rt)->n != 1) {
            snprintf(context->failure_detail, sizeof context->failure_detail,
                     "a64 boolean vector result of %u lanes",
                     ast_type(c, rt)->n);
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        } else if (codegen::virbuild_small_vector_result(e, rt, &lanes, &es,
                                                         &stride)) {
            /* (in d0, or s0 for one lane: see virbuild_small_vector_result) */
            r.is_record = false;
            r.classes[0] = WalkArgumentSse;
            if (lanes > 1)
                r.size = 8;
            else
                r.size = 4;
        }
        *rpc = virbuild_call_group_pack(&r, &context->f.extra[o + 1], true);
    }
    for (int k = 0; k < n; k++) {
        WalkArgument argument = a[k];
        if (virbuild_argument_split(&argument))
            for (auto &piece_class : argument.classes)
                piece_class = WalkArgumentInteger; /* (its pointers) */
        argument.is_in_memory = virbuild_argument_by_reference(&argument);
        virbuild_call_group_pack(
            &argument, &context->f.extra[o + 3 + static_cast<uint32_t>(2 * k)],
            false);
    }
    return o;
}

/* SysV wide arithmetic helpers use at most two arguments: each is either
 * one floating value, an x87 one's address or two integer words. The
 * operands are already in SSA. */
CodegenValue virbuild_wide_helper_call(CodegenContext *e, int helper,
                                       cc::AstQualifiedType result_type,
                                       cc::AstQualifiedType operand_type,
                                       unsigned nargs, const uint32_t *values)
{
    std::array<WalkArgument, 2> args;
    WalkArgument result{};
    virbuild_classify(e, operand_type, args.data(), false);
    args[1] = args[0];
    virbuild_classify(e, result_type, &result, false);
    uint32_t rpc = 0, sig = virbuild_call_signature_make(
                          e, args.data(), static_cast<int>(nargs), false,
                          result_type, &rpc);
    /* (an x87 argument in memory: its object's address) */
    uint32_t per_argument = args[0].eightbyte_count;
    if (args[0].is_in_memory)
        per_argument = 1;
    uint32_t count = nargs * per_argument;
    uint32_t operands = virbuild_extra_append(e, &count, 1);
    if (args[0].is_sse_up) {
        /* Windows x64: each __int128 operand by reference to a copy */
        for (unsigned k = 0; k < nargs; k++) {
            CodegenValue copy =
                virbuild_wide_pack(e, values[2 * k], values[2 * k + 1]);
            uint32_t ptr =
                virbuild_register_read(e, copy.register_number, vir::Type::Ptr);
            virbuild_tfree(e, copy.register_number);
            virbuild_extra_append(e, &ptr, 1);
        }
    } else {
        virbuild_extra_append(e, values, count);
    }
    uint32_t fn = virbuild_constant_make(e, vir::Op::Symaddr, vir::Type::Ptr,
                                         fixed_reference(helper), 0, 0);
    bool wide = result.eightbyte_count == 2;
    uint32_t call = virbuild_insn_append(e, vir::Op::Call,
                                         wide ? vir::Type::Multi
                                              : virbuild_pass_class_type(rpc),
                                         0, fn, sig, operands);
    if (result.is_sse_up) {
        /* Windows x64: an __int128 result in xmm0 */
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 16,
                            .offset = virbuild_walk_slot_temporary(e, 16, 16)};
        virbuild_vector_store(e, call, vir::Type::I64x2, &at);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number =
                               (uint8_t)(virbuild_laddr(e, &at)));
    }
    if (wide) {
        uint32_t lo = virbuild_insn_append(e, vir::Op::Proj, vir::Type::I64, 0,
                                           call, 0, 0);
        uint32_t hi = virbuild_insn_append(e, vir::Op::Proj, vir::Type::I64, 0,
                                           call, 1, 0);
        return virbuild_wide_pack(e, lo, hi);
    }
    int r = virbuild_ftreg(e);
    virbuild_register_write(e, r, call);
    return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                       .register_number = (uint8_t)r);
}

/* Pass a pointer to the walker's private, padded argument or result object. */
static uint32_t virbuild_call_slot_pointer(CodegenContext *e, int64_t offset)
{
    CodegenLvalue at = {.kind = CodegenLvalueFrame, .offset = offset};
    int q = virbuild_laddr(e, &at);
    uint32_t ptr = virbuild_register_read(e, q, vir::Type::Ptr);
    virbuild_tfree(e, q);
    return ptr;
}

/* A soft-float runtime helper's call (__addtf3, __truncsfbf2, ...): argument
   k of type types[k] is the one value values[k] of its class's type (a
   binary128 one an i64x2, a half one an f32); the call's value, of the
   result's class's type */
uint32_t virbuild_helper_call(CodegenContext *e, int helper,
                              cc::AstQualifiedType rt,
                              const cc::AstQualifiedType *types,
                              const uint32_t *values, int n)
{
    std::array<WalkArgument, 2> args;
    uint32_t rpc = 0;

    if (n > 2)
        VBUG("virbuild_helper_call: more than two arguments");
    /* (the runtime's convention: the target's, whatever the function's) */
    bool saved_msabi = e->msabi, saved_none = e->preserves_none;
    e->preserves_none = false;
    e->msabi = target_is_win64(e->compile_context);
    for (int k = 0; k < n; k++)
        virbuild_classify(e, types[static_cast<size_t>(k)],
                          &args[static_cast<size_t>(k)], false);
    uint32_t sig =
        virbuild_call_signature_make(e, args.data(), n, false, rt, &rpc);
    std::array<uint32_t, 3> words;
    uint32_t count = 0;
    /* Windows x64: a binary128 argument by reference to a copy, a binary128 result through a
       hidden pointer to a 16-byte object (as compiler-rt's helpers for MinGW) */
    WalkArgument result{};
    CodegenLvalue result_object = {.kind = CodegenLvalueFrame, .align = 16};
    virbuild_classify(e, rt, &result, false);
    /* (System V: an x87 argument is already its object's address, an x87
       result in st(0)) */
    bool win64 = target_is_win64(e->compile_context);
    bool sret = win64 && result.is_in_memory;
    if (sret) {
        result_object.offset = virbuild_walk_slot_temporary(e, 16, 16);
        words[count++] = virbuild_call_slot_pointer(e, result_object.offset);
    }
    for (int k = 0; k < n; k++) {
        if (!win64 ||
            !virbuild_argument_by_reference(&args[static_cast<size_t>(k)])) {
            words[count++] = values[k];
            continue;
        }
        CodegenLvalue copy = {.kind = CodegenLvalueFrame,
                              .align = 16,
                              .offset =
                                  virbuild_walk_slot_temporary(e, 16, 16)};
        virbuild_vector_store(e, values[k], vir::Type::I64x2, &copy);
        words[count++] = virbuild_call_slot_pointer(e, copy.offset);
    }
    uint32_t operands = virbuild_extra_append(e, &count, 1);
    virbuild_extra_append(e, words.data(), count);
    uint32_t fn = virbuild_constant_make(e, vir::Op::Symaddr, vir::Type::Ptr,
                                         fixed_reference(helper), 0, 0);
    vir::Type call_type = vir::Type::Void;
    if (!sret)
        call_type = virbuild_pass_class_type(rpc);
    uint32_t call =
        virbuild_insn_append(e, vir::Op::Call, call_type, 0, fn, sig, operands);
    if (sret) {
        int q = virbuild_laddr(e, &result_object);
        call = virbuild_vector_load(e, vir::Type::I64x2, 8, q, 0);
        virbuild_tfree(e, q);
    }
    e->msabi = saved_msabi;
    e->preserves_none = saved_none;
    return call;
}

CodegenValue virbuild_call(CodegenContext *e, uint32_t ref, CodegenValue *fn,
                           const WalkArgument *a, int n, bool variadic,
                           const WalkArgument *r, cc::AstQualifiedType rt)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;
    uint32_t callee = 0, sig = 0, rpc = 0, o = 0, v = 0;

    /* (a boolean vector result through x8: into the result's slot) */
    uint32_t result_lanes = 0;
    WalkArgument indirect{};
    if (r && !r->is_in_memory &&
        codegen::virbuild_bool_vector_result(e, rt, &result_lanes) == 3) {
        indirect = *r;
        indirect.is_in_memory = true;
        indirect.eightbyte_count = 0;
        indirect.destination = 0;
        r = &indirect;
    }
    WalkArgument x87{};
    if (r && virbuild_result_in_registers(r)) {
        x87 = *r;
        virbuild_register_result(&x87);
        r = &x87;
    }
    if (target_is_x64(c) && !target_is_win64(c) && !e->msabi)
        x64_abi_features_check(e, ref, a, n, variadic, rt);
    bool sret = r && r->is_in_memory;
    bool musttail = e->musttail;
    e->sibling = false; /* VIR finds its sibling calls itself */
    uint16_t call_flags = 0;

    /* (what the direct emitter refuses, or an argument in a copy in this
       frame: it says so) */
    if (musttail) {
        e->musttail = false;
        bool copies = sret;

        for (const auto &argument : common::vspan(a, n))
            copies = copies || virbuild_argument_by_reference(&argument);
        if (copies) {
            e->musttail = true;
            virbuild_fail(e, virbuild_failure(VirbuildFailureMusttail));
        }
        call_flags = vir::VirInsnFlagCallMusttail;
    }
    if (fn) {
        callee = virbuild_walker_value_get(e, fn, vir::Type::Ptr);
        if (fn->kind == CodegenValueRegister)
            virbuild_tfree(e, fn->register_number);
    } else {
        callee = virbuild_constant_make(e, vir::Op::Symaddr, vir::Type::Ptr,
                                        ref, 0, 0);
    }
    /* System V: a variadic call's named 32- or 64-byte vector is on the
       stack, aligned to its size (as virbuild_params) */
    std::array<WalkArgument, 32> moved;
    if (variadic && virbuild_variadic_wide_vector(e, a, n)) {
        if (n > 32)
            virbuild_fail(e, virbuild_failure(VirbuildFailureVariadicFunction));
        for (int k = 0; k < n; k++) {
            moved[static_cast<size_t>(k)] = a[static_cast<size_t>(k)];
            if (moved[static_cast<size_t>(k)].is_vector &&
                !moved[static_cast<size_t>(k)].is_in_memory &&
                moved[static_cast<size_t>(k)].size > 16) {
                moved[static_cast<size_t>(k)].is_in_memory = true;
                moved[static_cast<size_t>(k)].eightbyte_count = 0;
                moved[static_cast<size_t>(k)].align =
                    static_cast<uint32_t>(moved[static_cast<size_t>(k)].size);
            }
        }
        a = moved.data();
    }
    std::array<WalkArgument, VIRBUILD_LANE_ARGUMENTS_MAX> lane_arguments;
    std::array<uint16_t, VIRBUILD_LANE_ARGUMENTS_MAX> lane;
    bool by_lane = virbuild_has_lanes(a, n);
    if (by_lane) {
        unsigned m =
            virbuild_lanes_expand(e, a, n, lane_arguments.data(), lane.data());
        if (!m)
            virbuild_fail(
                e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
        a = lane_arguments.data();
        n = static_cast<int>(m);
    }
    /* (ms_abi on System V: no stack argument aligned past 16; Windows x64 passes it by
       reference) */
    if (e->msabi && !target_is_win64(c))
        for (const auto &argument : common::vspan(a, n))
            if (argument.is_in_memory && argument.align > 16)
                virbuild_fail(
                    e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
    sig = virbuild_call_signature_make(e, a, n, variadic, rt, &rpc);
    /* exceptions: with cleanups live, an invoke (its normal and unwind block after the values) */
    uint32_t unwind = VIRBUILD_BLOCK_NONE, successor_words = 0;

    /* (a direct call to a function no exception leaves needs no landing pad) */
    bool nothrow = !fn && reference_kind(ref) == CodegenReferenceSymbol &&
                   (SymbolInfo::of(c, reference_index(ref), false).flags &
                    cc::AstSymbolFlagNothrow);
    if (!musttail && !nothrow)
        unwind = virbuild_eh_unwind_block(e);

    if (unwind != VIRBUILD_BLOCK_NONE)
        successor_words = 2;
    o = context->f.extra_count;
    uint32_t count = sret, word = 0;
    for (const auto &argument : common::vspan(a, n)) {
        if (virbuild_argument_by_reference(&argument)) {
            count += 1;
        } else {
            count += argument.eightbyte_count;
        }
    }
    virbuild_extra_append(e, nullptr, 1 + count + successor_words);
    context->f.extra[o] = count;
    if (sret) {
        uint32_t ptr = 0;
        if (r->destination) {
            CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                .align = 8,
                                .offset = r->destination};
            int q = virbuild_treg(e);
            virbuild_load(e, q, &at, 8, false);
            ptr = virbuild_register_read(e, q, vir::Type::Ptr);
            virbuild_tfree(e, q);
        } else {
            ptr = virbuild_call_slot_pointer(e, r->slot);
        }
        context->f.extra[o + 1 + word++] = ptr;
    }
    for (int k = 0; k < n; k++) {
        const WalkArgument &argument = a[k];
        if (by_lane && lane[static_cast<size_t>(k)] != VIRBUILD_NOT_A_LANE) {
            uint32_t x = virbuild_call_narrow_load(e, argument.slot, 1);
            if (lane[static_cast<size_t>(k)])
                x = virbuild_insn_append(
                    e, vir::Op::Lshr, vir::Type::I64, 0, x,
                    virbuild_constant_integer(e, vir::Type::I64,
                                              lane[static_cast<size_t>(k)]),
                    0);
            context->f.extra[o + 1 + word++] = virbuild_insn_append(
                e, vir::Op::And, vir::Type::I64, 0, x,
                virbuild_constant_integer(e, vir::Type::I64, 1), 0);
            continue;
        }
        bool by_reference = virbuild_argument_by_reference(&argument);
        for (int j = 0; j < (by_reference ? 1 : argument.eightbyte_count);
             j++) {
            vir::Type ty = virbuild_pass_class_type(
                virbuild_piece_class(&argument, static_cast<unsigned>(j)));
            uint32_t x = 0;
            uint64_t bytes = 8;

            if (argument.is_record && !argument.is_in_memory &&
                ty == vir::Type::I64)
                bytes = argument.size -
                        static_cast<uint64_t>(
                            codegen::virbuild_piece_offset(&argument, j));
            if (virbuild_argument_split(&argument)) {
                x = virbuild_call_slot_pointer(e, argument.slot + 16 * j);
            } else if (by_reference && argument.is_sse_up &&
                       argument.size < 16) {
                /* Windows x64: a vector of 4 or 8 bytes, which LLVM reads as 16 bytes with
                   an aligned load: a 16-aligned copy of 16 */
                CodegenLvalue from = {.kind = CodegenLvalueFrame,
                                      .offset = argument.slot},
                              to = {.kind = CodegenLvalueFrame,
                                    .align = 16,
                                    .offset = virbuild_walk_slot_temporary(
                                        e, 16, 16)};
                int rs = virbuild_laddr(e, &from), rd = virbuild_laddr(e, &to);
                virbuild_copy(e, rd, rs, argument.size);
                virbuild_tfree(e, rs);
                virbuild_tfree(e, rd);
                x = virbuild_call_slot_pointer(e, to.offset);
            } else if (by_reference) {
                x = virbuild_call_slot_pointer(e, argument.slot);
            } else if (argument.piece_bytes == 2) {
                CodegenLvalue at = {
                    .kind = CodegenLvalueFrame,
                    .offset = argument.slot +
                              codegen::virbuild_piece_offset(&argument, j)};
                x = codegen::virbuild_half_piece_load(e, &at);
            } else if (vir::type_is_vector(ty))
                x = virbuild_call_vector_load(
                    e,
                    argument.slot +
                        codegen::virbuild_piece_offset(&argument, j),
                    ty);
            else if (bytes == 1 || bytes == 2 || bytes == 4)
                x = virbuild_call_narrow_load(
                    e,
                    argument.slot +
                        codegen::virbuild_piece_offset(&argument, j),
                    static_cast<int>(bytes));
            else
                x = virbuild_call_word_load(
                    e,
                    argument.slot +
                        codegen::virbuild_piece_offset(&argument, j),
                    ty);
            context->f.extra[o + 1 + word++] = x;
        }
    }
    bool multi =
        r && (r->eightbyte_count >= 2 ||
              (!sret && codegen::virbuild_result_lane_registers(e, rt)));
    vir::Type result_type = vir::Type::Void;

    if (multi)
        result_type = vir::Type::Multi;
    else if (rpc)
        result_type = virbuild_pass_class_type(rpc);
    if (unwind != VIRBUILD_BLOCK_NONE) {
        uint32_t normal = virbuild_block_new(e);

        context->f.extra[o + 1 + count] = normal;
        context->f.extra[o + 2 + count] = unwind;
        v = virbuild_insn_append(e, vir::Op::Invoke, result_type, 0, callee,
                                 sig, o);
        context->current_block = normal;
    } else
        v = virbuild_insn_append(e, vir::Op::Call, result_type, call_flags,
                                 callee, sig, o);
    if (r && !sret && r->is_vector && !r->is_record) {
        CodegenLvalue at = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = r->slot};
        virbuild_vector_store(
            e, v, virbuild_pass_class_type(virbuild_piece_class(r, 0)), &at);
        return codegen_value_constant(0);
    }
    uint32_t lanes = 0, es = 0, stride = 0;
    int bool_kind = 0;
    if (r && !sret)
        bool_kind = codegen::virbuild_bool_vector_result(e, rt, &lanes);
    if (bool_kind == 4) {
        CodegenLvalue at = {.kind = CodegenLvalueFrame,
                            .align = 16,
                            .offset = virbuild_walk_slot_temporary(e, 16, 16)};
        virbuild_vector_store(e, v, vir::Type::I64x2, &at);
        std::array<uint32_t, 16> lane_values;
        int q = virbuild_treg(e);
        for (uint32_t h = 0; h < 2; h++) {
            virbuild_load(e, q, &at, 8, false);
            uint32_t bits = virbuild_register_read(e, q, vir::Type::I64);
            for (uint32_t i = 0; i < 8; i++) {
                lane_values[8 * h + i] = bits;
                if (i)
                    lane_values[8 * h + i] = virbuild_insn_append(
                        e, vir::Op::Lshr, vir::Type::I64, 0, bits,
                        virbuild_constant_integer(e, vir::Type::I64, 8 * i), 0);
            }
            codegen_lvalue_advance(&at, 8);
        }
        virbuild_tfree(e, q);
        virbuild_bool_lanes_store(e, lane_values.data(), 16, r->slot);
        return codegen_value_constant(0);
    }
    if (bool_kind) {
        std::array<uint32_t, 8> lane_values;
        for (uint32_t i = 0; i < lanes; i++) {
            if (bool_kind == 2) {
                lane_values[i] = virbuild_insn_append(
                    e, vir::Op::Proj, vir::Type::I64, 0, v, i, 0);
                continue;
            }
            uint32_t bits = virbuild_insn_append(e, vir::Op::Bitcast,
                                                 vir::Type::I64, 0, v, 0, 0);
            lane_values[i] = bits;
            if (i)
                lane_values[i] = virbuild_insn_append(
                    e, vir::Op::Lshr, vir::Type::I64, 0, bits,
                    virbuild_constant_integer(e, vir::Type::I64,
                                              64 / lanes * i),
                    0);
        }
        virbuild_bool_lanes_store(e, lane_values.data(), lanes, r->slot);
        return codegen_value_constant(0);
    }
    if (r && !sret &&
        codegen::virbuild_small_vector_result(e, rt, &lanes, &es, &stride)) {
        virbuild_small_vector_result_store(e, v, rt, r->slot);
        return codegen_value_constant(0);
    }
    if (r && !sret && r->eightbyte_count) {
        std::array<uint32_t, 8> values = {v};
        for (int j = 0; multi && j < r->eightbyte_count; j++)
            values[static_cast<size_t>(j)] = virbuild_insn_append(
                e, vir::Op::Proj,
                virbuild_pass_class_type(
                    virbuild_piece_class(r, static_cast<unsigned>(j))),
                0, v, static_cast<uint32_t>(j), 0);
        for (int j = 0; j < r->eightbyte_count; j++) {
            uint32_t pc = virbuild_piece_class(r, static_cast<unsigned>(j));
            int q = 0;
            if (pc == vir::VirClassV128 || pc == vir::VirClassV256 ||
                pc == vir::VirClassV512) {
                CodegenLvalue at = {
                    .kind = CodegenLvalueFrame,
                    .align = 8,
                    .offset = r->slot + codegen::virbuild_piece_offset(r, j)};
                virbuild_vector_store(e, values[static_cast<size_t>(j)],
                                      virbuild_pass_class_type(pc), &at);
                continue;
            }
            if (r->piece_bytes == 2) {
                CodegenLvalue half_at = {
                    .kind = CodegenLvalueFrame,
                    .offset = r->slot + codegen::virbuild_piece_offset(r, j)};
                codegen::virbuild_half_piece_store(
                    e, values[static_cast<size_t>(j)], &half_at);
                continue;
            }
            if (pc == vir::VirClassInt) {
                q = virbuild_treg(e);
            } else {
                q = virbuild_ftreg(e);
            }
            CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                .align = 8,
                                .offset = r->slot +
                                          codegen::virbuild_piece_offset(r, j)};
            virbuild_register_write(e, q, values[static_cast<size_t>(j)]);
            int size_2 = 0;
            uint64_t rem = r->size - static_cast<uint64_t>(
                                         codegen::virbuild_piece_offset(r, j));
            if (pc == vir::VirClassF32) {
                size_2 = 4;
            } else if (pc == vir::VirClassInt &&
                       (rem == 1 || rem == 2 || rem == 4)) {
                size_2 = static_cast<int>(rem);
            } else {
                size_2 = 8;
            }
            virbuild_store(e, q, &at, size_2);
            virbuild_tfree(e, q);
        }
        return codegen_value_constant(0);
    }
    if (!rpc)
        return codegen_value_constant(0);
    if (rpc == vir::VirClassExternref) {
        const int q = virbuild_treg(e);
        virbuild_register_write(e, q, v);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)q);
    }
    if (rpc != vir::VirClassInt) {
        int q = virbuild_ftreg(e);

        if (virbuild_walk_type_size(c, rt) == 2) /* a half: s's low 16 bits */
            v = virbuild_insn_append(
                e, vir::Op::And, vir::Type::I32, 0,
                virbuild_insn_append(e, vir::Op::Bitcast, vir::Type::I32, 0, v,
                                     0, 0),
                virbuild_constant_integer(e, vir::Type::I32, 0xffff), 0);
        virbuild_register_write(e, q, v);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)q);
    }
    {
        int q = virbuild_treg(e), size = virbuild_walk_type_size(c, rt);
        bool sgn = virbuild_walk_type_is_signed(c, rt);

        if (codegen_type_is_pointer(c, rt))
            v = virbuild_value_convert(e, v, vir::Type::Ptr);
        virbuild_register_write(e, q, v);
        if (size == 4 && !sgn)
            virbuild_register_write(
                e, q, virbuild_value_convert(e, v, vir::Type::I32));
        else if (size < 8)
            virbuild_ext(e, q, size, sgn);
        return VCC_LITERAL(CodegenValue, .kind = CodegenValueRegister,
                           .register_number = (uint8_t)q);
    }
}

/* Memory parameters are copied into their ordinary local home at entry. */
bool virbuild_byref(CodegenContext *e, uint32_t s)
{
    (void)e, (void)s;
    return false;
}

void virbuild_params(CodegenContext *e, WalkArgument *a, int n,
                     const WalkArgument *r, bool variadic)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;
    SymbolInfo function =
        SymbolInfo::of(c, e->walk_state->function_symbol, false);

    /* (a boolean vector result through x8: kept as a record's, the walker
       copies its object there) */
    uint32_t result_lanes = 0;
    if ((!r || !r->is_in_memory) &&
        codegen::virbuild_bool_vector_result(e, e->walk_state->return_type,
                                             &result_lanes) == 3) {
        WalkArgument *rr = &e->walk_state->return_record;
        rr->is_in_memory = true;
        rr->eightbyte_count = 0;
        rr->size = codegen_type_size(c, e->walk_state->return_type);
        rr->align = 8;
        rr->slot = virbuild_walk_slot_temporary(e, 8, 8);
        r = rr;
    }
    if (r && virbuild_result_in_registers(r)) {
        WalkArgument *rr = &e->walk_state->return_record;
        *rr = *r;
        virbuild_register_result(rr);
        r = rr;
    }
    bool sret = r && r->is_in_memory;
    /* System V: a variadic function's named 32- or 64-byte vector is on
       the stack, aligned to its size (clang) */
    if (variadic && virbuild_variadic_wide_vector(e, a, n))
        for (auto &argument : common::vspan(a, n))
            if (argument.is_vector && !argument.is_in_memory &&
                argument.size > 16) {
                argument.is_in_memory = true;
                argument.eightbyte_count = 0;
                argument.align = static_cast<uint32_t>(argument.size);
            }
    uint32_t pv0 =
        context->f
            .insn_count; /* the params first (SPEC 15.2: the allocator reads them from the ABI registers) */

    if (sret) {
        virbuild_insn_append(e, vir::Op::Param, vir::Type::Ptr, 0,
                             vir::GROUP_RESULT, 0, 0);
        pv0++;
    }
    uint32_t group = 0;
    for (int k = 0; k < n; k++) {
        uint32_t sym = function.parameter(c, static_cast<uint32_t>(k));
        cc::AstQualifiedType ty = SymbolInfo::of(c, sym, false).type;
        if (a[k].bool_lane_count) {
            for (unsigned i = 0; i < a[k].bool_lane_count; i++)
                virbuild_insn_append(e, vir::Op::Param, vir::Type::I64, 0,
                                     group++, 0, 0);
            continue;
        }
        group++;
        bool by_reference = virbuild_argument_by_reference(&a[k]);
        for (int j = 0; j < (by_reference ? 1 : a[k].eightbyte_count); j++) {
            vir::Type vty{};
            if (by_reference || virbuild_argument_split(&a[k]) ||
                codegen_type_is_pointer(c, ty)) {
                vty = vir::Type::Ptr;
            } else {
                vty = virbuild_pass_class_type(
                    virbuild_piece_class(&a[k], static_cast<unsigned>(j)));
            }
            virbuild_insn_append(e, vir::Op::Param, vty, 0, group - 1,
                                 static_cast<uint32_t>(j), 0);
        }
    }
    uint32_t next = pv0;
    for (int k = 0; k < n; k++) {
        uint32_t sym = function.parameter(c, static_cast<uint32_t>(k));
        cc::AstQualifiedType ty = SymbolInfo::of(c, sym, false).type;
        uint32_t pc = vir::VirClassInt;
        if (a[k].classes[0] == WalkArgumentSse)
            pc = virbuild_piece_class(&a[k], 0);
        uint32_t v = next;
        if (a[k].bool_lane_count) {
            next += a[k].bool_lane_count;
            for (uint32_t b = 0; b < (a[k].bool_lane_count + 7u) / 8u; b++) {
                uint32_t acc = virbuild_constant_integer(e, vir::Type::I64, 0);
                for (uint32_t i = 0; i < 8 && 8 * b + i < a[k].bool_lane_count;
                     i++) {
                    uint32_t bit = virbuild_insn_append(
                        e, vir::Op::And, vir::Type::I64, 0, v + 8 * b + i,
                        virbuild_constant_integer(e, vir::Type::I64, 1), 0);
                    if (i)
                        bit = virbuild_insn_append(
                            e, vir::Op::Shl, vir::Type::I64, 0, bit,
                            virbuild_constant_integer(e, vir::Type::I64, i), 0);
                    acc = virbuild_insn_append(e, vir::Op::Or, vir::Type::I64,
                                               0, acc, bit, 0);
                }
                int q = virbuild_treg(e);
                virbuild_register_write(e, q, acc);
                CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                    .align = 1,
                                    .offset = a[k].slot + b};
                virbuild_store(e, q, &at, 1);
                virbuild_tfree(e, q);
            }
            continue;
        }
        if (virbuild_argument_by_reference(&a[k])) {
            next += 1;
        } else {
            next += a[k].eightbyte_count;
        }
        /* (arm64 Windows: a variadic function's floating-point parameter, in
           a general register) */
        if (target_is_winarm64(c) && codegen_type_is_float(c, ty) &&
            a[k].classes[0] == WalkArgumentInteger) {
            pc = vir::VirClassF64;
            vir::Type type = vir::Type::F64;
            uint32_t bits = v;
            if (a[k].size <= 4) {
                pc = vir::VirClassF32;
                type = vir::Type::F32;
                bits = virbuild_value_convert(e, v, vir::Type::I32);
            }
            v = virbuild_insn_append(e, vir::Op::Bitcast, type, 0, bits, 0, 0);
        }
        if (!a[k].is_in_memory && !a[k].eightbyte_count)
            continue;
        CodegenLvalue home{};
        int q = 0;

        /* A SysV memory argument already occupies a private, writable
		 * stack object. Use its address for this parameter's frame range
		 * (not at -O0: the copy is in a slot a debugger can be told). */
        if (e->unit->options->opt && a[k].is_in_memory && target_is_x64(c) &&
            !e->msabi && codegen_symbol_alignment(c, sym) <= a[k].align) {
            int64_t rel = 0;
            uint32_t slot = virbuild_slot_find(e, a[k].slot, a[k].size, &rel);
            context->slots[slot].incoming_object = v;
            continue;
        }
        if (virbuild_argument_split(&a[k])) {
            /* (Windows x64: a pointer per 16 bytes; each copied into its home) */
            for (int j = 0; j < a[k].eightbyte_count; j++) {
                CodegenLvalue at = {.kind = CodegenLvalueFrame,
                                    .align = 8,
                                    .offset = a[k].slot + 16 * j};
                q = virbuild_treg(e);
                virbuild_register_write(e, q, v + static_cast<uint32_t>(j));
                int dst = virbuild_laddr(e, &at);
                virbuild_copy(e, dst, q, 16);
                virbuild_tfree(e, dst);
                virbuild_tfree(e, q);
            }
            continue;
        }
        if (target_is_x64(c) && e->msabi &&
            virbuild_argument_by_reference(&a[k])) {
            /* (Windows x64: the caller's copy, at its address; copied into its home) */
            CodegenLvalue at = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = a[k].slot};
            q = virbuild_treg(e);
            virbuild_register_write(e, q, v);
            int dst = virbuild_laddr(e, &at);
            virbuild_copy(e, dst, q, a[k].size);
            virbuild_tfree(e, dst);
            virbuild_tfree(e, q);
            continue;
        }
        if (a[k].is_vector && !a[k].is_record && !a[k].is_in_memory) {
            CodegenLvalue at = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = a[k].slot};
            virbuild_vector_store(
                e, v, virbuild_pass_class_type(virbuild_piece_class(&a[k], 0)),
                &at);
            continue;
        }
        if (virbuild_walk_type_is_in_memory(e, ty) || a[k].is_in_memory) {
            /* (the home of a parameter aligned past its ABI alignment: as
               the type) */
            if (!a[k].is_in_memory &&
                codegen_symbol_alignment(c, sym) > a[k].align) {
                int64_t rel = 0;
                uint32_t home_slot =
                    virbuild_slot_find(e, a[k].slot, a[k].size, &rel);
                context->slots[home_slot].align =
                    std::max(context->slots[home_slot].align,
                             codegen_symbol_alignment(c, sym));
                if (context->slots[home_slot].final_slot != VIRBUILD_BLOCK_NONE)
                    context->f.slot[context->slots[home_slot].final_slot]
                        .align = context->slots[home_slot].align;
            }
            CodegenLvalue at = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = a[k].slot};
            if (!a[k].is_in_memory && pc != vir::VirClassInt) {
                q = virbuild_ftreg(e);
            } else {
                q = virbuild_treg(e);
            }
            virbuild_register_write(e, q, v);
            if (a[k].is_in_memory) {
                int dst = virbuild_laddr(e, &at);
                virbuild_copy(e, dst, q, a[k].size);
                virbuild_tfree(e, dst);
            } else {
                int64_t base = at.offset;
                for (int j = 0; j < a[k].eightbyte_count; j++) {
                    uint32_t piece =
                        virbuild_piece_class(&a[k], static_cast<unsigned>(j));
                    if (piece == vir::VirClassV128 ||
                        piece == vir::VirClassV256 ||
                        piece == vir::VirClassV512) {
                        at.offset =
                            base + codegen::virbuild_piece_offset(&a[k], j);
                        virbuild_vector_store(e, v + static_cast<uint32_t>(j),
                                              virbuild_pass_class_type(piece),
                                              &at);
                        continue;
                    }
                    if (a[k].piece_bytes == 2) {
                        at.offset =
                            base + codegen::virbuild_piece_offset(&a[k], j);
                        codegen::virbuild_half_piece_store(
                            e, v + static_cast<uint32_t>(j), &at);
                        continue;
                    }
                    if (j) {
                        virbuild_tfree(e, q);
                        if (piece == vir::VirClassInt) {
                            q = virbuild_treg(e);
                        } else {
                            q = virbuild_ftreg(e);
                        }
                        virbuild_register_write(e, q,
                                                v + static_cast<uint32_t>(j));
                    }
                    at.offset = base + codegen::virbuild_piece_offset(&a[k], j);
                    int size = 8;
                    if (piece == vir::VirClassF32)
                        size = 4;
                    uint64_t rem =
                        a[k].size - static_cast<uint64_t>(at.offset - base);
                    if (at.offset != base && piece == vir::VirClassInt &&
                        (rem == 1 || rem == 2 || rem == 4))
                        size = static_cast<int>(rem);
                    virbuild_store(e, q, &at, size);
                }
            }
            virbuild_tfree(e, q);
            continue;
        }
        if (pc == vir::VirClassInt || pc == vir::VirClassExternref) {
            q = virbuild_treg(e);
        } else {
            q = virbuild_ftreg(e);
        }
        virbuild_register_write(e, q, v);
        if (pc != vir::VirClassInt && virbuild_walk_type_size(c, ty) == 2)
            virbuild_register_write(/* a half: the low 16 bits of s */
                                    e, q,
                                    virbuild_insn_append(
                                        e, vir::Op::And, vir::Type::I32, 0,
                                        virbuild_insn_append(
                                            e, vir::Op::Bitcast, vir::Type::I32,
                                            0, v, 0, 0),
                                        virbuild_constant_integer(
                                            e, vir::Type::I32, 0xffff),
                                        0));
        else if (pc == vir::VirClassInt && virbuild_walk_type_size(c, ty) == 4)
            virbuild_register_write(
                e, q,
                virbuild_value_convert(
                    e, v,
                    vir::Type::
                        I32)); /* (the low half is the int; an i32 for the walker) */
        else if (pc == vir::VirClassInt && virbuild_walk_type_size(c, ty) < 4)
            virbuild_ext(e, q, virbuild_walk_type_size(c, ty),
                         virbuild_walk_type_is_signed(c, ty));
        if (virbuild_local(e, sym, &home)) {
            int size = static_cast<int>(a[k].size);
            if (pc == vir::VirClassInt)
                size = virbuild_walk_type_size(c, ty);
            /* K&R: a float parameter arrives as the double the caller promoted */
            if (pc == vir::VirClassF64 && virbuild_walk_type_size(c, ty) == 4) {
                virbuild_register_write(e, q,
                                        virbuild_insn_append(e, vir::Op::Ftrunc,
                                                             vir::Type::F32, 0,
                                                             v, 0, 0));
                size = 4;
            }
            virbuild_store(e, q, &home, size);
        } else {
            CodegenLvalue s = {
                .kind = CodegenLvalueFrame, .align = 8, .offset = a[k].slot};
            /* an integer narrower than 8 bytes is stored at its own width, as clang's -O0:
               every read of the slot is that wide, and the value needs no extension first */
            int size = 8;
            if (pc == vir::VirClassInt && virbuild_walk_type_size(c, ty) < 8)
                size = virbuild_walk_type_size(c, ty);

            virbuild_store(e, q, &s, size);
        }
        virbuild_tfree(e, q);
    }
    if (sret) {
        int q = virbuild_treg(e);
        CodegenLvalue at = {
            .kind = CodegenLvalueFrame, .align = 8, .offset = r->slot};
        virbuild_register_write(e, q, pv0 - 1);
        virbuild_store(e, q, &at, 8);
        virbuild_tfree(e, q);
    }
    context->parameter_count = next - pv0 + sret;
    {
        uint32_t rpc = 0;

        std::array<WalkArgument, VIRBUILD_LANE_ARGUMENTS_MAX> lane_arguments;
        std::array<uint16_t, VIRBUILD_LANE_ARGUMENTS_MAX> lane;
        const WalkArgument *groups = a;
        int count = n;
        if (virbuild_has_lanes(a, n)) {
            unsigned m = virbuild_lanes_expand(e, a, n, lane_arguments.data(),
                                               lane.data());
            if (!m)
                virbuild_fail(
                    e, virbuild_failure(VirbuildFailureRecordArgumentOrResult));
            groups = lane_arguments.data();
            count = static_cast<int>(m);
        }
        context->function_signature = virbuild_call_signature_make(
            e, groups, count, variadic, e->walk_state->return_type, &rpc);
    }
    if (target_is_windows(c) && !c->o->microsoft_abi &&
        SymbolInfo::of(c, e->walk_state->function_symbol, false).storage !=
            cc::AstStorageClass::Static &&
        codegen_identifier_is(
            SymbolInfo::of(c, e->walk_state->function_symbol, false).name_id,
            "main")) {
        /* MinGW: main calls __main first (the constructors), as clang; MSVC's CRT runs them */
        e->has_calls = true;
        virbuild_call(e, fixed_reference(FnMain), nullptr, nullptr, 0, false,
                      nullptr, codegen_type_primitive(cc::AstTypeKind::Void));
    }
}

void virbuild_ret(CodegenContext *e, CodegenValue *v, cc::AstQualifiedType t,
                  uint32_t lbl)
{
    VirbuildContext *context = e->vir_builder;
    cc::Unit *c = e->compile_context;

    if (v) {
        uint32_t x = 0;

        if (virbuild_walk_type_size(c, t) == 2 && codegen_type_is_float(c, t)) {
            /* a half: its bits in an s register's low 16 */
            x = virbuild_insn_append(
                e, vir::Op::Bitcast, vir::Type::F32, 0,
                virbuild_walker_value_get(e, v, vir::Type::I32), 0, 0);
            if (v->kind == CodegenValueRegister)
                virbuild_tfree(e, v->register_number);
        } else if (codegen_type_is_externref(c, t)) {
            x = virbuild_walker_value_get(e, v, vir::Type::Externref);
            virbuild_tfree(e, v->register_number);
        } else if (codegen_type_is_float(c, t)) {
            x = virbuild_walker_value_get(e, v, virbuild_float_type(e, t));
            if (v->kind == CodegenValueRegister) /* (its name is free) */
                virbuild_tfree(e, v->register_number);
        } else {
            int size = virbuild_walk_type_size(c, t);
            bool sgn = virbuild_walk_type_is_signed(c, t);

            if (v->kind == CodegenValueConstant) {
                auto k = static_cast<int64_t>(v->integer);

                if (size < 8) {
                    if (sgn) {
                        k = static_cast<int64_t>(static_cast<uint64_t>(k)
                                                 << (64 - 8 * size)) >>
                            (64 - 8 * size);
                    } else {
                        k = static_cast<int64_t>(static_cast<uint64_t>(k) &
                                                 ((1ull << (8 * size)) - 1));
                    }
                }
                x = virbuild_constant_integer(e,
                                              codegen_type_is_pointer(c, t)
                                                  ? vir::Type::Ptr
                                                  : vir::Type::I64,
                                              k);
            } else {
                int q = virbuild_toreg(e, v);

                if (size <
                    4) /* (an int's upper half is unspecified in AAPCS64: a free zero extension) */
                    virbuild_ext(e, q, size, sgn);
                else if (size == 4)
                    virbuild_register_write(
                        e, q, virbuild_register_read(e, q, vir::Type::I32));
                x = virbuild_register_read(e, q,
                                           codegen_type_is_pointer(c, t)
                                               ? vir::Type::Ptr
                                               : vir::Type::I64);
                virbuild_tfree(e, q);
            }
        }
        virbuild_variable_write(e, VIRBUILD_RESULT_VARIABLE,
                                context->current_block, x);
        context->result_type = virbuild_value_type(e, x);
    }
    virbuild_branch_emit(e, virbuild_label_block(e, lbl));
}

/* ---------------- the function ---------------- */

void virbuild_begin(CodegenContext *e, uint32_t s)
{
    VirbuildContext *context = virbuild_context_get(e);

    (void)s;
    context->failure_detail[0] = 0; /* (a detail is the failing function's) */
    context->indirect_dispatch = VIRBUILD_BLOCK_NONE;
    context->indirect_targets.clear();
    virbuild_function_start(e);
    context->pad_slot = 0;
    context->slots.clear();
    context->active_slots.clear();
    context->locations.clear();
    context->variable_types.clear();
    context->variable_is_signed.clear();
    context->debug_memory_records.clear();
    context->live_names[0] = context->live_names[1] = context->live_names[2] =
        0;
    context->live_float_names = 0;
    memset(context->float_products, 0, sizeof context->float_products);
    memset(context->register_types, 0, sizeof context->register_types);
    context->variable_definitions.clear();
    context->location_index.clear();
    /* (only the labels the last function used) */
    std::fill_n(context->labels.begin(), context->label_high,
                VIRBUILD_BLOCK_NONE);
    context->label_high = 0;
    context->joins.clear();
    context->failure_reason =
        nullptr; /* (one function's reason is not the next one's) */
    context->result_type = vir::Type::Void;
    context->parameter_count = 0;
    context->current_block = virbuild_block_new(e);
    e->debug_rows.clear();
}

void virbuild_finish(CodegenContext *e, uint32_t s)
{
    VirbuildContext *context = e->vir_builder;

    (void)s;
    { /* the return block: ret, with the result if there is one */
        uint32_t w0 = context->f.extra[context->function_signature + 1];
        vir::Type rty = vir::Type::Void;
        if (vir::group_kind(w0) == vir::VirGroupReg)
            rty = virbuild_pass_class_type(vir::group_class(w0, 0));
        uint32_t n = vir::group_piece_count(w0);
        std::array<uint32_t, 8> values;
        if (rty == vir::Type::I64 && context->result_type == vir::Type::Ptr)
            rty = vir::Type::Ptr;
        for (uint32_t j = 0; j < n; j++) {
            vir::Type ty{};
            if (j) {
                ty = virbuild_pass_class_type(vir::group_class(w0, j));
            } else {
                ty = rty;
            }
            values[j] = virbuild_value_convert(
                e,
                virbuild_variable_read(e, VIRBUILD_RESULT_VARIABLE + j,
                                       context->current_block, ty),
                ty);
        }
        uint32_t o = virbuild_extra_append(e, &n, 1);
        virbuild_extra_append(e, values.data(), n);
        virbuild_insn_append(e, vir::Op::Ret, vir::Type::Void, 0, 0, 0, o);
    }
    /* Give all computed gotos one dispatch block. Incoming branches reconcile
	 * their SSA values before the indirect jump, so each public label has
	 * exactly one incoming allocator state from indirect control flow. */
    if (context->indirect_dispatch != VIRBUILD_BLOCK_NONE) {
        uint32_t count = context->indirect_targets.size();
        uint32_t targets = virbuild_extra_append(e, &count, 1);
        for (const auto &indirect_target : context->indirect_targets)
            virbuild_extra_append(e, &indirect_target.block, 1);
        uint32_t dispatch = context->indirect_dispatch;
        uint32_t addr = virbuild_variable_read(e, VIRBUILD_JUMP_VARIABLE,
                                               dispatch, vir::Type::Ptr);
        virbuild_block_insn_append(e, dispatch, vir::Op::Ibr, vir::Type::Void,
                                   0, addr, 0, targets);
    }
    /* (labels whose address is taken without a goto *: the lowerings name them behind the
       blocks) */
    uint32_t end_row = UINT32_MAX;
    if (e->saves_functions)
        end_row = virbuild_pass_row("canon") + 1;
    if (!virbuild_function_finish(e) || !virbuild_function_emit(e, 0, end_row))
        virbuild_fail(e, context->failure_reason
                             ? context->failure_reason
                             : virbuild_failure(VirbuildFailureBuildFailed));
}

void virbuild_ecx_free(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    if (!context)
        return;
    common::vscratch_destroy(&context->pass_scratch);
    context->variable_definitions.release();
    context->location_index.release();
    context->joins.release();
    context->indirect_targets.release();
    context->label_places.release();
    context->slot_of.release(), context->stores.release(),
        context->labels.release(), context->slots.release(),
        context->active_slots.release();
    context->debug_memory_records.release();
    vir::debug_locations_free(&context->debug_locations);
    context->debug_points.release();
    context->debug_arguments.release();
    context->debug_point_done.release();
    context->debug_folded.release();
    context->locations.release(), context->variable_types.release(),
        context->variable_is_signed.release();
    context->lowering_slots.release(), context->lowering_spills.release(),
        context->lowering_labels.release(), context->lowering_uses.release(),
        context->lowering_saves.release(), context->lowering_jumps.release(),
        context->tail_calls_until.release(),
        context->lowering_edge_labels.release(),
        context->lowering_edge_written.release(),
        context->lowering_layout.release();
    context->lowering_parameters.release();
    context->eh_pad_blocks.release(), context->eh_node_slots.release(),
        context->eh_run_blocks.release();
    free(context);
    e->vir_builder = nullptr;
}
} // namespace codegen

} // extern "C++"
