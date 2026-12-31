/*
 * parse-builtin-macros.cpp: the macros that the language has of its own, those
 * of tokens and places.  The others are the library's (prelude.cpp).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* reference.macros of the standard library that are not there yet */
static constexpr auto missing_macros =
    std::to_array<const char *>({"format", "ready", "thread_local", "vec"});

void Parser::unknown_macro(const Path &name)
{
    if (lenient || may_be_refused) {
        unsupported("a macro used here");
        return;
    }
    /* (rustc looks for none where the crate is no syntax tree) */
    if (unit.is_cut)
        return;
    const Name macro = name.last().name;
    bool is_known = false;
    for (const char *missing : missing_macros)
        is_known = is_known || unit.is_named(macro, missing);
    if (is_known && may_be_built_in(unit, name))
        unit.error(name.at, nullptr,
                   "the macro `%.*s!` is not supported here yet",
                   unit.length_of(macro), unit.text_of(macro));
    else
        unit.error(name.at, nullptr, "cannot find macro `%.*s` in this scope",
                   unit.length_of(macro), unit.text_of(macro));
}

static const char *spelled(bool value)
{
    if (value)
        return "true";
    return "false";
}

void append_number(OwnedArray<uint8_t> &out, Bits value)
{
    constexpr uint32_t base = 10;
    if (value >= base)
        append_number(out, value / base);
    out.push_back(
        static_cast<uint8_t>('0' + static_cast<uint32_t>(value % base)));
}

/* concat!(literals): a string */
Expression *Parser::concatenated(Expression *call, TokenKind end)
{
    call->kind = Expression::Kind::String;
    OwnedArray<uint8_t> text;
    while (!at(end) && !failed) {
        const Expression *e = expression();
        if (e->kind == Expression::Kind::Negate) {
            text.push_back('-');
            e = e->left;
        }
        switch (e->kind) {
        case Expression::Kind::String:
        case Expression::Kind::Float:
            for (uint8_t c : e->text)
                text.push_back(c);
            break;
        case Expression::Kind::Integer:
            append_number(text, e->value);
            break;
        case Expression::Kind::Character:
            append_utf8(text, static_cast<uint32_t>(e->value));
            break;
        case Expression::Kind::Bool:
            for (const char *c = spelled(e->value != 0); *c; c++)
                text.push_back(static_cast<uint8_t>(*c));
            break;
        default:
            if (!failed)
                unit.error(e->at, nullptr, "expected a literal");
            stop();
            break;
        }
        if (!take(TokenKind::Comma))
            break;
    }
    expect(end);
    call->text = unit.pool.list(text);
    return call;
}

/* offset_of!(T, a.0.b): a usize whose value the checker finds */
Expression *Parser::field_offset(Expression *call, TokenKind end)
{
    call->kind = Expression::Kind::Integer;
    auto *offset = unit.pool.make<FieldOffset>();
    call->add_more(unit.pool).offset = offset;
    offset->at = call->at;
    offset->of = type_in("`offset_of!` parameters");
    expect(TokenKind::Comma);
    OwnedArray<Expression *> parts;
    bool goes_on = true;
    while (goes_on && !failed) {
        Expression *part = make(Expression::Kind::Field, current.at);
        parts.push_back(part);
        goes_on = false;
        if (at(TokenKind::Integer)) {
            if (current.suffix)
                unit.error(current.at, nullptr,
                           "suffixes on a tuple index are invalid");
            part->value = current.literal->value;
            advance();
        } else if (at(TokenKind::Float)) {
            /* 0.1: lexed as a number */
            const std::string_view digits = unit.text_at(current);
            /* (`0. 1`) */
            goes_on = digits.ends_with('.');
            for (const char c : digits.substr(0, digits.size() - goes_on)) {
                if (c == '.') {
                    part = make(Expression::Kind::Field, current.at);
                    parts.push_back(part);
                } else if (c >= '0' && c <= '9') {
                    part->value =
                        part->value * 10 + static_cast<unsigned char>(c - '0');
                } else {
                    fail("a field's name");
                    break;
                }
            }
            advance();
        } else {
            part->name = identifier();
        }
        goes_on = take(TokenKind::Dot) || goes_on;
    }
    take(TokenKind::Comma);
    expect(end);
    offset->parts = unit.pool.list(parts);
    return call;
}

