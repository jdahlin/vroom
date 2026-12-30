/* vcc code generator, x86-64: the System V ABI: classification, calls,
 * parameters, results, varargs (x64.cppm).  The walker's entry points
 * dispatch to abi-win64.c when e->msabi says the convention is Microsoft's. */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

/* ---------------- classification (System V 3.2.3) ---------------- */

enum {
    X64AbiClassNone,
    X64AbiClassInteger,
    X64AbiClassSse,
    X64AbiClassMemory,
    X64AbiClassSseUp,
    X64AbiClassX87,
    X64AbiClassX87Up
};

static int x64_abi_class_merge(int a, int b)
{
    if (a == b || b == X64AbiClassNone)
        return a;
    if (a == X64AbiClassNone)
        return b;
    if (a == X64AbiClassMemory || b == X64AbiClassMemory)
        return X64AbiClassMemory;
    if (a == X64AbiClassInteger || b == X64AbiClassInteger)
        return X64AbiClassInteger;
    if (a == X64AbiClassX87 || a == X64AbiClassX87Up || b == X64AbiClassX87 ||
        b == X64AbiClassX87Up)
        return X64AbiClassMemory;
    return X64AbiClassSse;
}

/* [abi:calls], [impl.clang]: the psABI has no class for _Atomic; a member or
   an element of such a type, or a whole record, gives MEMORY */
static bool x64_abi_type_is_atomic(cc::Unit *c, cc::AstQualifiedType t)
{
    return ast_type(c, t)->flags & cc::AstTypeFlagAtomic;
}

/* [impl.clang]: a record that ends in a flexible array member is of class
   MEMORY, whatever its size without the array */
static bool x64_abi_record_is_flexible(cc::Unit *c, cc::AstQualifiedType t)
{
    return c->types.tags[ast_type(c, t)->aux].flags & cc::AstRecordFlagFlexible;
}

/* the classes of the eightbytes of t at byte offset off; false: memory */
static bool x64_abi_classes_find(cc::Unit *c, cc::AstQualifiedType t,
                                 uint64_t off, int cls[2])
{
    const cc::Ctype *x = ast_type(c, t);
    const cc::AstTypeKind k = x->kind;

    if (k == cc::AstTypeKind::Struct || k == cc::AstTypeKind::Union) {
        const cc::Tag *r = &c->types.tags[x->aux];

        /* [abi:calls] and the psABI: an empty class, a field or base too,
           gives its eightbyte no class */
        if (r->flags & cc::AstRecordFlagNoData)
            return true;
        if (x64_abi_record_is_flexible(c, t))
            return false;
        for (const auto &entry : r->fields_range()) {
            const cc::Field *f = &entry;
            uint64_t fo = off + f->off / 8;

            if (f->bitfield) {
                /* "Unnamed bit-fields ... are ignored", clang's reading */
                if (!f->width || !f->name)
                    continue;
                /* the eightbytes its first and last bytes are in */
                cls[fo / 8] =
                    x64_abi_class_merge(cls[fo / 8], X64AbiClassInteger);
                fo += (f->off % 8 + f->width - 1) / 8;
                cls[fo / 8] =
                    x64_abi_class_merge(cls[fo / 8], X64AbiClassInteger);
                continue;
            }
            if (x64_abi_type_is_atomic(c, f->ty) ||
                !x64_abi_classes_find(c, f->ty, fo, cls))
                return false;
        }
        return true;
    }
    /* Natural alignment applies even to zero-length arrays: a packed
	   array at an unaligned offset still gives the record MEMORY class. */
    uint32_t align = c->types.ty[x->canon].align;
    if (align && off % align)
        return false;
    if (k == cc::AstTypeKind::Array) {
        uint64_t es = codegen_type_size(c, x->base),
                 n = es ? codegen_type_size(c, t) / es : 0;

        for (uint64_t i = 0; i < n; i++)
            if (x64_abi_type_is_atomic(c, x->base) ||
                !x64_abi_classes_find(c, x->base, off + i * es, cls))
                return false;
        return true;
    }
    if (k == cc::AstTypeKind::Vector) {
        /* clang's classes for vectors: up to 4 bytes INTEGER; 8 bytes SSE (<1 x double>
		   memory, <1 x i64> SSE); 16 bytes SSE + SSEUP; larger: memory (no AVX) */
        uint64_t sz = codegen_type_size(c, t),
                 es = codegen_type_size(c, x->base);

        if (sz <= 4) {
            cls[off / 8] =
                x64_abi_class_merge(cls[off / 8], X64AbiClassInteger);
            return (off % 8) + sz <= 8;
        }
        if (sz == 8 && off % 8 == 0) {
            if (es == 8 && codegen_type_is_float(c, x->base))
                return false;
            cls[off / 8] = x64_abi_class_merge(cls[off / 8], X64AbiClassSse);
            return true;
        }
        if (sz == 16 && off == 0) {
            cls[0] = x64_abi_class_merge(cls[0], X64AbiClassSse);
            cls[1] = x64_abi_class_merge(cls[1], X64AbiClassSseUp);
            return true;
        }
        return false; /* (a 32-byte vector alone: see x64_classify) */
    }
    if (k == cc::AstTypeKind::Float128) {
        if (off % 16)
            return false;
        cls[off / 8] = x64_abi_class_merge(cls[off / 8], X64AbiClassSse);
        cls[off / 8 + 1] =
            x64_abi_class_merge(cls[off / 8 + 1], X64AbiClassSseUp);
        return true;
    }
    if (k == cc::AstTypeKind::LongDouble && off == 0) {
        cls[0] = x64_abi_class_merge(cls[0], X64AbiClassX87);
        cls[1] = x64_abi_class_merge(cls[1], X64AbiClassX87Up);
        return true;
    }
    if (k == cc::AstTypeKind::LongDouble || k == cc::AstTypeKind::Int128 ||
        k == cc::AstTypeKind::Uint128) {
        if (k == cc::AstTypeKind::Int128 || k == cc::AstTypeKind::Uint128) {
            return (cls[off / 8] =
                        x64_abi_class_merge(cls[off / 8], X64AbiClassInteger),
                    cls[off / 8 + 1] = x64_abi_class_merge(cls[off / 8 + 1],
                                                           X64AbiClassInteger),
                    true);
        }
        return false;
    }
    if (codegen_type_size(c, t) == 0)
        return true;
    cls[off / 8] = x64_abi_class_merge(cls[off / 8], codegen_type_is_float(c, t)
                                                         ? X64AbiClassSse
                                                         : X64AbiClassInteger);
    return true;
}

