/*
 * symbol-name.c: the type and symbol helpers every backend needs: integer truncation to a type's width,
 * the canonical symbol of a declaration, a symbol's attributes, and the names symbols and
 * references are written under.
 *
 * codegen_integer_truncate wraps a constant to its type (sign or zero extended from the type's bits, bool to 0/1)
 * and is what every constant fold uses, so folding agrees with the hardware.  codegen_symbol_canonical follows the
 * `next` chain of a block-scope declaration to the file-scope symbol, so all references to one
 * object share one entry.  sym_name/codegen_reference_name_append write the assembler name (quoted when needed) and
 * codegen_fixed_function_names is the table of library functions the emitter may call by itself (memcpy, __udivti3,
 * soft-float helpers ...), numbered by the FN_* enum in codegen-internal.h: the two must stay in the same
 * order.
 */
#include <array>
#include "codegen-internal.h"

VPRIV i128 codegen_integer_truncate(cc::Context *c, i128 v,
                                    cc::ast_qualified_type t)
{
    int k = KIND(c, t);
    unsigned bits;

    if (k == cc::AST_TYPE_BOOL)
        return v != 0;
    if (k == cc::AST_TYPE_POINTER)
        return static_cast<i128>(static_cast<uint64_t>(v));
    if (codegen_type_is_integer(c, t) && T(c, t)->n &&
        !(T(c, t)->flags & cc::AST_TYPE_FLAG_ATOMIC)) {
        bits = T(c, t)->n;
    } else {
        bits = static_cast<unsigned>(codegen_type_size(c, t)) * 8;
    }
    if (bits >= 128) {
        if (codegen_type_is_signed(c, t)) {
            return v;
        } else {
            return static_cast<i128>(static_cast<u128>(v));
        }
    }
    {
        u128 m = (static_cast<u128>(1) << bits) - 1;
        u128 x = static_cast<u128>(v) & m;

        if (codegen_type_is_signed(c, t) && (x >> (bits - 1)) & 1)
            return static_cast<i128>(x | ~m);
        return static_cast<i128>(x);
    }
}

/* ---------------- names ---------------- */

static const auto codegen_fixed_function_names =
    std::to_array<const char *const>({
        "memcpy",
        "memset",
        "memmove",
        "__udivti3",
        "__divti3",
        "__umodti3",
        "__modti3",
        "strlen",
        "__ashlti3",
        "__lshrti3",
        "__ashrti3",
        "__floattisf",
        "__floattidf",
        "__floatuntisf",
        "__floatuntidf",
        "__fixsfti",
        "__fixdfti",
        "__fixunssfti",
        "__fixunsdfti",
        "__addtf3",
        "__subtf3",
        "__multf3",
        "__divtf3",
        "__eqtf2",
        "__netf2",
        "__lttf2",
        "__letf2",
        "__gttf2",
        "__getf2",
        "__unordtf2",
        "__extenddftf2",
        "__extendsftf2",
        "__trunctfdf2",
        "__trunctfsf2",
        "__floatsitf",
        "__floatditf",
        "__floatunsitf",
        "__floatunditf",
        "__floattitf",
        "__floatuntitf",
        "__fixtfsi",
        "__fixtfdi",
        "__fixunstfsi",
        "__fixunstfdi",
        "__fixtfti",
        "__fixunstfti",
        "__extendxftf2",
        "__trunctfxf2",
        "__extendbfsf2",
        "__truncsfbf2",
        "__truncdfbf2",
        "__truncxfbf2",
        "__trunctfbf2",
        "__extendhfsf2",
        "__truncsfhf2",
        "__truncdfhf2",
        "__truncxfhf2",
        "__trunctfhf2",
        "__floattixf",
        "__floatuntixf",
        "__fixxfti",
        "__fixunsxfti",
        "floorf",
        "ceilf",
        "truncf",
        "roundf",
        "rintf",
        "nearbyintf",
        "fabsf",
        "__main",
        "__stack_chk_guard",
        "__stack_chk_fail",
    });

VPRIV uint32_t codegen_symbol_canonical(cc::Context *c, uint32_t s)
{
    while (c->syms[s].next && c->syms[s].depth > 0)
        s = c->syms[s].next;
    return s;
}

VPRIV const attrs *codegen_symbol_attributes(cc::Context *c, uint32_t s)
{
    static const attrs none = {.x86_features.bits[0] = 0};

    if (c->syms[s].attrs) {
        return &c->attr[c->syms[s].attrs];
    } else {
        return &none;
    }
}

