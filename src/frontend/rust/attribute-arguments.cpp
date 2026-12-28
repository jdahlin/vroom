/*
 * attribute-arguments.cpp: what is wrong with an attribute's arguments, before
 * they are read: a cfg's condition, the names in #[link(...)] and the like,
 * the hints of a #[repr(...)], and the lints of an #[allow(...)].
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* is a word of `choices` */
bool is_choice(std::string_view choices, std::string_view word)
{
    while (!choices.empty()) {
        const size_t end = choices.find(' ');
        if (choices.substr(0, end) == word)
            return true;
        if (end == std::string_view::npos)
            return false;
        choices.remove_prefix(end + 1);
    }
    return false;
}

static bool is_literal(TokenKind kind)
{
    switch (kind) {
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::Character:
    case TokenKind::True:
    case TokenKind::False:
        return true;
    default:
        return false;
    }
}

/* (a = "b", c), whose names are `names`: an error's code, or null */
const char *Parser::ill_formed_names(std::string_view names) const
{
    if (!at(TokenKind::LeftParenthesis))
        return "E0539";
    const uint32_t end = closing(position);
    for (uint32_t n = position + 1; n < end; n++) {
        const Token &t = tokens[n];
        /* (what a macro is given is not looked at) */
        if (t.kind == TokenKind::OpenGroup)
            return nullptr;
        if (is_literal(t.kind))
            return "E0565";
        const std::string_view word = unit.text_at(t);
        if (t.kind != TokenKind::Identifier || !is_choice(names, word))
            return "E0539";
        for (uint32_t k = position + 1; k < n; k++)
            if (tokens[k].kind == TokenKind::Identifier &&
                tokens[k].name == t.name && word != "enable" &&
                tokens[k - 1].kind != TokenKind::Equal)
                return "E0538";
        const TokenKind behind = tokens[n + 1].kind;
        if (word == "soft" && behind != TokenKind::Equal) {
            n++;
        } else if (word == "cfg") {
            if (behind != TokenKind::LeftParenthesis)
                return "E0539";
            const Condition is = condition_from(n + 2);
            if (is.code)
                return is.code;
            if (is.end != closing(n + 1))
                return "E0805";
            n = is.end + 1;
        } else if (behind != TokenKind::Equal ||
                   (is_literal(tokens[n + 2].kind) &&
                    tokens[n + 2].kind != TokenKind::String)) {
            return "E0539";
        } else if (tokens[n + 2].kind != TokenKind::String) {
            return nullptr;
        } else {
            n += 3;
        }
        if (n < end && tokens[n].kind != TokenKind::Comma)
            return nullptr;
    }
    return nullptr;
}

/* the text of `name` in the (a = "b") here; is_there: there is one */
std::string_view Parser::named_text(std::string_view name, bool &is_there) const
{
    const uint32_t end = closing(position);
    for (uint32_t n = position + 1; n < end; n++)
        if (tokens[n].kind == TokenKind::Identifier &&
            unit.text_at(tokens[n]) == name &&
            tokens[n - 1].kind != TokenKind::Equal) {
            is_there = true;
            if (tokens[n + 2].kind == TokenKind::String)
                return Unit::string_of(tokens[n + 2]);
        }
    return {};
}

/* #[name = value]: a literal, or a macro that has one */
bool Parser::check_value()
{
    if (!at(TokenKind::Equal))
        return true;
    uint32_t n = position + 1;
    const bool is_group = tokens[n].kind == TokenKind::OpenGroup;
    while (tokens[n].kind == TokenKind::OpenGroup)
        n++;
    const Token first = tokens[n];
    switch (first.kind) {
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::Character:
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::True:
    case TokenKind::False:
        n++;
        break;
    case TokenKind::Identifier:
    case TokenKind::PathSeparator:
    case TokenKind::Crate:
        while (tokens[n].kind == TokenKind::Identifier ||
               tokens[n].kind == TokenKind::PathSeparator ||
               tokens[n].kind == TokenKind::Crate)
            n++;
        if (tokens[n].kind == TokenKind::Not) {
            name_in_passing(first.name);
            n = closing(n + 1) + 1;
            break;
        }
        [[fallthrough]];
    default:
        refuse(first.at, nullptr, "attribute value must be a literal");
        return false;
    }
    if (!is_group || tokens[n].kind == TokenKind::CloseGroup)
        return true;
    refuse(first.at, nullptr, "attribute value must be a literal");
    return false;
}

