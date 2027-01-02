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
 * soft-float helpers ...), numbered by the FN_* enum in internal.cppm: the two must stay in the same
 * order.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

common::IntegerType integer_type(cc::Unit *c, cc::AstQualifiedType t)
{
    cc::AstTypeKind k = ast_type_kind(c, t);

    if (k == cc::AstTypeKind::Pointer)
        return {.bits = static_cast<unsigned>(codegen_type_size(c, t)) * 8,
                .is_signed = false};
    unsigned bits = 0;
    if (codegen_type_is_integer(c, t) && ast_type(c, t)->n &&
        !(ast_type(c, t)->flags & cc::AstTypeFlagAtomic)) {
        bits = ast_type(c, t)->n;
    } else {
        bits = static_cast<unsigned>(codegen_type_size(c, t)) * 8;
    }
    return {.bits = bits, .is_signed = codegen_type_is_signed(c, t)};
}

uint32_t codegen_label_reference(uint32_t l)
{
    return reference_make(CodegenReferenceLabel, l);
}

I128 codegen_integer_truncate(cc::Unit *c, I128 v, cc::AstQualifiedType t)
{
    if (ast_type_kind(c, t) == cc::AstTypeKind::Bool)
        return v != 0;
    return common::integer_extend(codegen::integer_type(c, t),
                                  static_cast<U128>(v));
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
        "__mulsc3",
        "__muldc3",
        "__divsc3",
        "__divdc3",
        "__mulxc3",
        "__divxc3",
        "__multc3",
        "__divtc3",
        "__atomic_load",
        "__atomic_store",
        "__atomic_exchange",
        "__atomic_compare_exchange",
        "__atomic_load_16",
        "__atomic_store_16",
        "__atomic_exchange_16",
        "__atomic_compare_exchange_16",
        "__atomic_fetch_add_16",
        "__atomic_fetch_sub_16",
        "__atomic_fetch_and_16",
        "__atomic_fetch_or_16",
        "__atomic_fetch_xor_16",
        "__atomic_fetch_nand_16",
        "__main",
        "__stack_chk_guard",
        "__stack_chk_fail",
        "__clear_cache",
    });

uint32_t codegen_symbol_canonical(const cc::Unit *c, uint32_t s)
{
    if (c->usyms)
        return c->usyms[s].canonical;
    while (c->syms[s].next && c->syms[s].depth > 0)
        s = c->syms[s].next;
    return s;
}

uint8_t codegen_body_flags(const cc::Unit *c, uint32_t s)
{
    const cc::Sym *y = &c->syms[codegen_symbol_canonical(c, s)];

    if (y->kind != cc::AstSymbolKind::Function || !y->body)
        return 0;
    return ast_node(c, y->body)->flags;
}

const Attrs *codegen_symbol_attributes(const cc::Unit *c, uint32_t s)
{
    static const Attrs none = {};

    uint32_t attrs = c->syms[s].attrs;
    if (c->usyms)
        attrs = c->usyms[s].attrs;
    if (attrs) {
        return &c->attr[attrs];
    }
    return &none;
}

SymbolInfo SymbolInfo::of(const cc::Unit *c, uint32_t s, bool canonical)
{
    if (canonical)
        s = codegen_symbol_canonical(c, s);
    SymbolInfo info{};
    if (c->usyms) {
        const cc::UnitSymbol &y = c->usyms[s];
        info = {.index = s,
                .name = nullptr,
                .name_length = 0,
                .kind = y.kind,
                .storage = y.sc,
                .local = y.local,
                .flags = y.flags,
                .has_body = y.body != 0 || y.definition.defined,
                .body = y.body,
                .definition = y.definition,
                .type = y.ty,
                .raw = y.raw,
                .location = y.loc,
                .name_id = y.name,
                .typedef_symbol = y.tdef,
                .attributes = codegen_symbol_attributes(c, s),
                .value = y.val,
                .align = y.align};
    } else {
        const cc::Sym &y = c->syms[s];
        info = {.index = s,
                .name = nullptr,
                .name_length = 0,
                .kind = y.kind,
                .storage = y.sc,
                .local = y.depth > 0,
                .flags = y.flags,
                .has_body = y.body != 0 || y.definition.defined,
                .body = y.body,
                .definition = y.definition,
                .type = y.ty,
                .raw = y.raw,
                .location = y.loc,
                .name_id = y.name,
                .typedef_symbol = y.tdef,
                .attributes = codegen_symbol_attributes(c, s),
                .value = y.val,
                .align = y.align};
    }
    if (info.name_id) {
        info.name = port::intern_ents[info.name_id].s;
        info.name_length = port::intern_ents[info.name_id].len;
    }
    return info;
}

