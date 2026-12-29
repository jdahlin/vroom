/*
 * eh.cpp: exceptions in arm64's direct emitter (frontend/c/cc.h's eh; doc/PLAN-vir-eh.md E2).  In a
 * function where cleanup variables are live at a call, the call is bracketed by two labels and
 * notes the cleanups live there, as a node of a tree (the innermost variable and the node it was
 * declared in).  At the end of the body, one landing pad per node reached: it keeps the exception
 * (x0 at the pad) in a slot, runs the node's cleanup and its parents' to the outermost, then
 * _Unwind_Resume(exception).  A call in a pad (a cleanup that throws) goes to the terminate pad
 * (C++: __cxa_begin_catch, std::terminate; C: abort, as clang).  a64_lsda_append writes
 * .gcc_except_table after the function (func.cpp), the encodings GCC uses on arm64 (pc-relative
 * sdata4, the personality indirect: .Lvcc_personality, codegen/unit-emit.cpp).
 * The labels are external (CODEGEN_LABEL_EXTERNAL): the record passes keep them, and a pad is
 * entered from outside the function's branches.
 */
module;

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

static uint32_t a64_eh_label_place(CodegenContext *e)
{
    uint32_t l = a64_label_new(e);

    e->label_reference_counts[l] |= CODEGEN_LABEL_EXTERNAL;
    a64_record_emit(e, A64OpLabel)->label = l;
    return l;
}

/* VIR's lowering: the node standing for the landing pad at label (made on first use) */
uint32_t a64_eh_pad_node(CodegenContext *e, uint32_t label, uint32_t action)
{
    for (uint32_t k = 1; k <= e->eh_node_count; k++)
        if (e->eh_nodes[k].pad == label)
            return k;
    if (e->eh_node_count + 1 >= e->eh_node_capacity)
        codegen_fatal_report(e, 0, "too many landing pads");
    uint32_t k = ++e->eh_node_count;

    e->eh_nodes[k] = VCC_LITERAL(struct CodegenEhNode, .symbol = 0, .parent = 0,
                                 .pad = label, .action = action, .vir = true);
    return k;
}

/* VIR's lowering: in front of an invoke's bl/blr, unwinding to node's pad */
uint32_t a64_eh_call_site_begin(CodegenContext *e, uint32_t node)
{
    if (e->eh_site_count >= e->label_capacity / 2)
        codegen_fatal_report(e, 0, "too many calls for the exception table");
    CodegenEhSite *t = &e->eh_sites[e->eh_site_count++];

    t->node = node;
    t->cs_start = a64_eh_label_place(e);
    t->cs_end = 0;
    return e->eh_site_count;
}

/* after it */
void a64_eh_call_end(CodegenContext *e, uint32_t site)
{
    if (site)
        e->eh_sites[site - 1].cs_end = a64_eh_label_place(e);
}

/* the labels the records still have (a pass may have removed a call, or code it found dead) */
static uint8_t *a64_eh_labels_present(const CodegenContext *e)
{
    auto *seen = static_cast<uint8_t *>(calloc(e->label_count + 1, 1));

    for (const auto &entry : e->records_range())
        if (entry.opcode == A64OpLabel && entry.label <= e->label_count)
            seen[entry.label] = 1;
    return seen;
}

/* the function has a table: some call has a pad (func.cpp's .cfi_personality, .cfi_lsda) */
bool a64_eh_wanted(const CodegenContext *e)
{
    bool any = false;

    if (!e->eh_function || !e->eh_site_count)
        return false;
    uint8_t *seen = a64_eh_labels_present(e);

    for (uint32_t k = 0; k < e->eh_site_count && !any; k++) {
        const struct CodegenEhSite *t = &e->eh_sites[k];
        uint32_t pad = e->eh_terminate_pad;

        if (t->node != UINT32_MAX && t->node)
            pad = e->eh_nodes[t->node].pad;
        else if (t->node == 0)
            pad = 0;
        any = pad && seen[pad] && seen[t->cs_start] && t->cs_end &&
              seen[t->cs_end];
    }
    free(seen);
    return any;
}

/* the function's exception table, after its code: .cfi_lsda named it .
   Each call-site record is cs_start and cs_len (from the function's start), cs_lp (the
   landing pad, 0: none) and cs_action (1 + the action record's offset, 0: a cleanup only);
   the layout and names: codegen/eh-table.cpp */
