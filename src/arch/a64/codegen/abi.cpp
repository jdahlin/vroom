/* vcc code generator: AAPCS64 classification, spilling around calls */
#include "../../../codegen/codegen-internal.h"
#include "common/span.h"

/* ---------------- AAPCS64 (floating point and HFAs in v0-v7) ---------------- */

/*
 * A homogeneous floating-point or short-vector aggregate (HFA/HVA): a
 * record (nested records and arrays included) whose leaves are 1-4 of
 * the same floating type, or 1-4 short vectors (8 or 16 bytes) of the same
 * size, with no padding; a short vector alone counts as one.  Returns the
 * member size (4, 8 or 16) and sets *n, or 0.  In *base a vector size
 * carries A64_ABI_HFA_VECTOR, so floats and vectors never mix.
 */
enum { A64_ABI_HFA_VECTOR = 0x100 };

/* a C++ empty class: it overlaps ([[no_unique_address]]) or pads, and is no
   member of a homogeneous aggregate (clang) */
static bool a64_abi_no_data(cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *y = T(c, t);

    return y->kind == cc::AST_TYPE_STRUCT &&
           (c->tags[y->aux].flags & cc::AST_RECORD_FLAG_NO_DATA);
}

static int a64_abi_hfa_scan(cc::Context *c, cc::ast_qualified_type t, int *base,
                            uint64_t *n)
{
    const cc::ctype *y = T(c, t);

    if (y->kind == cc::AST_TYPE_VECTOR) {
        int b = static_cast<int>(y->size) | A64_ABI_HFA_VECTOR;

        if ((y->size != 8 && y->size != 16) || (*base && *base != b))
            return 0;
        *base = b;
        *n = 1;
        return 1;
    }
    if (y->kind == cc::AST_TYPE_BFLOAT16 || y->kind == cc::AST_TYPE_FLOAT16 ||
        y->kind == cc::AST_TYPE_FLOAT || y->kind == cc::AST_TYPE_DOUBLE ||
        y->kind ==
            cc::AST_TYPE_LONG_DOUBLE) { /* Apple: long double is 8 bytes */
        int b = static_cast<int>(y->size);

        if (*base && *base != b)
            return 0;
        *base = b;
        *n = 1;
        return 1;
    }
    if (y->kind == cc::AST_TYPE_ARRAY) {
        uint64_t m;

        if (y->flags & (cc::AST_TYPE_FLAG_VLA | cc::AST_TYPE_FLAG_INCOMPLETE) ||
            !a64_abi_hfa_scan(c, y->base, base, &m))
            return 0;
        *n = m * y->n;
        return y->n > 0;
    }
    if (y->kind == cc::AST_TYPE_STRUCT || y->kind == cc::AST_TYPE_UNION) {
        const cc::tag *g = &c->tags[y->aux];
        uint64_t tot = 0;

        for (const auto &entry : g->fields_range()) {
            uint64_t m;

            /* Empty fields and zero-width bit-fields contribute no
			   homogeneous members. Any padding they introduce is rejected
			   by the size check below. */
            if ((entry.bitfield && !entry.width) ||
                (!entry.bitfield && codegen_type_size(c, entry.ty) == 0) ||
                (!entry.bitfield && a64_abi_no_data(c, entry.ty)))
                continue;
            if (entry.bitfield || !a64_abi_hfa_scan(c, entry.ty, base, &m))
                return 0;
            if (y->kind == cc::AST_TYPE_UNION) {
                if (m > tot) {
                    tot = m;
                }
            } else
                tot += m;
        }
        *n = tot;
        return tot > 0 && *base &&
               tot * static_cast<uint64_t>(*base & ~A64_ABI_HFA_VECTOR) ==
                   g->size;
    }
    return 0;
}

VPRIV int a64_abi_hfa_classify(cc::Context *c, cc::ast_qualified_type t, int *n)
{
    int base = 0;
    uint64_t m = 0;

    if (codegen_type_is_bool_vector(c, t) &&
        (T(c, t)->n == 64 || T(c, t)->n == 128))
        return 0;
    if (!codegen_type_is_record_like(c, t) ||
        !a64_abi_hfa_scan(c, t, &base, &m) || m > 4)
        return 0;
    *n = static_cast<int>(m);
    return base & ~A64_ABI_HFA_VECTOR;
}

/* a homogeneous aggregate of float or double members (no vectors, no
   half or quad precision): the member size (4 or 8), else 0 */
namespace codegen
{
VPRIV int a64_abi_hfa_float_classify(cc::Context *c, cc::ast_qualified_type t,
                                     int *n)
{
    int base = 0;
    uint64_t m = 0;

    if (!codegen_type_is_record_like(c, t) ||
        !a64_abi_hfa_scan(c, t, &base, &m) || m > 4 || (base != 4 && base != 8))
        return 0;
    *n = static_cast<int>(m);
    return base;
}
} // namespace codegen

/* the alignment AAPCS64 passes t by: clang's unadjusted alignment (a
 * record's fields without its own aligned(), a scalar's without a typedef's);
 * Apple's ABI takes the type's alignment */
VPRIV uint32_t a64_abi_type_alignment(cc::Context *c, cc::ast_qualified_type t)
{
    const cc::ctype *ct = T(c, t);

    if (CODEGEN_IS_DARWIN(c))
        return codegen_type_alignment(c, t);
    if (codegen_type_is_record(c, t))
        return c->tags[ct->aux].ualign;
    return c->ty[ct->canon].align;
}

VPRIV void a64_abi_temporaries_spill(codegen_context *e, a64_abi_spill *s)
{
    s->mask = 0;
    for (int i = 0; i < CODEGEN_TEMPORARY_COUNT; i++)
        if ((e->temporaries_in_use & (1u << i)) &&
            codegen_temporary_registers[i] < 19) {
            s->slots[i] = a64_frame_slot_allocate(e, 8, 8);
            a64_record_emit_memory(e, A64_OP_ST, 3, 0,
                                   codegen_temporary_registers[i],
                                   A64_REGISTER_FRAME, s->slots[i]);
            if (e->is_reachable)
                e->records[e->record_count - 1].shift = A64_SPILL_RECORD;
            s->mask |= 1u << i;
        }
}

VPRIV void a64_abi_temporaries_restore(codegen_context *e,
                                       const a64_abi_spill *s)
{
    for (int i = 0; i < CODEGEN_TEMPORARY_COUNT; i++)
        if (s->mask & (1u << i)) {
            a64_record_emit_memory(e, A64_OP_LD, 3, 0,
                                   codegen_temporary_registers[i],
                                   A64_REGISTER_FRAME, s->slots[i]);
            if (e->is_reachable)
                e->records[e->record_count - 1].shift = A64_SPILL_RECORD;
        }
}

/* memcpy(a0, a1, n) / memset(a0, 0, n) with a0/a1 in temporaries */
VPRIV void a64_call_memory_function_emit(codegen_context *e, int fn, int a0,
                                         int a1, int a2, int64_t n)
{
    a64_abi_spill sp;
    a64_record *i;

    (void)a2;
    if (!e->is_reachable)
        return;
    e->has_calls = true;
    a64_abi_temporaries_spill(e, &sp);
    a64_record_emit_move(e, 1, 0, a0);
    if (a1 == -2)
        a64_record_emit_move_immediate(e, 0, 1, 0);
    else
        a64_record_emit_move(e, 1, 1, a1);
    a64_record_emit_move_immediate(e, 1, 2, n);
    i = a64_record_emit(e, A64_OP_BL);
    i->reference = CODEGEN_FIXED_REFERENCE(fn);
    a64_abi_temporaries_restore(e, &sp);
}
