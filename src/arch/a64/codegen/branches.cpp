/* vcc arm64 code generator: labels and branches */
#include "common/attributes.h"
#include "../../../codegen/codegen-internal.h"
namespace codegen
{

VPRIV uint32_t a64_label_new(CodegenContext *e)
{
    if (e->label_count == e->label_capacity) {
        codegen_fatal_report(e, 0, "function too large (more than %u labels)",
                             e->label_capacity);
    }
    e->label_reference_counts[e->label_count] = 0;
    e->label_states[e->label_count] = CodegenLabelStateOpen;
    return e->label_count++;
}

static VNORETURN void a64_label_back_edge_fail(CodegenContext *e, uint32_t l)
{
    codegen_fatal_report(
        e, e->current_location,
        "internal: jump back to label %u, dropped as unreachable", l);
}

/* a reachable edge to l (call before counting it in lrefc) */
VPRIV void a64_label_edge_add(CodegenContext *e, uint32_t l)
{
    if (e->label_states[l] == CodegenLabelStateDropped && !e->dry_run_depth)
        a64_label_back_edge_fail(e, l);
}

/* a label that is reachable from elsewhere whatever the counts say */
VPRIV void a64_label_define_forced(CodegenContext *e, uint32_t l)
{
    e->is_reachable = true;
    if (!e->dry_run_depth)
        e->label_states[l] = CodegenLabelStatePlaced;
    a64_record_emit(e, A64OpLabel)->label = l;
}

VPRIV void a64_jump_emit(CodegenContext *e, uint32_t l)
{
    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    a64_record_emit(e, A64OpB)->label = l;
    e->label_reference_counts[l]++;
    e->is_reachable = false;
}

VPRIV void a64_branch_condition_emit(CodegenContext *e, int cond, uint32_t l)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    i = a64_record_emit(e, A64OpBc);
    i->condition = static_cast<uint8_t>(cond);
    i->label = l;
    e->label_reference_counts[l]++;
}

VPRIV void a64_branch_compare_zero_emit(CodegenContext *e, bool nz, int x,
                                        int r, uint32_t l)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    int selected = 0;
    if (nz) {
        selected = A64OpCbnz;
    } else {
        selected = A64OpCbz;
    }
    i = a64_record_emit(e, selected);
    i->size = static_cast<uint8_t>(x), i->rd = static_cast<uint8_t>(r);
    i->label = l;
    e->label_reference_counts[l]++;
}

/* tbz, tbnz: bit of register r (a64_function_finish relaxes one whose label may be beyond 32 KB) */
VPRIV void a64_branch_test_bit_emit(CodegenContext *e, bool nz, int r, int bit,
                                    uint32_t l)
{
    A64Record *i = nullptr;

    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    int selected = 0;
    if (nz) {
        selected = A64OpTbnz;
    } else {
        selected = A64OpTbz;
    }
    i = a64_record_emit(e, selected);
    i->size = bit >= 32, i->rd = static_cast<uint8_t>(r),
    i->shift = static_cast<uint8_t>(bit);
    i->label = l;
    e->label_reference_counts[l]++;
}
} // namespace codegen
