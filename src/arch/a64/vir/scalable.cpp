/* arm64 lowering of VIR: the SVE procedure call standard (AAPCS64 6.1.3).  A
   vector or predicate is an object in memory to VIR (vir::GROUP_SCALABLE), in
   z or p registers only across a call. */
module;

#include <algorithm>
#include <array>
#include <stdint.h>
#include <string.h>
#include "port/stack-guard.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

namespace
{
/* z8-z23 and p4-p15 in the area they are kept in: at the largest vector
   length, the predicates, an eighth as long, below the vectors */
constexpr int FIRST_SAVED_VECTOR = 8, SAVED_VECTORS = 16;
constexpr int FIRST_SAVED_PREDICATE = 4, SAVED_PREDICATES = 12;
constexpr int PREDICATE_VECTORS = 2; /* (whole vectors the predicates take) */
constexpr uint64_t SAVE_BYTES =
    uint64_t{SAVED_VECTORS + PREDICATE_VECTORS} * vir::SCALABLE_VECTOR_BYTES;
constexpr uint64_t KEPT_VECTORS = 0xffff00;

/* an asm's clobber is one of p4-p15 */
bool clobbers_kept_predicate(const char *name)
{
    if (name[0] != 'p' || name[1] < '0' || name[1] > '9')
        return false;
    return name[2] || name[1] >= '0' + FIRST_SAVED_PREDICATE;
}
} // namespace

/* ldr or str of z or p register `number` at base + multiple registers of its
   kind */
void a64_vir_scalable_access(CodegenContext *e, bool load, A64VirScalable kind,
                             int number, int base, int multiple)
{
    uint32_t op = 0xe5800000u;
    if (load)
        op = 0x85800000u;
    if (kind == A64VirScalable::Vector)
        op |= 0x4000u;
    const auto offset = static_cast<uint32_t>(multiple);
    a64_record_emit_word(e, op | (offset >> 3 & 0x3f) << 16 |
                                (offset & 7) << 10 |
                                static_cast<uint32_t>(base) << 5 |
                                static_cast<uint32_t>(number));
}

/* a function with an SVE argument or result is of the variant that keeps
   z8-z23 and p4-p15 */
bool a64_vir_signature_is_scalable(const uint32_t *w)
{
    for (uint32_t g = 0; g <= vir::signature_group_count(w[0]); g++) {
        const uint32_t word = w[1 + 2 * g];
        if (vir::group_kind(word) != vir::VirGroupReg &&
            (vir::group_flags(word) & vir::GROUP_SCALABLE))
            return true;
    }
    return false;
}

/* whether f, of that variant, has code that does not keep those registers: a
   call of an ordinary function, or an asm that clobbers one of them */
bool a64_vir_scalable_must_save(const cc::Unit *c, const vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];
        if ((in->op == vir::Op::Call || in->op == vir::Op::Invoke) &&
            !a64_vir_signature_is_scalable(&f->extra[in->b]))
            return true;
        if ((in->op == vir::Op::Memcpy || in->op == vir::Op::Memset) &&
            a64_vir_insn_is_big_memory(f, in))
            return true;
        if (in->op != vir::Op::Asm && in->op != vir::Op::Asmgoto)
            continue;
        const uint32_t at =
            in->b + 2 + f->extra[in->b] + 2 * f->extra[in->b + 1];
        if (f->extra[at + 1] & KEPT_VECTORS)
            return true;
        /* (no value of VIR's is in a p register: only the text says) */
        const cc::AstAsmStatement *a = &c->asms[in->a];
        for (const uint32_t clobber : a->clobbers_range())
            if (clobbers_kept_predicate(c->strs[clobber - 1].s))
                return true;
    }
    return false;
}

/* at the entry: the incoming z and p registers into the frame, where `param`
   finds them, and a place for the result */
void a64_vir_scalable_parameters_store(A64VirContext *context)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    const uint32_t *w = &f->extra[f->signature];
    const uint32_t words = a64::vir_signature_word_count(w);
    auto *a = VALLOCA(A64VirArgument, words + 1);
    int32_t stack = 0;

    a64_vir_arguments_assign(f->target, w, common::vspan(a, words), &stack);
    context->scalable_offsets.assign(words, 0);
    for (uint32_t k = 0; k < words; k++) {
        if (a[k].scalable == A64VirScalable::None)
            continue;
        uint64_t bytes = vir::SCALABLE_VECTOR_BYTES;
        if (a[k].scalable == A64VirScalable::Predicate)
            bytes = vir::SCALABLE_PREDICATE_BYTES;
        const int64_t at = a64_frame_slot_allocate(e, bytes, 16);
        context->scalable_offsets[k] = at;
        if (a[k].is_scalable_result)
            continue;
        a64_record_emit_immediate(e, A64OpAddi, 1, RX16, A64RegisterFrame, at);
        a64_vir_scalable_access(e, false, a[k].scalable, a[k].scalable_number,
                                RX16);
    }
    if (context->saves_scalable)
        context->scalable_save_offset =
            a64_frame_slot_allocate(e, SAVE_BYTES, 16);
}

void a64_vir_scalable_callee_saved(A64VirContext *context, bool restore, int t)
{
    if (!context->saves_scalable)
        return;
    CodegenContext *e = context->context;
    a64_record_emit_immediate(e, A64OpAddi, 1, t, A64RegisterFrame,
                              context->scalable_save_offset);
    for (int k = 0; k < SAVED_PREDICATES; k++)
        a64_vir_scalable_access(e, restore, A64VirScalable::Predicate,
                                FIRST_SAVED_PREDICATE + k, t, k);
    for (int k = 0; k < SAVED_VECTORS; k++)
        a64_vir_scalable_access(e, restore, A64VirScalable::Vector,
                                FIRST_SAVED_VECTOR + k, t,
                                PREDICATE_VECTORS + k);
}

/* at a return: the result into z0 or p0 */
void a64_vir_scalable_result_load(A64VirContext *context)
{
    const vir::Function *f = context->function;
    const uint32_t *w = &f->extra[f->signature];
    if (vir::group_kind(w[1]) != vir::VirGroupSret ||
        !(vir::group_flags(w[1]) & vir::GROUP_SCALABLE))
        return;
    A64VirArgument result{};
    int32_t stack = 0;
    a64_vir_arguments_assign(f->target, w, common::vspan(&result, 1), &stack);
    a64_record_emit_immediate(context->context, A64OpAddi, 1, RX16,
                              A64RegisterFrame, context->scalable_offsets[0]);
    a64_vir_scalable_access(context->context, true, result.scalable, 0, RX16);
}
} // namespace codegen

} // extern "C++"
