/* values.cpp: values: reads, constants, string literals, conversions (emit-internal.h) */

#include <array>
#include "emit-internal.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::emission
{

/* ---- expressions ---------------------------------------------------- */

/* [ext:clang_source_location] the place is the call's inside a default
   argument (default_argument), else where the builtin is written */
/* two presumed file names, either of them null for none, are the same */
static bool same_file(const char *a, const char *b)
{
    if (!a)
        a = "";
    if (!b)
        b = "";
    return !strcmp(a, b);
}

bool CEmitter::source_location(const SemanticNode &n)
{
    TokenIndex at = n.at;
    EntityIndex function = n.entity_b();
    auto which = static_cast<SourceLocationBuiltin>(n.op);
    /* (a constant value's object stays where it was made) */
    if (call_site_at && which != SourceLocationBuiltin::PlacedObject) {
        at = call_site_at;
        function = analysis.index_of(call_site_function);
    }
    SourcePosition p = tokens.position(at);
    /* (a line or a column is a number: no object) */
    if (which == SourceLocationBuiltin::Line ||
        which == SourceLocationBuiltin::Column)
        return true;
    auto make_cstr = [&](const char *str, size_t len) {
        OwnedArray<uint8_t> bytes;
        bytes.resize(len + 1);
        for (size_t i = 0; i < len; i++)
            bytes[i] = static_cast<uint8_t>(str[i]);
        bytes[len] = 0;
        cc::AstQualifiedType ch = cc::ast_builder_type_qualified(
            c, cc::ast_builder_type_basic(cc::AstTypeChar),
            cc::AstQualifierConst);
        uint32_t array = cc::ast_builder_string(
            c, ch, bytes.data(), bytes.size(), 1, lex::LexTokenString);
        /* (CodegenReferenceString, codegen-internal.h) */
        location_reference =
            (1U << 28) | cc::ast_builder_string_index(c, array);
        return true;
    };
    if (which == SourceLocationBuiltin::Object ||
        which == SourceLocationBuiltin::PlacedObject) {
        QualifiedType pointee = record(n.type).operand;
        cc::AstQualifiedType impl_t = type(pointee, n.at);
        for (const EmittedSourceLocation &e : source_locations)
            if (e.line == p.line && e.column == p.column &&
                e.function == function && same_file(e.file, p.file_name)) {
                cc::ast_builder_symbol_flags_add(c, e.symbol,
                                                 cc::AstSymbolFlagAddressTaken);
                location_reference = e.symbol;
                return true;
            }
        const char *fname = "";
        if (p.file_name)
            fname = p.file_name;
        /* (the function's name as __PRETTY_FUNCTION__ has it) */
        OwnedBuffer func_text;
        if (function && !analysis.predefined_name_text(
                            analysis.function_or_none(function),
                            PredefinedNameForm::Pretty, func_text, n.at))
            spelling(function, func_text);
        /* the object is { const char *file, *function; unsigned line,
           column; }: the strings' addresses and the numbers, little-endian */
        auto string_reference = [&](const char *str, size_t len) {
            OwnedArray<uint8_t> chars;
            chars.resize(len + 1);
            for (size_t i = 0; i < len; i++)
                chars[i] = static_cast<uint8_t>(str[i]);
            chars[len] = 0;
            /* (CodegenReferenceString, codegen-internal.h) */
            return (1U << 28) |
                   cc::ast_builder_string_data(c, chars.data(), chars.size(), 1,
                                               lex::LexTokenString);
        };
        std::array<cc::RawRelocation, 2> addresses = {};
        addresses[0] = {.offset = 0,
                        .reference = string_reference(fname, strlen(fname)),
                        .addend = 0,
                        .size = 8};
        addresses[1] = {
            .offset = 8,
            .reference = string_reference(func_text.data(), func_text.size()),
            .addend = 0,
            .size = 8};
        std::array<uint8_t, 24> object = {};
        for (uint32_t i = 0; i < 4; i++) {
            object[16 + i] = static_cast<uint8_t>(p.line >> (8 * i));
            object[20 + i] = static_cast<uint8_t>(p.column >> (8 * i));
        }
        OwnedBuffer sym_name;
        print(sym_name.get(), ".L__srcloc.", ++generated_suffix);
        uint32_t s = cc::ast_builder_symbol(c, cc::AstSymbolVariable,
                                            sym_name.data(), sym_name.size(),
                                            impl_t, cc::AstStorageStatic, 0, 0);
        cc::ast_builder_toplevel(c, s);
        cc::ast_builder_symbol_raw_data(c, s, object.data(), object.size(),
                                        addresses.data(), addresses.size());
        cc::ast_builder_symbol_flags_add(
            c, s, cc::AstSymbolFlagDefined | cc::AstSymbolFlagUsed);
        source_locations.append({.file = p.file_name,
                                 .line = p.line,
                                 .column = p.column,
                                 .function = function,
                                 .symbol = s});
        location_reference = s;
        cc::ast_builder_symbol_flags_add(c, s, cc::AstSymbolFlagAddressTaken);
        return true;
    }
    OwnedBuffer text;
    if (which == SourceLocationBuiltin::Function) {
        /* (__FUNCTION__'s text: a destructor is "~C") */
        if (function && (analysis.entity_table[function].special !=
                             Entity::SpecialMember::Destructor ||
                         !analysis.predefined_name_text(
                             analysis.function_or_none(function),
                             PredefinedNameForm::Function, text, n.at)))
            spelling(function, text);
    } else {
        const char *name = p.file_name;
        if (which == SourceLocationBuiltin::FileName) {
            const char *slash = strrchr(name, '/');
            if (slash)
                name = slash + 1;
        }
        common::buffer_string_append(text.get(), name);
    }
    return make_cstr(text.data(), text.size());
}

} // namespace cplusplus::emission
