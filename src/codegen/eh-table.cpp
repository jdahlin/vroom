/*
 * eh-table.cpp: the type and action tables of a function's LSDA (.gcc_except_table), shared by the
 * direct emitters and VIR's lowerings (doc/PLAN-vir-eh.md E3).  A call site's action says which catch
 * types its landing pad can handle: the chain of the handlers of the try blocks around the call,
 * innermost first, ending at the first catch (...), and a final filter 0 record when a cleanup runs on
 * the way and no catch (...) ends the chain.  [except.handle].
 *
 * Itanium C++ ABI: Exception Handling, https://itanium-cxx-abi.github.io/cxx-abi/abi-eh.html
 *   (the personality routine's contract; it leaves the LSDA's layout to the implementation).
 * The layout is GCC's, and the names here are those of its reader, libsupc++'s
 *   https://gcc.gnu.org/git/?p=gcc.git;a=blob;f=libstdc%2B%2B-v3/libsupc%2B%2B/eh_personality.cc
 *   header: the LPStart encoding (DW_EH_PE_omit: landing pads from the function's start), the
 *     ttype_encoding and TType's offset, the call_site_encoding and the call-site table's length;
 *   call-site record: cs_start, cs_len, cs_lp, cs_action;
 *   action record: ar_filter, ar_disp;
 *   the type table (catch types, before TType) and the exception specification table (after it).
 * The background: HP aC++ "Exception Handling Tables" 7.3 to 7.7,
 *   https://itanium-cxx-abi.github.io/cxx-abi/exceptions.pdf
 */
module;

#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* the type table: a positive ar_filter is a 1-based index back from TType */
uint32_t codegen_eh_ttype_index(CodegenContext *e, CodegenEhLsda *l,
                                uint32_t symbol)
{
    if (symbol)
        symbol = codegen_symbol_canonical(e->compile_context, symbol);
    for (uint32_t i = 0; i < l->ttype_entries.size(); i++)
        if (l->ttype_entries[i] == symbol)
            return i + 1;
    l->ttype_entries.push_back(symbol);
    if (symbol) /* (the type_info object is emitted if it is this unit's) */
        codegen_reference_note(e,
                               reference_make(CodegenReferenceSymbol, symbol));
    return l->ttype_entries.size();
}

static void codegen_eh_sleb128_append(common::vector<uint8_t> *to, int64_t v)
{
    const size_t n = common::leb128_signed_length(v);

    common::leb128_signed_store(to->extend(n), v);
}

/* a filter's list in the exception specification table: the action record's ar_filter,
   -(1 + offset)
   the exception specification table: a negative ar_filter is -(1 + offset) after TType;
   each list is uleb128 indices ended by 0 */
static int32_t codegen_eh_exception_spec_add(CodegenContext *e,
                                             CodegenEhLsda *l,
                                             const CodegenEhChain *k)
{
    common::vector<uint8_t> &specs = l->exception_specs;
    const uint32_t start = specs.size();

    for (uint32_t type : k->filter) {
        const uint32_t index = codegen_eh_ttype_index(e, l, type);

        common::leb128_unsigned_store(
            specs.extend(common::leb128_unsigned_length(index)), index);
    }
    specs.push_back(0);
    /* (the same list, from the start of one: a 0 byte only ends a list) */
    const uint32_t n = specs.size() - start;
    for (uint32_t o = 0; o + n <= start; o++)
        if (!memcmp(&specs[o], &specs[start], n) && (!o || !specs[o - 1])) {
            specs.resize(start);
            return -static_cast<int32_t>(o + 1);
        }
    return -static_cast<int32_t>(start + 1);
}

void codegen_eh_chain_node(CodegenEhChain *k, cc::Unit *c, uint32_t symbol)
{
    uint32_t n = 0;
    const uint32_t *h = codegen_catch_scope(c, symbol, &n);

    if (k->closed)
        return;
    if (!h) {
        k->cleanup = true;
        return;
    }
    for (uint32_t i = 0; i < n && !k->closed; i++) {
        uint32_t t = h[2 * i];

        if (t & cc::AST_CATCH_FILTER) {
            /* a filter: its types, the chain's last entry (the function's outermost scope) */
            const uint32_t *list = c->lists + (t & ~cc::AST_CATCH_FILTER);
            for (uint32_t j = 0; j < list[0]; j++)
                k->filter.push_back(codegen_symbol_canonical(c, list[1 + j]));
            k->types.push_back(CODEGEN_EH_FILTER);
            return; /* (not closed: a cleanup inside it still runs for a type it allows) */
        }
        if (t)
            t = codegen_symbol_canonical(c, t);
        bool reached = true;
        for (uint32_t type : k->types)
            if (t && type == t)
                reached =
                    false; /* (an inner handler of the type comes first) */
        if (!reached)
            continue;
        k->types.push_back(t);
        if (!t)
            k->closed = true;
    }
}