/* clang passes and returns a vector of several __int128 in memory, whatever
   the features */
static bool x64_abi_vector_of_int128(cc::Unit *c, cc::AstQualifiedType t)
{
    cc::AstTypeKind element = ast_type_kind(c, ast_type(c, t)->base);

    return element == cc::AstTypeKind::Int128 ||
           element == cc::AstTypeKind::Uint128;
}

/* SSE followed by SSEUP alone.  Eightbytes of padding at the end have no class:
   a union aligned past its vector is still in one register, as in clang */
static bool x64_abi_classes_are_wide(const int *cls, uint64_t size)
{
    if (cls[0] != X64AbiClassSse || cls[1] != X64AbiClassSseUp)
        return false;
    for (uint64_t i = 2; i < size / 8; i++)
        if (cls[i] != X64AbiClassSseUp && cls[i] != X64AbiClassNone)
            return false;
    return true;
}

/* Wide records use AVX registers only for SSE followed entirely by SSEUP.
   Track all eightbytes, including union merges and padding, without changing
   the existing two-eightbyte transport classifier. */
static bool x64_abi_wide_classes_find(cc::Unit *c, cc::AstQualifiedType t,
                                      uint64_t off, int cls[8])
{
    const cc::Ctype *x = ast_type(c, t);
    uint64_t size = codegen_type_size(c, t);

    if (off + size > 64)
        return false;
    if (x->kind == cc::AstTypeKind::Struct ||
        x->kind == cc::AstTypeKind::Union) {
        const cc::Tag *r = &c->types.tags[x->aux];
        std::array<int, 8> fields = {0};

        if (x64_abi_record_is_flexible(c, t))
            return false;
        for (const auto &entry : r->fields_range()) {
            const cc::Field *f = &entry;
            uint64_t fo = off + f->off / 8;

            if (f->bitfield && !f->name)
                continue;
            if (x64_abi_type_is_atomic(c, f->ty))
                return false;
            if (size > 16 && x->kind != cc::AstTypeKind::Union &&
                codegen_type_size(c, f->ty) != size)
                return false;
            if (f->bitfield) {
                if (f->width) {
                    uint64_t last = fo + (f->off % 8 + f->width - 1) / 8;

                    if (last >= 64)
                        return false;
                    for (uint64_t j = fo / 8; j <= last / 8; j++)
                        fields[j] =
                            x64_abi_class_merge(fields[j], X64AbiClassInteger);
                }
            } else if (!x64_abi_wide_classes_find(c, f->ty, fo, fields.data()))
                return false;
        }
        if (size > 16) {
            if (!x64_abi_classes_are_wide(&fields[off / 8], size))
                return false;
        }
        for (unsigned i = 0; i < 8; i++)
            cls[i] = x64_abi_class_merge(cls[i], fields[i]);
        return true;
    }
    uint32_t align = c->types.ty[x->canon].align;
    if (align && off % align)
        return false;
    if (x->kind == cc::AstTypeKind::Array) {
        uint64_t es = codegen_type_size(c, x->base);

        /* Clang's wide-array early exit leaves NoClass after resetting
		   Current. In a union this contributes nothing to a wide vector. */
        if (size > 16 && size != es)
            return true;

        for (uint64_t i = 0; es && i < size / es; i++)
            if (x64_abi_type_is_atomic(c, x->base) ||
                !x64_abi_wide_classes_find(c, x->base, off + i * es, cls))
                return false;
        return true;
    }
    if (!size)
        return true;
    if (x->kind == cc::AstTypeKind::Vector && size >= 16) {
        if (size > 16 && x64_abi_vector_of_int128(c, t))
            return false;
        if (off % 8 || size % 8)
            return false;
        for (uint64_t i = 0; i < size / 8; i++)
            cls[off / 8 + i] = x64_abi_class_merge(
                cls[off / 8 + i], i ? X64AbiClassSseUp : X64AbiClassSse);
        return true;
    }
    std::array<int, 2> leaf = {X64AbiClassNone, X64AbiClassNone};
    if (size > 16 || !x64_abi_classes_find(c, t, off % 8, leaf.data()))
        return false;
    for (unsigned i = 0; i < 2 && off / 8 + i < 8; i++)
        cls[off / 8 + i] = x64_abi_class_merge(cls[off / 8 + i], leaf[i]);
    return true;
}

