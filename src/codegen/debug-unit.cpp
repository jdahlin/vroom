/*
 * debug-unit.cpp: -g: a translation unit's compile unit (.debug_abbrev, .debug_info, the ranges),
 * written after the unit's code as assembler text.  One DW_TAG_compile_unit with a
 * DW_TAG_subprogram per function emitted and the C types their signatures reach
 * (doc/PLAN-debuginfo.md); the line table is the assembler's, from the .loc rows
 * (debug-rows.cpp).  An entry's attributes are collected, then its abbreviation is found or made
 * from their shape; types are queued where referred to and written once, referred to by label.
 *
 * DWARF5 https://dwarfstd.org/doc/DWARF5.pdf: 7.5.1 unit headers, 7.5.2 entries, 7.5.3
 * abbreviations, 7.5.4 attributes, 7.5.6 forms, 2.5 expressions, 2.6 location descriptions and
 * lists, 2.17 address ranges.  The names (dwarf::DW_*) are the specification's, in common/dwarf.h.
 */
module;

#include <bit>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "common/fail.h"
#include "common/literal.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* what an attribute's value is: one of DWARF's forms (dwarf::DW_FORM_*), or one of these, written
   otherwise: a function's length (data4) and, below DWARF 4, its end (addr) */
static constexpr int
    DebugFormLength = 0xf0,
    DebugFormEnd = 0xf1,
    /* expressions (exprloc, below DWARF 4 block1): a register as the frame base, an offset from
       the frame base, a symbol's address */
    DebugFormFrameRegister = 0xf2, DebugFormFrameOffset = 0xf3,
    DebugFormSymbol = 0xf4,
    DebugFormMember = 0xf5, /* ref4: a member's declaration in its class */
    /* an expression: from an object's address, that of its virtual base */
    DebugFormVirtualBase = 0xf6,
    /* DW_OP_fbreg, DW_OP_deref: the frame slot holds the address */
    DebugFormFrameIndirect = 0xf7,
    /* DW_OP_bregN: an offset (number >> 8) from register N (number & 0xff) */
    DebugFormRegisterOffset = 0xf8,
    /* the address of a line row's label: number is function << 32 | row,
       row UINT32_MAX the function's end */
    DebugFormRow = 0xf9,
    /* DW_OP_const8u its offset in the thread block (COFF: its address in
       .tls, as clang writes it), DW_OP_GNU_push_tls_address */
    DebugFormThread = 0xfa,
    /* ref4: the abstract entry of the function number names, for its
       inlined copies */
    DebugFormAbstract = 0xfb,
    /* sec_offset: range list number of this unit's inlined calls */
    DebugFormRanges = 0xfc,
    /* sec_offset: location list number (PLAN-debuginfo D5d) */
    DebugFormLocationList = 0xfd;
static constexpr int DebugAttributes = 8, DebugShapes = 96;

struct DebugAttribute {
    uint16_t attribute;
    uint8_t form;
    const char *text; /* DEBUG_FORM_STRING, of number bytes */
    uint64_t number;  /* the value, type label or function symbol */
};

struct DebugDie {
    uint16_t tag;
    bool children;
    uint8_t count;
    std::array<DebugAttribute, DebugAttributes> attributes;
};

/* in the number of a typedef that names a declaration's type: the type is a pointer to the typedef's */
static constexpr uint32_t DEBUG_POINTER_TO = uint32_t{1} << 31;

struct DebugType {
    cc::AstQualifiedType type;
    uint32_t
        tdef; /* the typedef's entry, | DEBUG_POINTER_TO the pointer's; 0: the type's own */
    cc::AstDebugKind reference; /* the pointer type is one */
};

struct DebugMember {
    uint32_t type; /* its class's type index */
    uint32_t symbol;
};

struct DebugWriter {
    cc::Unit *c{};
    common::Buffer *b{};
    const char *word{}, *quad{}, *half{};
    std::array<DebugDie, DebugShapes> shapes{};
    uint32_t shape_count{};
    int version{};
    common::vector<DebugType> types; /* label i + 1's */
    uint32_t writing{};              /* the queued type being written */
    uint32_t *type_labels{},
        *typedef_labels{}; /* by qualified type, by sym; 0: none yet */
    uint32_t *typedef_pointer_labels{}; /* by sym: a pointer to the typedef */
    uint32_t *reference_labels{}; /* by qualified type, two per: & and && */
    common::vector<DebugMember>
        members;            /* the member functions and static members defined
                          here, declared in their classes */
    DebugMember *statics{}; /* the static locals here, by their function */
    uint32_t static_count{};
    const char *offset{}; /* a section offset's directive */
    /* the functions inlined here, whose abstract entries follow */
    uint8_t *abstract_wanted{}; /* per symbol */
    common::vector<uint32_t> abstracts;
    /* the inlined calls of more than one range: their lists, in order */
    struct InlineList {
        uint32_t function;
        const codegen::DebugInlineTree *tree;
        uint32_t node;
    };
    common::vector<InlineList> inline_lists;
    /* the variables' location lists (D5d): a variable's ranges in its function's frame */
    struct LocationList {
        uint32_t function;
        const CodegenDebugFrame *frame;
        uint32_t first, count;
    };
    common::vector<LocationList> location_lists;
};

static bool debug_chunk_is_function(const cc::Unit *c,
                                    const CodegenChunk *chunk)
{
    uint64_t key = chunk->key;

    return !(key & 1) && key < (static_cast<uint64_t>(1) << 62) &&
           SymbolInfo::of(c, static_cast<uint32_t>(key >> 1), false).kind ==
               cc::AstSymbolKind::Function;
}

/* what an address takes in the debug sections */
static uint32_t debug_address_bytes(const cc::Unit *c)
{
    if (c->o->target == pp::PpWasm32)
        return 4;
    return 8;
}

/* a debug section's flags and type, of an assembly file's .section */
static const char *debug_section_flags(const cc::Unit *c)
{
    if (target_is_windows(c))
        return "\"dr\"";
    if (target_is_wasm(c))
        return "\"\",@";
    return "\"\",@progbits";
}

/* "NAME, the label after function s's last instruction
   DWARF5 2.17.2: the address a range ends at */
static void debug_function_end_append(const cc::Unit *c, common::Buffer *b,
                                      uint32_t s)
{
    const char *end = ".Lfe";

    if (target_is_x64(c))
        end = ".Lfunc_end";
    common::buffer_format_append(b, "%s%u", end, s);
}

/* DWARF5 2.17: the address a DW_AT_low_pc or a range starts at */
void function_begin_append(const cc::Unit *c, common::Buffer *b, uint32_t s)
{
    const char *begin = ".Lfb";

    if (target_is_x64(c))
        begin = ".Lfunc_begin";
    common::buffer_format_append(b, "%s%u", begin, s);
}

/* an entry of tag, with children or not
   DWARF5 2.1: a debugging information entry: its tag and whether it has children (7.5.2) */
static DebugDie debug_die_new(int tag, bool children)
{
    DebugDie d = {};

    d.tag = static_cast<uint16_t>(tag);
    d.children = children;
    return d;
}

/* DWARF5 2.2: an attribute of an entry, with its form (7.5.4) */
static DebugAttribute *debug_die_add(DebugDie *d, int attribute, int form)
{
    DebugAttribute *a = &d->attributes[d->count++];

    a->attribute = static_cast<uint16_t>(attribute);
    a->form = static_cast<uint8_t>(form);
    return a;
}

static void debug_die_number(DebugDie *d, int attribute, int form,
                             uint64_t value)
{
    debug_die_add(d, attribute, form)->number = value;
}

/* a name of length bytes (the intern table's strings end at their length)
   DWARF5 7.5.5, class string: DW_FORM_string, inline and null-terminated */
static void debug_die_text(DebugDie *d, int attribute, const char *text,
                           size_t length)
{
    DebugAttribute *a = debug_die_add(d, attribute, dwarf::DW_FORM_string);

    a->text = text;
    a->number = length;
}

static void debug_die_identifier(DebugDie *d, uint32_t name)
{
    if (name)
        debug_die_text(d, dwarf::DW_AT_name, port::intern_ents[name].s,
                       port::intern_ents[name].len);
}

/* DWARF5 7.5.3: the abbreviation code of d's shape (code 1 is the compile unit's)
   DWARF5 7.5.3: an abbreviation declaration is (code, tag, children, (attribute, form)*);
   entries of one shape share it */
static uint32_t debug_abbreviation_declaration_find(DebugWriter *w,
                                                    const DebugDie *d)
{
    for (uint32_t i = 0; i < w->shape_count; i++) {
        const DebugDie *s = &w->shapes[i];
        bool same = s->tag == d->tag && s->children == d->children &&
                    s->count == d->count;

        for (int k = 0; same && k < d->count; k++)
            same = s->attributes[static_cast<size_t>(k)].attribute ==
                       d->attributes[static_cast<size_t>(k)].attribute &&
                   s->attributes[static_cast<size_t>(k)].form ==
                       d->attributes[static_cast<size_t>(k)].form;
        if (same)
            return i + 2;
    }
    if (w->shape_count == DebugShapes)
        VBUG("too many shapes of debug entries");
    w->shapes[w->shape_count++] = *d;
    return w->shape_count + 1;
}

/* DWARF5 7.5.2: an entry is its abbreviation code (uleb128), then the values in the
   declaration's order, each encoded by its form (7.5.5) */
/* TEXT, the start of a debug section or what subtracts it, for Mach-O: there an
   offset in another section is a difference, which the assembler resolves; ELF
   and COFF relocate against the label */
static const char *debug_section_start(const cc::Unit *c, const char *text)
{
    if (target_is_darwin(c))
        return text;
    return "";
}