/* a name as the program gives it to the assembler: quoted, as LLVM writes it, where the
   assembler would read an expression (clang's _GLOBAL__sub_I_a-b.cpp, Microsoft's ?f@@YAHXZ) */
void codegen_assembler_name_append(common::Buffer *b, const char *name,
                                   const char *prefix)
{
    bool plain = true;

    for (const char *p = name; *p; p++)
        if (!((*p >= 'a' && *p <= 'z') || (*p >= 'A' && *p <= 'Z') ||
              (*p >= '0' && *p <= '9') || *p == '_' || *p == '.' || *p == '$'))
            plain = false;
    if (!plain)
        common::vtext_char_append(b, '"');
    common::vtext_string_append(b, prefix);
    common::vtext_string_append(b, name);
    if (!plain)
        common::vtext_char_append(b, '"');
}

void codegen_symbol_name_append(cc::Unit *c, common::Buffer *b, uint32_t s,
                                const char *prefix)
{
    SymbolInfo y = SymbolInfo::of(c, s);
    s = y.index;
    if (y.attributes->asmname) {
        codegen_assembler_name_append(b, c->strs[y.attributes->asmname - 1].s,
                                      prefix);
        return;
    }
    if (!y.name) {
        common::vtext_string_append(b, prefix);
        common::vtext_string_append(b, ".Lcl.");
        common::vtext_unsigned_append(b, s);
        return;
    }
    if (target_is_darwin(c))
        common::vtext_char_append(b, '_');
    /* WebAssembly, as clang: the C library's entry calls main by the name
       its parameters give it (a wasm call checks the callee's type) */
    if (target_is_wasm(c) && y.kind == cc::AstSymbolKind::Function &&
        !y.local && y.name_length == 4 && !memcmp(y.name, "main", 4) &&
        !*prefix) {
        common::vector<char> parameters;
        char result = 0;

        wasm_abi_function_signature(c, y.type, &parameters, &result);
        /* (a definition without a prototype, main(argc, argv) int argc; ...:
           its parameters are the body's) */
        size_t count = parameters.size();
        if (ast_type(c, y.type)->flags & cc::AstTypeFlagNoPrototype) {
            SymbolInfo definition = SymbolInfo::of(c, s, true);

            if (definition.body)
                count = ast_node(c, definition.body)->aux;
        }
        /* (a front end that builds VIR: the function's signature) */
        if (c->from_ast_builder && c->prebuilt_functions) {
            const uint32_t *words = c->prebuilt_functions->signature(
                codegen_symbol_canonical(c, s));

            if (words)
                count = vir::signature_group_count(words[0]);
        }
        if (!count) {
            common::vtext_string_append(b, "__main_void");
            return;
        }
        if (count == 2) {
            common::vtext_string_append(b, "__main_argc_argv");
            return;
        }
    }
    /* (as LLVM: a longjmp whose address is taken is the one that throws) */
    if (target_is_wasm(c) && y.kind == cc::AstSymbolKind::Function &&
        !y.local && (c->o->wasm_features & ::wasm::FeatureExceptionHandling) &&
        (codegen_identifier_is(y.name_id, "longjmp") ||
         codegen_identifier_is(y.name_id, "_longjmp")) &&
        !SymbolInfo::of(c, s, true).has_body) {
        common::vtext_string_append(b, "__wasm_longjmp");
        return;
    }
    /* (arm64 Windows, as clang: the two-argument one, which the frame's
       address is given to) */
    if (target_is_winarm64(c) && y.kind == cc::AstSymbolKind::Function &&
        !y.local && codegen_identifier_is(y.name_id, "_setjmp") &&
        !SymbolInfo::of(c, s, true).has_body) {
        common::vtext_string_append(b, prefix);
        common::vtext_string_append(b, "_setjmpex");
        return;
    }
    /* LLVM's x86 assembler requires quotes around non-ASCII names */
    bool quoted =
        (target_is_x64(c) || target_is_wasm(c) || target_is_windows(c)) &&
        codegen_symbol_name_is_quoted(c, s);
    if (quoted)
        common::vtext_char_append(b, '"');
    /* (prefix: .refptr. or __imp_, one symbol with the name, so inside the
       quotes) */
    common::vtext_string_append(b, prefix);
    common::vtext_append(b, y.name, y.name_length);
    if (y.local && y.kind == cc::AstSymbolKind::Variable &&
        y.storage == cc::AstStorageClass::Static) {
        common::vtext_char_append(b, '.');
        common::vtext_unsigned_append(b, s);
    }
    if (quoted)
        common::vtext_char_append(b, '"');
}