static bool x64_abi_type_is_wide_record(cc::Unit *c, cc::AstQualifiedType t)
{
    uint64_t size = codegen_type_size(c, t);
    std::array<int, 8> cls = {0};

    if (!codegen_type_is_record(c, t) || (size != 32 && size != 64) ||
        !x64_abi_wide_classes_find(c, t, 0, cls.data()))
        return false;
    return x64_abi_classes_are_wide(cls.data(), size);
}

/* Clang retains the i1-vector ABI through singleton aggregate wrappers. */
static uint32_t x64_abi_bool_lane_count(cc::Unit *c, cc::AstQualifiedType t)
{
    const cc::Ctype *ty = ast_type(c, t);
    if (codegen_type_is_bool_vector(c, t))
        return ty->n;
    if (codegen_type_is_array(c, t) &&
        codegen_type_size(c, t) == codegen_type_size(c, ty->base))
        return x64_abi_bool_lane_count(c, ty->base);
    if (codegen_type_is_record(c, t)) {
        const cc::Tag *r = &c->types.tags[ty->aux];
        const cc::Field *only = nullptr;
        for (const auto &entry : r->fields_range()) {
            const cc::Field *f = &entry;
            if (!codegen_type_size(c, f->ty) || (f->bitfield && !f->width))
                continue;
            if (only || f->off || f->bitfield)
                return 0;
            only = f;
        }
        if (only && codegen_type_size(c, only->ty) == codegen_type_size(c, t))
            return x64_abi_bool_lane_count(c, only->ty);
    }
    return 0;
}

void x64_abi_classify_named(CodegenContext *e, cc::AstQualifiedType t,
                            WalkArgument *a);
