/* vcc code generator, x86-64: the System V ABI: classification, calls,
 * parameters, results, varargs (x64-internal.h).  The walker's entry points
 * dispatch to abi-win64.c when e->msabi says the convention is Microsoft's. */
#include "common/literal.h"
#include "x64-internal.h"
#include "common/span.h"

/* ---------------- classification (System V 3.2.3) ---------------- */

enum {
    X64_ABI_CLASS_NONE,
    X64_ABI_CLASS_INTEGER,
    X64_ABI_CLASS_SSE,
    X64_ABI_CLASS_MEMORY,
    X64_ABI_CLASS_SSE_UP,
    X64_ABI_CLASS_X87,
    X64_ABI_CLASS_X87_UP
};

static int x64_abi_class_merge(int a, int b)
{
    if (a == b || b == X64_ABI_CLASS_NONE)
        return a;
    if (a == X64_ABI_CLASS_NONE)
        return b;
    if (a == X64_ABI_CLASS_MEMORY || b == X64_ABI_CLASS_MEMORY)
        return X64_ABI_CLASS_MEMORY;
    if (a == X64_ABI_CLASS_INTEGER || b == X64_ABI_CLASS_INTEGER)
        return X64_ABI_CLASS_INTEGER;
    if (a == X64_ABI_CLASS_X87 || a == X64_ABI_CLASS_X87_UP ||
        b == X64_ABI_CLASS_X87 || b == X64_ABI_CLASS_X87_UP)
        return X64_ABI_CLASS_MEMORY;
    return X64_ABI_CLASS_SSE;
}

/* the classes of the eightbytes of t at byte offset off; false: memory */
static bool x64_abi_classes_find(cc::Context *c, cc::ast_qualified_type t,
                                 uint64_t off, int cls[2])
{
    const cc::ctype *x = T(c, t);
    int k = x->kind;

    if (k == cc::AST_TYPE_STRUCT || k == cc::AST_TYPE_UNION) {
        const cc::tag *r = &c->tags[x->aux];

        /* [abi:calls] and the psABI: an empty class, a field or base too,
           gives its eightbyte no class */
        if (r->flags & cc::AST_RECORD_FLAG_NO_DATA)
            return true;
        for (const auto &entry : r->fields_range()) {
            const cc::field *f = &entry;
            uint64_t fo = off + f->off / 8;

            if (f->bitfield) {
                if (!f->width)
                    continue;
                /* the eightbytes its first and last bytes are in */
                cls[fo / 8] =
                    x64_abi_class_merge(cls[fo / 8], X64_ABI_CLASS_INTEGER);
                fo += (f->off % 8 + f->width - 1) / 8;
                cls[fo / 8] =
                    x64_abi_class_merge(cls[fo / 8], X64_ABI_CLASS_INTEGER);
                continue;
            }
            if (!x64_abi_classes_find(c, f->ty, fo, cls))
                return false;
        }
        return true;
    }
    /* Natural alignment applies even to zero-length arrays: a packed
	   array at an unaligned offset still gives the record MEMORY class. */
    uint32_t align = c->ty[x->canon].align;
    if (align && off % align)
        return false;
    if (k == cc::AST_TYPE_ARRAY) {
        uint64_t es = codegen_type_size(c, x->base),
                 n = es ? codegen_type_size(c, t) / es : 0;

        for (uint64_t i = 0; i < n; i++)
            if (!x64_abi_classes_find(c, x->base, off + i * es, cls))
                return false;
        return true;
    }
    if (k == cc::AST_TYPE_VECTOR) {
        /* clang's classes for vectors: up to 4 bytes INTEGER; 8 bytes SSE (<1 x double>
		   memory, <1 x i64> SSE); 16 bytes SSE + SSEUP; larger: memory (no AVX) */
        uint64_t sz = codegen_type_size(c, t),
                 es = codegen_type_size(c, x->base);

        if (sz <= 4) {
            cls[off / 8] =
                x64_abi_class_merge(cls[off / 8], X64_ABI_CLASS_INTEGER);
            return (off % 8) + sz <= 8;
        }
        if (sz == 8 && off % 8 == 0) {
            if (es == 8 && codegen_type_is_float(c, x->base))
                return false;
            cls[off / 8] = x64_abi_class_merge(cls[off / 8], X64_ABI_CLASS_SSE);
            return true;
        }
        if (codegen_type_is_bool_vector(c, t) && sz == 16 && off == 0) {
            cls[0] = x64_abi_class_merge(cls[0], X64_ABI_CLASS_SSE);
            cls[1] = x64_abi_class_merge(cls[1], X64_ABI_CLASS_SSE_UP);
            return true;
        }
        if (sz == 16 && off == 0 && cls[0] == X64_ABI_CLASS_NONE &&
            cls[1] == X64_ABI_CLASS_NONE) {
            cls[0] = X64_ABI_CLASS_SSE, cls[1] = X64_ABI_CLASS_SSE_UP;
            return true;
        }
        return false; /* (a 32-byte vector alone: see x64_classify) */
    }
    if (k == cc::AST_TYPE_FLOAT128) {
        if (off % 16 || cls[off / 8] != X64_ABI_CLASS_NONE)
            return false;
        cls[off / 8] = X64_ABI_CLASS_SSE,
                  cls[off / 8 + 1] = X64_ABI_CLASS_SSE_UP;
        return true;
    }
    if (k == cc::AST_TYPE_LONG_DOUBLE && off == 0) {
        cls[0] = x64_abi_class_merge(cls[0], X64_ABI_CLASS_X87);
        cls[1] = x64_abi_class_merge(cls[1], X64_ABI_CLASS_X87_UP);
        return true;
    }
    if (k == cc::AST_TYPE_LONG_DOUBLE || k == cc::AST_TYPE_INT128 ||
        k == cc::AST_TYPE_UINT128) {
        if (k == cc::AST_TYPE_INT128 || k == cc::AST_TYPE_UINT128) {
            return (cls[off / 8] = x64_abi_class_merge(cls[off / 8],
                                                       X64_ABI_CLASS_INTEGER),
                    cls[off / 8 + 1] = x64_abi_class_merge(
                        cls[off / 8 + 1], X64_ABI_CLASS_INTEGER),
                    true);
        } else {
            return false;
        }
    }
    if (codegen_type_size(c, t) == 0)
        return true;
    cls[off / 8] = x64_abi_class_merge(
        cls[off / 8], codegen_type_is_float(c, t) ? X64_ABI_CLASS_SSE
                                                  : X64_ABI_CLASS_INTEGER);
    return true;
}

/* clang passes and returns a vector of several __int128 in memory, whatever
   the features */
static bool x64_abi_vector_of_int128(cc::Context *c, cc::ast_qualified_type t)
{
    int element = KIND(c, T(c, t)->base);

    return element == cc::AST_TYPE_INT128 || element == cc::AST_TYPE_UINT128;
}

/* Wide records use AVX registers only for SSE followed entirely by SSEUP.
   Track all eightbytes, including union merges and padding, without changing
   the existing two-eightbyte transport classifier. */