static List<uint8_t> bytes_of(Unit &unit, std::string_view text)
{
    OwnedArray<uint8_t> bytes;
    for (const char c : text)
        bytes.push_back(static_cast<uint8_t>(c));
    return unit.pool.list(bytes);
}

/* concat_bytes!(b"..", b'c', 1, [2, 3]) */
void Parser::joined_bytes(const Expression &e, OwnedArray<uint8_t> &out)
{
    switch (e.kind) {
    case Expression::Kind::ByteString:
        for (const uint8_t c : e.text)
            out.push_back(c);
        return;
    case Expression::Kind::Integer:
        out.push_back(static_cast<uint8_t>(e.value));
        return;
    case Expression::Kind::Array:
        for (const Expression *item : e.items)
            joined_bytes(*item, out);
        return;
    case Expression::Kind::Repeat:
        for (Bits n = 0; n < e.right->value; n++)
            joined_bytes(*e.left, out);
        return;
    default:
        if (!failed)
            unit.error(e.at, nullptr, "expected a byte literal");
        stop();
        return;
    }
}

/* env!("NAME", "what to say"), option_env!("NAME"): of the compiler's run */
Expression *Parser::environment(Expression *call, TokenKind end, bool is_option)
{
    static constexpr auto none =
        std::to_array<const char *>({"option", "Option", "None"});
    static constexpr auto some =
        std::to_array<const char *>({"option", "Option", "Some"});
    const Expression *name = expression();
    const Expression *message = nullptr;
    if (take(TokenKind::Comma) && !at(end)) {
        message = expression();
        take(TokenKind::Comma);
    }
    expect(end);
    if (failed)
        return call;
    OwnedArray<char> key;
    for (const uint8_t c : name->text)
        key.push_back(static_cast<char>(c));
    key.push_back('\0');
    /* (what the program asks for, not an option of the compiler's) */
    const char *value = getenv(key.data()); /* NOLINT(concurrency-mt-unsafe) */
    for (const Variable &v : scope->root()->variables)
        if (v.name == key.data())
            value = v.value;
    if (value) {
        call->kind = Expression::Kind::String;
        call->text = bytes_of(unit, value);
        if (!is_option)
            return call;
        Expression *made = make(Expression::Kind::Call, call->at);
        made->left = make(Expression::Kind::Path, call->at);
        made->left->path =
            library_path(call->at, {some.data(), some.data() + some.size()});
        made->items = unit.pool.list(&call, 1);
        return made;
    }
    if (is_option) {
        auto *text = unit.pool.make<TypeSyntax>();
        text->at = call->at;
        text->kind = TypeSyntax::Kind::Reference;
        text->element = named_type(unit.intern("str"), call->at);
        call->kind = Expression::Kind::Path;
        call->path =
            library_path(call->at, {none.data(), none.data() + none.size()});
        PathSegment &last = call->path->segments[none.size()];
        last.has_arguments = true;
        last.arguments = unit.pool.list(&text, 1);
        return call;
    }
    if (message)
        unit.error(call->at, nullptr, "%.*s",
                   static_cast<int>(message->text.count),
                   static_cast<const char *>(
                       static_cast<const void *>(message->text.items)));
    else
        unit.error(call->at, nullptr,
                   "environment variable `%s` not defined at compile time",
                   key.data());
    stop();
    return call;
}

/* a::b, where the call is */
List<uint8_t> Parser::module_path()
{
    OwnedArray<char> text;
    OwnedArray<const Module *> modules;
    const uint32_t edition = unit.edition_at(current.at, *scope);
    const Module *m = scope->nearest();
    for (; m->parent; m = m->parent->nearest())
        modules.push_back(m);
    if (is_keyword(m->name) || is_reserved(m->name, edition)) {
        text.push_back('r');
        text.push_back('#');
    }
    unit.write_crate(*m, text);
    for (size_t i = modules.size(); i-- > 0;) {
        text.push_back(':');
        text.push_back(':');
        if (is_keyword(modules[i]->name) ||
            is_reserved(modules[i]->name, edition)) {
            text.push_back('r');
            text.push_back('#');
        }
        for (int c = 0; c < unit.length_of(modules[i]->name); c++)
            text.push_back(unit.text_of(modules[i]->name)[c]);
    }
    return bytes_of(unit, {text.data(), text.size()});
}