/* the record of (ar_filter, the record at next - 1, 0: none), made if there is none: 1 + its offset */
static uint32_t codegen_eh_action_add(CodegenEhLsda *l, int32_t ar_filter,
                                      uint32_t next)
{
    for (const CodegenEhAction &action : l->actions)
        if (action.ar_filter == ar_filter && action.next == next)
            return action.offset + 1;
    const uint32_t offset = l->action_table.size();
    codegen_eh_sleb128_append(&l->action_table, ar_filter);
    /* ar_disp: from its own place to the next record */
    int64_t ar_disp = 0;
    if (next)
        ar_disp = int64_t{next} - 1 - l->action_table.size();
    codegen_eh_sleb128_append(&l->action_table, ar_disp);
    l->actions.push_back(
        {.ar_filter = ar_filter, .next = next, .offset = offset});
    return offset + 1;
}

/* the action table: records of (ar_filter, ar_disp), both sleb128; cs_action is 1 + the
   offset of the first, 0: cleanup only (HP "Exception Handling Tables" 7.3.3).  Of l->chain,
   from its end, so that nested try blocks share the records of the handlers around them: the
   table grows with the handlers, not with the handlers times the depth */
uint32_t codegen_eh_action_record(CodegenContext *e, CodegenEhLsda *l)
{
    CodegenEhChain *k = &l->chain;
    uint32_t next = 0;

    if (k->types.empty())
        return 0; /* at most a cleanup: action 0 */
    /* (the type table is in first-use order, the innermost handler's first) */
    for (uint32_t type : k->types)
        if (type != CODEGEN_EH_FILTER)
            codegen_eh_ttype_index(e, l, type);
    if (k->cleanup && !k->closed)
        next = codegen_eh_action_add(l, 0, 0);
    for (uint32_t i = k->types.size(); i-- > 0;) {
        int32_t ar_filter = 0;

        if (k->types[i] == CODEGEN_EH_FILTER)
            ar_filter = codegen_eh_exception_spec_add(e, l, k);
        else
            ar_filter =
                static_cast<int32_t>(codegen_eh_ttype_index(e, l, k->types[i]));
        next = codegen_eh_action_add(l, ar_filter, next);
    }
    return next;
}

/* the LSDA's header: the LPStart encoding, the ttype_encoding and (with a type table) TType's
   offset, the call_site_encoding and the call-site table's length */
void codegen_lsda_header_append(common::Buffer *b, const CodegenEhLsda *l,
                                uint32_t id, bool darwin)
{
    constexpr unsigned lpstart_encoding = dwarf::DW_EH_PE_omit;
    constexpr unsigned ttype_encoding = dwarf::DW_EH_PE_indirect |
                                        dwarf::DW_EH_PE_pcrel |
                                        dwarf::DW_EH_PE_sdata4;
    constexpr unsigned call_site_encoding = dwarf::DW_EH_PE_uleb128;

    common::vtext_string_append(b, "\t.p2align\t2\n");
    if (darwin) /* (the symbol of the table's atom, as clang) */
        common::buffer_format_append(b, "GCC_except_table%u:\n", id);
    if (!l->ttype_entries.empty() || !l->exception_specs.empty())
        common::buffer_format_append(
            b,
            ".Lvcclsda%u:\n\t.byte\t%u\n\t.byte\t%u\n\t.uleb128 "
            ".Lvccttb%u-.Lvccttr%u\n.Lvccttr%u:\n\t.byte\t%u\n\t.uleb128 "
            ".Lvcccse%u-.Lvcccsb%u\n.Lvcccsb%u:\n",
            id, lpstart_encoding, ttype_encoding, id, id, id,
            call_site_encoding, id, id, id);
    else
        common::buffer_format_append(
            b,
            ".Lvcclsda%u:\n\t.byte\t%u\n\t.byte\t%u\n\t.byte\t%u\n"
            "\t.uleb128 .Lvcccse%u-.Lvcccsb%u\n.Lvcccsb%u:\n",
            id, lpstart_encoding, unsigned{dwarf::DW_EH_PE_omit},
            call_site_encoding, id, id, id);
}