static bool x64_abi_wide_classes_find(cc::Context *c, cc::ast_qualified_type t,
                                      uint64_t off, int cls[8])
{
    const cc::ctype *x = T(c, t);
    uint64_t size = codegen_type_size(c, t);

    if (off + size > 64)
        return false;
    if (x->kind == cc::AST_TYPE_STRUCT || x->kind == cc::AST_TYPE_UNION) {
        const cc::tag *r = &c->tags[x->aux];
        int fields[8] = {0};

        for (const auto &entry : r->fields_range()) {
            const cc::field *f = &entry;
            uint64_t fo = off + f->off / 8;

            if (f->bitfield && !f->name)
                continue;
            if (size > 16 && x->kind != cc::AST_TYPE_UNION &&
                codegen_type_size(c, f->ty) != size)
                return false;
            if (f->bitfield) {
                if (f->width) {
                    uint64_t last = fo + (f->off % 8 + f->width - 1) / 8;

                    if (last >= 64)
                        return false;
                    for (uint64_t j = fo / 8; j <= last / 8; j++)
                        fields[j] = x64_abi_class_merge(fields[j],
                                                        X64_ABI_CLASS_INTEGER);
                }
            } else if (!x64_abi_wide_classes_find(c, f->ty, fo, fields))
                return false;
        }
        if (size > 16) {
            if (fields[off / 8] != X64_ABI_CLASS_SSE)
                return false;
            for (uint64_t i = 1; i < size / 8; i++)
                if (fields[off / 8 + i] != X64_ABI_CLASS_SSE_UP)
                    return false;
        }
        for (unsigned i = 0; i < 8; i++)
            cls[i] = x64_abi_class_merge(cls[i], fields[i]);
        return true;
    }
    uint32_t align = c->ty[x->canon].align;
    if (align && off % align)
        return false;
    if (x->kind == cc::AST_TYPE_ARRAY) {
        uint64_t es = codegen_type_size(c, x->base);

        /* Clang's wide-array early exit leaves NoClass after resetting
		   Current. In a union this contributes nothing to a wide vector. */
        if (size > 16 && size != es)
            return true;

        for (uint64_t i = 0; es && i < size / es; i++)
            if (!x64_abi_wide_classes_find(c, x->base, off + i * es, cls))
                return false;
        return true;
    }
    if (!size)
        return true;
    if (x->kind == cc::AST_TYPE_VECTOR && size >= 16) {
        if (size > 16 && x64_abi_vector_of_int128(c, t))
            return false;
        if (off % 8 || size % 8)
            return false;
        for (uint64_t i = 0; i < size / 8; i++)
            cls[off / 8 + i] = x64_abi_class_merge(
                cls[off / 8 + i], i ? X64_ABI_CLASS_SSE_UP : X64_ABI_CLASS_SSE);
        return true;
    }
    int leaf[2] = {X64_ABI_CLASS_NONE, X64_ABI_CLASS_NONE};
    if (size > 16 || !x64_abi_classes_find(c, t, off % 8, leaf))
        return false;
    for (unsigned i = 0; i < 2 && off / 8 + i < 8; i++)
        cls[off / 8 + i] = x64_abi_class_merge(cls[off / 8 + i], leaf[i]);
    return true;
}

static bool x64_abi_type_is_wide_record(cc::Context *c,
                                        cc::ast_qualified_type t)
{
    uint64_t size = codegen_type_size(c, t);
    int cls[8] = {0};

    if (!codegen_type_is_record(c, t) || (size != 32 && size != 64) ||
        !x64_abi_wide_classes_find(c, t, 0, cls) || cls[0] != X64_ABI_CLASS_SSE)
        return false;
    for (unsigned i = 1; i < size / 8; i++)
        if (cls[i] != X64_ABI_CLASS_SSE_UP)
            return false;
    return true;
}

/* the registers (bit = register) a System V result of type t is returned in;
   none for a result in memory or on the x87 stack */
VPRIV uint32_t x64_abi_result_registers(codegen_context *e,
                                        cc::ast_qualified_type t)
{
    cc::Context *c = e->compile_context;

    if (KIND(c, t) == cc::AST_TYPE_VOID)
        return 0;
    uint64_t size = codegen_type_size(c, t);

    if (size > 16) {
        /* wide vectors, in up to four registers */
        if (codegen_type_is_vector(c, t))
            return UINT32_C(0xf) << XMM0;
        if (x64_abi_type_is_wide_record(c, t))
            return UINT32_C(1) << XMM0;
        return 0;
    }
    int cls[2] = {X64_ABI_CLASS_NONE, X64_ABI_CLASS_NONE};

    if (!x64_abi_classes_find(c, t, 0, cls))
        return 0;
    static const uint8_t general_results[2] = {RAX, RDX};
    uint32_t registers = 0;
    int general = 0, vector = 0;

    for (int word : cls) {
        if (word == X64_ABI_CLASS_INTEGER)
            registers |= UINT32_C(1) << general_results[general++];
        else if (word == X64_ABI_CLASS_SSE)
            registers |= UINT32_C(1) << (XMM0 + vector++);
    }
    return registers;
}