/* value, which is to be of the type: convert::identity::<T>(value) */
Expression *Parser::ascribed(Expression *value, TypeSyntax *to)
{
    static constexpr auto same =
        std::to_array<const char *>({"convert", "identity"});
    Expression *call = make(Expression::Kind::Call, value->at);
    call->left = make(Expression::Kind::Path, value->at);
    call->left->path =
        library_path(value->at, {same.data(), same.data() + same.size()});
    PathSegment &last = call->left->path->segments[same.size()];
    last.has_arguments = true;
    last.arguments = unit.pool.list(&to, 1);
    call->items = unit.pool.list(&value, 1);
    return call;
}

/* the macros that are a literal; null: it is none of them */
Expression *Parser::token_macro(Name macro, TokenKind end, Expression *call)
{
    if (unit.is_named(macro, "concat"))
        return concatenated(call, end);
    if (unit.is_named(macro, "stringify")) {
        OwnedArray<uint8_t> text;
        uint32_t from = position;
        while (!at(end))
            skip_tree();
        append_text(unit, tokens.items + from, position - from, text);
        call->kind = Expression::Kind::String;
        call->text = unit.pool.list(text);
        advance();
        return call;
    }
    /* (what std was built for: its one use of env!) */
    if (unit.is_named(macro, "env") && scope->in_core &&
        Unit::string_of(current) == "STD_ENV_ARCH") {
        advance();
        expect(end);
        call->kind = Expression::Kind::String;
        const std::string_view name = unit.architecture();
        call->text = unit.pool.list(static_cast<const uint8_t *>(
                                        static_cast<const void *>(name.data())),
                                    static_cast<uint32_t>(name.size()));
        return call;
    }
    if (unit.is_named(macro, "asm") || unit.is_named(macro, "global_asm") ||
        unit.is_named(macro, "naked_asm"))
        return assembly(call, macro, end);
    if (unit.is_named(macro, "offset_of"))
        return field_offset(call, end);
    if (unit.is_named(macro, "iter") && unit.has_newer_library) {
        /* a closure whose call makes a gen { } */
        call->kind = Expression::Kind::Closure;
        call->coroutine = Coroutine::Gen;
        Expression *made = coroutine_closure(call);
        expect(end);
        return made;
    }
    if (unit.is_named(macro, "env") || unit.is_named(macro, "option_env"))
        return environment(call, end, unit.is_named(macro, "option_env"));
    if (unit.is_named(macro, "module_path")) {
        expect(end);
        call->kind = Expression::Kind::String;
        call->text = module_path();
        return call;
    }
    if (unit.is_named(macro, "concat_bytes")) {
        OwnedArray<uint8_t> bytes;
        while (!at(end) && !failed) {
            joined_bytes(*expression(), bytes);
            if (!take(TokenKind::Comma))
                break;
        }
        expect(end);
        call->kind = Expression::Kind::ByteString;
        call->text = unit.pool.list(bytes);
        return call;
    }
    if (unit.is_named(macro, "log_syntax") ||
        unit.is_named(macro, "trace_macros")) {
        while (!at(end))
            skip_tree();
        advance();
        return call;
    }
    if (unit.is_named(macro, "wrap_binder") ||
        unit.is_named(macro, "unwrap_binder")) {
        /* (an unsafe<'a> T is a T here) */
        Expression *value = expression();
        if (take(TokenKind::Semicolon))
            type();
        expect(end);
        return value;
    }
    if (unit.is_named(macro, "type_ascribe")) {
        Expression *value = expression();
        expect(TokenKind::Comma);
        TypeSyntax *to = type();
        take(TokenKind::Comma);
        expect(end);
        value->is_ascribed = true;
        return ascribed(value, to);
    }
    if (unit.is_named(macro, "concat_idents") && scope->in_core) {
        OwnedArray<char> joined;
        while (at(TokenKind::Identifier) && !failed) {
            for (char c : std::string_view(
                     unit.text_of(current.name),
                     static_cast<size_t>(unit.length_of(current.name))))
                joined.push_back(c);
            advance();
            take(TokenKind::Comma);
        }
        expect(end);
        call->kind = Expression::Kind::Path;
        call->path = unit.pool.make<Path>();
        call->path->at = call->at;
        call->path->scope = scope;
        const PathSegment named{
            .name = unit.intern(joined.data(), joined.size()), .at = call->at};
        call->path->segments = unit.pool.list(&named, 1);
        return call;
    }
    if (unit.is_named(macro, "compile_error")) {
        const Expression *message = expression();
        take(TokenKind::Comma);
        expect(end);
        if (!failed)
            unit.error(call->at, nullptr, "%.*s",
                       static_cast<int>(message->text.count),
                       static_cast<const char *>(
                           static_cast<const void *>(message->text.items)));
        stop();
        return call;
    }
    if (unit.is_named(macro, "gca")) {
        Expression *of_type = expression();
        expect(end);
        of_type->is_of_type = true;
        if (!failed && !matching)
            of_type->is_complex = !require_direct(*of_type);
        return of_type;
    }
    if (!unit.is_named(macro, "file") && !unit.is_named(macro, "line") &&
        !unit.is_named(macro, "column"))
        return nullptr;
    /* (where the crate's own text has the call that led to this one) */
    Place place = unit.place_of(unit.outermost_call(call->at));
    if (unit.is_named(macro, "file")) {
        call->kind = Expression::Kind::String;
        OwnedArray<uint8_t> text;
        for (const char *c = unit.path_in_program(*place.source); *c; c++)
            text.push_back(static_cast<uint8_t>(*c));
        call->text = unit.pool.list(text);
    } else {
        call->kind = Expression::Kind::Integer;
        call->suffix = unit.intern("u32");
        call->value = place.line;
        if (unit.is_named(macro, "column"))
            call->value = place.column;
    }
    expect(end);
    return call;
}

