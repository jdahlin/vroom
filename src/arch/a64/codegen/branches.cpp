/* vcc arm64 code generator: labels and branches, with the known-value edges they carry */
#include <bit>
#include "../../../codegen/codegen-internal.h"

VPRIV uint32_t a64_label_new(CodegenContext *e)
{
    if (e->label_count == e->label_capacity) {
        codegen_fatal_report(e, 0, "function too large (more than %u labels)",
                             e->label_capacity);
    }
    e->label_reference_counts[e->label_count] = 0;
    e->label_known_values_index[e->label_count] = 0;
    return e->label_count++;
}

static __attribute__((noreturn)) void
a64_label_back_edge_fail(CodegenContext *e, uint32_t l)
{
    const char *selected;
    if (e->label_known_values_index[l] == CodegenKnownLabelDropped) {
        selected = "dropped as unreachable";
    } else {
        selected = "placed with known values";
    }
    codegen_fatal_report(e, e->current_location,
                         "internal: jump back to label %u, %s", l, selected);
}

/* a reachable edge to l (call before counting it in lrefc) */
VPRIV void a64_label_edge_add(CodegenContext *e, uint32_t l)
{
    CodegenKnownValues *st;

    if (e->label_known_values_index[l] >= CodegenKnownLabelPlaced) {
        if (e->label_known_values_index[l] != CodegenKnownLabelPlaced &&
            !e->dry_run_depth)
            a64_label_back_edge_fail(e, l);
        return;
    }
    if (!e->known_value_count || !e->is_reachable)
        return;
    if (!e->label_known_values_index[l]) {
        if (e->known_value_state_count == CODEGEN_KNOWN_VALUES_CAPACITY) {
            e->known_value_count = 0, e->known_values_valid = 0,
            e->array_element_count = 0; /* out of room: stop tracking */
            return;
        }
        st = &e->known_value_states[e->known_value_state_count++];
        e->label_known_values_index[l] = e->known_value_state_count;
        if (e->label_reference_counts[l]) {
            st->valid = 0;
        } else {
            st->valid = e->known_values_valid;
        } /* earlier edges were untracked */
        memcpy(st->values, e->known_values, sizeof(st->values));
        return;
    }
    st = &e->known_value_states[e->label_known_values_index[l] - 1];
    for (uint16_t m = st->valid; m; m &= m - 1) {
        int k = std::countr_zero(static_cast<unsigned>(m));

        if (!(e->known_values_valid >> k & 1) ||
            st->values[k] != e->known_values[k])
            st->valid &= static_cast<uint16_t>(~(1u << k));
    }
}

/* a label that is reachable from elsewhere whatever the counts say */
VPRIV void a64_label_define_forced(CodegenContext *e, uint32_t l)
{
    e->known_values_valid = 0;
    e->is_reachable = true;
    if (!e->dry_run_depth)
        e->label_known_values_index[l] = CodegenKnownLabelPlaced;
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
    A64Record *i;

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
    A64Record *i;

    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    int selected;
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
    A64Record *i;

    if (!e->is_reachable)
        return;
    a64_label_edge_add(e, l);
    int selected;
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
