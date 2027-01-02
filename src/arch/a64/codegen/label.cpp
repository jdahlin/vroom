/* vcc code generator: emitting records, local labels and reachability */
module;

#include <stdint.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* ---------------- local labels and reachability ---------------- */

void deflabel(CodegenContext *e, uint32_t l)
{
    if (e->label_reference_counts[l])
        e->is_reachable = true;
    if (!e->is_reachable) {
        e->label_states[l] = CodegenLabelStateDropped;
        return;
    }
    e->label_states[l] = CodegenLabelStatePlaced;
    a64_record_emit(e, A64OpLabel)->label = l;
}

/* a loop head: the back edges come later */
void deflabel_loop(CodegenContext *e, uint32_t l, bool forced)
{
    if (forced)
        a64_label_define_forced(e, l);
    else
        deflabel(e, l);
}
} // namespace codegen

} // extern "C++"