/* the bytes of the widest vector register the features give */
static uint64_t x64_abi_vector_register_bytes(x86_features features)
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
static bool x64_abi_widths_differ(const walk_argument *a, bool result,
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
static void x64_abi_bool_vector_check(codegen_context *e, uint64_t size,
                                      bool bool_vector, x86_features features)
{
    if (bool_vector && size > 32 && x86_feature_has(features, X86_FEATURE_AVX))
        codegen_fatal_report(e, e->current_location,
                             "x86-64: AVX vector argument or return ABI is not "
                             "supported yet (PLAN-x86.md)");
}

/* Clang retains the i1-vector ABI through singleton aggregate wrappers. */
static uint32_t x64_abi_bool_lane_count(cc::Context *c,
                                        cc::ast_qualified_type t)
{
    const cc::ctype *ty = T(c, t);
    if (codegen_type_is_bool_vector(c, t))
        return ty->n;
    if (codegen_type_is_array(c, t) &&
        codegen_type_size(c, t) == codegen_type_size(c, ty->base))
        return x64_abi_bool_lane_count(c, ty->base);
    if (codegen_type_is_record(c, t)) {
        const cc::tag *r = &c->tags[ty->aux];
        const cc::field *only = nullptr;
        for (const auto &entry : r->fields_range()) {
            const cc::field *f = &entry;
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

VPRIV void x64_abi_classify_named(codegen_context *e, cc::ast_qualified_type t,
                                  walk_argument *a);

/* -mgeneral-regs-only, -mno-sse: no value may travel in a vector or x87 register */
VPRIV void x64_classify(codegen_context *e, cc::ast_qualified_type t,
                        walk_argument *a, bool unnamed)
{
    if (e->msabi) {
        x64w_classify(e, t, a, unnamed);
        return;
    }
    x64_abi_classify_named(e, t, a);
    if (CODEGEN_IS_WIN64(e->compile_context) && a->is_x87)
        a->is_x87 =
            false; /* sysv_abi on Windows: long double results through the hidden pointer too (clang) */
    a->is_unnamed = unnamed;
    uint32_t fn;
    if (e->walk_state->inline_call) {
        fn = e->walk_state->inline_call->function;
    } else {
        fn = e->walk_state->function_symbol;
    }
    x86_features features = cc::x86_features_get(e->compile_context, fn);
    uint64_t width = x64_abi_vector_register_bytes(features);
    bool bool_vector =
        a->is_vector && (a->bool_lane_count ||
                         codegen_type_is_bool_vector(e->compile_context, t));
    /* Unnamed wide vectors/records use the overflow area, never YMM/ZMM. */
    if (!unnamed)
        x64_abi_bool_vector_check(e, a->size, bool_vector, features);
    bool wide_vector = a->is_vector && !bool_vector && a->size > 16 &&
                       !x64_abi_vector_of_int128(e->compile_context, t);
    if (!unnamed && (wide_vector || a->is_wide_record) &&
        x64_abi_in_one_register(a->size, width)) {
        a->is_in_memory = false;
        a->is_sse_up = true;
        a->eightbyte_count = 1;
        a->classes[0] = WALK_ARGUMENT_SSE;
        a->align = 32;
        if (a->size == 64)
            a->align = 64;
    } else if (wide_vector) {
        uint64_t split = x64_abi_result_split(a->size, width);

        a->is_sse_up = split != 0;
        a->split_register_bytes = static_cast<uint8_t>(split);
    }
    if (a->is_in_memory && a->is_sse_up && x64_target_has_no_simd(e))
        a->is_sse_up =
            false; /* a 32-byte vector: returned in memory, not xmm0:xmm1 */
    if (a->is_x87 ||
        (!a->is_in_memory && a->eightbyte_count &&
         (a->classes[0] == WALK_ARGUMENT_SSE ||
          (a->eightbyte_count > 1 && a->classes[1] == WALK_ARGUMENT_SSE))))
        x64_nofp(e);
}

VPRIV void x64_abi_classify_named(codegen_context *e, cc::ast_qualified_type t,
                                  walk_argument *a)
{
    cc::Context *c = e->compile_context;
    uint64_t size = codegen_type_size(c, t);
    int cls[2] = {X64_ABI_CLASS_NONE, X64_ABI_CLASS_NONE};

    memset(a, 0, sizeof *a);
    a->size = size;
    a->is_vector = codegen_type_is_vector(c, t);
    a->is_wide_record = x64_abi_type_is_wide_record(c, t);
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
        a->classes[0] = a->classes[1] = codegen_type_is_float(c, t)
                                            ? WALK_ARGUMENT_SSE
                                            : WALK_ARGUMENT_INTEGER;
        if (KIND(c, t) == cc::AST_TYPE_LONG_DOUBLE)
            a->is_in_memory = true, a->eightbyte_count = 0,
            a->is_x87 = true; /* passed in memory, returned in st(0) */
        if (KIND(c, t) == cc::AST_TYPE_FLOAT128)
            a->eightbyte_count = 1, a->classes[0] = WALK_ARGUMENT_SSE,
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
        uint8_t selected;
        if (blanes <= 128) {
            selected = static_cast<uint8_t>(blanes);
        } else {
            selected = 0;
        }
        a->bool_lane_count = static_cast<uint8_t>(selected);
        return;
    }
    if (codegen_type_is_vector(c, t) && (size == 32 || size == 64) &&
        !x64_abi_vector_of_int128(c, t)) {
        /* clang without AVX: passed in memory, returned in 2 or 4 xmm registers (-Wpsabi) */
        a->is_in_memory = true, a->is_sse_up = true;
        return;
    }
    if (codegen_type_is_record(c, t) &&
        (c->tags[T(c, t)->aux].flags & cc::AST_RECORD_FLAG_COMPLEX) &&
        KIND(c, c->tags[T(c, t)->aux].f[0].ty) == cc::AST_TYPE_LONG_DOUBLE) {
        a->is_in_memory = true,
        a->is_x87 =
            true; /* COMPLEX_X87: passed in memory, returned in st(0) (real), st(1) */
        return;
    }
    if (size > 16 || !x64_abi_classes_find(c, t, 0, cls) ||
        cls[0] == X64_ABI_CLASS_MEMORY || cls[1] == X64_ABI_CLASS_MEMORY) {
        a->is_in_memory = true;
        return;
    }
    if (cls[0] == X64_ABI_CLASS_X87 && cls[1] == X64_ABI_CLASS_X87_UP) {
        a->is_in_memory = true, a->is_x87 = true;
        return;
    }
    if (cls[0] == X64_ABI_CLASS_X87 || cls[1] == X64_ABI_CLASS_X87_UP) {
        a->is_in_memory = true;
        return;
    }
    /* An orphan SSEUP eightbyte (e.g. vector/integer union) is SSE. */
    if (cls[1] == X64_ABI_CLASS_SSE_UP && cls[0] != X64_ABI_CLASS_SSE)
        cls[1] = X64_ABI_CLASS_SSE;
    if (cls[1] == X64_ABI_CLASS_SSE_UP) {
        a->eightbyte_count = 1, a->classes[0] = WALK_ARGUMENT_SSE,
        a->is_sse_up = true; /* one xmm register */
        return;
    }
    if (cls[1] != X64_ABI_CLASS_NONE) {
        a->eightbyte_count = 2;
    } else if (cls[0] != X64_ABI_CLASS_NONE) {
        a->eightbyte_count = 1;
    } else {
        a->eightbyte_count = 0;
    }
    for (int i = 0; i < a->eightbyte_count; i++) {
        if (cls[i] == X64_ABI_CLASS_SSE) {
            a->classes[i] = WALK_ARGUMENT_SSE;
        } else {
            a->classes[i] = WALK_ARGUMENT_INTEGER;
        }
    }
}

static int x64_abi_registers_need(const walk_argument *a, int cl)
{
    int k = 0;

    for (auto entry : common::vspan(a->classes, a->eightbyte_count))
        k += entry == cl;
    return k;
}

/* the bytes one register of a value moves: an eightbyte, or with SSEUP the
   whole xmm or ymm register */
static int x64_abi_register_bytes(const walk_argument *a)
{
    if (!a->is_sse_up)
        return 8;
    if (a->size == 32 || a->size == 64)
        return static_cast<int>(a->size);
    return 16;
}

static bool x64_abi_in_ymm(const walk_argument *a)
{
    return !a->is_in_memory && a->is_sse_up && a->size >= 32;
}

static int x64_abi_split_bytes(const walk_argument *r)
{
    if (r->split_register_bytes)
        return r->split_register_bytes;
    return 16;
}

/* once ymm registers are in memory: leave the upper halves clean for the SSE
   instructions that follow */
static void x64_vzeroupper(codegen_context *e)
{
    static const char text[] = "\tvzeroupper\n";
    record *r = x64_record_emit(e, X64_OP_RAW);

    r->offset = static_cast<int32_t>(e->raw.n);
    r->reference = static_cast<uint32_t>(sizeof text - 1);
    common::vtext_string_append(&e->raw, text);
}

/* fldt / fstpt of l (fp.c's x87 records) */

/* ---------------- calls ---------------- */

static codegen_lvalue x64_fr(int64_t off)
{
    return VCC_LITERAL(codegen_lvalue, .kind = CODEGEN_LVALUE_FRAME, .align = 8,
                       .offset = off);
}

/* push the live temporaries a call clobbers (general registers in `saved`, xmm8-xmm14 in
   `fsaved`) before it, and pop them after, in reverse */
VPRIV void x64_temporaries_save(codegen_context *e, uint32_t saved,
                                uint32_t fsaved)
{
    x64_lowering_context *X = e->x64_context;
    codegen_lvalue d = {.kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = RSP};

    for (int q = 0; q < 16; q++)
        if (saved & (1u << q)) {
            x64_record_emit_three_registers(
                e, X64_OP_PUSH, 8, X64_REGISTER_NONE, q, X64_REGISTER_NONE);
            X->outstanding_pushes++;
        }
    for (int q = XMM8; q < XMM15; q++)
        if (fsaved & (1u << q)) {
            x64_record_emit(e, X64_OP_ADJSP)->immediate = -8;
            x64_record_emit_memory(e, X64_OP_ST, 8, q, &d, false);
            X->outstanding_pushes++;
        }
}

VPRIV void x64_temporaries_restore(codegen_context *e, uint32_t saved,
                                   uint32_t fsaved)
{
    x64_lowering_context *X = e->x64_context;
    codegen_lvalue s = {.kind = CODEGEN_LVALUE_REGISTER,
                        .register_number = RSP};

    for (int q = XMM15 - 1; q >= XMM8; q--)
        if (fsaved & (1u << q)) {
            x64_record_emit_memory(e, X64_OP_LD, 8, q, &s, false);
            x64_record_emit(e, X64_OP_ADJSP)->immediate = 8;
            X->outstanding_pushes--;
        }
    for (int q = 15; q >= 0; q--)
        if (saved & (1u << q)) {
            x64_record_emit_three_registers(
                e, X64_OP_POP, 8, q, X64_REGISTER_NONE, X64_REGISTER_NONE);
            X->outstanding_pushes--;
        }
}

/* a wide vector's registers depend on the features: a direct call's caller
   and callee must agree (as clang).  VIR's records in one ymm or zmm piece
   (piece_bytes) are wide records here. */
VPRIV void x64_abi_features_check(codegen_context *e, uint32_t ref,
                                  const walk_argument *a, int n, bool variadic,
                                  cc::ast_qualified_type rt)
{
    cc::Context *c = e->compile_context;
    if (CODEGEN_REFERENCE_KIND(ref) == CODEGEN_REFERENCE_SYMBOL) {
        x86_features features =
            cc::x86_features_get(c, CODEGEN_REFERENCE_INDEX(ref));
        uint32_t caller = e->walk_state->function_symbol;
        if (e->walk_state->inline_call)
            caller = e->walk_state->inline_call->function;
        /* a wide vector's registers depend on the features: caller and callee
           must agree (as clang) */
        uint64_t ours = x64_abi_vector_register_bytes(
                     cc::x86_features_get(c, caller)),
                 theirs = x64_abi_vector_register_bytes(features);
        walk_argument result = {};
        result.size = codegen_type_size(c, rt);
        result.is_vector = codegen_type_is_vector(c, rt);
        result.is_wide_record = x64_abi_type_is_wide_record(c, rt);
        x64_abi_bool_vector_check(e, result.size,
                                  codegen_type_is_bool_vector(c, rt), features);
        bool differ = x64_abi_widths_differ(&result, true, ours, theirs);
        for (auto &argument : common::vspan(a, n)) {
            if (argument.is_unnamed)
                continue;
            x64_abi_bool_vector_check(
                e, argument.size,
                argument.is_vector && argument.bool_lane_count, features);
            walk_argument seen = argument;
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

VPRIV codegen_value x64_call(codegen_context *e, uint32_t ref,
                             codegen_value *fn, const walk_argument *a, int n,
                             bool variadic, const walk_argument *r,
                             cc::ast_qualified_type rt)
{
    cc::Context *c = e->compile_context;
    bool musttail = e->musttail, sibling = e->sibling;

    e->musttail = false;
    e->sibling = false;
    if (musttail) {
        const attrs *own =
            codegen_symbol_attributes(c, e->walk_state->function_symbol);

        /* (Windows x64: VIR's lowering jumps when no copy is needed; a copy for a
           by-reference argument would be in the frame the jump leaves, and clang's own
           code for one reads freed stack) */
        if (CODEGEN_IS_WIN64(c) && r && r->is_in_memory)
            codegen_musttail_refuse(
                e, "a result passed by reference (Windows x64)");
        if (CODEGEN_IS_WIN64(c))
            for (int k = 0; k < n; k++)
                if (a[k].is_in_memory || a[k].is_sse_up)
                    codegen_musttail_refuse(
                        e, "an argument passed by reference (Windows x64)");
        if (e->msabi || e->x64_context->msfn)
            codegen_musttail_refuse(e, "the Microsoft calling convention");
        if (own && own->interrupt)
            codegen_musttail_refuse(e, "an interrupt function");
        if (r && r->is_in_memory && !r->is_x87 && !r->is_sse_up)
            codegen_musttail_refuse(e, "a result returned in memory");
    }
    if (e->msabi)
        return x64w_call(e, ref, fn, a, n, variadic, r, rt);

    x64_abi_features_check(e, ref, a, n, variadic, rt);

    if (variadic) {
        /* The walker knows fixed parameters for direct and indirect calls. */
        for (auto &argument : common::vspan(a, n))
            if (argument.bool_lane_count && argument.is_unnamed)
                codegen_fatal_report(
                    e, e->current_location,
                    "x86-64: variadic transport of 65..128-lane packed boolean "
                    "vectors is not supported");
    }

    /* An explicit builtin needs no libm symbol. Copy the x87 representation
	 * and clear only its sign, without an FP load that could alter a NaN. */
    if (CODEGEN_REFERENCE_KIND(ref) == CODEGEN_REFERENCE_NAME &&
        CODEGEN_REFERENCE_INDEX(ref) < 0x8000000u && n == 1 && r && r->is_x87 &&
        KIND(c, rt) == cc::AST_TYPE_LONG_DOUBLE &&
        cc::builtin_library_kind(CODEGEN_REFERENCE_INDEX(ref)) ==
            cc::CC_LIBRARY_KIND_FABSL) {
        int q = x64_treg(e);
        codegen_lvalue src = x64_fr(a[0].slot), dst = x64_fr(r->slot);

        x64_record_emit_memory(e, X64_OP_LD, 8, q, &src, false);
        x64_record_emit_memory(e, X64_OP_ST, 8, q, &dst, false);
        src.offset += 8;
        dst.offset += 8;
        x64_record_emit_memory(e, X64_OP_LD, 2, q, &src, false);
        x64_record_emit_three_registers(e, X64_OP_ANDI, 8, q, q,
                                        X64_REGISTER_NONE)
            ->immediate = 0x7fff;
        x64_record_emit_memory(e, X64_OP_ST, 2, q, &dst, false);
        x64_tfree(e, q);
        return codegen_value_constant(0);
    }
    x64_lowering_context *X = e->x64_context;
    uint32_t saved = X->temporaries_in_use & X64_TEMPORARIES,
             fsaved = X->temporaries_in_use & X64_FLOAT_TEMPORARIES;
    int gp = r && r->is_in_memory && !r->is_x87 && !r->is_sse_up ? 1 : 0,
        fp = 0;
    int64_t total = 0, pad;
    uint32_t stackalign = 16;
    int64_t savedsp = 0;
    size_t selected;
    if (n) {
        selected = static_cast<size_t>(n);
    } else {
        selected = 1;
    }
    int64_t *place = static_cast<int64_t *>(
        calloc(static_cast<size_t>(selected),
               sizeof *place)); /* stack offset, or -1: registers */
    size_t selected_2;
    if (n) {
        selected_2 = static_cast<size_t>(n);
    } else {
        selected_2 = 1;
    }
    int *bregs = static_cast<int *>(
        calloc(static_cast<size_t>(selected_2), sizeof *bregs));
    record *i;

    for (int k = 0; k < n; k++) {
        int ng = x64_abi_registers_need(&a[k], WALK_ARGUMENT_INTEGER),
            nf = x64_abi_registers_need(&a[k], WALK_ARGUMENT_SSE);

        if (a[k].bool_lane_count) {
            bregs[k] = 6 - gp;
            gp = 6;
            place[k] = total;
            total +=
                (static_cast<int64_t>(a[k].bool_lane_count) - bregs[k]) * 8;
            continue;
        }
        if (!a[k].is_in_memory && a[k].eightbyte_count == 0) {
            place[k] = -1;
            continue;
        }
        /* (a variadic function takes no argument in a ymm register, named
           or not: as clang) */
        if (!a[k].is_in_memory && !(variadic && x64_abi_in_ymm(&a[k])) &&
            gp + ng <= 6 && fp + nf <= 8) {
            gp += ng, fp += nf;
            place[k] = -1;
            continue;
        }
        if (a[k].align > stackalign)
            stackalign = a[k].align;
        total =
            (total + a[k].align - 1) & ~static_cast<int64_t>(a[k].align - 1);
        place[k] = total;
        total +=
            static_cast<int64_t>((a[k].size + 7) & ~static_cast<uint64_t>(7));
    }
    if (musttail) {
        if (total)
            codegen_musttail_refuse(e, "arguments passed on the stack");
        if (X->outstanding_pushes)
            codegen_musttail_refuse(e, "values pushed across the call");
        /* (a return statement's: only the callee's address lives, and
           nothing is read after the jump) */
        saved = fsaved = 0;
    }
    /* a call in tail position: a jump where musttail could be one */
    sibling = sibling && !total && !X->outstanding_pushes && stackalign <= 16 &&
              !(r && r->is_in_memory && !r->is_x87 && !r->is_sse_up) &&
              !(variadic && fn) && !e->msabi && !X->msfn && !X->interrupt &&
              !CODEGEN_IS_WIN64(c);
    if (sibling)
        saved = fsaved = 0; /* (nothing is live in a tail position) */
    bool jump = musttail || sibling;
    x64_temporaries_save(e, saved, fsaved);
    if (stackalign > 16) {
        codegen_lvalue slot = x64_fr(savedsp = walk_slot_temporary(e, 8, 8));

        x64_record_emit_memory(e, X64_OP_ST, 8, RSP, &slot, false);
    }
    total = (total + 15) & ~static_cast<int64_t>(15);
    if ((X->outstanding_pushes * 8 + total) % 16) {
        pad = 8;
    } else {
        pad = 0;
    }
    if (total + pad) {
        x64_record_emit(e, X64_OP_ADJSP)->immediate = -(total + pad);
        X->outstanding_pushes += static_cast<int>((total + pad) / 8);
    }
    if (stackalign > 16)
        x64_record_emit_three_registers(e, X64_OP_ANDI, 8, RSP, RSP,
                                        X64_REGISTER_NONE)
            ->immediate = -static_cast<int64_t>(stackalign);
    /* stack arguments: their slots' words into the outgoing area */
    for (int k = 0; k < n; k++) {
        if (place[k] < 0)
            continue;
        if (a[k].bool_lane_count) {
            for (uint32_t bit = static_cast<uint32_t>(bregs[k]);
                 bit < a[k].bool_lane_count; bit++) {
                codegen_lvalue src = x64_fr(a[k].slot + bit / 8);
                codegen_lvalue dst = {
                    .kind = CODEGEN_LVALUE_REGISTER,
                    .register_number = RSP,
                    .offset =
                        place[k] + 8 * (bit - static_cast<uint32_t>(bregs[k]))};
                x64_record_emit_memory(e, X64_OP_LD, 1, R11, &src, false);
                if (bit % 8)
                    x64_record_emit_three_registers(e, X64_OP_SHRI, 8, R11, R11,
                                                    X64_REGISTER_NONE)
                        ->immediate = bit % 8;
                x64_record_emit_three_registers(e, X64_OP_ANDI, 8, R11, R11,
                                                X64_REGISTER_NONE)
                    ->immediate = 1;
                x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
            }
            continue;
        }
        if (a[k].size > 128) {
            /* A large by-value aggregate must not expand to one record per
			   word. Preserve live values (including an indirect callee)
			   while using the same REP copy as ordinary record assignment. */
            static const uint8_t regs[] = {RDI, RSI, RCX};
            uint32_t sv = x64_save(e, regs, 3, -1, -1);
            codegen_lvalue s = x64_fr(a[k].slot);
            codegen_lvalue d = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = RSP,
                                .offset =
                                    place[k] + 8 * __builtin_popcount(sv)};

            x64_record_emit_memory(e, X64_OP_LEA, 8, RSI, &s, false);
            x64_record_emit_memory(e, X64_OP_LEA, 8, RDI, &d, false);
            x64_record_emit_move_immediate(e, RCX,
                                           static_cast<int64_t>(a[k].size));
            x64_record_emit(e, X64_OP_REP)->condition = 0;
            x64_restore(e, sv);
            continue;
        }
        for (uint64_t o = 0; o < a[k].size; o += 8) {
            codegen_lvalue s = x64_fr(a[k].slot + static_cast<int64_t>(o)),
                           d = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = RSP,
                                .offset = place[k] + static_cast<int64_t>(o)};

            x64_record_emit_memory(e, X64_OP_LD, 8, R11, &s, false);
            x64_record_emit_memory(e, X64_OP_ST, 8, R11, &d, false);
        }
    }
    if (fn)
        x64_mov(e, R11, fn->register_number);
    /* register arguments */
    gp = 0, fp = 0;
    if (r && r->is_in_memory && !r->is_x87 && !r->is_sse_up) {
        int into = r->destination != 0;
        int64_t selected_3;
        if (into) {
            selected_3 = r->destination;
        } else {
            selected_3 = r->slot;
        }
        codegen_lvalue s = x64_fr(selected_3);

        x64_record_emit_memory(e, into ? X64_OP_LD : X64_OP_LEA, 8,
                               x64_argument_register(gp++), &s, false);
    }
    for (int k = 0; k < n; k++) {
        if (a[k].bool_lane_count) {
            for (int bit = 0; bit < bregs[k]; bit++) {
                codegen_lvalue src = x64_fr(a[k].slot + bit / 8);
                int reg = x64_argument_register(gp++);
                x64_record_emit_memory(e, X64_OP_LD, 1, reg, &src, false);
                if (bit % 8)
                    x64_record_emit_three_registers(e, X64_OP_SHRI, 8, reg, reg,
                                                    X64_REGISTER_NONE)
                        ->immediate = bit % 8;
                x64_record_emit_three_registers(e, X64_OP_ANDI, 8, reg, reg,
                                                X64_REGISTER_NONE)
                    ->immediate = 1;
            }
            continue;
        }
        if (place[k] >= 0)
            continue;
        for (int w = 0; w < a[k].eightbyte_count; w++) {
            codegen_lvalue s = x64_fr(a[k].slot + 8 * w);

            x64_record_emit_memory(e, X64_OP_LD, x64_abi_register_bytes(&a[k]),
                                   a[k].classes[w] == WALK_ARGUMENT_SSE
                                       ? XMM0 + fp++
                                       : x64_argument_register(gp++),
                                   &s, false);
        }
    }
    free(place);
    free(bregs);
    if (variadic)
        x64_record_emit_three_registers(e, X64_OP_MOVI, 4, RAX,
                                        X64_REGISTER_NONE, X64_REGISTER_NONE)
            ->immediate = fp; /* al: vector registers used */
    /* C++ exceptions: the call's bounds for the exception table, with the cleanup it unwinds into */
    walk_state *EW = e->walk_state;
    bool eh =
        !jump && EW &&
        EW->eh_fn; /* (a landing pad's calls too, no pad of their own: an address the table lacks terminates) */

    if (eh) {
        uint32_t k = x64_eh_site_new(EW);

        EW->eh_sites[k].begin = ++EW->eh_marks;
        EW->eh_sites[k].node = walk_eh_call_node(e);
        x64_record_emit(e, X64_OP_EHMARK)->label = EW->eh_sites[k].begin;
    }
    if (jump) {
        if (fn)
            x64_mov(e, RAX, R11);
        i = x64_record_emit(e, X64_OP_TAILCALL);
        i->condition = fn != nullptr;
        if (!fn)
            i->reference = ref;
    } else if (fn) {
        x64_record_emit_three_registers(e, X64_OP_CALLR, 8, X64_REGISTER_NONE,
                                        R11, X64_REGISTER_NONE);
    } else {
        i = x64_record_emit(e, X64_OP_CALL);
        i->reference = ref;
        i->condition = variadic;
    }
    if (eh) {
        EW->eh_sites[EW->eh_nsites - 1].end = ++EW->eh_marks;
        x64_record_emit(e, X64_OP_EHMARK)->label = EW->eh_marks;
    }
    if (savedsp) {
        codegen_lvalue slot = x64_fr(savedsp);

        x64_record_emit_memory(e, X64_OP_LD, 8, RSP, &slot, false);
        X->outstanding_pushes -= static_cast<int>((total + pad) / 8);
    } else if (total + pad) {
        x64_record_emit(e, X64_OP_ADJSP)->immediate = total + pad;
        X->outstanding_pushes -= static_cast<int>((total + pad) / 8);
    }
    if (r && r->is_x87) {
        codegen_lvalue d = x64_fr(r->slot);

        x64_x87st(e, &d);
        if (r->size == 32) {
            d.offset += 16;
            x64_x87st(
                e,
                &d); /* _Complex long double: the imaginary part from st(1) */
        }
    } else if (r && r->is_in_memory && r->is_sse_up) {
        x64_call_xmms(e, r);
        if (x64_abi_split_bytes(r) > 16)
            x64_vzeroupper(e);
    } else if (r && !r->is_in_memory && r->eightbyte_count) {
        /* a record in rax, rdx / xmm0, xmm1 (by class, in order) into its slot */
        int ng = 0, nf = 0;

        for (int w = 0; w < r->eightbyte_count; w++) {
            codegen_lvalue d = x64_fr(r->slot + 8 * w);

            x64_record_emit_memory(e, X64_OP_ST, x64_abi_register_bytes(r),
                                   r->classes[w] == WALK_ARGUMENT_SSE
                                       ? XMM0 + nf++
                                       : (ng++ ? RDX : RAX),
                                   &d, false);
        }
    } else if (!r) {
        x64_call_park(e, rt);
    }
    if (r && x64_abi_in_ymm(r))
        x64_vzeroupper(e);
    x64_temporaries_restore(e, saved, fsaved);
    return x64_call_value(e, fn, rt, r);
}

/* both conventions: a result in xmm0, xmm1, ... (a wide vector) to its slot */
VPRIV void x64_call_xmms(codegen_context *e, const walk_argument *r)
{
    int bytes = x64_abi_split_bytes(r);

    for (int w = 0; w < static_cast<int>(r->size) / bytes; w++) {
        codegen_lvalue d = x64_fr(r->slot + bytes * w);

        x64_record_emit_memory(e, X64_OP_ST, bytes, XMM0 + w, &d, false);
    }
}

/* both conventions: an integer result parked (extended) in r11 before the saved temporaries come
   back, which may include rax */
VPRIV void x64_call_park(codegen_context *e, cc::ast_qualified_type rt)
{
    cc::Context *c = e->compile_context;

    if (KIND(c, rt) != cc::AST_TYPE_VOID && !codegen_type_is_float(c, rt)) {
        x64_mov(e, R11, RAX);
        x64_ext(e, R11, walk_type_size(c, rt), walk_type_is_signed(c, rt));
    }
}

/* ... and the call's value once they are back: a float from xmm0, an integer from r11; nothing
   for a record result (r) or none */
VPRIV codegen_value x64_call_value(codegen_context *e, codegen_value *fn,
                                   cc::ast_qualified_type rt,
                                   const walk_argument *r)
{
    if (fn && fn->kind == CODEGEN_VALUE_REGISTER)
        x64_tfree(e, fn->register_number);
    if (KIND(e->compile_context, rt) == cc::AST_TYPE_VOID || r)
        return codegen_value_constant(0);
    if (codegen_type_is_float(e->compile_context, rt)) {
        int q = x64_ftreg(e);

        x64_mov(e, q, XMM0);
        return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                           .register_number = (uint8_t)q);
    }
    {
        int q = x64_treg(e);

        x64_mov(e, q, R11);
        return VCC_LITERAL(codegen_value, .kind = CODEGEN_VALUE_REGISTER,
                           .register_number = (uint8_t)q);
    }
}

/* ---------------- the incoming side ---------------- */

VPRIV void x64_params(codegen_context *e, walk_argument *a, int n,
                      const walk_argument *r, bool variadic)
{
    x64_lowering_context *X = e->x64_context;
    cc::Context *c = e->compile_context;
    const cc::node *body = N(c->syms[e->walk_state->function_symbol].body);
    int gp = 0, fp = 0;
    int64_t stk = 0;

    if (e->msabi) {
        x64w_params(e, a, n, r, variadic);
        return;
    }

    const attrs *fa = codegen_symbol_attributes(e->compile_context,
                                                e->walk_state->function_symbol);
    if (fa && fa->interrupt) {
        X->interrupt = n;
    } else {
        X->interrupt = 0;
    }
    X->result_pointer_slot = 0;
    if (X->interrupt) {
        /* The printer saves every GPR and establishes an aligned R12 frame
		   before these records execute; RBP retains the hardware frame. */
        if (e->walk_state->frame_alignment < 32)
            e->walk_state->frame_alignment = 32;
        int selected;
        if (n == 2) {
            selected = 16;
        } else {
            selected = 8;
        }
        codegen_lvalue frame = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = RBP,
                                .offset = selected};
        codegen_lvalue dst = x64_fr(a[0].slot);
        x64_record_emit_memory(e, X64_OP_LEA, 8, R11, &frame, false);
        x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
        if (n == 2) {
            frame.offset = 8;
            dst = x64_fr(a[1].slot);
            x64_record_emit_memory(e, X64_OP_LD, 8, R11, &frame, false);
            x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
        }
        return;
    }
    if (r && r->is_in_memory && !r->is_x87 && !r->is_sse_up) {
        codegen_lvalue d = x64_fr(r->slot);

        x64_record_emit_memory(e, X64_OP_ST, 8, x64_argument_register(gp++), &d,
                               false);
        X->result_pointer_slot = r->slot;
    }
    for (int k = 0; k < n; k++) {
        int ng = x64_abi_registers_need(&a[k], WALK_ARGUMENT_INTEGER),
            nf = x64_abi_registers_need(&a[k], WALK_ARGUMENT_SSE);
        uint32_t sym = c->lists[body->a + static_cast<uint32_t>(k)];
        cc::ast_qualified_type ty = c->syms[sym].ty;
        codegen_lvalue home;
        bool local = x64_local(e, sym, &home);

        if (a[k].bool_lane_count) {
            for (uint32_t bit = 0; bit < a[k].bool_lane_count; bit++) {
                if (!(bit % 8))
                    x64_record_emit_move_immediate(e, R10, 0);
                if (gp < 6)
                    x64_mov(e, R11, x64_argument_register(gp++));
                else {
                    codegen_lvalue src = x64_fr(16 + stk);
                    x64_record_emit_memory(e, X64_OP_LD, 8, R11, &src, false);
                    stk += 8;
                }
                x64_record_emit_three_registers(e, X64_OP_ANDI, 8, R11, R11,
                                                X64_REGISTER_NONE)
                    ->immediate = 1;
                if (bit % 8)
                    x64_record_emit_three_registers(e, X64_OP_SHLI, 8, R11, R11,
                                                    X64_REGISTER_NONE)
                        ->immediate = bit % 8;
                x64_record_emit_three_registers(e, X64_OP_OR, 8, R10, R10, R11);
                if (bit % 8 == 7 || bit + 1 == a[k].bool_lane_count) {
                    codegen_lvalue dst = x64_fr(a[k].slot + bit / 8);
                    x64_record_emit_memory(e, X64_OP_ST, 1, R10, &dst, false);
                }
            }
            continue;
        }
        if (!a[k].is_in_memory && a[k].eightbyte_count == 0)
            continue;
        if (!a[k].is_in_memory && !(variadic && x64_abi_in_ymm(&a[k])) &&
            gp + ng <= 6 && fp + nf <= 8) {
            if (local) {
                /* Selected homes are scalar integer/pointer words. Bind directly
				   without creating a stack copy; preserve the usual ABI count. */
                codegen_lvalue from = {.kind = CODEGEN_LVALUE_LOCAL_REGISTER,
                                       .register_number = static_cast<uint8_t>(
                                           x64_argument_register(gp++))};

                x64_load(e, home.register_number, &from, walk_type_size(c, ty),
                         walk_type_is_signed(c, ty));
                continue;
            }
            for (int w = 0; w < a[k].eightbyte_count; w++) {
                codegen_lvalue d = x64_fr(a[k].slot + 8 * w);

                x64_record_emit_memory(e, X64_OP_ST,
                                       x64_abi_register_bytes(&a[k]),
                                       a[k].classes[w] == WALK_ARGUMENT_SSE
                                           ? XMM0 + fp++
                                           : x64_argument_register(gp++),
                                       &d, false);
            }
            continue;
        }
        /* on the stack: the parameter is where the caller put it */
        stk = (stk + a[k].align - 1) & ~static_cast<int64_t>(a[k].align - 1);
        /* Overaligned wide scalars arrive at ABI alignment eight, but need
		 * their declared alignment when addressed in the function body.
		 * R11 is not an argument register, so later arguments stay intact. */
        uint32_t home_align = codegen_symbol_alignment(c, sym);
        if (codegen_type_is_bitint_big(c, ty) && home_align > 8) {
            a[k].slot = walk_slot_temporary(e, a[k].size, home_align);
            for (uint64_t off = 0; off < a[k].size; off += 8) {
                codegen_lvalue src =
                                   x64_fr(16 + stk + static_cast<int64_t>(off)),
                               dst = x64_fr(a[k].slot +
                                            static_cast<int64_t>(off));
                x64_record_emit_memory(e, X64_OP_LD, 8, R11, &src, false);
                x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
            }
        } else {
            a[k].slot = 16 + stk;
            if (local) {
                codegen_lvalue from = x64_fr(a[k].slot);

                x64_load(e, home.register_number, &from, walk_type_size(c, ty),
                         walk_type_is_signed(c, ty));
            }
        }
        stk +=
            static_cast<int64_t>((a[k].size + 7) & ~static_cast<uint64_t>(7));
    }
    for (const auto &argument : common::vspan(a, n))
        if (x64_abi_in_ymm(&argument)) {
            x64_vzeroupper(e);
            break;
        }
    X->general_register_arguments = gp, X->float_register_arguments = fp,
    X->stack_argument_bytes = static_cast<int32_t>(stk);
    X->variadic_save_slot = 0;
    if (variadic) {
        /* the register save area: rdi..r9, then xmm0..xmm7 if al says vector registers were used */
        uint32_t skip = walk_label_new(e);
        record *j;

        X->variadic_save_slot = walk_slot_permanent(e, 48 + 128, 16);
        for (int k = gp; k < 6; k++) {
            codegen_lvalue d = x64_fr(X->variadic_save_slot + 8 * k);

            x64_record_emit_memory(e, X64_OP_ST, 8, x64_argument_register(k),
                                   &d, false);
        }
        if (x64_target_has_no_simd(e))
            return; /* no vector registers to save (-mgeneral-regs-only, -mno-sse): as clang */
        x64_record_emit_three_registers(e, X64_OP_TEST, 1, X64_REGISTER_NONE,
                                        RAX, X64_REGISTER_NONE);
        j = x64_record_emit(e, X64_OP_JCC);
        j->condition = X64_CONDITION_E;
        j->label = skip;
        for (int k = fp; k < 8; k++) {
            codegen_lvalue d = x64_fr(X->variadic_save_slot + 48 + 16 * k);

            x64_record_emit_memory(e, X64_OP_ST, 16, XMM0 + k, &d, false);
        }
        x64_label(e, skip);
    }
}

/* a record result: its first words (from the object at raddr) in rax, rdx, or
   copied to the caller's object (the hidden pointer, also the result) */
VPRIV void x64_retrec(codegen_context *e, int raddr, const walk_argument *r,
                      uint32_t lbl)
{
    if (e->x64_context->msfn && r->is_sse_up && !r->is_in_memory &&
        r->size < 16) {
        x64w_xmm_part(
            e, X64_OP_LD, raddr,
            static_cast<int>(
                r->size)); /* (Microsoft: a short vector, not over-read) */
    } else if (r->is_x87) {
        codegen_lvalue s = {.kind = CODEGEN_LVALUE_REGISTER,
                            .register_number = static_cast<uint8_t>(raddr)};

        if (r->size == 32) {
            codegen_lvalue im = s;

            im.offset = 16;
            x64_x87ld(
                e, &im); /* _Complex long double: the imaginary part to st(1) */
        }
        x64_x87ld(e, &s); /* long double: in st(0) */
    } else if (r->is_in_memory && r->is_sse_up) {
        int bytes = x64_abi_split_bytes(r);

        for (int w = 0; w < static_cast<int>(r->size) / bytes; w++) {
            codegen_lvalue s = {.kind = CODEGEN_LVALUE_REGISTER,
                                .register_number = static_cast<uint8_t>(raddr),
                                .offset = bytes * w};

            x64_record_emit_memory(e, X64_OP_LD, bytes, XMM0 + w, &s, false);
        }
    } else if (r->is_in_memory) {
        codegen_lvalue s = x64_fr(e->x64_context->result_pointer_slot);
        int rd = x64_treg(e);

        x64_record_emit_memory(e, X64_OP_LD, 8, rd, &s, false);
        x64_copy(e, rd, raddr, r->size);
        x64_mov(e, RAX, rd);
        x64_tfree(e, rd);
    } else if (r->eightbyte_count) {
        /* the words by class: rax, rdx / xmm0, xmm1; a word for rax read last when raddr is rax */
        int ng = 0, nf = 0, dst[2];

        for (int w = 0; w < r->eightbyte_count; w++) {
            if (r->classes[w] == WALK_ARGUMENT_SSE) {
                dst[w] = XMM0 + nf++;
            } else if (ng++) {
                dst[w] = RDX;
            } else {
                dst[w] = RAX;
            }
        }
        for (int pass = 0; pass < 2; pass++)
            for (int w = 0; w < r->eightbyte_count; w++)
                if ((dst[w] == raddr) == (pass == 1)) {
                    codegen_lvalue s = {.kind = CODEGEN_LVALUE_REGISTER,
                                        .register_number =
                                            static_cast<uint8_t>(raddr),
                                        .offset = 8 * w};

                    x64_record_emit_memory(e, X64_OP_LD,
                                           x64_abi_register_bytes(r), dst[w],
                                           &s, false);
                }
    }
    x64_tfree(e, raddr);
    x64_jump(e, lbl);
}

/* ---------------- varargs ---------------- */

/* va_list at rap: gp_offset, fp_offset, overflow_arg_area, reg_save_area */
VPRIV void x64_va_start(codegen_context *e, int rap)
{
    x64_lowering_context *X = e->x64_context;
    codegen_lvalue gpo = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(rap),
                          .offset = 0},
                   fpo = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(rap),
                          .offset = 4};
    codegen_lvalue ov = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(rap),
                         .offset = 8},
                   rs = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(rap),
                         .offset = 16};
    codegen_lvalue sa = x64_fr(X->variadic_save_slot),
                   oa = x64_fr(16 + X->stack_argument_bytes);

    if (!X->variadic_save_slot)
        codegen_fatal_report(e, e->current_location,
                             "va_start in a function that is not variadic");
    if (e->msabi) {
        x64w_va_start(e, rap);
        return;
    }
    x64_record_emit_move_immediate(e, R11, 8 * X->general_register_arguments);
    x64_record_emit_memory(e, X64_OP_ST, 4, R11, &gpo, false);
    x64_record_emit_move_immediate(e, R11,
                                   48 + 16 * X->float_register_arguments);
    x64_record_emit_memory(e, X64_OP_ST, 4, R11, &fpo, false);
    x64_record_emit_memory(e, X64_OP_LEA, 8, R11, &oa, false);
    x64_record_emit_memory(e, X64_OP_ST, 8, R11, &ov, false);
    x64_record_emit_memory(e, X64_OP_LEA, 8, R11, &sa, false);
    x64_record_emit_memory(e, X64_OP_ST, 8, R11, &rs, false);
}

