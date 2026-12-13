/* values.cpp: values: reads, constants, string literals, conversions (lower-internal.h) */

#include <array>
#include "lower-internal.h"
#include "frontend/cplusplus/sema/enum.h"
#include "frontend/cplusplus/print.h"

namespace cplusplus::lowering
{

/* ---- expressions ---------------------------------------------------- */

cc::AstQualifiedType CLowering::type_of(uint32_t n)
{
    return cc::ast_builder_ast(c)->nodes[n].ty;
}

/* a value whose truth is tested (the operand of !, && and ||, a
   condition): a conversion to bool tests as its operand does
   ([conv.bool]/1: "A zero value, null pointer value, or null member
   pointer value is converted to false; any other value is converted to
   true", as C's test against 0), so the int C's comparisons and logical
   operators give is tested without being made a bool first */
uint32_t CLowering::truth(uint32_t value)
{
    if (!value)
        return 0;
    const struct cc::Node &x = cc::ast_builder_ast(c)->nodes[value];
    if (x.op == cc::AstNodeCast && x.aux == cc::AstCastBool)
        return x.a;
    return value;
}

void CLowering::address_taken(uint32_t lvalue)
{
    const struct cc::Node &n = cc::ast_builder_ast(c)->nodes[lvalue];
    if (n.op == cc::AstNodeVariable)
        cc::ast_builder_symbol_flags_add(c, n.a, cc::AstSymbolFlagAddressTaken);
}

uint32_t CLowering::address_of(uint32_t lvalue, cc::AstQualifiedType pointer)
{
    address_taken(lvalue);
    return make(cc::AstNodeAddress, pointer, lvalue, 0, 0, 0, 0);
}

/* a glvalue as a C lvalue.  [expr.ass]/1 and [expr.pre.incr]/1: an
   assignment's or prefix increment's result is its left operand, an
   lvalue, which C's is not: *({ T *p; p = &lhs; *p op= rhs; p; }), the
   left operand evaluated once */
uint32_t CLowering::member_access(const SemanticNode &n, uint32_t object)
{
    const Entity &x = analysis.entity_table[n.entity_b()];
    if (!is_reference(x.type) || is_reference(n.type))
        /* a reference member being initialized ([class.base.init]) is the
           pointer itself */
        return cc::ast_builder_member(c, object, c_fields[n.entity_b()],
                                      type(n.type, n.at));
    /* [expr.ref]/6.1: a reference member is the object it refers to */
    uint32_t pointer = cc::ast_builder_member(c, object, c_fields[n.entity_b()],
                                              type(x.type, n.at));
    return dereference(pointer, type(n.type, n.at));
}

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

uint32_t CLowering::SourceLocation(const SemanticNode &n)
{
    TokenIndex at = n.at;
    EntityIndex function = n.entity_b();
    auto which = static_cast<SourceLocationBuiltin>(n.op);
    /* (a constant value's object stays where it was made) */
    if (call_site_at && which != SourceLocationBuiltin::PlacedObject) {
        at = call_site_at;
        function = call_site_function;
    }
    SourcePosition p = tokens.position(at);
    cc::AstQualifiedType t = ast_unqualified_type(type(n.type, n.at));
    if (which == SourceLocationBuiltin::Line)
        return cc::ast_builder_integer(c, t, p.line);
    if (which == SourceLocationBuiltin::Column)
        return cc::ast_builder_integer(c, t, p.column);
    auto make_cstr = [&](const char *str, size_t len,
                         cc::AstQualifiedType ptr_t) {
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
        return cast(array, ptr_t, cc::AstCastArrayDecay);
    };
    if (which == SourceLocationBuiltin::Object ||
        which == SourceLocationBuiltin::PlacedObject) {
        QualifiedType pointee = record(n.type).operand;
        cc::AstQualifiedType impl_t = type(pointee, n.at);
        for (const EmittedSourceLocation &e : source_locations)
            if (e.line == p.line && e.column == p.column &&
                e.function == function && same_file(e.file, p.file_name)) {
                uint32_t var = c_variable(c, e.symbol, impl_t);
                address_taken(var);
                location_reference = e.symbol;
                return address_of(var, t);
            }
        const char *fname = "";
        if (p.file_name)
            fname = p.file_name;
        /* (the function's name as __PRETTY_FUNCTION__ has it) */
        OwnedBuffer func_text;
        if (function &&
            !analysis.predefined_name_text(function, PredefinedNameForm::Pretty,
                                           func_text, n.at))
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
        uint32_t var = c_variable(c, s, impl_t);
        address_taken(var);
        return address_of(var, t);
    }
    OwnedBuffer text;
    if (which == SourceLocationBuiltin::Function) {
        if (function)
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
    return make_cstr(text.data(), text.size(), t);
}

/* C adds a pointer and an integer of ptrdiff_t's type */
uint32_t CLowering::to_ptrdiff(uint32_t integer)
{
    cc::AstQualifiedType d = cc::ast_builder_type_ptrdiff(c);
    if (ast_unqualified_type(type_of(integer)) == d)
        return integer;
    return cast(integer, d, cc::AstCastInteger);
}

} // namespace cplusplus::lowering
