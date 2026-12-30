/*
 * eh.cpp: C++ exceptions in the direct emitter (frontend/cplusplus/c/cc.h's eh).  A function with cleanup variables
 * gets an exception table: x64_call brackets every call with marks (.Lvcceh<fn>_<n>) and notes the
 * innermost cleanup node live there; here, before the return label (jumped over), one landing pad per
 * node reached: it keeps the exception (in %rax at the pad) in a slot, then runs the node's cleanup and
 * its enclosing nodes' to the outermost, then _Unwind_Resume(exception).  x64_lsda_append (print.c) writes
 * .gcc_except_table, each call a call site, its landing pad that node's (0: none), action 0: a cleanup.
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
uint32_t x64_eh_call_site_new(WalkState *state)
{
    state->eh_sites.push_back({});
    return state->eh_sites.size() - 1;
}

/* the function's exception table, after its code: .cfi_lsda named it (print.c, with .cfi_personality) */
bool x64_eh_wanted(CodegenContext *e)
{
    WalkState *state = e->walk_state;

    if (!state || !state->eh_fn)
        return false;
    for (const auto &eh_site : state->eh_sites) {
        uint32_t m = eh_site.node;

        if (m ==
            UINT32_MAX) { /* (a call in a landing pad: the terminate pad) */
            if (state->eh_term)
                return true;
        } else if (m && state->eh_pad[m])
            return true;
    }
    return false;
}

/* a call site's action: its node's chain of catch types, a cleanup flag */
static uint32_t x64_eh_call_site_action(CodegenContext *e, uint32_t node)
{
    WalkState *state = e->walk_state;
    cc::Unit *c = e->compile_context;
    CodegenEhChain &k = state->eh_lsda.chain;

    if (state->eh_vir)
        return state->eh_action[node];
    k.clear();
    if (node == UINT32_MAX) { /* (the terminate pad: catch (...)) .
   Each call-site record is cs_start and cs_len (from the function's start), cs_lp (the
   landing pad, 0: none) and cs_action (1 + the action record's offset, 0: a cleanup only);
   the layout and names: codegen/eh-table.cpp */
        k.types.push_back(0);
        k.closed = true;
    } else
        for (uint32_t m = node; m; m = state->cleanup_nodes[m - 1].parent)
            codegen_eh_chain_node(&k, c, state->cleanup_nodes[m - 1].symbol);
    return codegen_eh_action_record(e, &state->eh_lsda);
}

void x64_lsda_append(CodegenContext *e, common::Buffer *b, uint32_t s)
{
    WalkState *state = e->walk_state;
    cc::Unit *c = e->compile_context;
    uint32_t f = state->function_symbol;
    auto *cs_action = static_cast<uint32_t *>(calloc(
        2 * static_cast<size_t>(state->eh_sites.size()) + 1, sizeof(uint32_t)));
    uint32_t *landing_pads = nullptr;
    if (cs_action) {
        landing_pads = cs_action + state->eh_sites.size();
    } else {
        landing_pads = nullptr;
    }
    bool term =
        state->eh_term && state->eh_seen && state->eh_seen[state->eh_term];

    if (!cs_action)
        common::out_of_memory();

    for (uint32_t k = 0; k < state->eh_sites.size(); k++) {
        uint32_t m = state->eh_sites[k].node,
                 pad = m == UINT32_MAX ? (term ? state->eh_term : 0)
                       : m             ? state->eh_pad[m]
                                       : 0;

        /* (a call a later pass removed: not a call site; a pad that is gone: none) */
        if (!state->eh_seen || !state->eh_seen[state->eh_sites[k].cs_start] ||
            !state->eh_seen[state->eh_sites[k].cs_end])
            pad = 0, m = 0;
        if (pad && !state->eh_seen[pad])
            pad = 0;
        landing_pads[k] = pad;
        if (pad) {
            cs_action[k] = x64_eh_call_site_action(e, m);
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
    for (uint32_t k = 0; k < state->eh_sites.size(); k++) {
        /* (a call a later pass removed: not a call site) */
        if (!state->eh_seen || !state->eh_seen[state->eh_sites[k].cs_start] ||
            !state->eh_seen[state->eh_sites[k].cs_end])
            continue;
        gap(state->eh_sites[k].cs_start);
        after = state->eh_sites[k].cs_end;
        common::buffer_format_append(b, "\t.uleb128 .Lvcceh%u_%u-", f,
                                     state->eh_sites[k].cs_start);
        codegen_symbol_name_append(c, b, s);
        common::buffer_format_append(
            b, "\n\t.uleb128 .Lvcceh%u_%u-.Lvcceh%u_%u\n", f,
            state->eh_sites[k].cs_end, f, state->eh_sites[k].cs_start);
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