/* what #[crate_type], #[crate_name], #[link_name] and #[export_name] name */
void Parser::check_text(std::string_view of, bool is_crates)
{
    if (!at(TokenKind::Equal) || ahead(1).kind != TokenKind::String)
        return;
    const Location where = ahead(1).at;
    const std::string_view text = Unit::string_of(ahead(1));
    if (is_crates && of == "crate_type" &&
        !is_choice("bin lib rlib dylib cdylib staticlib proc-macro sdylib",
                   text))
        unit.lint(Lint::CrateTypes, where, "invalid `crate_type` value");
    if (is_crates && of == "crate_name" && text.empty())
        refuse(where, nullptr, "crate name must not be empty");
    const bool is_link = of == "link_name";
    if (!is_link && of != "export_name")
        return;
    if (text.contains('\0') && is_link)
        refuse(where, "E0648", "link name may not contain null characters");
    else if (text.contains('\0'))
        refuse(where, "E0648", "`export_name` may not contain null characters");
    else if (text.empty() && is_link)
        refuse(where, "E0454", "link name must not be empty");
    else if (text.empty())
        refuse(where, nullptr, "`export_name` may not be empty");
}

/* #[link(...)], whose names are right */
void Parser::check_link(Location where)
{
    bool has_name = false, has_kind = false, has_modifiers = false,
         is_import = false, has_module = false, has_condition = false;
    const std::string_view name = named_text("name", has_name);
    const std::string_view kind = named_text("kind", has_kind);
    std::string_view modifiers = named_text("modifiers", has_modifiers);
    const std::string_view import = named_text("import_name_type", is_import);
    named_text("wasm_import_module", has_module);
    named_text("cfg", has_condition);
    if ((has_kind &&
         !is_choice("static dylib framework raw-dylib link-arg", kind)) ||
        (is_import && !is_choice("decorated noprefix undecorated", import)))
        refuse(where, "E0539", "malformed `link` attribute input");
    if (has_module && (has_name || has_kind || has_condition))
        refuse(where, nullptr,
               "`wasm_import_module` is incompatible with other arguments in "
               "`#[link]` attributes");
    else if (!has_module && !has_name)
        refuse(where, "E0459",
               "`#[link]` attribute requires a `name = \"string\"` argument");
    else if (!has_module && name.empty())
        refuse(where, "E0454", "link name must not be empty");
    else if (name.contains('\0'))
        refuse(where, "E0648", "link name may not contain null characters");
    if (is_import && kind != "raw-dylib")
        refuse(where, nullptr,
               "import name type is only supported for link kind `raw-dylib`");
    const std::string_view all = modifiers;
    while (has_modifiers) {
        const size_t end = modifiers.find(',');
        std::string_view one = modifiers.substr(0, end);
        const auto before = static_cast<size_t>(modifiers.data() - all.data());
        if (one.empty() || (one[0] != '+' && one[0] != '-')) {
            refuse(where, nullptr,
                   "invalid linking modifier syntax, expected '+' or '-' "
                   "prefix");
            return;
        }
        one.remove_prefix(1);
        if (!is_choice("bundle verbatim whole-archive as-needed export-symbols",
                       one))
            refuse(where, "E0539", "malformed `link` attribute input");
        else if (all.substr(0, before).contains(one))
            refuse(where, nullptr,
                   unit.joined("multiple `", one,
                               "` modifiers in a single `modifiers` "
                               "argument"));
        if (end == std::string_view::npos)
            return;
        modifiers.remove_prefix(end + 1);
    }
}

/* ---- cfg ---- */

/* the condition at tokens[n], and where it ends */
Parser::Condition Parser::condition_from(uint32_t n) const
{
    const Token &t = tokens[n];
    if (t.kind == TokenKind::OpenGroup) {
        Condition within = condition_from(n + 1);
        if (!within.code)
            within.end++;
        return within;
    }
    if (t.kind == TokenKind::True || t.kind == TokenKind::False)
        return {.end = n + 1};
    if (closes(t.kind) || t.kind == TokenKind::End)
        return {.end = n, .code = "E0805"};
    if (t.kind != TokenKind::Identifier ||
        tokens[n + 1].kind == TokenKind::PathSeparator)
        return {.end = n, .code = "E0539"};
    if (tokens[n + 1].kind == TokenKind::Equal) {
        const TokenKind value = tokens[n + 2].kind;
        if (value == TokenKind::OpenGroup)
            return {.end = closing(n + 2) + 1};
        if (value != TokenKind::String && is_literal(value))
            return {.end = n, .code = "E0539"};
        return {.end = n + 3};
    }
    if (tokens[n + 1].kind != TokenKind::LeftParenthesis)
        return {.end = n + 1};
    const uint32_t end = closing(n + 1);
    const std::string_view name = unit.text_at(t);
    if (name == "version" || name == "target" || name == "accessible")
        return {.end = end + 1};
    if (name != "all" && name != "any" && name != "not")
        return {.end = n, .code = "E0537", .predicate = t.name, .at = t.at};
    uint32_t count = 0;
    for (n += 2; n < end; n++) {
        const Condition one = condition_from(n);
        if (one.code)
            return one;
        count++;
        n = one.end;
        if (tokens[n].kind != TokenKind::Comma)
            break;
    }
    if (name == "not" && count != 1)
        return {.end = n, .code = "E0805"};
    return {.end = end + 1};
}

