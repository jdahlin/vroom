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
#include <array>
#include "codegen-internal.h"
#include "common/dwarf.h"
#include "vir/vir.h"
#include "common/span.h"
namespace codegen
{

/* the type table: a positive ar_filter is a 1-based index back from TType */
VPRIV uint32_t codegen_eh_ttype_index(CodegenContext *e, CodegenEhLsda *l,
                                      uint32_t symbol)
{
    if (symbol)
        symbol = codegen_symbol_canonical(e->compile_context, symbol);
    for (uint32_t i = 0; i < l->ttype_count; i++)
        if (l->ttype_entries[i] == symbol)
            return i + 1;
    if (l->ttype_count == 63 || l->ttype_count == CODEGEN_EH_TYPES)
        codegen_fatal_report(e, 0, "too many exception types in one function");
    l->ttype_entries[l->ttype_count++] = symbol;
    if (symbol) /* (the type_info object is emitted if it is this unit's) */
        codegen_reference_note(
            e, CODEGEN_REFERENCE_MAKE(CodegenReferenceSymbol, symbol));
    return l->ttype_count;
}

/* a filter's list in the exception specification table: the action record's ar_filter,
   -(1 + offset), as one sleb128 byte
   the exception specification table: a negative ar_filter is -(1 + offset) after TType;
   each list is uleb128 indices ended by 0 */
static uint32_t codegen_eh_exception_spec_add(CodegenContext *e,
                                              CodegenEhLsda *l,
                                              const CodegenEhChain *k)
{
    std::array<uint8_t, CODEGEN_EH_CHAIN_TYPES + 1> list;
    uint32_t n = 0;

    for (uint32_t i = 0; i < k->filter_count; i++)
        list[n++] =
            static_cast<uint8_t>(codegen_eh_ttype_index(e, l, k->filter[i]));
    list[n++] = 0;
    for (uint32_t o = 0; o + n <= l->exception_specs_size; o++)
        if (!memcmp(l->exception_specs + o, list.data(), n) &&
            (o == 0 || !l->exception_specs[o - 1]))
            return static_cast<uint8_t>(-static_cast<int32_t>(o + 1)) & 0x7f;
    if (l->exception_specs_size + n > sizeof l->exception_specs)
        codegen_fatal_report(e, 0,
                             "too many exception specifications in one "
                             "function");
    uint32_t o = l->exception_specs_size;
    memcpy(l->exception_specs + o, list.data(), n);
    l->exception_specs_size += n;
    return static_cast<uint8_t>(-static_cast<int32_t>(o + 1)) & 0x7f;
}

VPRIV void codegen_eh_chain_node(CodegenEhChain *k, cc::Unit *c,
                                 uint32_t symbol)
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

        if (t & AST_CATCH_FILTER) {
            /* a filter: its types, the chain's last entry (the function's outermost scope) */
            const uint32_t *list = c->lists + (t & ~AST_CATCH_FILTER);
            if (k->count == CODEGEN_EH_CHAIN_TYPES ||
                list[0] > CODEGEN_EH_CHAIN_TYPES) {
                k->overflow = true;
                return;
            }
            k->filter_count = list[0];
            for (uint32_t j = 0; j < list[0]; j++)
                k->filter[j] = codegen_symbol_canonical(c, list[1 + j]);
            k->types[k->count++] = CODEGEN_EH_FILTER;
            return; /* (not closed: a cleanup inside it still runs for a type it allows) */
        }
        if (t)
            t = codegen_symbol_canonical(c, t);
        for (uint32_t j = 0; j < k->count && t; j++)
            if (k->types[j] == t)
                t = UINT32_MAX; /* (an inner handler of the type comes first: this one is never reached) */
        if (t == UINT32_MAX)
            continue;
        if (k->count == CODEGEN_EH_CHAIN_TYPES) {
            k->overflow = true;
            return;
        }
        k->types[k->count++] = t;
        if (!t)
            k->closed = true;
    }
}

/* the action table: records of (ar_filter, ar_disp), both sleb128; cs_action is 1 + the
   offset of the first, 0: cleanup only (HP "Exception Handling Tables" 7.3.3) */
VPRIV uint32_t codegen_eh_action_record(CodegenContext *e, CodegenEhLsda *l,
                                        const CodegenEhChain *k)
{
    uint32_t records = k->count + (k->cleanup && !k->closed);

    if (k->overflow)
        codegen_fatal_report(e, 0,
                             "too many exception handlers or allowed types");

    if (!records)
        return 0;
    if (k->count == 0)
        return 0; /* only a cleanup: action 0 */
    for (const auto &chain : common::vspan(l->chains, l->chain_count)) {
        const CodegenEhChain *o = &chain;

        if (o->count == k->count && o->cleanup == k->cleanup &&
            !memcmp(o->types, k->types, k->count * sizeof k->types[0]) &&
            o->filter_count == k->filter_count &&
            !memcmp(o->filter, k->filter,
                    k->filter_count * sizeof k->filter[0]))
            return o->offset + 1u;
    }
    if (l->chain_count == CODEGEN_EH_CHAINS)
        codegen_fatal_report(e, 0,
                             "too many exception handlers in one function");
    CodegenEhChain *o = &l->chains[l->chain_count++];

    *o = *k;
    o->offset = static_cast<uint16_t>(l->action_table_size);
    for (uint32_t i = 0; i < records; i++) {
        uint32_t ar_filter = 0;

        if (i < k->count && k->types[i] == CODEGEN_EH_FILTER)
            ar_filter = codegen::codegen_eh_exception_spec_add(e, l, k);
        else if (i < k->count)
            ar_filter = codegen_eh_ttype_index(e, l, k->types[i]);
        l->action_table[l->action_table_size++] =
            static_cast<uint8_t>(ar_filter); /* sleb128, below 64 */
        /* ar_disp: from its own place to the next record */
        if (i + 1 < records) {
            l->action_table[l->action_table_size++] = 1;
        } else {
            l->action_table[l->action_table_size++] = 0;
        } /* the next record follows, or none */
    }
    return o->offset + 1u;
}