static void debug_die_write(DebugWriter *w, const DebugDie *d)
{
    common::Buffer *b = w->b;

    common::buffer_format_append(b, "\t.uleb128\t%u\n",
                                 debug_abbreviation_declaration_find(w, d));
    for (const auto &attribute :
         common::vspan(d->attributes.data(), d->count)) {
        const DebugAttribute *a = &attribute;

        switch (a->form) {
        case dwarf::DW_FORM_string:
            common::vtext_string_append(b, "\t.asciz\t\"");
            for (auto entry : common::vspan(a->text, a->number)) {
                if (entry == '"' || entry == '\\')
                    common::vtext_char_append(b, '\\');
                common::vtext_char_append(b, entry);
            }
            common::vtext_string_append(b, "\"\n");
            break;
        case dwarf::DW_FORM_flag:
            common::buffer_format_append(
                b, "\t.byte\t%llu\n",
                static_cast<unsigned long long>(a->number));
            break;
        case dwarf::DW_FORM_udata:
            common::buffer_format_append(
                b, "\t.uleb128\t%llu\n",
                static_cast<unsigned long long>(a->number));
            break;
        case dwarf::DW_FORM_sdata:
            common::buffer_format_append(b, "\t.sleb128\t%lld\n",
                                         static_cast<long long>(a->number));
            break;
        case dwarf::DW_FORM_ref4:
            common::buffer_format_append(
                b, "\t.%s\t.Ldbg_t%llu-.Ldbg_cu\n", w->word,
                static_cast<unsigned long long>(a->number));
            break;
        case dwarf::DW_FORM_addr: /* a function's start */
            common::buffer_format_append(b, "\t.%s\t", w->quad);
            codegen::function_begin_append(w->c, b,
                                           static_cast<uint32_t>(a->number));
            common::vtext_char_append(b, '\n');
            break;
        case DebugFormLength: /* its length, or its end below DWARF 4 */
        case DebugFormEnd:
            if (a->form == DebugFormLength)
                common::buffer_format_append(b, "\t.%s\t", w->word);
            else
                common::buffer_format_append(b, "\t.%s\t", w->quad);
            debug_function_end_append(w->c, b,
                                      static_cast<uint32_t>(a->number));
            if (a->form == DebugFormLength) {
                common::vtext_char_append(b, '-');
                codegen::function_begin_append(
                    w->c, b, static_cast<uint32_t>(a->number));
            }
            common::vtext_char_append(b, '\n');
            break;
        case DebugFormFrameRegister: /* DW_OP_reg0 + n, or the CFA */
            if (target_is_wasm(w->c))
                /* DW_OP_WASM_location, a local; DW_OP_stack_value */
                common::buffer_format_append(
                    b, "\t.byte\t4, 237, 0, %llu, 159\n",
                    static_cast<unsigned long long>(a->number));
            else if (a->number == CODEGEN_DEBUG_CFA_FRAME_BASE)
                common::buffer_format_append(b, "\t.byte\t1, %u\n",
                                             dwarf::DW_OP_call_frame_cfa);
            else
                common::buffer_format_append(
                    b, "\t.byte\t1, %u\n",
                    dwarf::DW_OP_reg0 + static_cast<unsigned>(a->number));
            break;
        case DebugFormThread:
            common::buffer_format_append(b, "\t.byte\t10, %u\n",
                                         dwarf::DW_OP_const8u);
            common::buffer_format_append(b, "\t.%s\t", w->quad);
            codegen_symbol_name_append(w->c, b,
                                       static_cast<uint32_t>(a->number));
            if (target_is_darwin(w->c)) {
                /* (the address of its descriptor) */
                common::buffer_format_append(b, "\n\t.byte\t%u\n",
                                             dwarf::DW_OP_form_tls_address);
                break;
            }
            if (!target_is_windows(w->c))
                common::vtext_string_append(b, "@DTPOFF");
            common::buffer_format_append(b, "\n\t.byte\t%u\n",
                                         dwarf::DW_OP_GNU_push_tls_address);
            break;
        case DebugFormAbstract:
            common::buffer_format_append(
                b, "\t.%s\t.Ldbg_a%llu-.Ldbg_cu\n", w->word,
                static_cast<unsigned long long>(a->number));
            break;
        case DebugFormRanges:
            common::buffer_format_append(
                b, "\t.%s\t.Ldbg_il%llu%s\n", w->offset,
                static_cast<unsigned long long>(a->number),
                debug_section_start(w->c, "-.Lsection_ranges"));
            break;
        case DebugFormLocationList:
            common::buffer_format_append(
                b, "\t.%s\t.Ldbg_ll%llu%s\n", w->offset,
                static_cast<unsigned long long>(a->number),
                debug_section_start(w->c, "-.Lsection_loc"));
            break;
        case DebugFormRow: {
            auto function = static_cast<uint32_t>(a->number >> 32);
            auto row = static_cast<uint32_t>(a->number);

            common::buffer_format_append(b, "\t.%s\t", w->quad);
            if (row == UINT32_MAX)
                debug_function_end_append(w->c, b, function);
            else
                common::buffer_format_append(b, ".Ldbg_r%u_%u", function, row);
            common::vtext_char_append(b, '\n');
            break;
        }
        case DebugFormRegisterOffset: {
            int64_t offset = static_cast<int64_t>(a->number) >> 8;
            auto bytes =
                static_cast<unsigned>(common::leb128_signed_length(offset));
            common::buffer_format_append(
                b, "\t.byte\t%u, %u\n\t.sleb128\t%lld\n", bytes + 1,
                dwarf::DW_OP_breg0 + static_cast<unsigned>(a->number & 0xff),
                static_cast<long long>(offset));
            break;
        }
        case DebugFormFrameIndirect:
        case DebugFormFrameOffset: { /* DW_OP_fbreg */
            auto offset = static_cast<int64_t>(a->number);
            auto bytes =
                static_cast<unsigned>(common::leb128_signed_length(offset));
            bool indirect = a->form == DebugFormFrameIndirect;

            common::buffer_format_append(
                b, "\t.byte\t%u, %u\n\t.sleb128\t%lld\n", bytes + 1 + indirect,
                dwarf::DW_OP_fbreg, static_cast<long long>(offset));
            if (indirect)
                common::buffer_format_append(b, "\t.byte\t%u\n",
                                             dwarf::DW_OP_deref);
            break;
        }
        case DebugFormMember:
            common::buffer_format_append(
                b, "\t.%s\t.Ldbg_m%llu-.Ldbg_cu\n", w->word,
                static_cast<unsigned long long>(a->number));
            break;
        case DebugFormVirtualBase: {
            /* DW_OP_dup, deref (the virtual table), constu N, minus, deref
               (the base's offset), plus */
            auto bytes = static_cast<unsigned>(
                common::leb128_unsigned_length(a->number));
            common::buffer_format_append(
                b,
                "\t.byte\t%u, %u, %u, %u\n\t.uleb128\t%llu\n"
                "\t.byte\t%u, %u, %u\n",
                bytes + 6, dwarf::DW_OP_dup, dwarf::DW_OP_deref,
                dwarf::DW_OP_constu, static_cast<unsigned long long>(a->number),
                dwarf::DW_OP_minus, dwarf::DW_OP_deref, dwarf::DW_OP_plus);
            break;
        }
        case DebugFormSymbol: /* DW_OP_addr */
            common::buffer_format_append(b, "\t.byte\t%u, %u\n\t.%s\t",
                                         debug_address_bytes(w->c) + 1,
                                         dwarf::DW_OP_addr, w->quad);
            codegen_symbol_name_append(w->c, b,
                                       static_cast<uint32_t>(a->number));
            common::vtext_char_append(b, '\n');
            break;
        default:
            VBUG("a debug entry's form");
        }
    }
}

/* DWARF5 2.3: a null entry (abbreviation code 0) ends a chain of siblings */
static void debug_children_end(DebugWriter *w)
{
    common::vtext_string_append(w->b, "\t.byte\t0\n");
}

/* opens the namespace entries of scope ("a::b", an unnamed one "?", an inline one "+b"; 0: none), returning how many
   to close after the entry inside them
   DWARF5 3.2.2: DW_TAG_namespace entries; an unnamed one has no DW_AT_name */
static uint32_t debug_namespace_open(DebugWriter *w, uint32_t scope)
{
    const char *p = nullptr;
    uint32_t depth = 0;

    if (!scope)
        return 0;
    p = w->c->strs[scope - 1].s;
    while (*p) {
        const char *end = strstr(p, "::");
        size_t length = strlen(p);

        if (end)
            length = static_cast<size_t>(end - p);
        DebugDie d = debug_die_new(dwarf::DW_TAG_namespace, true);

        bool inline_ = *p == '+';
        if (inline_) {
            p++;
            length--;
        }
        if (!(length == 1 && *p == '?'))
            debug_die_text(&d, dwarf::DW_AT_name, p, length);
        if (inline_)
            debug_die_number(&d, dwarf::DW_AT_export_symbols,
                             dwarf::DW_FORM_flag, 1);
        debug_die_write(w, &d);
        depth++;
        p += length;
        if (end)
            p += 2;
    }
    return depth;
}

static void debug_namespace_close(DebugWriter *w, uint32_t depth)
{
    while (depth--)
        debug_children_end(w);
}

/* the source's name of a variable: C++'s identifier where its symbol is mangled */
static void debug_die_source_name(cc::Unit *c, DebugDie *d, uint32_t s)
{
    const cc::Attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_name)
        debug_die_text(d, dwarf::DW_AT_name, c->strs[a->debug_name - 1].s,
                       strlen(c->strs[a->debug_name - 1].s));
    else
        debug_die_identifier(d, SymbolInfo::of(c, s, false).name_id);
}

/* the type a debugger is told symbol s has */
static cc::AstQualifiedType debug_type_of(cc::Unit *c, uint32_t s)
{
    const cc::Attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_type)
        return a->debug_type;
    return SymbolInfo::of(c, s, false).type;
}

/* the function type a debugger is told function s has: its own, or the one an analysis whose symbols
   have no types gave it */
static const cc::Ctype *debug_function_type(cc::Unit *c, uint32_t s)
{
    const cc::Attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_type &&
        ast_type(c, a->debug_type)->kind == cc::AstTypeKind::Function)
        return ast_type(c, a->debug_type);
    return ast_type(c, SymbolInfo::of(c, s, false).type);
}

/* the type a debugger is told function s returns */
static cc::AstQualifiedType debug_result_type(cc::Unit *c, uint32_t s)
{
    const cc::Attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_type &&
        ast_type(c, a->debug_type)->kind != cc::AstTypeKind::Function)
        return a->debug_type;
    return debug_function_type(c, s)->base;
}

static uint32_t debug_type_queue(DebugWriter *w, uint32_t *slot, DebugType t)
{
    if (*slot)
        return *slot;
    w->types.push_back(t);
    *slot = w->types.size();
    return *slot;
}

/* the label of the entry of t (as debug_typedef_of names it, 0: by itself), queued when new; 0: void */
static uint32_t debug_type_label(DebugWriter *w, cc::AstQualifiedType t,
                                 uint32_t tdef)
{
    cc::Unit *c = w->c;
    /* the labels by type, and by typedef name */
    uint32_t *slot = &w->type_labels[t];

    if (!tdef && !cc::ast_type_qualifiers(t) &&
        ast_type(c, t)->kind == cc::AstTypeKind::Void &&
        !(ast_type(c, t)->flags & cc::AstTypeFlagAtomic))
        return 0;
    if (tdef & DEBUG_POINTER_TO)
        slot = &w->typedef_pointer_labels[tdef & ~DEBUG_POINTER_TO];
    else if (tdef)
        slot = &w->typedef_labels[tdef];
    return debug_type_queue(
        w, slot, VCC_LITERAL(DebugType, t, tdef, cc::AstDebugKind::Plain));
}

/* DW_AT_type of a declaration: its type, or for a C++ reference (a pointer to C) a reference
   DWARF5 2.7, 5.3: DW_AT_type; a reference type is a type modifier entry */
static void debug_die_declared(DebugWriter *w, DebugDie *d,
                               cc::AstQualifiedType t, uint32_t tdef,
                               cc::AstDebugKind kind)
{
    uint32_t label = 0;

    if ((kind == cc::AstDebugKind::Reference ||
         kind == cc::AstDebugKind::RvalueReference) &&
        ast_type(w->c, t)->kind == cc::AstTypeKind::Pointer)
        label = debug_type_queue(
            w,
            &w->reference_labels[2 * static_cast<size_t>(t) +
                                 (kind == cc::AstDebugKind::RvalueReference)],
            VCC_LITERAL(DebugType, t, 0, kind));
    else
        label = debug_type_label(w, t, tdef);
    if (label)
        debug_die_number(d, dwarf::DW_AT_type, dwarf::DW_FORM_ref4, label);
}

/* the typedef to name a declaration's type by: tdef (the typedef name it was written with) when
   it is the type itself, with DEBUG_POINTER_TO when the type is a pointer to it, else none */
static uint32_t debug_typedef_of(const cc::Unit *c, uint32_t tdef,
                                 cc::AstQualifiedType t)
{
    if (!tdef)
        return 0;
    const cc::AstQualifiedType named = SymbolInfo::of(c, tdef, false).type;
    if (named == t)
        return tdef;
    const cc::Ctype *pointer = ast_type(c, t);
    if (pointer->kind == cc::AstTypeKind::Pointer &&
        !cc::ast_type_qualifiers(t) &&
        !(pointer->flags & cc::AstTypeFlagAtomic) && pointer->base == named)
        return tdef | DEBUG_POINTER_TO;
    return 0;
}

static void debug_die_type(DebugWriter *w, DebugDie *d, cc::AstQualifiedType t,
                           uint32_t tdef)
{
    uint32_t label = debug_type_label(w, t, tdef);

    if (label)
        debug_die_number(d, dwarf::DW_AT_type, dwarf::DW_FORM_ref4, label);
}

