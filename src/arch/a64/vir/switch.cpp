/* arm64 lowering of VIR: the switch instruction. */

#include "common/literal.h"
#include "lowering-internal.h"
namespace codegen
{

VPRIV void a64_vir_switch_lower(A64VirContext *context, uint32_t b,
                                const vir::Insn *in)
{
    CodegenContext *e = context->context;
    const vir::Function *f = context->function;
    int x = a64_vir_value_is_64_bit(f, in->a),
        r = a64_vir_operand_general_register(context, 0, RX16);
    uint32_t n = vir::switch_count(f, in);
    uint32_t dl = a64_vir_successor_label(context, b, 0, in->b);
    uint64_t span = 0, lo = 0;

    uint32_t first = 0;
    if (vir::switch_is_dense(f, in, &lo, &span, &first) &&
        !e->unit->cleanups_disabled) {
        uint32_t tab = a64_label_new(e), off = e->jump_table_label_count;
        int ix = r;

        /* the index: the selector itself from 0 (a word through uxtw), else x17; never x16,
		 * which a64_jump_tables_expand' adr writes first, nor zr */
        if (lo)
            a64_record_emit_immediate(e, A64OpSubi, x, ix = RX17, r,
                                      static_cast<int64_t>(lo));
        else if (r == RX16 || r >= 31)
            a64_record_emit_three_registers(e, A64OpMov, x, ix = RX17, r, 0);
        a64_record_emit_immediate(e, A64OpSubsi, x, Zr, ix,
                                  static_cast<int64_t>(span));
        a64_branch_condition_emit(e, A64ConditionHi, dl);
        e->jump_table_labels = static_cast<uint32_t *>(common::vector_reserve(
            e->jump_table_labels, &e->jump_table_label_capacity,
            static_cast<size_t>(e->jump_table_label_count) + span + 1,
            sizeof *e->jump_table_labels));
        e->jump_tables = static_cast<CodegenJumpTable *>(
            common::vector_reserve(e->jump_tables, &e->jump_table_capacity,
                                   static_cast<size_t>(e->jump_table_count) + 1,
                                   sizeof *e->jump_tables));
        uint32_t cursor = 0, l = 0;
        int32_t labelled = -1;

        /* (span + 1 entries counted, not v <= lo + span: a table ending at the top of the
           type wraps v to 0, switch_values' UINT64_MAX case) */
        for (uint64_t entry = 0; entry <= span; entry++) {
            int32_t k =
                vir::switch_table_case(f, in, first, lo, entry, &cursor);
            uint32_t t = dl;

            if (k >= 0) {
                if (k != labelled) {
                    l = a64_vir_successor_label(
                        context, b, 1 + static_cast<uint32_t>(k),
                        vir::switch_case_get(f, in, static_cast<uint32_t>(k))
                            .block);
                    labelled = k;
                }
                t = l;
            }
            e->jump_table_labels[e->jump_table_label_count++] = t;
            if (!(e->label_reference_counts[t] & CODEGEN_LABEL_EXTERNAL)) {
                e->label_reference_counts[t]++;
                e->label_reference_counts[t] |= CODEGEN_LABEL_EXTERNAL;
            }
        }
        e->jump_tables[e->jump_table_count++] =
            VCC_LITERAL(struct CodegenJumpTable, tab, off, (uint32_t)span + 1);
        A64Record *i = a64_record_emit(e, A64OpJt);
        i->rd = static_cast<uint8_t>(ix);
        if (ix != RX17 && !x) {
            i->condition = 2;
        } else {
            i->condition = 0;
        }
        i->label = tab;
        e->is_reachable = false;
        return;
    }
    for (uint32_t k = 0; k < n; k++) {
        vir::SwitchCase c = vir::switch_case_get(f, in, k);
        uint64_t a = c.lo, h = c.hi;
        uint32_t t = a64_vir_successor_label(context, b, 1 + k, c.block);

        if (a == h) {
            int64_t selected = 0;
            if (x) {
                selected = static_cast<int64_t>(a);
            } else {
                selected = static_cast<int64_t>(static_cast<int32_t>(a));
            }
            a64_record_emit_immediate(e, A64OpSubsi, x, Zr, r, selected);
            a64_branch_condition_emit(e, A64ConditionEq, t);
        } else {
            if (r == RX17)
                a64_vir_fail(context, VIRBUILD_FAILURE(switch_lowering));
            a64_record_emit_immediate(e, A64OpSubi, x, RX17, r,
                                      static_cast<int64_t>(a));
            /* (unsigned: a span of 2^63 or more is no immediate; one of
               12 bits, or of 12 shifted by 12, is) */
            uint64_t width = h - a;
            bool immediate =
                width <= 4095 || ((width & 0xfff) == 0 && width < (1u << 24));
            if (immediate) {
                a64_record_emit_immediate(e, A64OpSubsi, x, Zr, RX17,
                                          static_cast<int64_t>(width));
            } else {
                /* (a constant add/sub cannot encode is built in x17 by the
                   printer, which holds the difference: x16 takes it) */
                if (r == RX16)
                    a64_vir_fail(context, VIRBUILD_FAILURE(switch_lowering));
                a64_record_emit_move_immediate(e, x, RX16,
                                               static_cast<int64_t>(width));
                a64_record_emit_three_registers(e, A64OpSubs, x, Zr, RX17,
                                                RX16);
            }
            a64_branch_condition_emit(e, A64ConditionLs, t);
        }
    }
    a64_jump_emit(e, dl);
}
} // namespace codegen