/* what cfg, cfg_attr or cfg! has from tokens[n] on.  false: nothing that can
   be read, and the error is given at `where` */
bool Parser::check_condition(Location where, uint32_t n, uint32_t end,
                             std::string_view of)
{
    if (scope->in_core)
        return true;
    const bool is_before = of == "cfg_attr";
    std::string_view what = "` attribute input";
    if (of == "cfg!") {
        of = "cfg";
        what = "` macro input";
    }
    Condition is = condition_from(n);
    if (is.code && is.predicate) {
        refuse(is.at, is.code,
               unit.joined("invalid predicate `",
                           std::string_view(unit.text_of(is.predicate),
                                            static_cast<size_t>(
                                                unit.length_of(is.predicate))),
                           "`"));
        return false;
    }
    if (!is.code && is_before && is.end == end) {
        refuse(tokens[end].at, nullptr,
               "expected `,`, found end of `cfg_attr` input");
        return false;
    }
    const bool is_all =
        is.end == end ||
        (is.end + 1 == end && tokens[is.end].kind == TokenKind::Comma);
    if (!is.code && !is_before && !is_all &&
        tokens[is.end].kind == TokenKind::Comma) {
        if (of == "cfg" && what == "` macro input") {
            refuse(where, nullptr, "expected 1 cfg-pattern");
            return false;
        }
        is.code = "E0805";
    }
    if (!is.code)
        return true;
    if (is_before && n == end)
        is.code = "E0539";
    refuse(where, is.code, unit.joined("malformed `", of, what));
    return false;
}

/* ---- repr ---- */

struct ReprRow {
    std::string_view name;
    ReprHint::Kind kind;
};
static constexpr auto repr_names = std::to_array<ReprRow>({
    {.name = "C", .kind = ReprHint::Kind::C},
    {.name = "Rust", .kind = ReprHint::Kind::Rust},
    {.name = "transparent", .kind = ReprHint::Kind::Transparent},
    {.name = "simd", .kind = ReprHint::Kind::Simd},
    {.name = "align", .kind = ReprHint::Kind::Align},
    {.name = "packed", .kind = ReprHint::Kind::Packed},
    {.name = "u8", .kind = ReprHint::Kind::Integer},
    {.name = "i8", .kind = ReprHint::Kind::Integer},
    {.name = "u16", .kind = ReprHint::Kind::Integer},
    {.name = "i16", .kind = ReprHint::Kind::Integer},
    {.name = "u32", .kind = ReprHint::Kind::Integer},
    {.name = "i32", .kind = ReprHint::Kind::Integer},
    {.name = "u64", .kind = ReprHint::Kind::Integer},
    {.name = "i64", .kind = ReprHint::Kind::Integer},
    {.name = "u128", .kind = ReprHint::Kind::Integer},
    {.name = "i128", .kind = ReprHint::Kind::Integer},
    {.name = "usize", .kind = ReprHint::Kind::Integer},
    {.name = "isize", .kind = ReprHint::Kind::Integer},
});

/* the (8) of align and packed */
uint64_t Parser::represented_bytes(Location where, bool is_align)
{
    const char *kind = "packed", *code = "E0552";
    if (is_align) {
        kind = "align";
        code = "E0693";
    }
    if (at(TokenKind::Equal)) {
        refuse(where, "E0693",
               unit.joined("incorrect `repr(", kind, ")` attribute format"));
        skip_attribute_arguments();
        return 0;
    }
    if (!at(TokenKind::LeftParenthesis)) {
        if (!is_align)
            return 1;
        refuse(where, "E0589",
               "invalid `repr(align)` attribute: `align` needs an argument");
        return 0;
    }
    if (!check_literal())
        return 0;
    const uint32_t end = closing(position);
    advance();
    const bool is_group = take(TokenKind::OpenGroup);
    const Token value = current;
    uint32_t size = 1;
    if (is_group)
        size = 2;
    if (position + size != end) {
        refuse(where, code,
               unit.joined("incorrect `repr(", kind, ")` attribute format"));
        go_to(end + 1);
        return 0;
    }
    go_to(end + 1);
    constexpr uint64_t most = 1u << 29;
    const auto bytes = static_cast<uint64_t>(value.value);
    std::string_view why = ")` attribute: not a power of two";
    if (value.kind != TokenKind::Integer || value.suffix)
        why = ")` attribute: not an unsuffixed integer";
    else if (std::has_single_bit(bytes) && bytes <= most)
        return bytes;
    else if (std::has_single_bit(bytes))
        why = ")` attribute: larger than 2^29";
    refuse(value.at, "E0589", unit.joined("invalid `repr(", kind, why));
    return 0;
}

