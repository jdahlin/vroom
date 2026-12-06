/*
 * debug-unit.cpp: -g: a translation unit's compile unit (.debug_abbrev, .debug_info, the ranges),
 * written after the unit's code as assembler text.  One DW_TAG_compile_unit with a
 * DW_TAG_subprogram per function emitted and the C types their signatures reach
 * (doc/PLAN-debuginfo.md); the line table is the assembler's, from the .loc rows
 * (debug-rows.cpp).  An entry's attributes are collected, then its abbreviation is found or made
 * from their shape; types are queued where referred to and written once, referred to by label.
 */
#include <array>
#include "common/literal.h"
#include "codegen-internal.h"
#include "common/span.h"

enum {
    DEBUG_TAG_ARRAY_TYPE = 0x01,
    DEBUG_TAG_ENUMERATION_TYPE = 0x04,
    DEBUG_TAG_FORMAL_PARAMETER = 0x05,
    DEBUG_TAG_LEXICAL_BLOCK = 0x0b,
    DEBUG_TAG_MEMBER = 0x0d,
    DEBUG_TAG_REFERENCE_TYPE = 0x10,
    DEBUG_TAG_INHERITANCE = 0x1c,
    DEBUG_TAG_RVALUE_REFERENCE_TYPE = 0x42,
    DEBUG_TAG_POINTER_TYPE = 0x0f,
    DEBUG_TAG_STRUCTURE_TYPE = 0x13,
    DEBUG_TAG_SUBROUTINE_TYPE = 0x15,
    DEBUG_TAG_TYPEDEF = 0x16,
    DEBUG_TAG_UNION_TYPE = 0x17,
    DEBUG_TAG_UNSPECIFIED_PARAMETERS = 0x18,
    DEBUG_TAG_SUBRANGE_TYPE = 0x21,
    DEBUG_TAG_BASE_TYPE = 0x24,
    DEBUG_TAG_CONST_TYPE = 0x26,
    DEBUG_TAG_ENUMERATOR = 0x28,
    DEBUG_TAG_SUBPROGRAM = 0x2e,
    DEBUG_TAG_VARIABLE = 0x34,
    DEBUG_TAG_NAMESPACE = 0x39,
    DEBUG_TAG_VOLATILE_TYPE = 0x35,
    DEBUG_TAG_RESTRICT_TYPE = 0x37,
    DEBUG_TAG_UNSPECIFIED_TYPE = 0x3b,
    DEBUG_TAG_ATOMIC_TYPE = 0x47,
};
enum {
    DEBUG_AT_LOCATION = 0x02,
    DEBUG_AT_NAME = 0x03,
    DEBUG_AT_BYTE_SIZE = 0x0b,
    DEBUG_AT_BIT_SIZE = 0x0d,
    DEBUG_AT_LOW_PC = 0x11,
    DEBUG_AT_HIGH_PC = 0x12,
    DEBUG_AT_CONST_VALUE = 0x1c,
    DEBUG_AT_PROTOTYPED = 0x27,
    DEBUG_AT_COUNT = 0x37,
    DEBUG_AT_DATA_MEMBER_LOCATION = 0x38,
    DEBUG_AT_DECLARATION = 0x3c,
    DEBUG_AT_ENCODING = 0x3e,
    DEBUG_AT_EXTERNAL = 0x3f,
    DEBUG_AT_FRAME_BASE = 0x40,
    DEBUG_AT_TYPE = 0x49,
    DEBUG_AT_DATA_BIT_OFFSET = 0x6b,
    DEBUG_AT_ARTIFICIAL = 0x34,
    DEBUG_AT_SPECIFICATION = 0x47,
    DEBUG_AT_VIRTUALITY = 0x4c,
    DEBUG_AT_ENUM_CLASS = 0x6d,
    DEBUG_AT_LINKAGE_NAME = 0x6e,
};
/* DWARF's forms, and two that are written otherwise: a function's length (data4) and, below
   DWARF 4, its end (addr) */
enum {
    DEBUG_FORM_ADDRESS = 0x01,
    DEBUG_FORM_STRING = 0x08,
    DEBUG_FORM_FLAG = 0x0c,
    DEBUG_FORM_SDATA = 0x0d,
    DEBUG_FORM_UDATA = 0x0f,
    DEBUG_FORM_REFERENCE = 0x13, /* ref4 */
    DEBUG_FORM_LENGTH = 0xf0,
    DEBUG_FORM_END = 0xf1,
    /* expressions (exprloc, below DWARF 4 block1): a register as the frame base, an offset from
       the frame base, a symbol's address */
    DEBUG_FORM_FRAME_REGISTER = 0xf2,
    DEBUG_FORM_FRAME_OFFSET = 0xf3,
    DEBUG_FORM_SYMBOL = 0xf4,
    DEBUG_FORM_MEMBER = 0xf5, /* ref4: a member's declaration in its class */
    /* an expression: from an object's address, that of its virtual base */
    DEBUG_FORM_VIRTUAL_BASE = 0xf6,
    /* DW_OP_fbreg, DW_OP_deref: the frame slot holds the address */
    DEBUG_FORM_FRAME_INDIRECT = 0xf7,
    /* DW_OP_bregN: an offset (number >> 8) from register N (number & 0xff) */
    DEBUG_FORM_REGISTER_OFFSET = 0xf8,
    /* the address of a line row's label: number is function << 32 | row,
       row UINT32_MAX the function's end */
    DEBUG_FORM_ROW = 0xf9,
    /* DW_OP_const8u its offset in the thread block (COFF: its address in
       .tls, as clang writes it), DW_OP_GNU_push_tls_address */
    DEBUG_FORM_THREAD = 0xfa,
};
enum { DEBUG_ATTRIBUTES = 8, DEBUG_SHAPES = 96 };

struct debug_attribute {
    uint16_t attribute;
    uint8_t form;
    const char *text; /* DEBUG_FORM_STRING, of number bytes */
    uint64_t number;  /* the value, type label or function symbol */
};

struct debug_die {
    uint16_t tag;
    bool children;
    uint8_t count;
    debug_attribute attributes[DEBUG_ATTRIBUTES];
};

struct debug_type {
    cc::ast_qualified_type type;
    uint32_t tdef;
    uint8_t reference; /* AST_DEBUG_*REFERENCE: the pointer type is one */
};

struct debug_member {
    uint32_t type; /* its class's type index */
    uint32_t symbol;
};

struct debug_writer {
    cc::Context *c;
    common::tbuf *b;
    const char *word, *quad;
    std::array<debug_die, DEBUG_SHAPES> shapes;
    uint32_t shape_count;
    int version;
    debug_type *types; /* label i + 1's */
    uint32_t type_count, type_capacity;
    uint32_t writing; /* the queued type being written */
    uint32_t *type_labels,
        *typedef_labels;        /* by qualified type, by sym; 0: none yet */
    uint32_t *reference_labels; /* by qualified type, two per: & and && */
    debug_member *members; /* the member functions and static members defined
                          here, declared in their classes */
    uint32_t member_count, member_capacity;
    debug_member *statics; /* the static locals here, by their function */
    uint32_t static_count;
};

static bool debug_chunk_is_function(const cc::Context *c,
                                    const codegen_chunk *chunk)
{
    uint64_t key = chunk->key;

    return !(key & 1) && key < (static_cast<uint64_t>(1) << 62) &&
           c->syms[key >> 1].kind == cc::AST_SYMBOL_FUNCTION;
}

/* "NAME, the label after function s's last instruction */
static void debug_function_end_append(const cc::Context *c, common::tbuf *b,
                                      uint32_t s)
{
    const char *end = ".Lfe";

    if (CODEGEN_IS_X64(c))
        end = ".Lfunc_end";
    common::vtext_format_append(b, "%s%u", end, s);
}

/* an entry of tag, with children or not */
static debug_die debug_die_new(int tag, bool children)
{
    debug_die d = {};

    d.tag = static_cast<uint16_t>(tag);
    d.children = children;
    return d;
}