/* the LSDA's header: the LPStart encoding, the ttype_encoding and (with a type table) TType's
   offset, the call_site_encoding and the call-site table's length */
VPRIV void codegen_lsda_header_append(common::Buffer *b, const CodegenEhLsda *l,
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
    if (l->ttype_count || l->exception_specs_size)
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
VPRIV void codegen_lsda_tables_append(common::Buffer *b, cc::Unit *c,
                                      const CodegenEhLsda *l, uint32_t id)
{
    common::buffer_format_append(b, ".Lvcccse%u:\n", id);
    if (!l->ttype_count && !l->exception_specs_size)
        return;
    for (auto action : common::vspan(l->action_table, l->action_table_size))
        common::buffer_format_append(b, "\t.byte\t%u\n", action);
    common::vtext_string_append(b, "\t.p2align\t2\n");
    /* entry i (1-based) is i words in front of the table's base: the last first */
    for (uint32_t i = l->ttype_count; i > 0; i--) {
        if (!l->ttype_entries[i - 1])
            common::vtext_string_append(b, "\t.long\t0\n");
        else if (CODEGEN_IS_DARWIN(c)) {
            common::vtext_string_append(b, "\t.long\t");
            codegen_symbol_name_append(c, b, l->ttype_entries[i - 1]);
            common::vtext_string_append(b, "@GOT-.\n");
        } else
            common::buffer_format_append(b, "\t.long\t.Lvccty%u_%u-.\n", id, i);
    }
    common::buffer_format_append(b, ".Lvccttb%u:\n", id);
    /* the exception specifications follow the base */
    for (auto spec : common::vspan(l->exception_specs, l->exception_specs_size))
        common::buffer_format_append(b, "\t.byte\t%u\n", spec);
    if (CODEGEN_IS_DARWIN(c))
        return; /* (the GOT holds the type_infos' addresses) */
    /* the indirect cells: the type_info's address, a data relocation */
    for (uint32_t i = 1; i <= l->ttype_count; i++) {
        if (!l->ttype_entries[i - 1])
            continue;
        /* (COFF: a self-relative offset needs the cell in the table's own section) */
        if (!CODEGEN_IS_WINDOWS(c))
            common::vtext_string_append(
                b, "\t.pushsection\t.data.rel.ro,\"aw\",@progbits\n");
        common::buffer_format_append(
            b, "\t.p2align\t3\n.Lvccty%u_%u:\n\t.quad\t", id, i);
        codegen_symbol_name_append(c, b, l->ttype_entries[i - 1]);
        common::vtext_char_append(b, '\n');
        if (!CODEGEN_IS_WINDOWS(c))
            common::vtext_string_append(b, "\t.popsection\n");
    }
}

/* VIR: the call site action of landing pad block b, from its landingpad's clauses (extra: flags with the
   cleanup bit, the count, per clause its symbol reference + 1, 0: catch (...)) */
VPRIV uint32_t codegen_eh_vir_action_record(CodegenContext *e, CodegenEhLsda *l,
                                            const vir::Function *f, uint32_t b)
{
    const vir::Block *k = &f->blocks[b];
    CodegenEhChain chain{};

    memset(&chain, 0, sizeof chain);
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

            if (chain.count == CODEGEN_EH_CHAIN_TYPES) {
                chain.overflow = true;
                break;
            }
            if (t & vir::LANDINGPAD_FILTER) {
                /* a filter: its count, then its types' references + 1 */
                uint32_t m = t & ~vir::LANDINGPAD_FILTER;
                if (m > CODEGEN_EH_CHAIN_TYPES)
                    chain.overflow = true;
                for (uint32_t j = 0;
                     j < m && j < CODEGEN_EH_CHAIN_TYPES && c + 1 + j < n; j++)
                    chain.filter[chain.filter_count++] =
                        CODEGEN_REFERENCE_INDEX(f->extra[x->a + 3 + c + j] - 1);
                chain.types[chain.count++] = CODEGEN_EH_FILTER;
                break;
            }
            if (!t)
                chain.closed = true;
            else
                t = CODEGEN_REFERENCE_INDEX(t - 1);
            chain.types[chain.count++] = t;
        }
        break;
    }
    return codegen_eh_action_record(e, l, &chain);
}
} // namespace codegen