/* one of #[repr(...)]'s */
void Parser::represent(Attributes &given)
{
    Representation &r = given.representation;
    const Location where = current.at;
    /* (a macro's $repr:ty) */
    if (take(TokenKind::OpenGroup)) {
        represent(given);
        expect(TokenKind::CloseGroup);
        return;
    }
    if (is_literal(current.kind)) {
        refuse(where, "E0565", "meta item in `repr` must be an identifier");
        skip_attribute_arguments();
        return;
    }
    const Name name = identifier();
    const std::string_view text(unit.text_of(name),
                                static_cast<size_t>(unit.length_of(name)));
    const ReprRow *found = nullptr;
    for (const ReprRow &row : repr_names)
        if (row.name == text)
            found = &row;
    if (!found) {
        refuse(where, "E0552", "unrecognized representation hint");
        skip_attribute_arguments();
        return;
    }
    OwnedArray<ReprHint> hints;
    for (const ReprHint &before : given.hints)
        hints.push_back(before);
    hints.push_back({.kind = found->kind, .at = where});
    given.hints = unit.pool.list(hints);
    switch (found->kind) {
    case ReprHint::Kind::Transparent:
        r.is_transparent = true;
        break;
    case ReprHint::Kind::C:
        r.is_c = true;
        break;
    case ReprHint::Kind::Simd:
        gate(where, "repr_simd",
             "SIMD types are experimental and possibly buggy");
        r.is_simd = true;
        /* (core::arch's, arch.cpp) */
        r.is_vector = scope->in_core && r.is_c;
        break;
    case ReprHint::Kind::Integer:
        r.number = name;
        break;
    case ReprHint::Kind::Align:
        r.align = std::max(
            r.align, static_cast<uint32_t>(represented_bytes(where, true)));
        return;
    case ReprHint::Kind::Packed: {
        const uint64_t bytes = represented_bytes(where, false);
        if (r.packed && bytes && r.packed != bytes)
            unit.error(where, "E0634",
                       "type has conflicting packed representation hints");
        else if (bytes)
            r.packed = static_cast<uint32_t>(bytes);
        return;
    }
    default:
        break;
    }
    if (at(TokenKind::LeftParenthesis))
        refuse(where, "E0552",
               unit.joined("invalid representation hint: `", text,
                           "` does not take a parenthesized argument list"));
    else if (at(TokenKind::Equal))
        refuse(where, "E0552",
               unit.joined("invalid representation hint: `", text,
                           "` does not take a value"));
    skip_attribute_arguments();
}

/* at (: whether one token is in it, and not an expression, which no
   attribute reads */
bool Parser::check_literal()
{
    const TokenKind first = ahead(1).kind;
    std::string_view what = "expression";
    if (first == TokenKind::OpenGroup && closing(position + 1) > position + 3)
        what = "`expr` metavariable";
    else if (first != TokenKind::Minus)
        return true;
    refuse(ahead(1).at, nullptr,
           unit.joined("expected a literal (`1u8`, `1.0f32`, `\"string\"`, "
                       "etc.) here, found ",
                       what, ""));
    skip_tree();
    return false;
}

/* #[rustc_align(16)]: 0 if it is not right */
uint32_t Parser::alignment()
{
    if (!check_literal())
        return 0;
    expect(TokenKind::LeftParenthesis);
    const bool is_group = take(TokenKind::OpenGroup);
    const Token value = current;
    advance();
    if (is_group)
        expect(TokenKind::CloseGroup);
    expect(TokenKind::RightParenthesis);
    constexpr uint64_t most = 1u << 29;
    const auto bytes = static_cast<uint64_t>(value.value);
    std::string_view why = "not a power of two";
    if (value.kind != TokenKind::Integer || value.suffix)
        why = "not an unsuffixed integer";
    else if (std::has_single_bit(bytes) && bytes <= most)
        return static_cast<uint32_t>(bytes);
    else if (std::has_single_bit(bytes))
        why = "larger than 2^29";
    refuse(value.at, "E0589",
           unit.joined("invalid alignment value: ", why, ""));
    return 0;
}