static debug_attribute *debug_die_add(debug_die *d, int attribute, int form)
{
    debug_attribute *a = &d->attributes[d->count++];

    a->attribute = static_cast<uint16_t>(attribute);
    a->form = static_cast<uint8_t>(form);
    return a;
}

static void debug_die_number(debug_die *d, int attribute, int form,
                             uint64_t value)
{
    debug_die_add(d, attribute, form)->number = value;
}

/* a name of length bytes (the intern table's strings end at their length) */
static void debug_die_text(debug_die *d, int attribute, const char *text,
                           size_t length)
{
    debug_attribute *a = debug_die_add(d, attribute, DEBUG_FORM_STRING);

    a->text = text;
    a->number = length;
}

static void debug_die_identifier(debug_die *d, uint32_t name)
{
    if (name)
        debug_die_text(d, DEBUG_AT_NAME, common::intern_ents[name].s,
                       common::intern_ents[name].len);
}

/* the abbreviation code of d's shape (code 1 is the compile unit's) */
static uint32_t debug_abbreviation_find(debug_writer *w, const debug_die *d)
{
    for (uint32_t i = 0; i < w->shape_count; i++) {
        const debug_die *s = &w->shapes[i];
        bool same = s->tag == d->tag && s->children == d->children &&
                    s->count == d->count;

        for (int k = 0; same && k < d->count; k++)
            same = s->attributes[k].attribute == d->attributes[k].attribute &&
                   s->attributes[k].form == d->attributes[k].form;
        if (same)
            return i + 2;
    }
    if (w->shape_count == DEBUG_SHAPES)
        VBUG("too many shapes of debug entries");
    w->shapes[w->shape_count++] = *d;
    return w->shape_count + 1;
}

static void debug_die_write(debug_writer *w, const debug_die *d)
{
    common::tbuf *b = w->b;

    common::vtext_format_append(b, "\t.uleb128\t%u\n",
                                debug_abbreviation_find(w, d));
    for (auto &attribute : common::vspan(d->attributes, d->count)) {
        const debug_attribute *a = &attribute;

        switch (a->form) {
        case DEBUG_FORM_STRING:
            common::vtext_string_append(b, "\t.asciz\t\"");
            for (auto entry : common::vspan(a->text, a->number)) {
                if (entry == '"' || entry == '\\')
                    common::vtext_char_append(b, '\\');
                common::vtext_char_append(b, entry);
            }
            common::vtext_string_append(b, "\"\n");
            break;
        case DEBUG_FORM_FLAG:
            common::vtext_format_append(
                b, "\t.byte\t%llu\n",
                static_cast<unsigned long long>(a->number));
            break;
        case DEBUG_FORM_UDATA:
            common::vtext_format_append(
                b, "\t.uleb128\t%llu\n",
                static_cast<unsigned long long>(a->number));
            break;
        case DEBUG_FORM_SDATA:
            common::vtext_format_append(b, "\t.sleb128\t%lld\n",
                                        static_cast<long long>(a->number));
            break;
        case DEBUG_FORM_REFERENCE:
            common::vtext_format_append(
                b, "\t.%s\t.Ldbg_t%llu-.Ldbg_cu\n", w->word,
                static_cast<unsigned long long>(a->number));
            break;
        case DEBUG_FORM_ADDRESS: /* a function's start */
            common::vtext_format_append(b, "\t.%s\t", w->quad);
            codegen_symbol_name_append(w->c, b,
                                       static_cast<uint32_t>(a->number));
            common::vtext_char_append(b, '\n');
            break;
        case DEBUG_FORM_LENGTH: /* its length, or its end below DWARF 4 */
        case DEBUG_FORM_END:
            if (a->form == DEBUG_FORM_LENGTH)
                common::vtext_format_append(b, "\t.%s\t", w->word);
            else
                common::vtext_format_append(b, "\t.%s\t", w->quad);
            debug_function_end_append(w->c, b,
                                      static_cast<uint32_t>(a->number));
            if (a->form == DEBUG_FORM_LENGTH) {
                common::vtext_char_append(b, '-');
                codegen_symbol_name_append(w->c, b,
                                           static_cast<uint32_t>(a->number));
            }
            common::vtext_char_append(b, '\n');
            break;
        case DEBUG_FORM_FRAME_REGISTER: /* DW_OP_reg0 + n */
            common::vtext_format_append(
                b, "\t.byte\t1, %u\n", 0x50 + static_cast<unsigned>(a->number));
            break;
        case DEBUG_FORM_THREAD:
            common::vtext_string_append(b, "\t.byte\t10, 14\n");
            common::vtext_format_append(b, "\t.%s\t", w->quad);
            codegen_symbol_name_append(w->c, b,
                                       static_cast<uint32_t>(a->number));
            if (!CODEGEN_IS_WIN64(w->c))
                common::vtext_string_append(b, "@DTPOFF");
            common::vtext_string_append(b, "\n\t.byte\t224\n");
            break;
        case DEBUG_FORM_ROW: {
            auto function = static_cast<uint32_t>(a->number >> 32);
            auto row = static_cast<uint32_t>(a->number);

            common::vtext_format_append(b, "\t.%s\t", w->quad);
            if (row == UINT32_MAX)
                debug_function_end_append(w->c, b, function);
            else
                common::vtext_format_append(b, ".Ldbg_r%u_%u", function, row);
            common::vtext_char_append(b, '\n');
            break;
        }
        case DEBUG_FORM_REGISTER_OFFSET: {
            int64_t offset = static_cast<int64_t>(a->number) >> 8;
            unsigned bytes = 1;

            for (int64_t v = offset; v < -64 || v > 63; v >>= 7)
                bytes++;
            common::vtext_format_append(
                b, "\t.byte\t%u, %u\n\t.sleb128\t%lld\n", bytes + 1,
                0x70 + static_cast<unsigned>(a->number & 0xff),
                static_cast<long long>(offset));
            break;
        }
        case DEBUG_FORM_FRAME_INDIRECT:
        case DEBUG_FORM_FRAME_OFFSET: { /* DW_OP_fbreg */
            auto offset = static_cast<int64_t>(a->number);
            unsigned bytes = 1;

            for (int64_t v = offset; v < -64 || v > 63; v >>= 7)
                bytes++;
            bool indirect = a->form == DEBUG_FORM_FRAME_INDIRECT;

            common::vtext_format_append(
                b, "\t.byte\t%u, 145\n\t.sleb128\t%lld\n", bytes + 1 + indirect,
                static_cast<long long>(offset));
            if (indirect)
                common::vtext_string_append(b, "\t.byte\t6\n");
            break;
        }
        case DEBUG_FORM_MEMBER:
            common::vtext_format_append(
                b, "\t.%s\t.Ldbg_m%llu-.Ldbg_cu\n", w->word,
                static_cast<unsigned long long>(a->number));
            break;
        case DEBUG_FORM_VIRTUAL_BASE: {
            /* DW_OP_dup, deref (the virtual table), constu N, minus, deref
               (the base's offset), plus */
            unsigned bytes = 1;

            for (uint64_t v = a->number; v > 127; v >>= 7)
                bytes++;
            common::vtext_format_append(
                b,
                "\t.byte\t%u, 18, 6, 16\n\t.uleb128\t%llu\n"
                "\t.byte\t28, 6, 34\n",
                bytes + 6, static_cast<unsigned long long>(a->number));
            break;
        }
        case DEBUG_FORM_SYMBOL: /* DW_OP_addr */
            common::vtext_format_append(b, "\t.byte\t9, 3\n\t.%s\t", w->quad);
            codegen_symbol_name_append(w->c, b,
                                       static_cast<uint32_t>(a->number));
            common::vtext_char_append(b, '\n');
            break;
        default:
            VBUG("a debug entry's form");
        }
    }
}

static void debug_children_end(debug_writer *w)
{
    common::vtext_string_append(w->b, "\t.byte\t0\n");
}