/* DWARF5 5.1: DW_TAG_base_type with DW_AT_name, DW_AT_encoding (7.8), DW_AT_byte_size */
static void debug_base_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    struct BaseType {
        const char *name;
        uint8_t encoding;
    };
    static const auto base = common::indexed_table<BaseType,
                                                   cc::AstBasicTypeCount>(
        {{cc::AstTypeKind::Void, {.name = "void", .encoding = 0}},
         {cc::AstTypeKind::Bool,
          {.name = "_Bool", .encoding = dwarf::DW_ATE_boolean}},
         {cc::AstTypeKind::Char,
          {.name = "char", .encoding = dwarf::DW_ATE_signed_char}},
         {cc::AstTypeKind::SignedChar,
          {.name = "signed char", .encoding = dwarf::DW_ATE_signed_char}},
         {cc::AstTypeKind::UnsignedChar,
          {.name = "unsigned char", .encoding = dwarf::DW_ATE_unsigned_char}},
         {cc::AstTypeKind::Short,
          {.name = "short", .encoding = dwarf::DW_ATE_signed}},
         {cc::AstTypeKind::UnsignedShort,
          {.name = "unsigned short", .encoding = dwarf::DW_ATE_unsigned}},
         {cc::AstTypeKind::Int,
          {.name = "int", .encoding = dwarf::DW_ATE_signed}},
         {cc::AstTypeKind::UnsignedInt,
          {.name = "unsigned int", .encoding = dwarf::DW_ATE_unsigned}},
         {cc::AstTypeKind::Long,
          {.name = "long", .encoding = dwarf::DW_ATE_signed}},
         {cc::AstTypeKind::UnsignedLong,
          {.name = "unsigned long", .encoding = dwarf::DW_ATE_unsigned}},
         {cc::AstTypeKind::LongLong,
          {.name = "long long", .encoding = dwarf::DW_ATE_signed}},
         {cc::AstTypeKind::UnsignedLongLong,
          {.name = "unsigned long long", .encoding = dwarf::DW_ATE_unsigned}},
         {cc::AstTypeKind::Int128,
          {.name = "__int128", .encoding = dwarf::DW_ATE_signed}},
         {cc::AstTypeKind::Uint128,
          {.name = "unsigned __int128", .encoding = dwarf::DW_ATE_unsigned}},
         {cc::AstTypeKind::Bfloat16,
          {.name = "__bf16", .encoding = dwarf::DW_ATE_float}},
         {cc::AstTypeKind::Float16,
          {.name = "_Float16", .encoding = dwarf::DW_ATE_float}},
         {cc::AstTypeKind::Float,
          {.name = "float", .encoding = dwarf::DW_ATE_float}},
         {cc::AstTypeKind::Double,
          {.name = "double", .encoding = dwarf::DW_ATE_float}},
         {cc::AstTypeKind::LongDouble,
          {.name = "long double", .encoding = dwarf::DW_ATE_float}},
         {cc::AstTypeKind::Float128,
          {.name = "__float128", .encoding = dwarf::DW_ATE_float}}});
    const cc::Ctype *y = ast_type(w->c, t);
    DebugDie d = debug_die_new(dwarf::DW_TAG_base_type, false);
    int encoding = base[y->kind].encoding;

    /* plain char is unsigned on Linux arm64 */
    if (y->kind == cc::AstTypeKind::Char &&
        w->c->o->target == pp::PpLinuxAarch64)
        encoding = dwarf::DW_ATE_unsigned_char;
    const char *name = base[y->kind].name;
    if (y->kind == cc::AstTypeKind::Bool && w->c->from_ast_builder)
        name = "bool"; /* C++'s */
    debug_die_text(&d, dwarf::DW_AT_name, name, strlen(name));
    debug_die_number(&d, dwarf::DW_AT_encoding, dwarf::DW_FORM_udata,
                     static_cast<uint64_t>(encoding));
    debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata, y->size);
    debug_die_write(w, &d);
}

/* _Complex T, C's struct { T re, im; }: a base type, DW_ATE_complex_float (an integer element:
   clang's DW_ATE_lo_user)
   DWARF5 5.1, table 5.1: a complex type as one base type (DW_ATE_complex_float) */
static void debug_complex_write(DebugWriter *w, cc::AstQualifiedType t)
{
    const cc::Unit *c = w->c;
    const cc::Tag *r = &c->types.tags[ast_type(c, t)->aux];
    DebugDie d = debug_die_new(dwarf::DW_TAG_base_type, false);
    int encoding = dwarf::DW_ATE_complex_float;

    if (ast_type(c, r->f[0].ty)->kind < cc::AstTypeKind::Bfloat16)
        encoding = dwarf::DW_ATE_lo_user; /* clang's integer complex */
    debug_die_text(&d, dwarf::DW_AT_name, "complex", 7);
    debug_die_number(&d, dwarf::DW_AT_encoding, dwarf::DW_FORM_udata,
                     static_cast<uint64_t>(encoding));
    debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata, r->size);
    debug_die_write(w, &d);
}

/* the declaration in its class of the member s defined in this unit: a member function (its object
   parameter artificial) or a static data member
   DWARF5 5.7.7, 5.7.8: a member function's or static data member's declaration in its class */
static void debug_member_write(DebugWriter *w, uint32_t s)
{
    cc::Unit *c = w->c;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const cc::Attrs *a = codegen_symbol_attributes(c, s);
    bool function = y.kind == cc::AstSymbolKind::Function;
    int tag_of = dwarf::DW_TAG_variable;

    if (function)
        tag_of = dwarf::DW_TAG_subprogram;
    else if (w->version < 5)
        tag_of = dwarf::DW_TAG_member;
    const cc::Ctype *type = debug_function_type(c, s);
    DebugDie d = debug_die_new(tag_of, function && type->n);

    common::buffer_format_append(w->b, ".Ldbg_m%u:\n", s);
    debug_die_source_name(c, &d, s);
    if (a->asmname)
        debug_die_text(&d, dwarf::DW_AT_linkage_name, c->strs[a->asmname - 1].s,
                       strlen(c->strs[a->asmname - 1].s));
    else
        debug_die_text(&d, dwarf::DW_AT_linkage_name,
                       port::intern_ents[y.name_id].s,
                       port::intern_ents[y.name_id].len);
    if (function) {
        debug_die_type(w, &d, debug_result_type(c, s), 0);
    } else {
        debug_die_declared(w, &d, debug_type_of(c, s), 0, a->debug_kind);
    }
    debug_die_number(&d, dwarf::DW_AT_declaration, dwarf::DW_FORM_flag, 1);
    debug_die_number(&d, dwarf::DW_AT_external, dwarf::DW_FORM_flag, 1);
    debug_die_write(w, &d);
    if (!function || !type->n)
        return;
    for (uint32_t i = 0; i < type->n; i++) {
        DebugDie p = debug_die_new(dwarf::DW_TAG_formal_parameter, false);
        bool object = false;

        if (!i && y.parameter_count(c)) {
            uint32_t first = y.parameter(c, 0);
            const cc::Attrs *f = codegen_symbol_attributes(c, first);

            object =
                f->debug_name && !strcmp(c->strs[f->debug_name - 1].s, "this");
        }
        debug_die_type(w, &p, c->types.params[type->aux + i], 0);
        if (object)
            debug_die_number(&p, dwarf::DW_AT_artificial, dwarf::DW_FORM_flag,
                             1);
        debug_die_write(w, &p);
    }
    debug_children_end(w);
}

/* a definition of a class's member: its class's entry is queued and will declare it */
static void debug_member_note(DebugWriter *w, uint32_t s,
                              cc::AstQualifiedType debug_class)
{
    w->members.push_back(
        VCC_LITERAL(DebugMember, cc::ast_type_index(debug_class), s));
    debug_type_label(w, debug_class, 0);
}

/* DWARF5 5.1: a character type that is another integer type's in C: UTF's, or wchar_t, of the
   encoding its representation has */
static void debug_character_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    const cc::Unit *c = w->c;
    const cc::Ctype *y = ast_type(c, t);
    const char *name = c->strs[c->types.tags[y->aux].debug_name - 1].s;
    DebugDie d = debug_die_new(dwarf::DW_TAG_base_type, false);
    int encoding = dwarf::DW_ATE_UTF;
    const cc::AstTypeKind kind = ast_type(c, y->base)->kind;

    if (!strcmp(name, "wchar_t")) {
        encoding = dwarf::DW_ATE_signed;
        if (kind == cc::AstTypeKind::UnsignedShort ||
            kind == cc::AstTypeKind::UnsignedInt)
            encoding = dwarf::DW_ATE_unsigned;
    }
    debug_die_text(&d, dwarf::DW_AT_name, name, strlen(name));
    debug_die_number(&d, dwarf::DW_AT_encoding, dwarf::DW_FORM_udata,
                     static_cast<uint64_t>(encoding));
    debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata, y->size);
    debug_die_write(w, &d);
}

static void debug_die_string(const cc::Unit *c, DebugDie *d, int attribute,
                             uint32_t string)
{
    if (string)
        debug_die_text(d, attribute, c->strs[string - 1].s,
                       strlen(c->strs[string - 1].s));
}

/* whether the member called `name` is one this unit defines */
static bool debug_is_defined(cc::Unit *c,
                             common::VspanRange<const DebugMember> defined,
                             uint32_t name)
{
    for (const DebugMember &member : defined) {
        const cc::Attrs *a = codegen_symbol_attributes(c, member.symbol);
        if (a->debug_name &&
            !strcmp(c->strs[a->debug_name - 1].s, c->strs[name - 1].s))
            return true;
    }
    return false;
}

/* DWARF5 2.23: the template arguments of a class, [ext:gnu_dwarf] a pack's and a template's, and
   5.3: the typedefs that are its members */
static void
debug_class_children_write(DebugWriter *w, const cc::Tag *r,
                           common::VspanRange<const DebugMember> defined)
{
    static constexpr auto tags = std::to_array<uint16_t>(
        {dwarf::DW_TAG_template_type_parameter,
         dwarf::DW_TAG_template_value_parameter,
         dwarf::DW_TAG_template_value_parameter,
         dwarf::DW_TAG_GNU_template_template_param,
         dwarf::DW_TAG_GNU_template_parameter_pack, 0, dwarf::DW_TAG_typedef,
         dwarf::DW_TAG_variable, dwarf::DW_TAG_variable});
    cc::Unit *c = w->c;

    for (uint32_t i = 0; i < r->debug_child_count; i++) {
        cc::AstDebugChildWords words{};
        for (uint32_t k = 0; k < words.size(); k++)
            words[k] = c->lists[r->debug_children + i * words.size() + k];
        auto child = std::bit_cast<cc::AstDebugChild>(words);
        if (child.kind == cc::AstDebugChildKind::PackEnd) {
            debug_children_end(w);
            continue;
        }
        bool static_ = child.kind >= cc::AstDebugChildKind::StaticMember;
        if (static_ && debug_is_defined(c, defined, child.name))
            continue;
        int tag = tags[static_cast<size_t>(child.kind)];
        if (static_ && w->version < 5)
            tag = dwarf::DW_TAG_member;
        DebugDie d =
            debug_die_new(tag, child.kind == cc::AstDebugChildKind::PackBegin);

        debug_die_string(c, &d, dwarf::DW_AT_name, child.name);
        debug_die_string(c, &d, dwarf::DW_AT_GNU_template_name,
                         child.template_name);
        if (child.kind != cc::AstDebugChildKind::PackBegin &&
            child.kind != cc::AstDebugChildKind::TemplateParameter)
            debug_die_type(w, &d, child.type, 0);
        if (static_) {
            debug_die_number(&d, dwarf::DW_AT_declaration, dwarf::DW_FORM_flag,
                             1);
            debug_die_number(&d, dwarf::DW_AT_external, dwarf::DW_FORM_flag, 1);
        }
        if (child.kind == cc::AstDebugChildKind::ValueParameter ||
            child.kind == cc::AstDebugChildKind::StaticConstant)
            debug_die_number(&d, dwarf::DW_AT_const_value, dwarf::DW_FORM_sdata,
                             static_cast<uint64_t>(child.high) << 32 |
                                 child.low);
        debug_die_write(w, &d);
    }
}