VPRIV void codegen_symbol_name_append(cc::Context *c, common::tbuf *b,
                                      uint32_t s)
{
    const cc::sym *y;
    const attrs *a;

    s = codegen_symbol_canonical(c, s);
    y = &c->syms[s];
    a = codegen_symbol_attributes(c, s);
    if (a->asmname) {
        const char *name = c->strs[a->asmname - 1].s;
        bool plain = true;

        for (const char *p = name; *p; p++)
            if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
                  (*p >= '0' && *p <= '9') || *p == '_' || *p == '.' ||
                  *p == '$'))
                plain = false;
        /* a name the assembler would read as an expression (clang's
           _GLOBAL__sub_I_a-b.cpp): quoted, as LLVM writes it */
        if (!plain)
            common::vtext_char_append(b, '"');
        common::vtext_string_append(b, name);
        if (!plain)
            common::vtext_char_append(b, '"');
        return;
    }
    if (!y->name) {
        common::vtext_string_append(b, ".Lcl.");
        common::vtext_unsigned_append(b, s);
        return;
    }
    if (CODEGEN_IS_DARWIN(c))
        common::vtext_char_append(b, '_');
    if ((WASM(c) || CODEGEN_IS_X64(c)) && codegen_symbol_name_is_quoted(c, s)) {
        /* LLVM's wasm and x86 assemblers require quotes around non-ASCII names. */
        common::vtext_char_append(b, '"');
        common::vtext_append(b, common::intern_ents[y->name].s,
                             common::intern_ents[y->name].len);
        if (y->depth > 0 && y->kind == cc::AST_SYMBOL_VARIABLE &&
            y->sc == cc::AST_STORAGE_STATIC) {
            common::vtext_char_append(b, '.');
            common::vtext_unsigned_append(b, s);
        }
        common::vtext_char_append(b, '"');
        return;
    }
    common::vtext_append(b, common::intern_ents[y->name].s,
                         common::intern_ents[y->name].len);
    if (y->depth > 0 && y->kind == cc::AST_SYMBOL_VARIABLE &&
        y->sc == cc::AST_STORAGE_STATIC) {
        common::vtext_char_append(b, '.');
        common::vtext_unsigned_append(b, s);
    }
}

/* wasm/x86 assembly: non-ASCII names need quotes (asm labels are explicit). */
VPRIV bool codegen_symbol_name_is_quoted(cc::Context *c, uint32_t s)
{
    const cc::sym *y;

    s = codegen_symbol_canonical(c, s);
    y = &c->syms[s];
    if (!y->name || codegen_symbol_attributes(c, s)->asmname)
        return false;
    for (uint32_t i = 0; i < common::intern_ents[y->name].len; i++)
        if (static_cast<unsigned char>(common::intern_ents[y->name].s[i]) >=
            0x80)
            return true;
    return false;
}

VPRIV void codegen_reference_name_append(cc::Context *c, common::tbuf *b,
                                         uint32_t r)
{
    uint32_t i = CODEGEN_REFERENCE_INDEX(r);

    switch (CODEGEN_REFERENCE_KIND(r)) {
    case CODEGEN_REFERENCE_SYMBOL:
        codegen_symbol_name_append(c, b, i);
        break;
    case CODEGEN_REFERENCE_STRING:
        common::vtext_string_append(b, ".L.str.");
        common::vtext_unsigned_append(b, i);
        break;
    case CODEGEN_REFERENCE_LABEL:
        common::vtext_string_append(b, ".Ltmp.lbl.");
        common::vtext_unsigned_append(b, i);
        break;
    case CODEGEN_REFERENCE_TABLE:
        common::vtext_string_append(b, ".Lswitch.values.");
        common::vtext_unsigned_append(b, i);
        break;
    case CODEGEN_REFERENCE_NAME:
        if (CODEGEN_IS_DARWIN(c))
            common::vtext_char_append(b, '_');
        if (i >= 0x8000000u) {
            common::vtext_string_append(
                b, codegen_fixed_function_names[i - 0x8000000u]);
        } else {
            const char *n = cc::builtin_name_get(i);

            if (!strncmp(n, "__builtin_", 10))
                n += 10;
            common::vtext_string_append(b, n);
        }
        break;
    }
}

VPRIV void codegen_reference_offset_append(cc::Context *c, common::tbuf *b,
                                           uint32_t r, int64_t off)
{
    codegen_reference_name_append(c, b, r);
    if (off > 0) {
        common::vtext_char_append(b, '+');
        common::vtext_signed_append(b, off);
    } else if (off < 0) {
        common::vtext_signed_append(b, off);
    }
}