void a64_lsda_append(CodegenContext *e, common::Buffer *b, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    uint8_t *seen = a64_eh_labels_present(e);
    bool term = e->eh_terminate_pad && seen[e->eh_terminate_pad];
    auto *cs_action = static_cast<uint32_t *>(
             calloc(e->eh_site_count + 1, sizeof(uint32_t))),
         *landing_pads = static_cast<uint32_t *>(
             calloc(e->eh_site_count + 1, sizeof(uint32_t)));

    for (uint32_t k = 0; k < e->eh_site_count; k++) {
        const struct CodegenEhSite *t = &e->eh_sites[k];
        bool in_pad = t->node == UINT32_MAX;
        uint32_t pad = 0;
        CodegenEhChain chain{};

        memset(&chain, 0, sizeof chain);
        if (!seen[t->cs_start] || !t->cs_end || !seen[t->cs_end])
            continue;
        if (in_pad && term)
            pad = e->eh_terminate_pad;
        else if (!in_pad && t->node)
            pad = e->eh_nodes[t->node].pad;
        if (pad && !seen[pad])
            pad = 0;
        landing_pads[k] = pad;
        if (!pad)
            continue;
        if (!in_pad && e->eh_nodes[t->node].vir) {
            cs_action[k] = e->eh_nodes[t->node].action;
            continue;
        }
        if (in_pad) {
            chain.types[chain.count++] = 0; /* (catch (...)) */
            chain.closed = true;
        } else
            for (uint32_t m = t->node; m; m = e->eh_nodes[m].parent)
                codegen_eh_chain_node(&chain, c, e->eh_nodes[m].symbol);
        cs_action[k] = codegen_eh_action_record(e, &e->eh_lsda, &chain);
    }
    bool darwin = target_is_darwin(c);
    if (darwin)
        common::vtext_string_append(
            b, "\t.section\t\"__TEXT,__gcc_except_tab\",\"a\",@progbits\n");
    else if (target_is_windows(c))
        common::vtext_string_append(b, "\t.pushsection\t.rdata,\"dr\"\n");
    else
        common::vtext_string_append(
            b, "\t.pushsection\t.gcc_except_table,\"a\",@progbits\n");
    codegen_lsda_header_append(b, &e->eh_lsda, s, darwin);
    /* every address of the function is in the table: C++'s personality
       routine terminates at a call in none.  Between the sites listed, one
       without a pad (a call that unwinds through, which is given no site) */
    uint32_t after = 0;
    auto gap = [&](uint32_t until) {
        common::vtext_string_append(b, "\t.uleb128 ");
        if (after) {
            a64_print_label(b, s, after);
            common::vtext_char_append(b, '-');
            codegen_symbol_name_append(c, b, s);
        } else
            common::vtext_char_append(b, '0');
        common::vtext_string_append(b, "\n\t.uleb128 ");
        if (until)
            a64_print_label(b, s, until);
        else
            common::buffer_format_append(b, ".Lfe%u", s);
        common::vtext_char_append(b, '-');
        if (after)
            a64_print_label(b, s, after);
        else
            codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "\n\t.byte\t0\n\t.uleb128 0\n");
    };
    for (uint32_t k = 0; k < e->eh_site_count; k++) {
        const struct CodegenEhSite *t = &e->eh_sites[k];

        if (!seen[t->cs_start] || !t->cs_end || !seen[t->cs_end])
            continue;
        gap(t->cs_start);
        after = t->cs_end;
        common::vtext_string_append(b, "\t.uleb128 ");
        a64_print_label(b, s, t->cs_start);
        common::vtext_char_append(b, '-');
        codegen_symbol_name_append(c, b, s);
        common::vtext_string_append(b, "\n\t.uleb128 ");
        a64_print_label(b, s, t->cs_end);
        common::vtext_char_append(b, '-');
        a64_print_label(b, s, t->cs_start);
        common::vtext_char_append(b, '\n');
        if (landing_pads[k]) {
            common::vtext_string_append(b, "\t.uleb128 ");
            a64_print_label(b, s, landing_pads[k]);
            common::vtext_char_append(b, '-');
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        } else
            common::vtext_string_append(b, "\t.byte\t0\n");
        common::buffer_format_append(b, "\t.uleb128 %u\n", cs_action[k]);
    }
    gap(0);
    codegen_lsda_tables_append(b, c, &e->eh_lsda, s);
    if (darwin)
        common::vtext_string_append(b, "\t.text\n");
    else
        common::vtext_string_append(b, "\t.popsection\n");
    free(seen), free(cs_action), free(landing_pads);
}
} // namespace codegen

} // extern "C++"