/* DWARF5 5.7.1: DW_TAG_structure_type and DW_TAG_union_type; 5.7.3 inheritance, 5.7.6 data
   members (DW_AT_data_member_location, DW_AT_data_bit_offset) */
static void debug_structure_or_union_type_write(DebugWriter *w,
                                                cc::AstQualifiedType t)
{
    cc::Unit *c = w->c;
    const cc::Tag *r = &c->types.tags[ast_type(c, t)->aux];
    bool complete = r->flags & cc::AstRecordFlagComplete;
    int kind = dwarf::DW_TAG_structure_type;

    if (r->flags & cc::AstRecordFlagUnion)
        kind = dwarf::DW_TAG_union_type;
    /* 5.7.1: DW_AT_name, DW_AT_byte_size; an incomplete type has DW_AT_declaration (2.13.1) */
    DebugDie d = debug_die_new(kind, complete || r->debug_child_count);

    if (r->debug_name)
        debug_die_text(&d, dwarf::DW_AT_name, c->strs[r->debug_name - 1].s,
                       strlen(c->strs[r->debug_name - 1].s));
    else
        debug_die_identifier(&d, r->name);
    if (complete)
        debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata,
                         r->size);
    else
        debug_die_number(&d, dwarf::DW_AT_declaration, dwarf::DW_FORM_flag, 1);
    debug_die_write(w, &d);
    /* (members are sorted by class: this one's start where the search
       says) */
    uint32_t of = cc::ast_type_index(t), low = 0, high = w->members.size();

    while (low < high) {
        uint32_t middle = low + (high - low) / 2;

        if (w->members[middle].type < of)
            low = middle + 1;
        else
            high = middle;
    }
    uint32_t end = low;
    while (end < w->members.size() && w->members[end].type == of)
        end++;
    auto defined = common::vspan(
        static_cast<const DebugMember *>(w->members.data()) + low, end - low);
    debug_class_children_write(w, r, defined);
    if (!complete) {
        if (r->debug_child_count)
            debug_children_end(w);
        return;
    }
    /* 5.7.6 members and 5.7.3 bases: DW_AT_data_member_location in bytes, a bit field's
       DW_AT_bit_size and DW_AT_data_bit_offset */
    for (const auto &entry : r->fields_range()) {
        const cc::Field *f = &entry;

        if ((f->bitfield && !f->name) ||
            f->debug_kind == cc::AstDebugKind::Hidden)
            continue;
        int tag_of = dwarf::DW_TAG_member;

        if (f->debug_kind == cc::AstDebugKind::Base)
            tag_of = dwarf::DW_TAG_inheritance;
        DebugDie m = debug_die_new(tag_of, false);

        debug_die_identifier(&m, f->name);
        cc::AstQualifiedType type = f->ty;

        if (f->debug_kind == cc::AstDebugKind::Base)
            type = f->debug_base;
        else if (f->debug_type)
            type = f->debug_type;
        debug_die_declared(w, &m, type, debug_typedef_of(c, f->tdef, type),
                           f->debug_kind);
        if (f->bitfield) {
            debug_die_number(&m, dwarf::DW_AT_bit_size, dwarf::DW_FORM_udata,
                             f->width);
            debug_die_number(&m, dwarf::DW_AT_data_bit_offset,
                             dwarf::DW_FORM_udata, f->off);
        } else {
            debug_die_number(&m, dwarf::DW_AT_data_member_location,
                             dwarf::DW_FORM_udata, f->off / 8);
        }
        debug_die_write(w, &m);
    }
    /* 5.7.3: a virtual base: DW_AT_virtuality (2.10), its location an expression */
    for (uint32_t i = 0; i < r->debug_virtual_base_count; i++) {
        const uint32_t *pair = &c->lists[r->debug_virtual_bases + 2 * i];
        DebugDie v = debug_die_new(dwarf::DW_TAG_inheritance, false);

        debug_die_type(w, &v, pair[0], 0);
        debug_die_number(&v, dwarf::DW_AT_data_member_location,
                         DebugFormVirtualBase, pair[1]);
        debug_die_number(&v, dwarf::DW_AT_virtuality, dwarf::DW_FORM_udata, 1);
        debug_die_write(w, &v);
    }
    for (const DebugMember &member : defined)
        debug_member_write(w, member.symbol);
    debug_children_end(w);
}

/* DWARF5 5.9: DW_TAG_enumeration_type with its DW_TAG_enumerator children */
static void debug_enumeration_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    cc::Unit *c = w->c;
    const cc::Ctype *y = ast_type(c, t);
    const cc::Tag *r = &c->types.tags[y->aux];
    DebugDie d = debug_die_new(dwarf::DW_TAG_enumeration_type, true);
    bool negative = false;

    for (uint32_t i = 0; i < r->nenum; i++)
        negative = negative ||
                   SymbolInfo::of(c, c->lists[r->enums + i], false).value < 0;
    if (r->debug_name)
        debug_die_text(&d, dwarf::DW_AT_name, c->strs[r->debug_name - 1].s,
                       strlen(c->strs[r->debug_name - 1].s));
    else
        debug_die_identifier(&d, r->name);
    debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata, y->size);
    debug_die_type(w, &d, y->base, 0);
    if (r->flags & cc::AstRecordFlagEnumScoped)
        debug_die_number(&d, dwarf::DW_AT_enum_class, dwarf::DW_FORM_flag, 1);
    debug_die_write(w, &d);
    for (uint32_t i = 0; i < r->nenum; i++) {
        SymbolInfo s = SymbolInfo::of(c, c->lists[r->enums + i], false);
        DebugDie v = debug_die_new(dwarf::DW_TAG_enumerator, false);
        int form = dwarf::DW_FORM_udata;

        if (negative)
            form = dwarf::DW_FORM_sdata;
        debug_die_identifier(&v, s.name_id);
        debug_die_number(&v, dwarf::DW_AT_const_value, form,
                         static_cast<uint64_t>(s.value));
        debug_die_write(w, &v);
    }
    debug_children_end(w);
}

/* DWARF5 5.5: DW_TAG_array_type, a DW_TAG_subrange_type (5.13) child per dimension */
static void debug_array_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    cc::Unit *c = w->c;
    cc::AstQualifiedType element = t;
    DebugDie d = debug_die_new(dwarf::DW_TAG_array_type, true);

    while (ast_type(c, element)->kind == cc::AstTypeKind::Array)
        element = ast_type(c, element)->base;
    debug_die_type(w, &d, element, 0);
    debug_die_write(w, &d);
    for (cc::AstQualifiedType a = t;
         ast_type(c, a)->kind == cc::AstTypeKind::Array;
         a = ast_type(c, a)->base) {
        const cc::Ctype *y = ast_type(c, a);
        DebugDie r = debug_die_new(dwarf::DW_TAG_subrange_type, false);

        if (!(y->flags & (cc::AstTypeFlagIncomplete | cc::AstTypeFlagVla)))
            debug_die_number(&r, dwarf::DW_AT_count, dwarf::DW_FORM_udata,
                             y->n);
        debug_die_write(w, &r);
    }
    debug_children_end(w);
}

/* a vector: an array that says it is one (GNU's extension), with its size
   where its lanes do not fill it; one of bool, a bit a lane, as its bytes */
static void debug_vector_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    const cc::Ctype *y = ast_type(w->c, t);
    DebugDie d = debug_die_new(dwarf::DW_TAG_array_type, true);
    DebugDie r = debug_die_new(dwarf::DW_TAG_subrange_type, false);
    uint64_t lanes = y->n;

    cc::AstQualifiedType lane = y->base;

    if (y->ext)
        lanes = y->ext;
    if (ast_type(w->c, y->base)->kind == cc::AstTypeKind::Bool) {
        lane = cc::ast_qualified_type(cc::AstTypeKind::Char, 0);
        lanes = y->size;
    }
    debug_die_number(&d, dwarf::DW_AT_GNU_vector, dwarf::DW_FORM_flag, 1);
    if (lanes * ast_type(w->c, lane)->size != y->size)
        debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata,
                         y->size);
    debug_die_type(w, &d, lane, 0);
    debug_die_write(w, &d);
    debug_die_number(&r, dwarf::DW_AT_count, dwarf::DW_FORM_udata, lanes);
    debug_die_write(w, &r);
    debug_children_end(w);
}

/* DWARF5 5.10: DW_TAG_subroutine_type, its parameters and DW_TAG_unspecified_parameters */
static void debug_subroutine_type_write(DebugWriter *w, cc::AstQualifiedType t)
{
    cc::Unit *c = w->c;
    const cc::Ctype *y = ast_type(c, t);
    DebugDie d = debug_die_new(dwarf::DW_TAG_subroutine_type, true);

    debug_die_type(w, &d, y->base, 0);
    if (!(y->flags & cc::AstTypeFlagNoPrototype))
        debug_die_number(&d, dwarf::DW_AT_prototyped, dwarf::DW_FORM_flag, 1);
    debug_die_write(w, &d);
    for (uint32_t i = 0; i < y->n; i++) {
        DebugDie p = debug_die_new(dwarf::DW_TAG_formal_parameter, false);

        debug_die_type(w, &p, c->types.params[y->aux + i], 0);
        debug_die_write(w, &p);
    }
    if (y->flags & cc::AstTypeFlagVariadic) {
        DebugDie v = debug_die_new(dwarf::DW_TAG_unspecified_parameters, false);

        debug_die_write(w, &v);
    }
    debug_children_end(w);
}

/* a pointer's, a qualified type's or a typedef's entry: tag over the type under it
   DWARF5 5.3 (pointer, reference, const, volatile, restrict, atomic) and 5.4 (typedef):
   one entry over the type under it */
static void debug_type_modifier_write(DebugWriter *w, int kind,
                                      cc::AstQualifiedType under, uint32_t name,
                                      uint64_t size, uint32_t under_tdef = 0)
{
    DebugDie d = debug_die_new(kind, false);

    debug_die_identifier(&d, name);
    if (size)
        debug_die_number(&d, dwarf::DW_AT_byte_size, dwarf::DW_FORM_udata,
                         size);
    debug_die_type(w, &d, under, under_tdef);
    debug_die_write(w, &d);
}

