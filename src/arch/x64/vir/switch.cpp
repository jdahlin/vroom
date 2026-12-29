/* x86-64 lowering of VIR: the switch instruction (dense table and range chain). */
module;

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>

module codegen;

import :internal;
import :x64_lowering;

extern "C++" {

namespace codegen
{

/* Switch edges retain their allocator edits in separate stubs. Dense tables use
 * signed offsets from a RIP-relative base, so the dispatch stays position independent. */
void x64_vir_constant_compare_emit(X64VirContext *context, int reg, int size,
                                   uint64_t value)
{
    int64_t k = 0;
    if (size == 4) {
        k = static_cast<int64_t>(static_cast<int32_t>(value));
    } else {
        k = static_cast<int64_t>(value);
    }
    if (k == static_cast<int32_t>(k))
        x64_record_emit_three_registers(context->context, X64OpCmpi, size,
                                        X64RegisterNone, reg, X64RegisterNone)
            ->immediate = k;
    else {
        x64_record_emit_move_immediate(context->context, R11, k);
        x64_record_emit_three_registers(context->context, X64OpCmp, size,
                                        X64RegisterNone, reg, R11);
    }
}

void x64_vir_switch_lower(X64VirContext *context, uint32_t block,
                          const vir::Insn *in, int selector)
{
    CodegenContext *e = context->context;
    vir::Function *f = context->function;
    const bool wide = vir::switch_is_wide(f->insns[in->a].type);
    uint32_t size = wide ? 8 : 4, n = vir::switch_count(f, in);
    auto *labels = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(n) + 1) * sizeof(uint32_t)));
    if (!labels)
        common::out_of_memory();
    for (uint32_t k = 0; k <= n; k++)
        labels[k] = x64_vir_edge_target(
            context, block, k,
            k ? vir::switch_case_get(f, in, k - 1).block : in->b);
    uint64_t lo = 0, span = 0;
    uint32_t first = 0;
    if (vir::switch_is_dense(f, in, &lo, &span, &first)) {
        uint32_t table = virbuild_walk_label_new(e);
        if (selector != R10 || (size == 4 && !x64_last_u32(e, R10)))
            x64_record_emit_three_registers(e, X64OpMov, static_cast<int>(size),
                                            R10, selector, X64RegisterNone);
        if (lo) {
            int64_t selected = 0;
            if (size == 4) {
                selected = static_cast<int64_t>(static_cast<int32_t>(lo));
            } else {
                selected = static_cast<int64_t>(lo);
            }
            x64_record_emit_move_immediate(e, R11, selected);
            x64_record_emit_three_registers(e, X64OpSub, static_cast<int>(size),
                                            R10, R10, R11);
        }
        x64_vir_constant_compare_emit(context, R10, static_cast<int>(size),
                                      span);
        Record *r = x64_record_emit(e, X64OpJcc);
        r->condition = X64ConditionA;
        r->label = labels[0];
        x64_record_emit_three_registers(e, X64OpLeal, 8, R11, X64RegisterNone,
                                        X64RegisterNone)
            ->label = table;
        r = x64_record_emit_three_registers(e, X64OpLdx, 4, R10, R11,
                                            X64RegisterNone);
        r->registers[3] = R10;
        r->shift = 2;
        r->condition = 1;
        x64_record_emit_three_registers(e, X64OpAdd, 8, R10, R10, R11);
        x64_record_emit_three_registers(e, X64OpJmpr, 8, X64RegisterNone, R10,
                                        X64RegisterNone);
        x64_label(e, table);
        uint32_t cursor = 0;
        for (uint64_t offset = 0; offset <= span; offset++) {
            int32_t k =
                vir::switch_table_case(f, in, first, lo, offset, &cursor);
            r = x64_record_emit(e, X64OpJte);
            r->label = labels[k + 1];
            r->reference = table;
        }
    } else {
        for (uint32_t k = 0; k < n; k++) {
            vir::SwitchCase c = vir::switch_case_get(f, in, k);
            uint64_t a = c.lo, h = c.hi;
            int reg = selector;
            if (a != h) {
                int64_t selected_2 = 0;
                if (size == 4) {
                    selected_2 = static_cast<int64_t>(static_cast<int32_t>(a));
                } else {
                    selected_2 = static_cast<int64_t>(a);
                }
                x64_record_emit_move_immediate(e, R11, selected_2);
                x64_record_emit_three_registers(
                    e, X64OpSub, static_cast<int>(size), R10, selector, R11);
                reg = R10;
            }
            uint64_t value = 0;
            if (a == h) {
                value = a;
            } else {
                value = h - a;
            }
            x64_vir_constant_compare_emit(context, reg, static_cast<int>(size),
                                          value);
            Record *r = x64_record_emit(e, X64OpJcc);
            if (a == h) {
                r->condition = X64ConditionE;
            } else {
                r->condition = X64ConditionBe;
            }
            r->label = labels[k + 1];
        }
        x64_jump(e, labels[0]);
    }
    free(labels);
}
} // namespace codegen

} // extern "C++"