/* of an item, which is a type if it is one of the three */
void Parser::check_hints(const List<ReprHint> &hints, bool is_struct,
                         bool is_enum, bool is_union)
{
    uint32_t integers = 0, others = 0;
    bool is_transparent = false, is_rust = false, is_simd = false, is_c = false;
    for (const ReprHint &hint : hints) {
        const char *wanted = nullptr;
        if (hint.kind == ReprHint::Kind::Align &&
            (at_function() || at(TokenKind::Static))) {
            const char *what = "functions";
            if (at(TokenKind::Static))
                what = "statics";
            refuse(hint.at, nullptr,
                   unit.joined("`#[repr(align(...))]` is not supported on ",
                               what, ""));
            continue;
        }
        if (!is_struct && !is_enum && !is_union)
            wanted = "attribute should be applied to a struct, enum, or union";
        else if (hint.kind == ReprHint::Kind::Integer && !is_enum)
            wanted = "attribute should be applied to an enum";
        else if (hint.kind == ReprHint::Kind::Packed && is_enum)
            wanted = "attribute should be applied to a struct or union";
        else if (hint.kind == ReprHint::Kind::Simd && !is_struct)
            wanted = "attribute should be applied to a struct";
        if (wanted)
            refuse(hint.at, "E0517", wanted);
        integers += hint.kind == ReprHint::Kind::Integer;
        others += hint.kind != ReprHint::Kind::Align &&
                  hint.kind != ReprHint::Kind::Packed;
        is_transparent =
            is_transparent || hint.kind == ReprHint::Kind::Transparent;
        is_rust = is_rust || hint.kind == ReprHint::Kind::Rust;
        is_simd = is_simd || hint.kind == ReprHint::Kind::Simd;
        is_c = is_c || hint.kind == ReprHint::Kind::C;
    }
    if (is_transparent && hints.count > 1) {
        const char *what = "transparent struct cannot have other repr hints";
        if (is_enum)
            what = "transparent enum cannot have other repr hints";
        else if (is_union)
            what = "transparent union cannot have other repr hints";
        refuse(hints[0].at, "E0692", what);
    } else if (integers > 1 || (is_rust && others > 1) || (is_simd && is_c)) {
        refuse(hints[0].at, "E0566", "conflicting representation hints");
    }
}

/* ---- lints ---- */

/* (unused, clippy::all, reason = "...") */
void Parser::check_lint_names()
{
    if (scope->in_core || matching || failed || !at(TokenKind::LeftParenthesis))
        return;
    const uint32_t end = closing(position);
    for (uint32_t n = position + 1; n < end; n++) {
        const uint32_t first = n;
        if (tokens[n].kind == TokenKind::OpenGroup)
            return;
        bool is_name = !is_literal(tokens[n].kind);
        uint32_t parts = 1;
        while (tokens[n + 1].kind == TokenKind::PathSeparator) {
            n += 2;
            parts++;
        }
        n++;
        if (tokens[n].kind == TokenKind::Equal) {
            /* (the last one, and a text) */
            is_name = unit.text_at(tokens[first]) == "reason" &&
                      tokens[n + 1].kind == TokenKind::String;
            n += 2;
            is_name = is_name &&
                      (n == end ||
                       (n + 1 == end && tokens[n].kind == TokenKind::Comma));
        } else if (tokens[n].kind == TokenKind::LeftParenthesis) {
            is_name = false;
            n = closing(n) + 1;
        }
        if (!is_name)
            refuse(tokens[first].at, "E0452", "malformed lint attribute input");
        const std::string_view tool = unit.text_at(tokens[first]);
        bool is_known = tool == "clippy" || tool == "rustc" ||
                        tool == "rustdoc" || tool == "miri" ||
                        tool == "rust_analyzer" || tool == "diagnostic" ||
                        tool == "rustfmt";
        for (const Name given : scope->root()->tools)
            is_known = is_known || given == tokens[first].name;
        if (is_name && parts > 1 && !is_known)
            refuse(tokens[first].at, "E0710",
                   unit.joined("unknown tool name `", tool,
                               "` found in scoped lint"));
        if (tokens[n].kind != TokenKind::Comma)
            return;
    }
}

} // namespace rust

} // extern "C++"