/* DWARF5 chapter 5: the entry for a type, by its kind */
static void debug_type_write(DebugWriter *w, cc::AstQualifiedType t,
                             uint32_t tdef)
{
    cc::Unit *c = w->c;
    const cc::Ctype *y = ast_type(c, t);
    int q = cc::ast_type_qualifiers(t);

    if (w->types[w->writing].reference != cc::AstDebugKind::Plain) {
        int kind = dwarf::DW_TAG_reference_type;

        if (w->types[w->writing].reference == cc::AstDebugKind::RvalueReference)
            kind = dwarf::DW_TAG_rvalue_reference_type;
        debug_type_modifier_write(w, kind, y->base, 0, y->size);
    } else if (tdef & DEBUG_POINTER_TO) {
        debug_type_modifier_write(w, dwarf::DW_TAG_pointer_type, y->base, 0,
                                  y->size, tdef & ~DEBUG_POINTER_TO);
    } else if (tdef) {
        /* the typedef's own qualifiers are in its type already */
        debug_type_modifier_write(w, dwarf::DW_TAG_typedef,
                                  SymbolInfo::of(c, tdef, false).type,
                                  SymbolInfo::of(c, tdef, false).name_id, 0);
    } else if (q & cc::AstQualifierConst) {
        debug_type_modifier_write(
            w, dwarf::DW_TAG_const_type,
            t & ~static_cast<cc::AstQualifiedType>(cc::AstQualifierConst), 0,
            0);
    } else if (q & cc::AstQualifierVolatile) {
        debug_type_modifier_write(
            w, dwarf::DW_TAG_volatile_type,
            t & ~static_cast<cc::AstQualifiedType>(cc::AstQualifierVolatile), 0,
            0);
    } else if (q & cc::AstQualifierRestrict) {
        debug_type_modifier_write(w, dwarf::DW_TAG_restrict_type,
                                  cc::ast_type_unqualified(t), 0, 0);
    } else if (y->flags & cc::AstTypeFlagAtomic) {
        debug_type_modifier_write(w, dwarf::DW_TAG_atomic_type,
                                  cc::ast_qualified_type(y->n, 0), 0, 0);
    } else if (y->kind == cc::AstTypeKind::Pointer) {
        debug_type_modifier_write(w, dwarf::DW_TAG_pointer_type, y->base, 0,
                                  y->size);
    } else if (y->kind == cc::AstTypeKind::Array) {
        debug_array_type_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Vector) {
        debug_vector_type_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Function) {
        debug_subroutine_type_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Struct &&
               (c->types.tags[y->aux].flags & cc::AstRecordFlagComplex)) {
        debug_complex_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Struct ||
               y->kind == cc::AstTypeKind::Union) {
        debug_structure_or_union_type_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Enum &&
               (c->types.tags[y->aux].flags & cc::AstRecordFlagCharacter)) {
        debug_character_type_write(w, t);
    } else if (y->kind == cc::AstTypeKind::Enum) {
        debug_enumeration_type_write(w, t);
    } else if (y->kind <= cc::AstTypeKind::Float128) {
        debug_base_type_write(w, t);
    } else {
        /* _BitInt, scalable types: not described yet */
        DebugDie d = debug_die_new(dwarf::DW_TAG_unspecified_type, false);

        debug_die_text(&d, dwarf::DW_AT_name, "?", 1);
        debug_die_write(w, &d);
    }
}

/* DW_AT_location of s, of static or thread storage; none for a thread's on arm64 Linux, as clang
   DWARF5 4.1: DW_AT_location of static storage: DW_OP_addr, or a thread-local address (2.5.1) */
static void debug_die_storage(DebugWriter *w, DebugDie *d, uint32_t s)
{
    cc::Unit *c = w->c;

    if (!(SymbolInfo::of(c, s, false).flags & cc::AstSymbolFlagThread))
        debug_die_number(d, dwarf::DW_AT_location, DebugFormSymbol, s);
    else if (target_is_x64(c) || target_is_darwin(c))
        debug_die_number(d, dwarf::DW_AT_location, DebugFormThread, s);
}

/* a C object of file scope with storage here: where it is
   DWARF5 4.1: DW_TAG_variable of a file-scope object */
static void debug_global_write(DebugWriter *w, uint32_t s, bool coff)
{
    cc::Unit *c = w->c;
    SymbolInfo y = SymbolInfo::of(c, s, false);

    if (y.kind != cc::AstSymbolKind::Variable || y.local || !y.name_id ||
        (y.flags & cc::AstSymbolFlagNodebug) ||
        codegen_symbol_attributes(c, s)->debug_owner ||
        (coff && (y.flags & cc::AstSymbolFlagWeak)))
        return;
    DebugDie d = debug_die_new(dwarf::DW_TAG_variable, false);

    const cc::Attrs *a = codegen_symbol_attributes(c, s);
    bool member = a->debug_class &&
                  (c->types.tags[ast_type(c, a->debug_class)->aux].flags &
                   cc::AstRecordFlagComplete);
    uint32_t depth = 0;

    if (member) {
        debug_member_note(w, s, a->debug_class);
        debug_die_number(&d, dwarf::DW_AT_specification, DebugFormMember, s);
    } else {
        depth = debug_namespace_open(w, a->debug_scope);
        debug_die_source_name(c, &d, s);
        debug_die_declared(w, &d, debug_type_of(c, s),
                           debug_typedef_of(c, y.typedef_symbol, y.type),
                           a->debug_kind);
        debug_die_number(&d, dwarf::DW_AT_external, dwarf::DW_FORM_flag,
                         y.storage != cc::AstStorageClass::Static);
    }
    debug_die_storage(w, &d, s);
    debug_die_write(w, &d);
    debug_namespace_close(w, depth);
}

/* the entries of every type referred to, those they refer to too */
static void debug_types_write(DebugWriter *w)
{
    for (uint32_t i = 0; i < w->types.size(); i++) {
        DebugType t = w->types[i];

        const cc::Ctype *y = ast_type(w->c, t.type);
        uint32_t depth = 0;

        /* (a class's entry is in its namespaces, its label on the entry) */
        if (t.reference == cc::AstDebugKind::Plain && !t.tdef &&
            !cc::ast_type_qualifiers(t.type) &&
            !(y->flags & cc::AstTypeFlagAtomic) &&
            (y->kind == cc::AstTypeKind::Struct ||
             y->kind == cc::AstTypeKind::Union ||
             y->kind == cc::AstTypeKind::Enum))
            depth =
                debug_namespace_open(w, w->c->types.tags[y->aux].debug_scope);
        common::buffer_format_append(w->b, ".Ldbg_t%u:\n", i + 1);
        w->writing = i;
        debug_type_write(w, t.type, t.tdef);
        debug_namespace_close(w, depth);
    }
}

/* DWARF5 7.5.3: .debug_abbrev: each declaration ends with a (0, 0) pair, the table with code 0 */
static void debug_abbrev_section_write(const DebugWriter *w, common::Buffer *b)
{
    for (uint32_t i = 0; i < w->shape_count; i++) {
        const DebugDie *s = &w->shapes[i];

        common::buffer_format_append(
            b, "\t.uleb128\t%u\n\t.uleb128\t%d\n\t.byte\t%d\n", i + 2, s->tag,
            s->children);
        for (const auto &attribute :
             common::vspan(s->attributes.data(), s->count)) {
            int form = attribute.form;

            if (form == DebugFormLength)
                form = dwarf::DW_FORM_data4;
            else if (form == DebugFormEnd || form == DebugFormRow)
                form = dwarf::DW_FORM_addr;
            else if (form == DebugFormMember || form == DebugFormAbstract)
                form = dwarf::DW_FORM_ref4;
            else if (form == DebugFormRanges || form == DebugFormLocationList) {
                form = dwarf::DW_FORM_data4;
                if (w->version >= 4)
                    form = dwarf::DW_FORM_sec_offset;
            } else if (form >= DebugFormFrameRegister) {
                form = dwarf::DW_FORM_block1;
                if (w->version >= 4)
                    form = dwarf::DW_FORM_exprloc;
            }
            common::buffer_format_append(b, "\t.uleb128\t%d\n\t.uleb128\t%d\n",
                                         attribute.attribute, form);
        }
        common::vtext_string_append(b, "\t.byte\t0, 0\n");
    }
    common::vtext_string_append(b, "\t.byte\t0\n");
}

/*
 * A function's DIE: where it is, what it is called and, in C, its type and parameters.  C: its name
 * in the source.  The other front end (C++, c->describe_location set): the symbol is the mangled
 * linkage name, the source's identifier is attrs' debug_name (0: none, an operator's or a
 * closure's), and its types are not described yet (D4).
 */
namespace
{
/* D5d: the location list of variable s in function's frame, if it has ranges (its number,
   else UINT32_MAX)
   DWARF5 2.6.2: a variable whose location changes takes a location list */
uint32_t debug_loclist_add(DebugWriter *w, uint32_t function,
                           const CodegenDebugFrame *frame, uint32_t s)
{
    if (!frame || !frame->range_count)
        return UINT32_MAX;
    const codegen::DebugRange *ranges = frame->ranges;
    const codegen::DebugRange *first = std::lower_bound(
        ranges, ranges + frame->range_count, s,
        [](const codegen::DebugRange &r, uint32_t x) { return r.symbol < x; });
    const codegen::DebugRange *end = first;

    while (end != ranges + frame->range_count && end->symbol == s)
        end++;
    if (first == end)
        return UINT32_MAX;
    w->location_lists.push_back({.function = function,
                                 .frame = frame,
                                 .first = static_cast<uint32_t>(first - ranges),
                                 .count = static_cast<uint32_t>(end - first)});
    return w->location_lists.size() - 1;
}
} // namespace

/* a parameter or variable: its name, type and, where known, place in the frame (above -O0:
   its location list, function's)
   DWARF5 4.1: DW_TAG_variable or DW_TAG_formal_parameter (3.3.4) */
static void debug_object_write(DebugWriter *w, int tag, uint32_t s,
                               const CodegenDebugLocal *l, uint32_t function,
                               const CodegenDebugFrame *frame)
{
    SymbolInfo y = SymbolInfo::of(w->c, s, false);
    const cc::Attrs *a = codegen_symbol_attributes(w->c, s);
    DebugDie d = debug_die_new(tag, false);

    debug_die_source_name(w->c, &d, s);
    debug_die_declared(w, &d, debug_type_of(w->c, s),
                       debug_typedef_of(w->c, y.typedef_symbol, y.type),
                       a->debug_kind);
    /* 4.1: DW_AT_location: a location list (2.6.2), or one location description (2.6.1)
       relative to the frame base (DW_OP_fbreg) or a register (DW_OP_bregN) */
    if (l && !l->is_placed) {
        uint32_t list = debug_loclist_add(w, function, frame, s);

        if (list != UINT32_MAX)
            debug_die_number(&d, dwarf::DW_AT_location, DebugFormLocationList,
                             list);
    } else if (l) {
        int form = DebugFormFrameOffset;
        auto value = static_cast<uint64_t>(l->offset);

        if (l->is_indirect)
            form = DebugFormFrameIndirect;
        if (l->base_register) {
            form = DebugFormRegisterOffset;
            value = value << 8 | l->base_register;
        }
        debug_die_number(&d, dwarf::DW_AT_location, form, value);
    }
    debug_die_write(w, &d);
}

static bool debug_is_parameter(const cc::Unit *c, uint32_t function, uint32_t s)
{
    SymbolInfo y = SymbolInfo::of(c, function, false);

    for (uint32_t i = 0; i < y.parameter_count(c); i++)
        if (y.parameter(c, i) == s)
            return true;
    return false;
}

/* a constructor or destructor: its variants are several functions of one declaration, which
   classes do not list yet */
static bool debug_is_structor(cc::Unit *c, uint32_t s)
{
    const cc::Attrs *a = codegen_symbol_attributes(c, s);
    const cc::Tag *r = &c->types.tags[ast_type(c, a->debug_class)->aux];
    const char *name = nullptr;

    if (!a->debug_name)
        return true;
    name = c->strs[a->debug_name - 1].s;
    return name[0] == '~' || (strlen(name) == port::intern_ents[r->name].len &&
                              !memcmp(name, port::intern_ents[r->name].s,
                                      port::intern_ents[r->name].len));
}

/* by class, then by symbol: the order does not depend on the sort */
static bool debug_member_before(const DebugMember &x, const DebugMember &y)
{
    if (x.type != y.type)
        return x.type < y.type;
    return x.symbol < y.symbol;
}

/* the first of the static locals of function (they are sorted by function) */
static uint32_t debug_statics_first(const DebugWriter *w, uint32_t function)
{
    uint32_t low = 0, high = w->static_count;

    while (low < high) {
        uint32_t middle = low + (high - low) / 2;

        if (w->statics[middle].type < function)
            low = middle + 1;
        else
            high = middle;
    }
    return low;
}