/* opens the namespace entries of scope ("a::b", an unnamed one "?"; 0: none), returning how many
   to close after the entry inside them */
static uint32_t debug_scope_open(debug_writer *w, uint32_t scope)
{
    const char *p;
    uint32_t depth = 0;

    if (!scope)
        return 0;
    p = w->c->strs[scope - 1].s;
    while (*p) {
        const char *end = strstr(p, "::");
        size_t length = strlen(p);

        if (end)
            length = static_cast<size_t>(end - p);
        debug_die d = debug_die_new(DEBUG_TAG_NAMESPACE, true);

        if (!(length == 1 && *p == '?'))
            debug_die_text(&d, DEBUG_AT_NAME, p, length);
        debug_die_write(w, &d);
        depth++;
        p += length;
        if (end)
            p += 2;
    }
    return depth;
}

static void debug_scope_close(debug_writer *w, uint32_t depth)
{
    while (depth--)
        debug_children_end(w);
}

/* the source's name of a variable: C++'s identifier where its symbol is mangled */
static void debug_die_source_name(cc::Context *c, debug_die *d, uint32_t s)
{
    const attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_name)
        debug_die_text(d, DEBUG_AT_NAME, c->strs[a->debug_name - 1].s,
                       strlen(c->strs[a->debug_name - 1].s));
    else
        debug_die_identifier(d, c->syms[s].name);
}

/* the type a debugger is told symbol s has */
static cc::ast_qualified_type debug_type_of(cc::Context *c, uint32_t s)
{
    const attrs *a = codegen_symbol_attributes(c, s);

    if (a->debug_type)
        return a->debug_type;
    return c->syms[s].ty;
}

static uint32_t debug_type_queue(debug_writer *w, uint32_t *slot, debug_type t)
{
    if (*slot)
        return *slot;
    if (w->type_count == w->type_capacity) {
        w->type_capacity = 2 * w->type_capacity + 64;
        w->types = static_cast<debug_type *>(
            realloc(w->types, w->type_capacity * sizeof *w->types));
        if (!w->types)
            common::out_of_memory();
    }
    w->types[w->type_count++] = t;
    *slot = w->type_count;
    return *slot;
}