void x64_abi_classify_named(CodegenContext *e, cc::AstQualifiedType t,
                            WalkArgument *a)
{
    cc::Unit *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    std::array<int, 2> cls = {X64AbiClassNone, X64AbiClassNone};

    memset(a, 0, sizeof *a);
    a->size = size;
    a->is_vector = codegen_type_is_vector(c, t);
    bool atomic_record =
        codegen_type_is_record(c, t) && x64_abi_type_is_atomic(c, t);
    a->is_wide_record = !atomic_record && x64_abi_type_is_wide_record(c, t);
    if (codegen_type_alignment(c, t) > 8) {
        a->align = codegen_type_alignment(c, t);
    } else {
        a->align = 8;
    }
    if (codegen_type_is_in_memory(c, t)) {
        /* [abi:calls]: a C++ class non-trivial for calls */
        a->is_in_memory = true;
        return;
    }
    if (atomic_record) {
        a->is_in_memory = true;
        return;
    }
    /* SysV classifies _BitInt wider than 128 bits as MEMORY, including
	 * unnamed variadic arguments. Returns use the ordinary hidden pointer. */
    if (codegen_type_is_bitint_big(c, t)) {
        a->align = 8; /* typedef alignment does not change the scalar ABI */
        a->is_in_memory = true;
        return;
    }
    if (!codegen_type_is_record(c, t) && !codegen_type_is_array(c, t) &&
        !codegen_type_is_vector(c, t)) {
        if (size > 8) {
            a->eightbyte_count = 2;
        } else {
            a->eightbyte_count = 1;
        }
        a->classes[0] = a->classes[1] =
            codegen_type_is_float(c, t) ? WalkArgumentSse : WalkArgumentInteger;
        if (ast_type_kind(c, t) == cc::AstTypeKind::LongDouble)
            a->is_in_memory = true, a->eightbyte_count = 0,
            a->is_x87 = true; /* passed in memory, returned in st(0) */
        if (ast_type_kind(c, t) == cc::AstTypeKind::Float128)
            a->eightbyte_count = 1, a->classes[0] = WalkArgumentSse,
            a->is_sse_up = true; /* SSE + SSEUP: one xmm register */
        return;
    }
    if (size == 0)
        return; /* an empty record: nothing is passed */
    uint32_t blanes = x64_abi_bool_lane_count(c, t);
    if (blanes && size > 8) {
        /* LLVM scalarizes <65..128 x i1> arguments into individual integer
		   arguments. Results use a hidden pointer; larger arguments are
		   packed by-value memory rather than ordinary SIMD vectors. */
        a->is_in_memory = true;
        uint8_t selected = 0;
        if (blanes <= 128) {
            selected = static_cast<uint8_t>(blanes);
        } else {
            selected = 0;
        }
        a->bool_lane_count = selected;
        return;
    }
    if (codegen_type_is_vector(c, t) && (size == 32 || size == 64) &&
        !x64_abi_vector_of_int128(c, t)) {
        /* clang without AVX: passed in memory, returned in 2 or 4 xmm registers (-Wpsabi) */
        a->is_in_memory = true, a->is_sse_up = true;
        return;
    }
    if (codegen_type_is_record(c, t) &&
        (c->types.tags[ast_type(c, t)->aux].flags & cc::AstRecordFlagComplex) &&
        ast_type_kind(c, c->types.tags[ast_type(c, t)->aux].f[0].ty) ==
            cc::AstTypeKind::LongDouble) {
        a->is_in_memory = true,
        a->is_x87 =
            true; /* COMPLEX_X87: passed in memory, returned in st(0) (real), st(1) */
        return;
    }
    if (size > 16 || !x64_abi_classes_find(c, t, 0, cls.data()) ||
        cls[0] == X64AbiClassMemory || cls[1] == X64AbiClassMemory) {
        a->is_in_memory = true;
        return;
    }
    if (cls[0] == X64AbiClassX87 && cls[1] == X64AbiClassX87Up) {
        a->is_in_memory = true, a->is_x87 = true;
        return;
    }
    if (cls[0] == X64AbiClassX87 || cls[1] == X64AbiClassX87Up) {
        a->is_in_memory = true;
        a->is_x87_then_integer = cls[1] == X64AbiClassInteger;
        return;
    }
    /* An orphan SSEUP eightbyte (e.g. vector/integer union) is SSE. */
    if (cls[1] == X64AbiClassSseUp && cls[0] != X64AbiClassSse)
        cls[1] = X64AbiClassSse;
    if (cls[1] == X64AbiClassSseUp) {
        a->eightbyte_count = 1, a->classes[0] = WalkArgumentSse,
        a->is_sse_up = true; /* one xmm register */
        return;
    }
    if (cls[0] == X64AbiClassNone && cls[1] != X64AbiClassNone) {
        /* [impl.clang]: padding alone takes no register; the second
           eightbyte is passed by itself (GCC gives both one) */
        a->eightbyte_count = 1;
        a->padding_bytes = 8;
        cls[0] = cls[1];
    } else if (cls[1] != X64AbiClassNone) {
        a->eightbyte_count = 2;
    } else if (cls[0] != X64AbiClassNone) {
        a->eightbyte_count = 1;
    } else {
        a->eightbyte_count = 0;
    }
    for (int i = 0; i < a->eightbyte_count; i++) {
        if (cls[static_cast<size_t>(i)] == X64AbiClassSse) {
            a->classes[i] = WalkArgumentSse;
        } else {
            a->classes[i] = WalkArgumentInteger;
        }
    }
}