/* DWARF5 4.1: a function's static local, an entry inside its subprogram */
static void debug_static_write(DebugWriter *w, uint32_t s)
{
    cc::Unit *c = w->c;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    DebugDie d = debug_die_new(dwarf::DW_TAG_variable, false);

    debug_die_source_name(c, &d, s);
    cc::AstQualifiedType type = debug_type_of(c, s);
    debug_die_declared(w, &d, type, debug_typedef_of(c, y.typedef_symbol, type),
                       codegen_symbol_attributes(c, s)->debug_kind);
    debug_die_storage(w, &d, s);
    debug_die_write(w, &d);
}

/* the block of frame that holds what block `scope` declares: itself, or the
   nearest one around it whose rows are known */
static uint32_t debug_scope_of(const CodegenDebugFrame *frame, uint32_t scope)
{
    while (scope && (!frame->scope_count || !frame->scopes[scope].is_ranged)) {
        if (frame->scope_count) {
            scope = frame->scopes[scope].parent;
        } else {
            scope = 0;
        }
    }
    return scope;
}

/* a function's blocks as chains: each block's variables and blocks in order (0 ends a chain; the
   variables are numbered from 1) */
struct DebugTree {
    uint32_t *first_local, *next_local, *first_block, *next_block;
};

static DebugTree debug_tree_make(const cc::Unit *c, uint32_t function,
                                 const CodegenDebugFrame *frame)
{
    size_t blocks = static_cast<size_t>(frame->scope_count) + 1;
    size_t locals = static_cast<size_t>(frame->count) + 1;
    auto *all =
        static_cast<uint32_t *>(calloc(3 * blocks + locals, sizeof(uint32_t)));
    DebugTree t{};

    if (!all)
        common::out_of_memory();
    t.first_local = all;
    t.first_block = all + blocks;
    t.next_block = all + 2 * blocks;
    t.next_local = all + 3 * blocks;
    /* (backwards, so that each chain is in order) */
    for (uint32_t i = frame->count; i; i--) {
        const CodegenDebugLocal *l = &frame->locals[i - 1];
        uint32_t in = debug_scope_of(frame, l->scope);

        if (debug_is_parameter(c, function, l->symbol))
            continue;
        t.next_local[i] = t.first_local[in];
        t.first_local[in] = i;
    }
    for (uint32_t k = frame->scope_count; k; k--) {
        const CodegenDebugScope *s = &frame->scopes[k];
        uint32_t in = debug_scope_of(frame, s->parent);

        if (!s->is_ranged || !s->has_objects)
            continue;
        t.next_block[k] = t.first_block[in];
        t.first_block[in] = k;
    }
    return t;
}

/* the variables block `scope` of function declares, then the blocks in it
   (0: the function itself) */
static void debug_inlined_subroutines_write(DebugWriter *w, uint32_t function,
                                            const codegen::DebugInlineTree *t,
                                            uint32_t node,
                                            const CodegenDebugFrame *frame,
                                            uint32_t block);

/* DWARF5 3.5: DW_TAG_lexical_block */
static void debug_lexical_block_write(DebugWriter *w, uint32_t function,
                                      const CodegenDebugFrame *frame,
                                      const DebugTree *t, uint32_t scope,
                                      const codegen::DebugInlineTree *inlines)
{
    for (uint32_t i = t->first_local[scope]; i; i = t->next_local[i])
        debug_object_write(w, dwarf::DW_TAG_variable,
                           frame->locals[i - 1].symbol, &frame->locals[i - 1],
                           function, frame);
    for (uint32_t k = t->first_block[scope]; k; k = t->next_block[k]) {
        const CodegenDebugScope *s = &frame->scopes[k];
        DebugDie d = debug_die_new(dwarf::DW_TAG_lexical_block, true);

        debug_die_number(&d, dwarf::DW_AT_low_pc, DebugFormRow,
                         static_cast<uint64_t>(function) << 32 | s->first_row);
        debug_die_number(&d, dwarf::DW_AT_high_pc, DebugFormRow,
                         static_cast<uint64_t>(function) << 32 | s->end_row);
        debug_die_write(w, &d);
        debug_lexical_block_write(w, function, frame, t, k, inlines);
        debug_children_end(w);
    }
    if (scope && inlines)
        codegen::debug_inlined_subroutines_write(w, function, inlines, 0, frame,
                                                 scope);
}

/* the address of row (UINT32_MAX: the function's end) */
static void debug_row_address_append(const cc::Unit *c, common::Buffer *b,
                                     uint32_t function, uint32_t row)
{
    if (row == UINT32_MAX)
        debug_function_end_append(c, b, function);
    else
        common::buffer_format_append(b, ".Ldbg_r%u_%u", function, row);
}

static bool debug_inline_has_children(const codegen::DebugInlineTree *t,
                                      uint32_t node)
{
    for (uint32_t k = node + 1; k <= t->count; k++)
        if (t->nodes[k].parent == node && t->nodes[k].range_count)
            return true;
    return false;
}

/* whether scope k is inside scope outer (both of the frame; 0: the function) */
static bool debug_scope_within(const CodegenDebugFrame *frame, uint32_t k,
                               uint32_t outer)
{
    for (uint32_t s = frame->scopes[k].parent; s; s = frame->scopes[s].parent)
        if (s == outer)
            return true;
    return false;
}

/* the block (-O0) an inlined call in the function itself is written in:
   the smallest written one around all its rows, the innermost of equal
   ones (nested blocks with no rows of their own share their ranges)
   (0: the function) */
static uint32_t debug_inline_block(const CodegenDebugFrame *frame,
                                   const codegen::DebugInlineTree *t,
                                   uint32_t node)
{
    const codegen::DebugInlineNode *call = &t->nodes[node];
    uint32_t first = t->ranges[2 * call->first_range];
    uint32_t end = t->ranges[2 * (call->first_range + call->range_count) - 1];
    uint32_t best = 0;

    for (uint32_t k = 1; frame && k <= frame->scope_count; k++) {
        const CodegenDebugScope *s = &frame->scopes[k];

        if (!s->is_ranged || !s->has_objects || s->first_row > first ||
            s->end_row < end)
            continue;
        uint32_t size = s->end_row - s->first_row;
        uint32_t best_size =
            frame->scopes[best].end_row - frame->scopes[best].first_row;
        if (!best || size < best_size ||
            (size == best_size && debug_scope_within(frame, k, best)))
            best = k;
    }
    return best;
}

/* the inlined calls in call `node` of function (0: in the function itself,
   those of block `block`), each a DW_TAG_inlined_subroutine over its rows
   DWARF5 3.3.8.2: a concrete inlined instance, DW_TAG_inlined_subroutine with
   DW_AT_call_file, DW_AT_call_line, DW_AT_call_column */
static void debug_inlined_subroutines_write(DebugWriter *w, uint32_t function,
                                            const codegen::DebugInlineTree *t,
                                            uint32_t node,
                                            const CodegenDebugFrame *frame,
                                            uint32_t block)
{
    /* (a call's calls are numbered after it) */
    for (uint32_t k = node + 1; k <= t->count; k++) {
        const codegen::DebugInlineNode *call = &t->nodes[k];

        if (call->parent != node || !call->range_count)
            continue;
        if (!node && debug_inline_block(frame, t, k) != block)
            continue;
        bool children = debug_inline_has_children(t, k);
        DebugDie d = debug_die_new(dwarf::DW_TAG_inlined_subroutine, children);
        const uint32_t *range = &t->ranges[2 * call->first_range];

        if (!w->abstract_wanted[call->function]) {
            w->abstract_wanted[call->function] = 1;
            w->abstracts.push_back(call->function);
        }
        debug_die_number(&d, dwarf::DW_AT_abstract_origin, DebugFormAbstract,
                         call->function);
        if (call->range_count == 1) {
            debug_die_number(&d, dwarf::DW_AT_low_pc, DebugFormRow,
                             static_cast<uint64_t>(function) << 32 | range[0]);
            debug_die_number(&d, dwarf::DW_AT_high_pc, DebugFormRow,
                             static_cast<uint64_t>(function) << 32 | range[1]);
        } else {
            debug_die_number(&d, dwarf::DW_AT_ranges, DebugFormRanges,
                             w->inline_lists.size());
            w->inline_lists.push_back(
                {.function = function, .tree = t, .node = k});
        }
        if (call->call_line) {
            debug_die_number(&d, dwarf::DW_AT_call_file, dwarf::DW_FORM_udata,
                             call->call_file);
            debug_die_number(&d, dwarf::DW_AT_call_line, dwarf::DW_FORM_udata,
                             call->call_line);
            debug_die_number(&d, dwarf::DW_AT_call_column, dwarf::DW_FORM_udata,
                             call->call_column);
        }
        debug_die_write(w, &d);
        if (children) {
            debug_inlined_subroutines_write(w, function, t, k, frame, 0);
            debug_children_end(w);
        }
    }
}

/* the entry an inlined copy of function refers to: its names, inlined
   DWARF5 3.3.8.1: the abstract instance root, DW_AT_inline; instances refer to it by
   DW_AT_abstract_origin */
static void debug_abstract_instance_write(DebugWriter *w, uint32_t function)
{
    cc::Unit *c = w->c;
    SymbolInfo y = SymbolInfo::of(c, function, false);
    const cc::Attrs *a = codegen_symbol_attributes(c, function);
    DebugDie d = debug_die_new(dwarf::DW_TAG_subprogram, false);

    if (!c->from_ast_builder) {
        debug_die_identifier(&d, y.name_id);
    } else {
        if (a->debug_name)
            debug_die_text(&d, dwarf::DW_AT_name, c->strs[a->debug_name - 1].s,
                           strlen(c->strs[a->debug_name - 1].s));
        if (a->asmname)
            debug_die_text(&d, dwarf::DW_AT_linkage_name,
                           c->strs[a->asmname - 1].s,
                           strlen(c->strs[a->asmname - 1].s));
        else
            debug_die_text(&d, dwarf::DW_AT_linkage_name,
                           port::intern_ents[y.name_id].s,
                           port::intern_ents[y.name_id].len);
    }
    debug_die_number(&d, dwarf::DW_AT_inline, dwarf::DW_FORM_udata,
                     dwarf::DW_INL_inlined);
    common::buffer_format_append(w->b, ".Ldbg_a%u:\n", function);
    debug_die_write(w, &d);
}

/* DWARF5 2.5, 2.6.1: a location expression's bytes: a register, an offset from the frame base, a constant */
static void debug_location_description_append(common::Buffer *b,
                                              const codegen::DebugRange &r,
                                              bool two_byte_length,
                                              const char *half)
{
    std::array<uint8_t, 16> bytes{};
    uint32_t n = 0;

    auto sleb = [&](int64_t v) {
        n += static_cast<uint32_t>(
            common::leb128_signed_store(bytes.data() + n, v));
    };
    switch (r.kind) {
    case codegen::DebugRangeKind::Register:
        if (r.reg < 32) {
            bytes[n++] = static_cast<uint8_t>(dwarf::DW_OP_reg0 + r.reg);
        } else {
            bytes[n++] = dwarf::DW_OP_regx;
            bytes[n++] = r.reg;
            if (r.reg >= 128) {
                bytes[n - 1] = static_cast<uint8_t>(r.reg | 0x80);
                bytes[n++] = static_cast<uint8_t>(r.reg >> 7);
            }
        }
        break;
    case codegen::DebugRangeKind::Frame:
        bytes[n++] = dwarf::DW_OP_fbreg;
        sleb(r.value);
        break;
    case codegen::DebugRangeKind::Constant:
        bytes[n++] = dwarf::DW_OP_consts;
        sleb(r.value);
        bytes[n++] = dwarf::DW_OP_stack_value;
        break;
    }
    /* the length (uleb128 in DWARF 5, here one byte; 2 bytes below), then the expression */
    if (two_byte_length)
        common::buffer_format_append(b, "\t.%s\t%u\n\t.byte\t%u", half, n,
                                     bytes[0]);
    else
        common::buffer_format_append(b, "\t.byte\t%u, %u", n, bytes[0]);
    for (uint32_t i = 1; i < n; i++)
        common::buffer_format_append(b, ", %u", bytes[i]);
    common::vtext_char_append(b, '\n');
}