/* the label of the entry of t (as the typedef named tdef, 0: none), queued when new; 0: void */
static uint32_t debug_type_label(debug_writer *w, cc::ast_qualified_type t,
                                 uint32_t tdef)
{
    cc::Context *c = w->c;
    /* the labels by type, and by typedef name */
    uint32_t *slot = &w->type_labels[t];

    if (!tdef && !AST_QUALIFIED_TYPE_QUALIFIERS(t) &&
        T(c, t)->kind == cc::AST_TYPE_VOID &&
        !(T(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC))
        return 0;
    if (tdef)
        slot = &w->typedef_labels[tdef];
    return debug_type_queue(
        w, slot, VCC_LITERAL(debug_type, t, tdef, cc::AST_DEBUG_PLAIN));
}

/* DW_AT_type of a declaration: its type, or for a C++ reference (a pointer to C) a reference */
static void debug_die_declared(debug_writer *w, debug_die *d,
                               cc::ast_qualified_type t, uint32_t tdef,
                               int kind)
{
    uint32_t label;

    if ((kind == cc::AST_DEBUG_REFERENCE ||
         kind == cc::AST_DEBUG_RVALUE_REFERENCE) &&
        T(w->c, t)->kind == cc::AST_TYPE_POINTER)
        label = debug_type_queue(
            w,
            &w->reference_labels[2 * static_cast<size_t>(t) +
                                 static_cast<size_t>(kind -
                                                     cc::AST_DEBUG_REFERENCE)],
            VCC_LITERAL(debug_type, t, 0, (uint8_t)kind));
    else
        label = debug_type_label(w, t, tdef);
    if (label)
        debug_die_number(d, DEBUG_AT_TYPE, DEBUG_FORM_REFERENCE, label);
}

/* the typedef to name a declaration's type by: tdef (the typedef name it was written with) when
   it is the type itself (a pointer to it records it too), else none */
static uint32_t debug_typedef_of(const cc::Context *c, uint32_t tdef,
                                 cc::ast_qualified_type t)
{
    if (tdef && c->syms[tdef].ty == t)
        return tdef;
    return 0;
}

static void debug_die_type(debug_writer *w, debug_die *d,
                           cc::ast_qualified_type t, uint32_t tdef)
{
    uint32_t label = debug_type_label(w, t, tdef);

    if (label)
        debug_die_number(d, DEBUG_AT_TYPE, DEBUG_FORM_REFERENCE, label);
}

static void debug_base_write(debug_writer *w, cc::ast_qualified_type t)
{
    static const struct {
        const char *name;
        uint8_t encoding;
    } base[] = {
        [cc::AST_TYPE_VOID] = {.name = "void", .encoding = 0},
        [cc::AST_TYPE_BOOL] = {.name = "_Bool", .encoding = 2},
        [cc::AST_TYPE_CHAR] = {.name = "char", .encoding = 6},
        [cc::AST_TYPE_SIGNED_CHAR] = {.name = "signed char", .encoding = 6},
        [cc::AST_TYPE_UNSIGNED_CHAR] = {.name = "unsigned char", .encoding = 8},
        [cc::AST_TYPE_SHORT] = {.name = "short", .encoding = 5},
        [cc::AST_TYPE_UNSIGNED_SHORT] = {.name = "unsigned short",
                                         .encoding = 7},
        [cc::AST_TYPE_INT] = {.name = "int", .encoding = 5},
        [cc::AST_TYPE_UNSIGNED_INT] = {.name = "unsigned int", .encoding = 7},
        [cc::AST_TYPE_LONG] = {.name = "long", .encoding = 5},
        [cc::AST_TYPE_UNSIGNED_LONG] = {.name = "unsigned long", .encoding = 7},
        [cc::AST_TYPE_LONG_LONG] = {.name = "long long", .encoding = 5},
        [cc::AST_TYPE_UNSIGNED_LONG_LONG] = {.name = "unsigned long long",
                                             .encoding = 7},
        [cc::AST_TYPE_INT128] = {.name = "__int128", .encoding = 5},
        [cc::AST_TYPE_UINT128] = {.name = "unsigned __int128", .encoding = 7},
        [cc::AST_TYPE_BFLOAT16] = {.name = "__bf16", .encoding = 4},
        [cc::AST_TYPE_FLOAT16] = {.name = "_Float16", .encoding = 4},
        [cc::AST_TYPE_FLOAT] = {.name = "float", .encoding = 4},
        [cc::AST_TYPE_DOUBLE] = {.name = "double", .encoding = 4},
        [cc::AST_TYPE_LONG_DOUBLE] = {.name = "long double", .encoding = 4},
        [cc::AST_TYPE_FLOAT128] = {.name = "__float128", .encoding = 4},
    };
    const cc::ctype *y = T(w->c, t);
    debug_die d = debug_die_new(DEBUG_TAG_BASE_TYPE, false);
    int encoding = base[y->kind].encoding;

    /* plain char is unsigned on Linux arm64 */
    if (y->kind == cc::AST_TYPE_CHAR && w->c->o->target == pp::PP_LINUX_AARCH64)
        encoding = 8;
    debug_die_text(&d, DEBUG_AT_NAME, base[y->kind].name,
                   strlen(base[y->kind].name));
    debug_die_number(&d, DEBUG_AT_ENCODING, DEBUG_FORM_UDATA,
                     static_cast<uint64_t>(encoding));
    debug_die_number(&d, DEBUG_AT_BYTE_SIZE, DEBUG_FORM_UDATA, y->size);
    debug_die_write(w, &d);
}

/* _Complex T, C's struct { T re, im; }: a base type, DW_ATE_complex_float (an integer element:
   clang's lo_user) */
static void debug_complex_write(debug_writer *w, cc::ast_qualified_type t)
{
    const cc::Context *c = w->c;
    const cc::tag *r = &c->tags[T(c, t)->aux];
    debug_die d = debug_die_new(DEBUG_TAG_BASE_TYPE, false);
    int encoding = 3;

    if (T(c, r->f[0].ty)->kind < cc::AST_TYPE_BFLOAT16)
        encoding = 0x80;
    debug_die_text(&d, DEBUG_AT_NAME, "complex", 7);
    debug_die_number(&d, DEBUG_AT_ENCODING, DEBUG_FORM_UDATA,
                     static_cast<uint64_t>(encoding));
    debug_die_number(&d, DEBUG_AT_BYTE_SIZE, DEBUG_FORM_UDATA, r->size);
    debug_die_write(w, &d);
}

/* the declaration in its class of the member s defined in this unit: a member function (its object
   parameter artificial) or a static data member */
static void debug_member_write(debug_writer *w, uint32_t s)
{
    cc::Context *c = w->c;
    const cc::sym *y = &c->syms[s];
    const attrs *a = codegen_symbol_attributes(c, s);
    bool function = y->kind == cc::AST_SYMBOL_FUNCTION;
    int tag_of = DEBUG_TAG_VARIABLE;

    if (function)
        tag_of = DEBUG_TAG_SUBPROGRAM;
    else if (w->version < 5)
        tag_of = DEBUG_TAG_MEMBER;
    const cc::ctype *type = T(c, y->ty);
    debug_die d = debug_die_new(tag_of, function && type->n);

    common::vtext_format_append(w->b, ".Ldbg_m%u:\n", s);
    debug_die_source_name(c, &d, s);
    if (a->asmname)
        debug_die_text(&d, DEBUG_AT_LINKAGE_NAME, c->strs[a->asmname - 1].s,
                       strlen(c->strs[a->asmname - 1].s));
    else
        debug_die_text(&d, DEBUG_AT_LINKAGE_NAME,
                       common::intern_ents[y->name].s,
                       common::intern_ents[y->name].len);
    if (function) {
        cc::ast_qualified_type result = type->base;

        if (a->debug_type)
            result = a->debug_type;
        debug_die_type(w, &d, result, 0);
    } else {
        debug_die_declared(w, &d, debug_type_of(c, s), 0, a->debug_kind);
    }
    debug_die_number(&d, DEBUG_AT_DECLARATION, DEBUG_FORM_FLAG, 1);
    debug_die_number(&d, DEBUG_AT_EXTERNAL, DEBUG_FORM_FLAG, 1);
    debug_die_write(w, &d);
    if (!function || !type->n)
        return;
    for (uint32_t i = 0; i < type->n; i++) {
        debug_die p = debug_die_new(DEBUG_TAG_FORMAL_PARAMETER, false);
        bool object = false;

        if (!i && N(y->body)->aux) {
            uint32_t first = c->lists[N(y->body)->a];
            const attrs *f = codegen_symbol_attributes(c, first);

            object =
                f->debug_name && !strcmp(c->strs[f->debug_name - 1].s, "this");
        }
        debug_die_type(w, &p, c->params[type->aux + i], 0);
        if (object)
            debug_die_number(&p, DEBUG_AT_ARTIFICIAL, DEBUG_FORM_FLAG, 1);
        debug_die_write(w, &p);
    }
    debug_children_end(w);
}

/* a definition of a class's member: its class's entry is queued and will declare it */
static void debug_member_note(debug_writer *w, uint32_t s,
                              cc::ast_qualified_type debug_class)
{
    if (w->member_count == w->member_capacity) {
        w->member_capacity = 2 * w->member_capacity + 32;
        w->members = static_cast<debug_member *>(
            realloc(w->members, w->member_capacity * sizeof *w->members));
        if (!w->members)
            common::out_of_memory();
    }
    w->members[w->member_count++] =
        VCC_LITERAL(debug_member, AST_QUALIFIED_TYPE_INDEX(debug_class), s);
    debug_type_label(w, debug_class, 0);
}

static void debug_record_write(debug_writer *w, cc::ast_qualified_type t)
{
    cc::Context *c = w->c;
    const cc::tag *r = &c->tags[T(c, t)->aux];
    bool complete = r->flags & cc::AST_RECORD_FLAG_COMPLETE;
    int kind = DEBUG_TAG_STRUCTURE_TYPE;

    if (r->flags & cc::AST_RECORD_FLAG_UNION)
        kind = DEBUG_TAG_UNION_TYPE;
    debug_die d = debug_die_new(kind, complete);

    if (r->debug_name)
        debug_die_text(&d, DEBUG_AT_NAME, c->strs[r->debug_name - 1].s,
                       strlen(c->strs[r->debug_name - 1].s));
    else
        debug_die_identifier(&d, r->name);
    if (complete)
        debug_die_number(&d, DEBUG_AT_BYTE_SIZE, DEBUG_FORM_UDATA, r->size);
    else
        debug_die_number(&d, DEBUG_AT_DECLARATION, DEBUG_FORM_FLAG, 1);
    debug_die_write(w, &d);
    if (!complete)
        return;
    for (const auto &entry : r->fields_range()) {
        const cc::field *f = &entry;

        if ((f->bitfield && !f->name) || f->debug_kind == cc::AST_DEBUG_HIDDEN)
            continue;
        int tag_of = DEBUG_TAG_MEMBER;

        if (f->debug_kind == cc::AST_DEBUG_BASE)
            tag_of = DEBUG_TAG_INHERITANCE;
        debug_die m = debug_die_new(tag_of, false);

        debug_die_identifier(&m, f->name);
        cc::ast_qualified_type type = f->ty;

        if (f->debug_kind == cc::AST_DEBUG_BASE)
            type = f->debug_base;
        else if (f->debug_type)
            type = f->debug_type;
        debug_die_declared(w, &m, type, debug_typedef_of(c, f->tdef, type),
                           f->debug_kind);
        if (f->bitfield) {
            debug_die_number(&m, DEBUG_AT_BIT_SIZE, DEBUG_FORM_UDATA, f->width);
            debug_die_number(&m, DEBUG_AT_DATA_BIT_OFFSET, DEBUG_FORM_UDATA,
                             f->off);
        } else {
            debug_die_number(&m, DEBUG_AT_DATA_MEMBER_LOCATION,
                             DEBUG_FORM_UDATA, f->off / 8);
        }
        debug_die_write(w, &m);
    }
    for (uint32_t i = 0; i < r->debug_virtual_base_count; i++) {
        const uint32_t *pair = &c->lists[r->debug_virtual_bases + 2 * i];
        debug_die v = debug_die_new(DEBUG_TAG_INHERITANCE, false);

        debug_die_type(w, &v, pair[0], 0);
        debug_die_number(&v, DEBUG_AT_DATA_MEMBER_LOCATION,
                         DEBUG_FORM_VIRTUAL_BASE, pair[1]);
        debug_die_number(&v, DEBUG_AT_VIRTUALITY, DEBUG_FORM_UDATA, 1);
        debug_die_write(w, &v);
    }
    /* (members are sorted by class: this one's start where the search
       says) */
    uint32_t of = AST_QUALIFIED_TYPE_INDEX(t), low = 0, high = w->member_count;

    while (low < high) {
        uint32_t middle = low + (high - low) / 2;

        if (w->members[middle].type < of)
            low = middle + 1;
        else
            high = middle;
    }
    while (low < w->member_count && w->members[low].type == of)
        debug_member_write(w, w->members[low++].symbol);
    debug_children_end(w);
}

static void debug_enum_write(debug_writer *w, cc::ast_qualified_type t)
{
    cc::Context *c = w->c;
    const cc::ctype *y = T(c, t);
    const cc::tag *r = &c->tags[y->aux];
    debug_die d = debug_die_new(DEBUG_TAG_ENUMERATION_TYPE, true);
    bool negative = false;

    for (uint32_t i = 0; i < r->nenum; i++)
        negative = negative || c->syms[c->lists[r->enums + i]].val < 0;
    if (r->debug_name)
        debug_die_text(&d, DEBUG_AT_NAME, c->strs[r->debug_name - 1].s,
                       strlen(c->strs[r->debug_name - 1].s));
    else
        debug_die_identifier(&d, r->name);
    debug_die_number(&d, DEBUG_AT_BYTE_SIZE, DEBUG_FORM_UDATA, y->size);
    debug_die_type(w, &d, y->base, 0);
    if (r->flags & cc::AST_RECORD_FLAG_ENUM_SCOPED)
        debug_die_number(&d, DEBUG_AT_ENUM_CLASS, DEBUG_FORM_FLAG, 1);
    debug_die_write(w, &d);
    for (uint32_t i = 0; i < r->nenum; i++) {
        const cc::sym *s = &c->syms[c->lists[r->enums + i]];
        debug_die v = debug_die_new(DEBUG_TAG_ENUMERATOR, false);
        int form = DEBUG_FORM_UDATA;

        if (negative)
            form = DEBUG_FORM_SDATA;
        debug_die_identifier(&v, s->name);
        debug_die_number(&v, DEBUG_AT_CONST_VALUE, form,
                         static_cast<uint64_t>(s->val));
        debug_die_write(w, &v);
    }
    debug_children_end(w);
}

static void debug_array_write(debug_writer *w, cc::ast_qualified_type t)
{
    cc::Context *c = w->c;
    cc::ast_qualified_type element = t;
    debug_die d = debug_die_new(DEBUG_TAG_ARRAY_TYPE, true);

    while (T(c, element)->kind == cc::AST_TYPE_ARRAY)
        element = T(c, element)->base;
    debug_die_type(w, &d, element, 0);
    debug_die_write(w, &d);
    for (cc::ast_qualified_type a = t; T(c, a)->kind == cc::AST_TYPE_ARRAY;
         a = T(c, a)->base) {
        const cc::ctype *y = T(c, a);
        debug_die r = debug_die_new(DEBUG_TAG_SUBRANGE_TYPE, false);

        if (!(y->flags &
              (cc::AST_TYPE_FLAG_INCOMPLETE | cc::AST_TYPE_FLAG_VLA)))
            debug_die_number(&r, DEBUG_AT_COUNT, DEBUG_FORM_UDATA, y->n);
        debug_die_write(w, &r);
    }
    debug_children_end(w);
}

static void debug_function_type_write(debug_writer *w, cc::ast_qualified_type t)
{
    cc::Context *c = w->c;
    const cc::ctype *y = T(c, t);
    debug_die d = debug_die_new(DEBUG_TAG_SUBROUTINE_TYPE, true);

    debug_die_type(w, &d, y->base, 0);
    if (!(y->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE))
        debug_die_number(&d, DEBUG_AT_PROTOTYPED, DEBUG_FORM_FLAG, 1);
    debug_die_write(w, &d);
    for (uint32_t i = 0; i < y->n; i++) {
        debug_die p = debug_die_new(DEBUG_TAG_FORMAL_PARAMETER, false);

        debug_die_type(w, &p, c->params[y->aux + i], 0);
        debug_die_write(w, &p);
    }
    if (y->flags & cc::AST_TYPE_FLAG_VARIADIC) {
        debug_die v = debug_die_new(DEBUG_TAG_UNSPECIFIED_PARAMETERS, false);

        debug_die_write(w, &v);
    }
    debug_children_end(w);
}

/* a pointer's, a qualified type's or a typedef's entry: tag over the type under it */
static void debug_wrapper_write(debug_writer *w, int kind,
                                cc::ast_qualified_type under, uint32_t name,
                                uint64_t size)
{
    debug_die d = debug_die_new(kind, false);

    debug_die_identifier(&d, name);
    if (size)
        debug_die_number(&d, DEBUG_AT_BYTE_SIZE, DEBUG_FORM_UDATA, size);
    debug_die_type(w, &d, under, 0);
    debug_die_write(w, &d);
}

static void debug_type_write(debug_writer *w, cc::ast_qualified_type t,
                             uint32_t tdef)
{
    cc::Context *c = w->c;
    const cc::ctype *y = T(c, t);
    int q = AST_QUALIFIED_TYPE_QUALIFIERS(t);

    if (w->types[w->writing].reference) {
        int kind = DEBUG_TAG_REFERENCE_TYPE;

        if (w->types[w->writing].reference == cc::AST_DEBUG_RVALUE_REFERENCE)
            kind = DEBUG_TAG_RVALUE_REFERENCE_TYPE;
        debug_wrapper_write(w, kind, y->base, 0, y->size);
    } else if (tdef) {
        /* the typedef's own qualifiers are in its type already */
        debug_wrapper_write(w, DEBUG_TAG_TYPEDEF, c->syms[tdef].ty,
                            c->syms[tdef].name, 0);
    } else if (q & cc::AST_QUALIFIER_CONST) {
        debug_wrapper_write(
            w, DEBUG_TAG_CONST_TYPE,
            t & ~static_cast<cc::ast_qualified_type>(cc::AST_QUALIFIER_CONST),
            0, 0);
    } else if (q & cc::AST_QUALIFIER_VOLATILE) {
        debug_wrapper_write(w, DEBUG_TAG_VOLATILE_TYPE,
                            t & ~static_cast<cc::ast_qualified_type>(
                                    cc::AST_QUALIFIER_VOLATILE),
                            0, 0);
    } else if (q & cc::AST_QUALIFIER_RESTRICT) {
        debug_wrapper_write(w, DEBUG_TAG_RESTRICT_TYPE,
                            AST_QUALIFIED_TYPE_UNQUALIFIED(t), 0, 0);
    } else if (y->flags & cc::AST_TYPE_FLAG_ATOMIC) {
        debug_wrapper_write(w, DEBUG_TAG_ATOMIC_TYPE,
                            AST_QUALIFIED_TYPE(y->n, 0), 0, 0);
    } else if (y->kind == cc::AST_TYPE_POINTER) {
        debug_wrapper_write(w, DEBUG_TAG_POINTER_TYPE, y->base, 0, y->size);
    } else if (y->kind == cc::AST_TYPE_ARRAY) {
        debug_array_write(w, t);
    } else if (y->kind == cc::AST_TYPE_FUNCTION) {
        debug_function_type_write(w, t);
    } else if (y->kind == cc::AST_TYPE_STRUCT &&
               (c->tags[y->aux].flags & cc::AST_RECORD_FLAG_COMPLEX)) {
        debug_complex_write(w, t);
    } else if (y->kind == cc::AST_TYPE_STRUCT ||
               y->kind == cc::AST_TYPE_UNION) {
        debug_record_write(w, t);
    } else if (y->kind == cc::AST_TYPE_ENUM) {
        debug_enum_write(w, t);
    } else if (y->kind <= cc::AST_TYPE_FLOAT128) {
        debug_base_write(w, t);
    } else {
        /* vectors, _BitInt, scalable types: not described yet */
        debug_die d = debug_die_new(DEBUG_TAG_UNSPECIFIED_TYPE, false);

        debug_die_text(&d, DEBUG_AT_NAME, "?", 1);
        debug_die_write(w, &d);
    }
}

/* DW_AT_location of s, of static or thread storage; none for a thread's on arm64, as clang */
static void debug_die_storage(debug_writer *w, debug_die *d, uint32_t s)
{
    cc::Context *c = w->c;

    if (!(c->syms[s].flags & cc::AST_SYMBOL_FLAG_THREAD))
        debug_die_number(d, DEBUG_AT_LOCATION, DEBUG_FORM_SYMBOL, s);
    else if (CODEGEN_IS_X64(c))
        debug_die_number(d, DEBUG_AT_LOCATION, DEBUG_FORM_THREAD, s);
}

/* a C object of file scope with storage here: where it is */
static void debug_global_write(debug_writer *w, uint32_t s, bool coff)
{
    cc::Context *c = w->c;
    const cc::sym *y = &c->syms[s];

    if (y->kind != cc::AST_SYMBOL_VARIABLE || y->depth || !y->name ||
        codegen_symbol_attributes(c, s)->debug_owner ||
        (coff && (y->flags & cc::AST_SYMBOL_FLAG_WEAK)))
        return;
    debug_die d = debug_die_new(DEBUG_TAG_VARIABLE, false);

    const attrs *a = codegen_symbol_attributes(c, s);
    bool member = a->debug_class && (c->tags[T(c, a->debug_class)->aux].flags &
                                     cc::AST_RECORD_FLAG_COMPLETE);
    uint32_t depth = 0;

    if (member) {
        debug_member_note(w, s, a->debug_class);
        debug_die_number(&d, DEBUG_AT_SPECIFICATION, DEBUG_FORM_MEMBER, s);
    } else {
        depth = debug_scope_open(w, a->debug_scope);
        debug_die_source_name(c, &d, s);
        debug_die_declared(w, &d, debug_type_of(c, s),
                           debug_typedef_of(c, y->tdef, y->ty), a->debug_kind);
        debug_die_number(&d, DEBUG_AT_EXTERNAL, DEBUG_FORM_FLAG,
                         y->sc != cc::AST_STORAGE_STATIC);
    }
    debug_die_storage(w, &d, s);
    debug_die_write(w, &d);
    debug_scope_close(w, depth);
}

/* the entries of every type referred to, those they refer to too */
static void debug_types_write(debug_writer *w)
{
    for (uint32_t i = 0; i < w->type_count; i++) {
        debug_type t = w->types[i];

        const cc::ctype *y = T(w->c, t.type);
        uint32_t depth = 0;

        /* (a class's entry is in its namespaces, its label on the entry) */
        if (!t.reference && !t.tdef && !AST_QUALIFIED_TYPE_QUALIFIERS(t.type) &&
            !(y->flags & cc::AST_TYPE_FLAG_ATOMIC) &&
            (y->kind == cc::AST_TYPE_STRUCT || y->kind == cc::AST_TYPE_UNION ||
             y->kind == cc::AST_TYPE_ENUM))
            depth = debug_scope_open(w, w->c->tags[y->aux].debug_scope);
        common::vtext_format_append(w->b, ".Ldbg_t%u:\n", i + 1);
        w->writing = i;
        debug_type_write(w, t.type, t.tdef);
        debug_scope_close(w, depth);
    }
}

static void debug_abbreviations_write(const debug_writer *w, common::tbuf *b)
{
    for (uint32_t i = 0; i < w->shape_count; i++) {
        const debug_die *s = &w->shapes[i];

        common::vtext_format_append(
            b, "\t.uleb128\t%u\n\t.uleb128\t%d\n\t.byte\t%d\n", i + 2, s->tag,
            s->children);
        for (auto &attribute : common::vspan(s->attributes, s->count)) {
            int form = attribute.form;

            if (form == DEBUG_FORM_LENGTH)
                form = 6; /* data4 */
            else if (form == DEBUG_FORM_END)
                form = DEBUG_FORM_ADDRESS;
            else if (form == DEBUG_FORM_ROW)
                form = DEBUG_FORM_ADDRESS;
            else if (form == DEBUG_FORM_MEMBER)
                form = DEBUG_FORM_REFERENCE;
            else if (form >= DEBUG_FORM_FRAME_REGISTER) {
                form = 0x0a; /* block1 */
                if (w->version >= 4)
                    form = 0x18; /* exprloc */
            }
            common::vtext_format_append(b, "\t.uleb128\t%d\n\t.uleb128\t%d\n",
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
/* a parameter or variable: its name, type and, where known, place in the frame */
static void debug_object_write(debug_writer *w, int tag, uint32_t s,
                               const codegen_debug_local *l)
{
    const cc::sym *y = &w->c->syms[s];
    const attrs *a = codegen_symbol_attributes(w->c, s);
    debug_die d = debug_die_new(tag, false);

    debug_die_source_name(w->c, &d, s);
    debug_die_declared(w, &d, debug_type_of(w->c, s),
                       debug_typedef_of(w->c, y->tdef, y->ty), a->debug_kind);
    if (l) {
        int form = DEBUG_FORM_FRAME_OFFSET;
        auto value = static_cast<uint64_t>(l->offset);

        if (l->is_indirect)
            form = DEBUG_FORM_FRAME_INDIRECT;
        if (l->base_register) {
            form = DEBUG_FORM_REGISTER_OFFSET;
            value = value << 8 | l->base_register;
        }
        debug_die_number(&d, DEBUG_AT_LOCATION, form, value);
    }
    debug_die_write(w, &d);
}

static bool debug_is_parameter(const cc::Context *c, uint32_t function,
                               uint32_t s)
{
    const cc::node *body = N(c->syms[function].body);

    for (uint32_t i = 0; i < body->aux; i++)
        if (c->lists[body->a + i] == s)
            return true;
    return false;
}

/* a constructor or destructor: its variants are several functions of one declaration, which
   classes do not list yet */
static bool debug_is_structor(cc::Context *c, uint32_t s)
{
    const attrs *a = codegen_symbol_attributes(c, s);
    const cc::tag *r = &c->tags[T(c, a->debug_class)->aux];
    const char *name;

    if (!a->debug_name)
        return true;
    name = c->strs[a->debug_name - 1].s;
    return name[0] == '~' ||
           (strlen(name) == common::intern_ents[r->name].len &&
            !memcmp(name, common::intern_ents[r->name].s,
                    common::intern_ents[r->name].len));
}

/* by class, then by symbol: the order does not depend on the sort */
static int debug_member_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const debug_member *>(a);
    const auto *y = static_cast<const debug_member *>(b);

    if (x->type != y->type) {
        if (x->type < y->type) {
            return -1;
        } else {
            return 1;
        }
    }
    if (x->symbol < y->symbol) {
        return -1;
    } else {
        return static_cast<int>(x->symbol > y->symbol);
    }
}

/* the first of the static locals of function (they are sorted by function) */
static uint32_t debug_statics_first(const debug_writer *w, uint32_t function)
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

static void debug_static_write(debug_writer *w, uint32_t s)
{
    cc::Context *c = w->c;
    const cc::sym *y = &c->syms[s];
    debug_die d = debug_die_new(DEBUG_TAG_VARIABLE, false);

    debug_die_source_name(c, &d, s);
    debug_die_declared(w, &d, y->ty, debug_typedef_of(c, y->tdef, y->ty), 0);
    debug_die_storage(w, &d, s);
    debug_die_write(w, &d);
}

/* the block of frame that holds what block `scope` declares: itself, or the
   nearest one around it whose rows are known */
static uint32_t debug_scope_of(const codegen_debug_frame *frame, uint32_t scope)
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
struct debug_tree {
    uint32_t *first_local, *next_local, *first_block, *next_block;
};

static debug_tree debug_tree_make(const cc::Context *c, uint32_t function,
                                  const codegen_debug_frame *frame)
{
    size_t blocks = static_cast<size_t>(frame->scope_count) + 1;
    size_t locals = static_cast<size_t>(frame->count) + 1;
    auto *all =
        static_cast<uint32_t *>(calloc(3 * blocks + locals, sizeof(uint32_t)));
    debug_tree t;

    if (!all)
        common::out_of_memory();
    t.first_local = all;
    t.first_block = all + blocks;
    t.next_block = all + 2 * blocks;
    t.next_local = all + 3 * blocks;
    /* (backwards, so that each chain is in order) */
    for (uint32_t i = frame->count; i; i--) {
        const codegen_debug_local *l = &frame->locals[i - 1];
        uint32_t in = debug_scope_of(frame, l->scope);

        if (debug_is_parameter(c, function, l->symbol))
            continue;
        t.next_local[i] = t.first_local[in];
        t.first_local[in] = i;
    }
    for (uint32_t k = frame->scope_count; k; k--) {
        const codegen_debug_scope *s = &frame->scopes[k];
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
static void debug_block_write(debug_writer *w, uint32_t function,
                              const codegen_debug_frame *frame,
                              const debug_tree *t, uint32_t scope)
{
    for (uint32_t i = t->first_local[scope]; i; i = t->next_local[i])
        debug_object_write(w, DEBUG_TAG_VARIABLE, frame->locals[i - 1].symbol,
                           &frame->locals[i - 1]);
    for (uint32_t k = t->first_block[scope]; k; k = t->next_block[k]) {
        const codegen_debug_scope *s = &frame->scopes[k];
        debug_die d = debug_die_new(DEBUG_TAG_LEXICAL_BLOCK, true);

        debug_die_number(&d, DEBUG_AT_LOW_PC, DEBUG_FORM_ROW,
                         static_cast<uint64_t>(function) << 32 | s->first_row);
        debug_die_number(&d, DEBUG_AT_HIGH_PC, DEBUG_FORM_ROW,
                         static_cast<uint64_t>(function) << 32 | s->end_row);
        debug_die_write(w, &d);
        debug_block_write(w, function, frame, t, k);
        debug_children_end(w);
    }
}

static void debug_function_append(debug_writer *w, uint32_t function,
                                  int version, const codegen_debug_frame *frame)
{
    cc::Context *c = w->c;
    const cc::sym *y = &c->syms[function];
    const attrs *a = codegen_symbol_attributes(c, function);
    bool other = c->describe_location != nullptr;
    uint32_t parameters = 0;

    parameters = N(y->body)->aux;
    const cc::ctype *type = T(c, y->ty);
    bool variadic = (type->flags & cc::AST_TYPE_FLAG_VARIADIC);
    uint32_t first = debug_statics_first(w, function);
    bool has_statics =
        first < w->static_count && w->statics[first].type == function;
    debug_die d = debug_die_new(DEBUG_TAG_SUBPROGRAM,
                                parameters || variadic ||
                                    (frame && frame->count) || has_statics);

    /* (a class's member: declared in it, which this definition completes) */
    bool member = a->debug_class &&
                  (c->tags[T(c, a->debug_class)->aux].flags &
                   cc::AST_RECORD_FLAG_COMPLETE) &&
                  !debug_is_structor(c, function);

    if (member) {
        debug_member_note(w, function, a->debug_class);
        debug_die_number(&d, DEBUG_AT_SPECIFICATION, DEBUG_FORM_MEMBER,
                         function);
    } else if (!other) {
        debug_die_identifier(&d, y->name);
    } else {
        if (a->debug_name)
            debug_die_text(&d, DEBUG_AT_NAME, c->strs[a->debug_name - 1].s,
                           strlen(c->strs[a->debug_name - 1].s));
        if (a->asmname)
            debug_die_text(&d, DEBUG_AT_LINKAGE_NAME, c->strs[a->asmname - 1].s,
                           strlen(c->strs[a->asmname - 1].s));
        else
            debug_die_text(&d, DEBUG_AT_LINKAGE_NAME,
                           common::intern_ents[y->name].s,
                           common::intern_ents[y->name].len);
    }
    debug_die_number(&d, DEBUG_AT_LOW_PC, DEBUG_FORM_ADDRESS, function);
    if (version >= 4)
        debug_die_number(&d, DEBUG_AT_HIGH_PC, DEBUG_FORM_LENGTH, function);
    else
        debug_die_number(&d, DEBUG_AT_HIGH_PC, DEBUG_FORM_END, function);
    if (!member)
        debug_die_number(&d, DEBUG_AT_EXTERNAL, DEBUG_FORM_FLAG,
                         y->sc != cc::AST_STORAGE_STATIC);
    if (!member) {
        cc::ast_qualified_type result = type->base;

        if (a->debug_type)
            result = a->debug_type;
        debug_die_type(w, &d, result, 0);
        if (!(type->flags & cc::AST_TYPE_FLAG_NO_PROTOTYPE))
            debug_die_number(&d, DEBUG_AT_PROTOTYPED, DEBUG_FORM_FLAG, 1);
    }
    if (frame)
        debug_die_number(&d, DEBUG_AT_FRAME_BASE, DEBUG_FORM_FRAME_REGISTER,
                         frame->frame_register);
    uint32_t scope = a->debug_scope;

    if (member)
        scope = 0;
    uint32_t depth = debug_scope_open(w, scope);

    debug_die_write(w, &d);
    for (uint32_t i = 0; i < parameters; i++) {
        uint32_t p = c->lists[N(y->body)->a + i];
        const codegen_debug_local *l = nullptr;

        /* (the parameters are the first the walker noted) */
        for (uint32_t k = 0; frame && !l && k < frame->count; k++)
            if (frame->locals[k].symbol == p)
                l = &frame->locals[k];
        debug_object_write(w, DEBUG_TAG_FORMAL_PARAMETER, p, l);
    }
    if (variadic) {
        debug_die v = debug_die_new(DEBUG_TAG_UNSPECIFIED_PARAMETERS, false);

        debug_die_write(w, &v);
    }
    if (frame) {
        debug_tree tree = debug_tree_make(c, function, frame);

        debug_block_write(w, function, frame, &tree, 0);
        free(tree.first_local);
    }
    while (first < w->static_count && w->statics[first].type == function)
        debug_static_write(w, w->statics[first++].symbol);
    if (d.children)
        debug_children_end(w);
    debug_scope_close(w, depth);
}

VPRIV void codegen_debug_unit_append(cc::Context *c, common::tbuf *tail,
                                     const codegen_chunk *chunks,
                                     uint32_t chunk_count,
                                     codegen_debug_frame *const *frames)
{
    const cc::Options *o = c->o;
    /* one compile unit over .text: producer, C11, name, its line table, dir, pc range;
			   DWARF 5's unit header has the unit type and the address size before the abbreviations'
			   offset, 4's (and 2's, 3's) after it; below 4 the line table's offset is data4 and the
			   high pc an address */
    /* (x86: .word is 2 bytes there, so .short/.long/.quad; COFF: "dr" sections, section-relative offsets) */
    bool x = CODEGEN_IS_X64(c), w = CODEGEN_IS_WIN64(c);
    int v = CODEGEN_DWARF_VERSION(c);
    const char *half = x ? "short" : "hword", *word = x ? "long" : "word",
               *quad = x ? "quad" : "xword";
    const char *offset;
    if (w) {
        offset = "secrel32";
    } else {
        offset = word;
    }
    /* COFF: a function outside .text (-ffunction-sections' .text$NAME COMDATs, a section
			   attribute) makes the unit's pc range DW_AT_ranges, one range per function, as clang
			   (a debugger finds the unit of an address by its ranges); not below DWARF 3.  ELF: so
			   does a function in a COMDAT group (C++ vague linkage) */
    bool ranges = false;

    for (uint32_t i = 0;
         !CODEGEN_IS_DARWIN(c) && v >= 3 && i < chunk_count && !ranges; i++) {
        auto s = static_cast<uint32_t>(chunks[i].key >> 1);

        if (!debug_chunk_is_function(c, &chunks[i]))
            continue;
        if (w)
            ranges =
                (o->sections & 1) || codegen_symbol_attributes(c, s)->section;
        else
            ranges = c->syms[s].flags & cc::AST_SYMBOL_FLAG_COMDAT;
    }
    const char *selected;
    if (w) {
        selected = "\"dr\"";
    } else {
        selected = "\"\",@progbits";
    }
    const char *selected_2;
    if (v >= 4) {
        selected_2 = "23";
    } else {
        selected_2 = "6";
    }
    const char *selected_3;
    if (ranges) {
        if (v >= 4) {
            selected_3 = "23";
        } else {
            selected_3 = "6";
        }
    } else if (v >= 4) {
        selected_3 = "6";
    } else {
        selected_3 = "1";
    }
    const char *selected_4;
    if (ranges) {
        selected_4 = "85";
    } else {
        selected_4 = "18";
    }
    common::vtext_format_append(tail,
                                "\t.text\n.Ldbg_text1:\n\t.section\t.debug_"
                                "abbrev,%s\n.Ldbg_abbrev:\n"
                                "\t.byte\t1, 17, 1, 37, 8, 19, 5, 3, 8, 16, "
                                "%s, 27, 8, 17, 1, %s, %s, 0, 0\n",
                                selected, selected_2, selected_4, selected_3);
    const char *selected_5;
    if (w) {
        selected_5 = "\"dr\"";
    } else {
        selected_5 = "\"\",@progbits";
    }
    common::vtext_format_append(tail, "\t.section\t.debug_info,%s\n",
                                selected_5);
    common::vtext_format_append(
        tail,
        ".Ldbg_cu:\n\t.%s\t.Ldbg_cu_end-.Ldbg_cu_start\n.Ldbg_cu_"
        "start:\n\t.%s\t%d\n",
        word, half, v);
    if (v >= 5)
        common::vtext_format_append(
            tail, "\t.byte\t1, 8\n\t.%s\t.Ldbg_abbrev\n", offset);
    else
        common::vtext_format_append(tail, "\t.%s\t.Ldbg_abbrev\n\t.byte\t8\n",
                                    offset);
    /* DW_LANG_C11, DW_LANG_C_plus_plus_14 (debuggers demangle by it) */
    int language = 29;

    if (c->describe_location)
        language = 33;
    common::vtext_format_append(
        tail, "\t.byte\t1\n\t.asciz\t\"vcc\"\n\t.%s\t%d\n\t.asciz\t", half,
        language);
    const char *selected_6;
    if (o->dbg_name) {
        selected_6 = o->dbg_name;
    } else {
        selected_6 = "<stdin>";
    }
    codegen_string_quote_append(tail, selected_6);
    common::vtext_format_append(
        tail, "\n\t.%s\t.Lline_table_start0\n\t.asciz\t", offset);
    const char *selected_7;
    if (o->dbg_dir) {
        selected_7 = o->dbg_dir;
    } else {
        selected_7 = ".";
    }
    codegen_string_quote_append(tail, selected_7);
    if (ranges) {
        common::vtext_format_append(tail, "\n\t.%s\t0\n\t.%s\t.Ldbg_ranges\n",
                                    quad, offset);
    } else if (v >= 4)
        common::vtext_format_append(tail,
                                    "\n\t.%s\t.Ldbg_text0\n\t.%s\t.Ldbg_text1-."
                                    "Ldbg_text0\n",
                                    quad, word);
    else
        common::vtext_format_append(
            tail, "\n\t.%s\t.Ldbg_text0\n\t.%s\t.Ldbg_text1\n", quad, quad);

    static_assert(sizeof(debug_writer) < 32768, "on the stack");
    debug_writer writer = {};

    writer.c = c;
    writer.b = tail;
    writer.word = word;
    writer.quad = quad;
    writer.version = v;
    writer.type_labels = static_cast<uint32_t *>(calloc(
        static_cast<size_t>(AST_QUALIFIED_TYPE(c->nty, 0)), sizeof(uint32_t)));
    writer.typedef_labels =
        static_cast<uint32_t *>(calloc(c->nsym, sizeof(uint32_t)));
    writer.reference_labels = static_cast<uint32_t *>(
        calloc(2 * static_cast<size_t>(AST_QUALIFIED_TYPE(c->nty, 0)),
               sizeof(uint32_t)));
    if (!writer.type_labels || !writer.typedef_labels ||
        !writer.reference_labels)
        common::out_of_memory();
    /* the static locals with storage here, for their functions' entries
       (a data chunk's key is odd) */
    writer.statics = static_cast<debug_member *>(
        malloc((static_cast<size_t>(chunk_count) + 1) * sizeof(debug_member)));
    if (!writer.statics)
        common::out_of_memory();
    for (auto &chunk : common::vspan(chunks, chunk_count)) {
        uint64_t key = chunk.key;
        auto s = static_cast<uint32_t>(key >> 1);

        if (!(key & 1) || key >= (static_cast<uint64_t>(1) << 62) ||
            !codegen_symbol_attributes(c, s)->debug_owner)
            continue;
        writer.statics[writer.static_count++] = VCC_LITERAL(
            debug_member, codegen_symbol_attributes(c, s)->debug_owner, s);
    }
    qsort(writer.statics, writer.static_count, sizeof *writer.statics,
          debug_member_compare);
    for (auto &chunk : common::vspan(chunks, chunk_count)) {
        auto function = static_cast<uint32_t>(chunk.key >> 1);

        uint64_t key = chunk.key;

        if ((key & 1) && key < (static_cast<uint64_t>(1) << 62))
            debug_global_write(&writer, function, w);
        /* (COFF: a weak function's name is a weak external, whose address in
           the object is not the code's: no entry) */
        if (debug_chunk_is_function(c, &chunk) &&
            !(w && (c->syms[function].flags & cc::AST_SYMBOL_FLAG_WEAK))) {
            const codegen_debug_frame *frame = nullptr;

            if (frames)
                frame = frames[function];
            debug_function_append(&writer, function, v, frame);
        }
    }
    if (writer.member_count)
        qsort(writer.members, writer.member_count, sizeof *writer.members,
              debug_member_compare);
    debug_types_write(&writer);
    free(writer.types);
    free(writer.type_labels);
    free(writer.typedef_labels);
    free(writer.reference_labels);
    free(writer.members);
    free(writer.statics);
    common::vtext_string_append(tail, "\t.byte\t0\n.Ldbg_cu_end:\n");
    const char *selected_8;
    if (w) {
        selected_8 = "\"dr\"";
    } else {
        selected_8 = "\"\",@progbits";
    }
    common::vtext_format_append(tail, "\t.section\t.debug_abbrev,%s\n",
                                selected_8);
    debug_abbreviations_write(&writer, tail);
    if (ranges) {
        const char *name = ".debug_ranges", *flags = "\"\",@progbits";

        if (v >= 5)
            name = ".debug_rnglists";
        if (w)
            flags = "\"dr\"";
        common::vtext_format_append(tail, "\t.section\t%s,%s\n", name, flags);
        if (v >= 5)
            common::vtext_string_append(
                tail, "\t.long\t.Ldbg_rnglists_end-.Ldbg_rnglists_start\n"
                      ".Ldbg_rnglists_start:\n\t.short\t5\n\t.byte\t8, "
                      "0\n\t.long\t0\n");
        common::vtext_string_append(tail, ".Ldbg_ranges:\n");
        for (auto &chunk : common::vspan(chunks, chunk_count)) {
            auto function = static_cast<uint32_t>(chunk.key >> 1);

            if (!debug_chunk_is_function(c, &chunk))
                continue;
            /* DWARF 5: DW_RLE_start_end (6); below: a begin, end pair (the base is the unit's 0) */
            const char *selected_9;
            if (v >= 5) {
                selected_9 = "\t.byte\t6\n\t.quad\t";
            } else {
                selected_9 = "\t.quad\t";
            }
            common::vtext_string_append(tail, selected_9);
            codegen_symbol_name_append(c, tail, function);
            common::vtext_string_append(tail, "\n\t.quad\t");
            debug_function_end_append(c, tail, function);
            common::vtext_char_append(tail, '\n');
        }
        const char *selected_10;
        if (v >= 5) {
            selected_10 = "\t.byte\t0\n.Ldbg_rnglists_end:\n";
        } else {
            selected_10 = "\t.quad\t0\n\t.quad\t0\n";
        }
        common::vtext_string_append(tail, selected_10);
    }
    const char *selected_11;
    if (w) {
        selected_11 = "\t.section\t.debug_line,\"dr\"\n.Lline_table_start0:\n";
    } else {
        selected_11 = "\t.section\t.debug_line,\"\",@progbits\n.Lline_table_"
                      "start0:\n";
    }
    common::vtext_string_append(tail, selected_11);
}