/* fldt / fstpt of l (fp.c's x87 records) */

/* ---------------- calls ---------------- */

CodegenLvalue x64_fr(int64_t off)
{
    return VCC_LITERAL(CodegenLvalue, .kind = CodegenLvalueFrame, .align = 8,
                       .offset = off);
}

/* the bytes of the widest vector register the features give */
static uint64_t x64_abi_vector_register_bytes(X86Features features)
{
    if (x86_feature_has(features, X86_FEATURE_AVX512F))
        return 64;
    if (x86_feature_has(features, X86_FEATURE_AVX))
        return 32;
    return 16;
}

/* [x86-64 psABI 3.2.3] a named __m256 or __m512 (or a record of one) is SSE
   and SSEUPs: one register, where there is one that wide */
static bool x64_abi_in_one_register(uint64_t size, uint64_t width)
{
    return (size == 32 || size == 64) && size <= width;
}

/* a wider vector result is split over up to four registers, else it goes
   through the hidden pointer (clang): the bytes in each, 0 for the pointer */
static uint64_t x64_abi_result_split(uint64_t size, uint64_t width)
{
    if (size < 32 || size / width > 4)
        return 0;
    if (size < width)
        return size;
    return width;
}

/* whether caller and callee, with vector registers of these widths, would
   place a value differently */
static bool x64_abi_widths_differ(const WalkArgument *a, bool result,
                                  uint64_t caller, uint64_t callee)
{
    if (!a->is_vector && !a->is_wide_record)
        return false;
    if (x64_abi_in_one_register(a->size, caller) !=
        x64_abi_in_one_register(a->size, callee))
        return true;
    if (!result || !a->is_vector || x64_abi_in_one_register(a->size, caller))
        return false;
    return x64_abi_result_split(a->size, caller) !=
           x64_abi_result_split(a->size, callee);
}

/* LLVM's transport of a vector of more than 256 packed bools is not done */
static void x64_abi_bool_vector_check(CodegenContext *e, uint64_t size,
                                      bool bool_vector, X86Features features)
{
    if (bool_vector && size > 32 && x86_feature_has(features, X86_FEATURE_AVX))
        codegen_fatal_report(e, e->current_location,
                             "x86-64: AVX vector argument or return ABI is not "
                             "supported yet");
}

/* a wide vector's registers depend on the features: a direct call's caller
   and callee must agree (as clang).  VIR's records in one ymm or zmm piece
   (piece_bytes) are wide records here. */
void x64_abi_features_check(CodegenContext *e, uint32_t ref,
                            const WalkArgument *a, int n, bool variadic,
                            cc::AstQualifiedType rt)
{
    cc::Unit *c = e->compile_context;
    if (reference_kind(ref) == CodegenReferenceSymbol) {
        X86Features features = cc::x86_features_get(c, reference_index(ref));
        uint32_t caller = e->walk_state->function_symbol;
        if (e->walk_state->inline_call)
            caller = e->walk_state->inline_call->function;
        /* a wide vector's registers depend on the features: caller and callee
           must agree (as clang) */
        uint64_t ours = x64_abi_vector_register_bytes(
                     cc::x86_features_get(c, caller)),
                 theirs = x64_abi_vector_register_bytes(features);
        WalkArgument result = {};
        result.size = codegen_type_size(c, rt);
        result.is_vector = codegen_type_is_vector(c, rt);
        result.is_wide_record = x64_abi_type_is_wide_record(c, rt);
        x64_abi_bool_vector_check(e, result.size,
                                  codegen_type_is_bool_vector(c, rt), features);
        bool differ = x64_abi_widths_differ(&result, true, ours, theirs);
        for (const auto &argument : common::vspan(a, n)) {
            if (argument.is_unnamed)
                continue;
            x64_abi_bool_vector_check(
                e, argument.size,
                argument.is_vector && argument.bool_lane_count, features);
            WalkArgument seen = argument;
            if (seen.piece_bytes >= 32)
                seen.is_wide_record = true;
            if (!variadic && x64_abi_widths_differ(&seen, false, ours, theirs))
                differ = true;
        }
        if (differ)
            codegen_fatal_report(
                e, e->current_location,
                "x86-64: AVX vector argument or return ABI differs between "
                "caller and callee (their target features differ)");
    }
}

/* ---------------- the incoming side ---------------- */

/* ---------------- varargs ---------------- */
} // namespace codegen

} // extern "C++"