/* D5d, DWARF5 2.6.2, 7.29: the variables' location lists: .debug_loclists (DW_LLE_start_end, 7), below DWARF 5
   .debug_loc (a base address selection of 0, then begin, end pairs, each with a 2-byte
   expression length) */
static void debug_loclists_write(const DebugWriter *w, common::Buffer *b)
{
    const char *flags = debug_section_flags(w->c);

    if (w->location_lists.empty())
        return;

    if (w->version >= 5)
        common::buffer_format_append(
            b,
            "\t.section\t.debug_loclists,%s\n%s"
            "\t.long\t.Ldbg_loclists_end-.Ldbg_loclists_start\n"
            ".Ldbg_loclists_start:\n\t.short\t5\n\t.byte\t8, 0\n\t.long\t0\n",
            flags, debug_section_start(w->c, ".Lsection_loc:\n"));
    else
        common::buffer_format_append(
            b, "\t.section\t.debug_loc,%s\n%s", flags,
            debug_section_start(w->c, ".Lsection_loc:\n"));
    for (uint32_t i = 0; i < w->location_lists.size(); i++) {
        const DebugWriter::LocationList &l = w->location_lists[i];

        common::buffer_format_append(b, ".Ldbg_ll%u:\n", i);
        if (w->version < 5)
            common::buffer_format_append(b, "\t.%s\t-1\n\t.%s\t0\n", w->quad,
                                         w->quad);
        for (const auto &r :
             common::vspan(l.frame->ranges + l.first, l.count)) {
            /* (below DWARF 4 there is no DW_OP_stack_value, and a bare number would be an
               address: the constant is left out) */
            if (w->version < 4 && r.kind == codegen::DebugRangeKind::Constant)
                continue;
            if (w->version >= 5)
                common::buffer_format_append(b, "\t.byte\t%u\n",
                                             dwarf::DW_LLE_start_end);
            common::buffer_format_append(b, "\t.%s\t", w->quad);
            if (r.is_from_entry)
                codegen::function_begin_append(w->c, b, l.function);
            else
                common::buffer_format_append(b, ".Ldbg_v%u_%u", l.function,
                                             r.start);
            common::buffer_format_append(b, "\n\t.%s\t.Ldbg_v%u_%u\n", w->quad,
                                         l.function, r.end);
            debug_location_description_append(b, r, w->version < 5, w->half);
        }
        if (w->version >= 5)
            common::vtext_string_append(b, "\t.byte\t0\n");
        else
            common::buffer_format_append(b, "\t.%s\t0\n\t.%s\t0\n", w->quad,
                                         w->quad);
    }
    if (w->version >= 5)
        common::vtext_string_append(b, ".Ldbg_loclists_end:\n");
}

/* DWARF5 2.17.3, 7.28: the range lists of the inlined calls written with DW_AT_ranges */
static void debug_rnglists_write(const DebugWriter *w, common::Buffer *b)
{
    for (uint32_t i = 0; i < w->inline_lists.size(); i++) {
        const DebugWriter::InlineList *l = &w->inline_lists[i];
        const codegen::DebugInlineNode *call = &l->tree->nodes[l->node];
        const uint32_t *range = &l->tree->ranges[2 * call->first_range];

        common::buffer_format_append(b, ".Ldbg_il%u:\n", i);
        /* (below DWARF 5: a base address selection, absolute addresses
           after it) */
        if (w->version < 5)
            common::buffer_format_append(b, "\t.%s\t-1\n\t.%s\t0\n", w->quad,
                                         w->quad);
        for (uint32_t r = 0; r < call->range_count; r++) {
            if (w->version >= 5)
                common::buffer_format_append(b, "\t.byte\t%u\n\t.%s\t",
                                             dwarf::DW_RLE_start_end, w->quad);
            else
                common::buffer_format_append(b, "\t.%s\t", w->quad);
            debug_row_address_append(w->c, b, l->function, range[2 * r]);
            common::buffer_format_append(b, "\n\t.%s\t", w->quad);
            debug_row_address_append(w->c, b, l->function, range[2 * r + 1]);
            common::vtext_char_append(b, '\n');
        }
        if (w->version >= 5)
            common::vtext_string_append(b, "\t.byte\t0\n");
        else
            common::buffer_format_append(b, "\t.%s\t0\n\t.%s\t0\n", w->quad,
                                         w->quad);
    }
}

/* DWARF5 3.3: DW_TAG_subprogram with DW_AT_low_pc, DW_AT_high_pc, DW_AT_frame_base, its
   parameters, variables and blocks */
static void debug_subprogram_write(DebugWriter *w, uint32_t function,
                                   int version, const CodegenDebugFrame *frame,
                                   const codegen::DebugInlineTree *inlines)
{
    cc::Unit *c = w->c;
    SymbolInfo y = SymbolInfo::of(c, function, false);
    const cc::Attrs *a = codegen_symbol_attributes(c, function);
    bool other = c->from_ast_builder;
    uint32_t parameters = 0;

    parameters = y.parameter_count(c);
    const cc::Ctype *type = debug_function_type(c, function);
    bool variadic = (type->flags & cc::AstTypeFlagVariadic);
    uint32_t first = debug_statics_first(w, function);
    bool has_statics =
        first < w->static_count && w->statics[first].type == function;
    DebugDie d = debug_die_new(
        dwarf::DW_TAG_subprogram,
        parameters || variadic || (frame && frame->count) || has_statics ||
            (inlines && codegen::debug_inline_has_children(inlines, 0)));

    /* 3.3.1: DW_TAG_subprogram; children when it has parameters (3.3.4), variables, blocks or
       inlined calls */
    /* (a class's member: declared in it, which this definition completes) */
    bool member = a->debug_class &&
                  (c->types.tags[ast_type(c, a->debug_class)->aux].flags &
                   cc::AstRecordFlagComplete) &&
                  !debug_is_structor(c, function);

    /* 2.13.2: a definition completing a declaration refers to it by DW_AT_specification;
       otherwise DW_AT_name, DW_AT_linkage_name (2.22) */
    if (member) {
        debug_member_note(w, function, a->debug_class);
        debug_die_number(&d, dwarf::DW_AT_specification, DebugFormMember,
                         function);
    } else if (!other) {
        debug_die_identifier(&d, y.name_id);
    } else {
        if (a->debug_name)
            debug_die_text(&d, dwarf::DW_AT_name, c->strs[a->debug_name - 1].s,
                           strlen(c->strs[a->debug_name - 1].s));
        if (a->asmname)
            debug_die_text(&d, dwarf::DW_AT_linkage_name,
                           c->strs[a->asmname - 1].s,
                           strlen(c->strs[a->asmname - 1].s));
        else
            debug_die_text(&d, dwarf::DW_AT_linkage_name,
                           port::intern_ents[y.name_id].s,
                           port::intern_ents[y.name_id].len);
    }
    /* 2.17.2: a contiguous range; DWARF 4 and later write DW_AT_high_pc as a length */
    debug_die_number(&d, dwarf::DW_AT_low_pc, dwarf::DW_FORM_addr, function);
    if (version >= 4)
        debug_die_number(&d, dwarf::DW_AT_high_pc, DebugFormLength, function);
    else
        debug_die_number(&d, dwarf::DW_AT_high_pc, DebugFormEnd, function);
    if (!member)
        debug_die_number(&d, dwarf::DW_AT_external, dwarf::DW_FORM_flag,
                         y.storage != cc::AstStorageClass::Static);
    /* 3.3.2: DW_AT_type, the return type; 3.3.1: DW_AT_prototyped */
    if (!member) {
        debug_die_type(w, &d, debug_result_type(c, function), 0);
        if (!(type->flags & cc::AstTypeFlagNoPrototype))
            debug_die_number(&d, dwarf::DW_AT_prototyped, dwarf::DW_FORM_flag,
                             1);
    }
    /* 3.3.5: DW_AT_frame_base, what DW_OP_fbreg is relative to (2.5.1.2) */
    if (frame && frame->frame_register != CODEGEN_DEBUG_NO_FRAME_BASE)
        debug_die_number(&d, dwarf::DW_AT_frame_base, DebugFormFrameRegister,
                         frame->frame_register);
    uint32_t scope = a->debug_scope;

    if (member)
        scope = 0;
    uint32_t depth = debug_namespace_open(w, scope);

    debug_die_write(w, &d);
    /* 3.3.4: the children: the formal parameters in order, then (variadic)
       DW_TAG_unspecified_parameters, blocks (3.5), inlined calls (3.3.8.2) */
    for (uint32_t i = 0; i < parameters; i++) {
        uint32_t p = y.parameter(c, i);
        const CodegenDebugLocal *l = nullptr;

        /* (the parameters are the first the walker noted) */
        for (uint32_t k = 0; frame && !l && k < frame->count; k++)
            if (frame->locals[k].symbol == p)
                l = &frame->locals[k];
        debug_object_write(w, dwarf::DW_TAG_formal_parameter, p, l, function,
                           frame);
    }
    if (variadic) {
        DebugDie v = debug_die_new(dwarf::DW_TAG_unspecified_parameters, false);

        debug_die_write(w, &v);
    }
    if (frame) {
        DebugTree tree = debug_tree_make(c, function, frame);

        debug_lexical_block_write(w, function, frame, &tree, 0, inlines);
        free(tree.first_local);
    }
    if (inlines)
        codegen::debug_inlined_subroutines_write(w, function, inlines, 0, frame,
                                                 0);
    while (first < w->static_count && w->statics[first].type == function)
        debug_static_write(w, w->statics[first++].symbol);
    if (d.children)
        debug_children_end(w);
    debug_namespace_close(w, depth);
}

/* DWARF5 7.5.1.1: the unit header (unit_length, version, unit_type, address_size,
   debug_abbrev_offset), then the DW_TAG_compile_unit entry (3.1.1) */
