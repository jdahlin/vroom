/*
 * eh.cpp: a function's exception table, .gcc_except_table, from the call sites and landing pads that its lowering noted
 * (FunctionState): each call between two marks (.Lvcceh<fn>_<n>), its landing pad's mark (0: none) and its action.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

/* the index of a new call site (no limit: a function without all of them in its table would let an
   exception pass its handlers and destructors, [except.ctor]) */
uint32_t x64_eh_call_site_new(FunctionState *state)
{
    state->call_sites.push_back({});
    return state->call_sites.size() - 1;
}

/* the function's exception table, after its code: .cfi_lsda named it (print.cpp, with .cfi_personality) */
bool x64_eh_wanted(CodegenContext *e)
{
    const FunctionState *state = e->function_state;

    if (!state || !state->has_exception_table)
        return false;
    for (const auto &site : state->call_sites)
        if (site.pad_block && state->eh_pad[site.pad_block])
            return true;
    return false;
}

void x64_lsda_append(CodegenContext *e, common::Buffer *b, uint32_t s)
{
    FunctionState *state = e->function_state;
    cc::Unit *c = e->compile_context;
    uint32_t f = state->function_symbol;
    auto *cs_action = static_cast<uint32_t *>(
        calloc(2 * static_cast<size_t>(state->call_sites.size()) + 1,
               sizeof(uint32_t)));
    uint32_t *landing_pads = nullptr;
    if (cs_action) {
        landing_pads = cs_action + state->call_sites.size();
    } else {
        landing_pads = nullptr;
    }
    if (!cs_action)
        common::out_of_memory();

    for (uint32_t k = 0; k < state->call_sites.size(); k++) {
        uint32_t m = state->call_sites[k].pad_block,
                 pad = m ? state->eh_pad[m] : 0;

        /* (a call a later pass removed: not a call site; a pad that is gone: none) */
        if (!state->eh_seen || !state->eh_seen[state->call_sites[k].start] ||
            !state->eh_seen[state->call_sites[k].end])
            pad = 0, m = 0;
        if (pad && !state->eh_seen[pad])
            pad = 0;
        landing_pads[k] = pad;
        if (pad) {
            cs_action[k] = state->eh_action[m];
        } else {
            cs_action[k] = 0;
        }
    }
    codegen_lsda_header_append(b, &state->eh_lsda, f, false);
    /* every address of the function is in the table: C++'s personality
       routine terminates at a call in none.  Between the sites listed, one
       without a pad (a throw outside every try, which the VIR lowering
       gives no site) */
    uint32_t after = 0;
    auto gap = [&](uint32_t until) {
        if (after)
            common::buffer_format_append(b, "\t.uleb128 .Lvcceh%u_%u-", f,
                                         after);
        else
            common::vtext_string_append(b, "\t.uleb128 0\n\t.uleb128 ");
        if (after) {
            codegen_symbol_name_append(c, b, s);
            common::vtext_string_append(b, "\n\t.uleb128 ");
        }
        if (until)
            common::buffer_format_append(b, ".Lvcceh%u_%u-", f, until);
        else
            common::buffer_format_append(b, ".Lfunc_end%u-", s);
        if (after)
            common::buffer_format_append(b, ".Lvcceh%u_%u", f, after);
        else
            codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "\n\t.byte\t0\n\t.uleb128 0\n");
    };
    for (uint32_t k = 0; k < state->call_sites.size(); k++) {
        /* (a call a later pass removed: not a call site) */
        if (!state->eh_seen || !state->eh_seen[state->call_sites[k].start] ||
            !state->eh_seen[state->call_sites[k].end])
            continue;
        gap(state->call_sites[k].start);
        after = state->call_sites[k].end;
        common::buffer_format_append(b, "\t.uleb128 .Lvcceh%u_%u-", f,
                                     state->call_sites[k].start);
        codegen_symbol_name_append(c, b, s);
        common::buffer_format_append(
            b, "\n\t.uleb128 .Lvcceh%u_%u-.Lvcceh%u_%u\n", f,
            state->call_sites[k].end, f, state->call_sites[k].start);
        if (landing_pads[k]) {
            common::buffer_format_append(b, "\t.uleb128 .Lvcceh%u_%u-", f,
                                         landing_pads[k]);
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        } else
            common::vtext_string_append(b, "\t.byte\t0\n");
        common::buffer_format_append(b, "\t.uleb128 %u\n", cs_action[k]);
    }
    gap(0);
    codegen_lsda_tables_append(b, c, &state->eh_lsda, f);
    free(cs_action);
}
} // namespace codegen

} // extern "C++"