/* x86 assembly: non-ASCII and Microsoft-mangled names need quotes (asm labels are explicit). */
bool codegen_symbol_name_is_quoted(cc::Unit *c, uint32_t s)
{
    SymbolInfo y = SymbolInfo::of(c, s);
    if (!y.name || y.attributes->asmname)
        return false;
    /* (and Microsoft's mangling: ?f@@YAHXZ; $ of an Itanium lambda name) */
    for (uint32_t i = 0; i < y.name_length; i++) {
        auto ch = static_cast<unsigned char>(y.name[i]);
        if (ch >= 0x80 || ch == '?' || ch == '@' || ch == '$')
            return true;
    }
    return false;
}

void codegen_reference_name_append(cc::Unit *c, common::Buffer *b, uint32_t r)
{
    uint32_t i = reference_index(r);

    switch (reference_kind(r)) {
    case CodegenReferenceSymbol:
        codegen_symbol_name_append(c, b, i);
        break;
    case CodegenReferenceString:
        common::vtext_string_append(b, ".L.str.");
        common::vtext_unsigned_append(b, i);
        break;
    case CodegenReferenceLabel:
        common::vtext_string_append(b, ".Ltmp.lbl.");
        common::vtext_unsigned_append(b, i);
        break;
    case CodegenReferenceTable:
        common::vtext_string_append(b, ".Lswitch.values.");
        common::vtext_unsigned_append(b, i);
        break;
    case CodegenReferenceName:
        if (target_is_darwin(c))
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

void codegen_local_name_append(cc::Unit *c, common::Buffer *b, uint32_t s)
{
    codegen_symbol_name_append(c, b, s, ".L");
    const bool quoted = b->p[b->n - 1] == '"';
    if (quoted)
        b->n--;
    common::vtext_string_append(b, "$local");
    if (quoted)
        common::vtext_char_append(b, '"');
}

void codegen_code_reference_append(cc::Unit *c, common::Buffer *b, uint32_t r,
                                   int64_t offset)
{
    if (reference_kind(r) != CodegenReferenceSymbol ||
        !codegen_symbol_has_local_name(c, reference_index(r))) {
        codegen_reference_offset_append(c, b, r, offset);
        return;
    }
    codegen_local_name_append(c, b, reference_index(r));
    if (offset > 0)
        common::vtext_char_append(b, '+');
    if (offset)
        common::vtext_signed_append(b, offset);
}

void codegen_reference_offset_append(cc::Unit *c, common::Buffer *b, uint32_t r,
                                     int64_t off)
{
    codegen_reference_name_append(c, b, r);
    if (off > 0) {
        common::vtext_char_append(b, '+');
        common::vtext_signed_append(b, off);
    } else if (off < 0) {
        common::vtext_signed_append(b, off);
    }
}

const char *gen::runtime_name(uint32_t reference)
{
    constexpr uint32_t first = 0x8000000u;
    const uint32_t i = reference_index(reference);
    if (reference_kind(reference) != CodegenReferenceName || i < first ||
        i - first >= codegen_fixed_function_names.size())
        return nullptr;
    return codegen_fixed_function_names[i - first];
}
} // namespace codegen

} // extern "C++"