void codegen_debug_compile_unit_append(cc::Unit *c, common::Buffer *tail,
                                       const CodegenChunk *chunks,
                                       uint32_t chunk_count,
                                       CodegenDebugFrame *const *frames,
                                       codegen::DebugInlineTree *const *inlines)
{
    const cc::Options *o = c->o;
    /* one compile unit over .text: producer, C11, name, its line table, dir, pc range;
			   DWARF 5's unit header has the unit type and the address size before the abbreviations'
			   offset, 4's (and 2's, 3's) after it; below 4 the line table's offset is data4 and the
			   high pc an address */
    /* (x86: .word is 2 bytes there, so .short/.long/.quad; COFF: "dr" sections, section-relative offsets) */
    bool x = has_gnu_directives(c), w = target_is_windows(c);
    int v = dwarf_version(c);
    const char *half = x ? "short" : "hword", *word = x ? "long" : "word",
               *quad = x ? "quad" : "xword";
    /* the bytes of an address (a wasm32 one is a .long) */
    const uint32_t address_size = debug_address_bytes(c);

    if (address_size == 4)
        quad = word;
    const char *offset = nullptr;
    if (w) {
        offset = "secrel32";
    } else {
        offset = word;
    }
    /* COFF: a function outside .text (-ffunction-sections' .text$NAME COMDATs, a section
			   attribute) makes the unit's pc range DW_AT_ranges, one range per function, as clang
			   (a debugger finds the unit of an address by its ranges); not below DWARF 3.  ELF: so
               do these and a function in a COMDAT group (C++ vague linkage); Mach-O: one with a section
       attribute.  WebAssembly: a section each, and an address is one within a function */
    bool ranges = target_is_wasm(c) && v >= 3;

    for (uint32_t i = 0; v >= 3 && i < chunk_count && !ranges; i++) {
        auto s = static_cast<uint32_t>(chunks[i].key >> 1);

        if (!debug_chunk_is_function(c, &chunks[i]))
            continue;
        if (w)
            ranges =
                (o->sections & 1) || codegen_symbol_attributes(c, s)->section;
        else if (target_is_darwin(c))
            ranges = codegen_symbol_attributes(c, s)->section;
        else
            ranges =
                (o->sections & 1) || codegen_symbol_attributes(c, s)->section ||
                SymbolInfo::of(c, s, false).flags & cc::AstSymbolFlagComdat;
    }
    const char *selected = debug_section_flags(c);
    /* DWARF5 7.5.3: the compile unit's abbreviation (code 1), the rest follow */
    unsigned line_table_form = dwarf::DW_FORM_data4;
    if (v >= 4)
        line_table_form = dwarf::DW_FORM_sec_offset;
    unsigned range_attribute = dwarf::DW_AT_high_pc;
    unsigned range_form = dwarf::DW_FORM_addr;
    if (ranges) {
        range_attribute = dwarf::DW_AT_ranges;
        range_form = line_table_form;
    } else if (v >= 4) {
        range_form = dwarf::DW_FORM_data4;
    }
    common::buffer_format_append(
        tail,
        "\t.text\n.Ldbg_text1:\n\t.section\t.debug_abbrev,%s\n.Ldbg_abbrev:\n"
        "\t.byte\t1, %u, 1, %u, %u, %u, %u, %u, %u, %u, "
        "%u, %u, %u, %u, %u, %u, %u, 0, 0\n",
        selected, dwarf::DW_TAG_compile_unit, dwarf::DW_AT_producer,
        dwarf::DW_FORM_string, dwarf::DW_AT_language, dwarf::DW_FORM_data2,
        dwarf::DW_AT_name, dwarf::DW_FORM_string, dwarf::DW_AT_stmt_list,
        line_table_form, dwarf::DW_AT_comp_dir, dwarf::DW_FORM_string,
        dwarf::DW_AT_low_pc, dwarf::DW_FORM_addr, range_attribute, range_form);
    const char *selected_5 = debug_section_flags(c);
    common::buffer_format_append(tail, "\t.section\t.debug_info,%s\n",
                                 selected_5);
    common::buffer_format_append(
        tail,
        ".Ldbg_cu:\n\t.%s\t.Ldbg_cu_end-.Ldbg_cu_start\n.Ldbg_cu_"
        "start:\n\t.%s\t%d\n",
        word, half, v);
    const char *abbreviations = debug_section_start(c, "-.Ldbg_abbrev");
    if (v >= 5)
        common::buffer_format_append(
            tail, "\t.byte\t%u, %u\n\t.%s\t.Ldbg_abbrev%s\n",
            dwarf::DW_UT_compile, address_size, offset, abbreviations);
    else
        common::buffer_format_append(tail,
                                     "\t.%s\t.Ldbg_abbrev%s\n\t.byte\t%u\n",
                                     offset, abbreviations, address_size);
    /* DW_TAG_compile_unit's attributes in the abbreviation's order (3.1.1): DW_AT_producer,
       DW_AT_language (debuggers demangle by it), DW_AT_name, DW_AT_stmt_list, DW_AT_comp_dir,
       DW_AT_low_pc, then DW_AT_high_pc or DW_AT_ranges */
    int language = dwarf::DW_LANG_C11;

    if (c->from_ast_builder)
        language = dwarf::DW_LANG_C_plus_plus_14;
    common::buffer_format_append(
        tail, "\t.byte\t1\n\t.asciz\t\"vcc\"\n\t.%s\t%d\n\t.asciz\t", half,
        language);
    const char *selected_6 = nullptr;
    if (o->dbg_name) {
        selected_6 = o->dbg_name;
    } else {
        selected_6 = "<stdin>";
    }
    codegen_string_quote_append(tail, selected_6);
    common::buffer_format_append(
        tail, "\n\t.%s\t.Lline_table_start0%s\n\t.asciz\t", offset,
        debug_section_start(c, "-.Lsection_line"));
    const char *selected_7 = nullptr;
    if (o->dbg_dir) {
        selected_7 = o->dbg_dir;
    } else {
        selected_7 = ".";
    }
    codegen_string_quote_append(tail, selected_7);
    if (ranges) {
        common::buffer_format_append(
            tail, "\n\t.%s\t0\n\t.%s\t.Ldbg_ranges%s\n", quad, offset,
            debug_section_start(c, "-.Lsection_ranges"));
    } else if (v >= 4 && target_is_darwin(c))
        /* (a constant by its name: the difference reaches over many atoms) */
        common::buffer_format_append(
            tail,
            "\n\t.set\t.Ldbg_text_size, .Ldbg_text1-.Ldbg_text0\n"
            "\t.%s\t.Ldbg_text0\n\t.%s\t.Ldbg_text_size\n",
            quad, word);
    else if (v >= 4)
        common::buffer_format_append(
            tail,
            "\n\t.%s\t.Ldbg_text0\n\t.%s\t.Ldbg_text1-."
            "Ldbg_text0\n",
            quad, word);
    else
        common::buffer_format_append(
            tail, "\n\t.%s\t.Ldbg_text0\n\t.%s\t.Ldbg_text1\n", quad, quad);

    static_assert(sizeof(DebugWriter) < 32768, "on the stack");
    DebugWriter writer = {};

    writer.c = c;
    writer.b = tail;
    writer.word = word;
    writer.half = half;
    writer.quad = quad;
    writer.offset = offset;
    writer.abstract_wanted =
        static_cast<uint8_t *>(calloc(codegen_symbol_count(c), 1));
    if (!writer.abstract_wanted)
        common::out_of_memory();
    writer.version = v;
    writer.type_labels = static_cast<uint32_t *>(
        calloc(static_cast<size_t>(cc::ast_qualified_type(c->types.nty, 0)),
               sizeof(uint32_t)));
    writer.typedef_labels = static_cast<uint32_t *>(
        calloc(codegen_symbol_count(c), sizeof(uint32_t)));
    writer.typedef_pointer_labels = static_cast<uint32_t *>(
        calloc(codegen_symbol_count(c), sizeof(uint32_t)));
    writer.reference_labels = static_cast<uint32_t *>(
        calloc(2 * static_cast<size_t>(cc::ast_qualified_type(c->types.nty, 0)),
               sizeof(uint32_t)));
    if (!writer.type_labels || !writer.typedef_labels ||
        !writer.typedef_pointer_labels || !writer.reference_labels)
        common::out_of_memory();
    /* the static locals with storage here, for their functions' entries
       (a data chunk's key is odd) */
    writer.statics = static_cast<DebugMember *>(
        malloc((static_cast<size_t>(chunk_count) + 1) * sizeof(DebugMember)));
    if (!writer.statics)
        common::out_of_memory();
    for (const auto &chunk : common::vspan(chunks, chunk_count)) {
        uint64_t key = chunk.key;
        auto s = static_cast<uint32_t>(key >> 1);

        if (!(key & 1) || key >= (static_cast<uint64_t>(1) << 62) ||
            !codegen_symbol_attributes(c, s)->debug_owner)
            continue;
        writer.statics[writer.static_count++] = VCC_LITERAL(
            DebugMember, codegen_symbol_attributes(c, s)->debug_owner, s);
    }
    std::sort(writer.statics, writer.statics + writer.static_count,
              debug_member_before);
    for (const auto &chunk : common::vspan(chunks, chunk_count)) {
        auto function = static_cast<uint32_t>(chunk.key >> 1);

        uint64_t key = chunk.key;

        if ((key & 1) && key < (static_cast<uint64_t>(1) << 62))
            debug_global_write(&writer, function, w);
        /* (COFF: a weak function's name is a weak external, whose address in
           the object is not the code's: no entry) */
        if (debug_chunk_is_function(c, &chunk) &&
            !(w && (SymbolInfo::of(c, function, false).flags &
                    cc::AstSymbolFlagWeak))) {
            const CodegenDebugFrame *frame = nullptr;

            if (frames)
                frame = frames[function];
            const codegen::DebugInlineTree *tree = nullptr;

            if (inlines)
                tree = inlines[function];
            debug_subprogram_write(&writer, function, v, frame, tree);
        }
    }
    for (uint32_t i = 0; i < writer.abstracts.size(); i++)
        codegen::debug_abstract_instance_write(&writer, writer.abstracts[i]);
    writer.abstracts.release();
    free(writer.abstract_wanted);
    std::sort(writer.members.begin(), writer.members.end(),
              debug_member_before);
    debug_types_write(&writer);
    writer.types.release();
    free(writer.type_labels);
    free(writer.typedef_labels);
    free(writer.typedef_pointer_labels);
    free(writer.reference_labels);
    writer.members.release();
    free(writer.statics);
    common::vtext_string_append(tail, "\t.byte\t0\n.Ldbg_cu_end:\n");
    const char *selected_8 = debug_section_flags(c);
    common::buffer_format_append(tail, "\t.section\t.debug_abbrev,%s\n",
                                 selected_8);
    debug_abbrev_section_write(&writer, tail);
    if (ranges || !writer.inline_lists.empty()) {
        const char *name = ".debug_ranges", *flags = debug_section_flags(c);

        if (v >= 5)
            name = ".debug_rnglists";
        common::buffer_format_append(
            tail, "\t.section\t%s,%s\n%s", name, flags,
            debug_section_start(c, ".Lsection_ranges:\n"));
        if (v >= 5)
            common::buffer_format_append(
                tail,
                "\t.long\t.Ldbg_rnglists_end-.Ldbg_rnglists_start\n"
                ".Ldbg_rnglists_start:\n\t.short\t5\n\t.byte\t%u, "
                "0\n\t.long\t0\n",
                address_size);
        if (ranges) {
            common::vtext_string_append(tail, ".Ldbg_ranges:\n");
            for (const auto &chunk : common::vspan(chunks, chunk_count)) {
                auto function = static_cast<uint32_t>(chunk.key >> 1);

                if (!debug_chunk_is_function(c, &chunk))
                    continue;
                /* DWARF 5: DW_RLE_start_end; below: a begin, end pair (the base is the unit's 0) */
                static_assert(dwarf::DW_RLE_start_end == 6);
                if (v >= 5)
                    common::vtext_string_append(tail, "\t.byte\t6\n");
                common::buffer_format_append(tail, "\t.%s\t", quad);
                codegen::function_begin_append(c, tail, function);
                common::buffer_format_append(tail, "\n\t.%s\t", quad);
                debug_function_end_append(c, tail, function);
                common::vtext_char_append(tail, '\n');
            }
            if (v >= 5)
                common::vtext_string_append(tail, "\t.byte\t0\n");
            else
                common::buffer_format_append(tail, "\t.%s\t0\n\t.%s\t0\n", quad,
                                             quad);
        }
        codegen::debug_rnglists_write(&writer, tail);
        if (v >= 5)
            common::vtext_string_append(tail, ".Ldbg_rnglists_end:\n");
    }
    writer.inline_lists.release();
    codegen::debug_loclists_write(&writer, tail);
    writer.location_lists.release();
    common::buffer_format_append(
        tail, "\t.section\t.debug_line,%s\n%s.Lline_table_start0:\n",
        debug_section_flags(c), debug_section_start(c, ".Lsection_line:\n"));
}
} // namespace codegen

} // extern "C++"