/* the address of the next argument of type t, in a temporary (System V 3.5.7):
   from the register save area while its registers last (the words gathered
   into a slot, general and vector ones apart there), else the overflow area */
VPRIV int x64_va_arg(codegen_context *e, int rap, cc::ast_qualified_type t)
{
    walk_argument a;
    codegen_lvalue gpo = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(rap),
                          .offset = 0},
                   fpo = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(rap),
                          .offset = 4};
    codegen_lvalue ov = {.kind = CODEGEN_LVALUE_REGISTER,
                         .register_number = static_cast<uint8_t>(rap),
                         .offset = 8},
                   rsa = {.kind = CODEGEN_LVALUE_REGISTER,
                          .register_number = static_cast<uint8_t>(rap),
                          .offset = 16};
    int ra, ng, nf;
    uint32_t lstk, ldone;

    if (e->msabi)
        return x64w_va_arg(e, rap, t);
    ra = x64_treg(e), lstk = walk_label_new(e), ldone = walk_label_new(e);
    x64_classify(e, t, &a, true);
    if (a.bool_lane_count)
        codegen_fatal_report(e, e->current_location,
                             "x86-64: variadic transport of 65..128-lane "
                             "packed boolean vectors is not supported");
    ng = x64_abi_registers_need(&a, WALK_ARGUMENT_INTEGER),
    nf = x64_abi_registers_need(&a, WALK_ARGUMENT_SSE);
    if (!a.is_in_memory && a.eightbyte_count) {
        int rg = x64_treg(e), rf = x64_treg(e), rs = x64_treg(e);
        codegen_lvalue tmp = x64_fr(walk_slot_temporary(e, 16, 16));
        record *j;

        x64_record_emit_memory(e, X64_OP_LD, 4, rg, &gpo, false);
        x64_record_emit_memory(e, X64_OP_LD, 4, rf, &fpo, false);
        if (ng) {
            x64_record_emit_three_registers(
                e, X64_OP_CMPI, 4, X64_REGISTER_NONE, rg, X64_REGISTER_NONE)
                ->immediate = 48 - 8 * ng;
            j = x64_record_emit(e, X64_OP_JCC);
            j->condition = X64_CONDITION_A;
            j->label = lstk;
        }
        if (nf) {
            x64_record_emit_three_registers(
                e, X64_OP_CMPI, 4, X64_REGISTER_NONE, rf, X64_REGISTER_NONE)
                ->immediate = 176 - 16 * nf;
            j = x64_record_emit(e, X64_OP_JCC);
            j->condition = X64_CONDITION_A;
            j->label = lstk;
        }
        x64_record_emit_memory(e, X64_OP_LEA, 8, ra, &tmp, false);
        x64_record_emit_memory(e, X64_OP_LD, 8, rs, &rsa, false);
        for (int w = 0; w < a.eightbyte_count; w++) {
            int ro;
            if (a.classes[w] == WALK_ARGUMENT_SSE) {
                ro = rf;
            } else {
                ro = rg;
            }
            codegen_lvalue src = {.kind = CODEGEN_LVALUE_REGISTER,
                                  .register_number = R11},
                           dst = {.kind = CODEGEN_LVALUE_REGISTER,
                                  .register_number = static_cast<uint8_t>(ra),
                                  .offset = 8 * w};

            x64_mov(e, R11, rs);
            x64_record_emit_three_registers(e, X64_OP_ADD, 8, R11, R11, ro);
            x64_record_emit_memory(e, X64_OP_LD, 8, R11, &src, false);
            x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
            if (a.is_sse_up) { /* a 16-byte vector: the whole register's save slot */
                x64_mov(e, R11, rs);
                x64_record_emit_three_registers(e, X64_OP_ADD, 8, R11, R11, ro);
                src.offset = 8, dst.offset += 8;
                x64_record_emit_memory(e, X64_OP_LD, 8, R11, &src, false);
                x64_record_emit_memory(e, X64_OP_ST, 8, R11, &dst, false);
            }
            if (a.classes[w] == WALK_ARGUMENT_SSE) {
                x64_record_emit_three_registers(e, X64_OP_ADDI, 4, ro, ro,
                                                X64_REGISTER_NONE)
                    ->immediate = 16;
            } else {
                x64_record_emit_three_registers(e, X64_OP_ADDI, 4, ro, ro,
                                                X64_REGISTER_NONE)
                    ->immediate = 8;
            }
        }
        x64_record_emit_memory(e, X64_OP_ST, 4, rg, &gpo, false);
        x64_record_emit_memory(e, X64_OP_ST, 4, rf, &fpo, false);
        x64_tfree(e, rg);
        x64_tfree(e, rf);
        x64_tfree(e, rs);
        x64_jump(e, ldone);
    }
    x64_label(e, lstk);
    x64_record_emit_memory(e, X64_OP_LD, 8, ra, &ov, false);
    /* An empty aggregate consumes no argument area, including alignment
	   padding. Keep the overflow cursor unchanged for the following value. */
    if (a.size && a.align > 8) {
        x64_record_emit_three_registers(e, X64_OP_ADDI, 8, ra, ra,
                                        X64_REGISTER_NONE)
            ->immediate = static_cast<int64_t>(a.align) - 1;
        x64_record_emit_three_registers(e, X64_OP_ANDI, 8, ra, ra,
                                        X64_REGISTER_NONE)
            ->immediate = -static_cast<int64_t>(a.align);
    }
    {
        codegen_lvalue nx = {.kind = CODEGEN_LVALUE_REGISTER,
                             .register_number = static_cast<uint8_t>(ra),
                             .offset = static_cast<int64_t>(
                                 (a.size + 7) & ~static_cast<uint64_t>(7))};

        x64_record_emit_memory(e, X64_OP_LEA, 8, R11, &nx, false);
        x64_record_emit_memory(e, X64_OP_ST, 8, R11, &ov, false);
    }
    x64_label(e, ldone);
    return ra;
}

VPRIV void x64_ret(codegen_context *e, codegen_value *v,
                   cc::ast_qualified_type t, uint32_t lbl)
{
    cc::Context *c = e->compile_context;
    int size = walk_type_size(c, t);
    bool sgn = walk_type_is_signed(c, t);

    if (v && codegen_type_is_float(c, t)) {
        x64_mov(e, XMM0, v->register_number);
        x64_tfree(e, v->register_number);
        v = nullptr;
    }
    if (v) {
        int r = x64_toreg(e, v);

        x64_ext(e, r, size, sgn);
        x64_mov(e, RAX, r);
        x64_tfree(e, r);
    }
    x64_jump(e, lbl);
}
