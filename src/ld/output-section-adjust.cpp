/* lld's adjustOutputSections: which output sections survive. */
module;

#include <stdint.h>

module ld;

import :internal;

extern "C++" {

namespace ld
{

/* ---------------- adjustOutputSections ---------------- */

static bool output_section_is_discardable(ld::OutputSection *os)
{
    if (os->discard)
        return true;
    if (os->uses_symbols || os->used_in_expression)
        return false;
    for (auto &command : os->commands) {
        ld::Command *cm = &command;
        if (cm->kind == ld::LdCommandAssignment) {
            if (cm->assignment->symbol != LD_NONE && !cm->assignment->defined &&
                !cm->assignment->is_assert)
                continue;
            return false;
        }
    }
    return true;
}

void output_sections_adjust(ld::Context *ctx)
{
    uint64_t flags = ld::ShfAlloc;
    for (uint32_t c = 0; c < ctx->script.commands.size(); c++) {
        if (ctx->script.commands[c].kind != ld::LdCommandOutputSection)
            continue;
        ld::OutputSection *os =
            &ctx->script.sections[ctx->script.commands[c].index];
        if (os->align_expression) {
            uint64_t a = ld::expression_value_resolve(
                ctx, ld::expression_eval(ctx, os->align_expression));
            if (a > os->address_alignment)
                os->address_alignment = static_cast<uint32_t>(a);
        }
        bool empty = true;
        for (uint32_t k = 0; k < os->commands.size() && empty; k++)
            if (os->commands[k].kind == ld::LdCommandInputSectionDescription &&
                !ctx->script.input_descriptions[os->commands[k].index]
                     .sections.empty())
                empty = false;
        bool discardable = empty && ld::output_section_is_discardable(os);
        if (os->has_input && !discardable)
            flags = os->flags;
        if (empty)
            os->flags =
                flags &
                ((os->not_allocated ? 0 : static_cast<uint32_t>(ld::ShfAlloc)) |
                 ld::ShfWrite);
        os->live = !discardable;
    }
}

} // namespace ld

} // extern "C++"