/* the action table, the type table (its entries last first) and the exception
   specification table (HP 7.6, 7.7) */
void codegen_lsda_tables_append(common::Buffer *b, cc::Unit *c,
                                const CodegenEhLsda *l, uint32_t id)
{
    common::buffer_format_append(b, ".Lvcccse%u:\n", id);
    if (l->ttype_entries.empty() && l->exception_specs.empty())
        return;
    for (auto action : l->action_table)
        common::buffer_format_append(b, "\t.byte\t%u\n", action);
    common::vtext_string_append(b, "\t.p2align\t2\n");
    /* entry i (1-based) is i words in front of the table's base: the last first */
    for (uint32_t i = l->ttype_entries.size(); i > 0; i--) {
        if (!l->ttype_entries[i - 1])
            common::vtext_string_append(b, "\t.long\t0\n");
        else if (target_is_darwin(c)) {
            common::vtext_string_append(b, "\t.long\t");
            codegen_symbol_name_append(c, b, l->ttype_entries[i - 1]);
            common::vtext_string_append(b, "@GOT-.\n");
        } else
            common::buffer_format_append(b, "\t.long\t.Lvccty%u_%u-.\n", id, i);
    }
    common::buffer_format_append(b, ".Lvccttb%u:\n", id);
    /* the exception specifications follow the base */
    for (auto spec : l->exception_specs)
        common::buffer_format_append(b, "\t.byte\t%u\n", spec);
    if (target_is_darwin(c))
        return; /* (the GOT holds the type_infos' addresses) */
    /* the indirect cells: the type_info's address, a data relocation */
    for (uint32_t i = 1; i <= l->ttype_entries.size(); i++) {
        if (!l->ttype_entries[i - 1])
            continue;
        /* (COFF: a self-relative offset needs the cell in the table's own section) */
        if (!target_is_windows(c))
            common::vtext_string_append(
                b, "\t.pushsection\t.data.rel.ro,\"aw\",@progbits\n");
        common::buffer_format_append(
            b, "\t.p2align\t3\n.Lvccty%u_%u:\n\t.quad\t", id, i);
        codegen_symbol_name_append(c, b, l->ttype_entries[i - 1]);
        common::vtext_char_append(b, '\n');
        if (!target_is_windows(c))
            common::vtext_string_append(b, "\t.popsection\n");
    }
}

/* VIR: the call site action of landing pad block b, from its landingpad's clauses (extra: flags with the
   cleanup bit, the count, per clause its symbol reference + 1, 0: catch (...)) */
uint32_t codegen_eh_vir_action_record(CodegenContext *e, CodegenEhLsda *l,
                                      const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];
    CodegenEhChain &chain = l->chain;

    chain.clear();
    for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
        const vir::Insn *x = &f->insns[i];
        uint32_t n = 0;

        if (vir::opcode_is_constant(x->op))
            continue;
        if (x->op != vir::Op::Landingpad)
            break;
        n = f->extra[x->a + 1];
        chain.cleanup = f->extra[x->a] & 1;
        for (uint32_t c = 0; c < n && !chain.closed; c++) {
            uint32_t t = f->extra[x->a + 2 + c];

            if (t & vir::LANDINGPAD_FILTER) {
                /* a filter: its count, then its types' references + 1 */
                uint32_t m = t & ~vir::LANDINGPAD_FILTER;
                for (uint32_t j = 0; j < m && c + 1 + j < n; j++)
                    chain.filter.push_back(
                        reference_index(f->extra[x->a + 3 + c + j] - 1));
                chain.types.push_back(CODEGEN_EH_FILTER);
                break;
            }
            if (!t)
                chain.closed = true;
            else
                t = reference_index(t - 1);
            chain.types.push_back(t);
        }
        break;
    }
    return codegen_eh_action_record(e, l);
}
} // namespace codegen

} // extern "C++"