Expression *Parser::built_in_macro(Path *name)
{
    Stream outside;
    if (enter_unwrapped(outside)) {
        Expression *made = built_in_macro(name);
        go_back(outside);
        if (!failed)
            skip_tree();
        return made;
    }
    const Name macro = compiler_macro(unit, *name, textual);
    Expression *call = make(Expression::Kind::Tuple, name->at);
    note_call(*name);
    if (!macro) {
        unknown_macro(*name);
        stop();
        return call;
    }
    gate_macro(name->at, macro);
    if (traces(*name)) {
        skip_tree();
        return call;
    }
    const bool is_text = unit.is_named(macro, "include_str");
    if (is_text || unit.is_named(macro, "include_bytes")) {
        uint32_t file = 0;
        if (!included_file(file, true))
            return call;
        call->kind = Expression::Kind::ByteString;
        if (is_text)
            call->kind = Expression::Kind::String;
        const SourceText &source_text = unit.sources[file];
        call->text = bytes_of(unit, {source_text.text, source_text.length});
        return call;
    }
    TokenKind end = tokens[closing(position)].kind;
    advance();
    if (Expression *made = token_macro(macro, end, call))
        return made;
    if (unit.is_named(macro, "cfg")) {
        call->kind = Expression::Kind::Bool;
        uint32_t last = position;
        while (tokens[last].kind != TokenKind::End &&
               !closes(tokens[last].kind))
            if (opens(tokens[last].kind))
                last = closing(last) + 1;
            else
                last++;
        if (!check_condition(call->at, position, last, "cfg!")) {
            go_to(last);
        } else {
            call->value = static_cast<uint64_t>(configuration());
            take(TokenKind::Comma);
        }
        expect(end);
        return call;
    }
    const bool ends_line = unit.is_named(macro, "format_args_nl");
    if (ends_line || unit.is_named(macro, "format_args")) {
        call = format_arguments(call->at, ends_line);
        take(TokenKind::Comma);
        expect(end);
        return call;
    }
    if (!failed)
        unknown_macro(*name);
    stop();
    return call;
}

} // namespace rust

} // extern "C++"
