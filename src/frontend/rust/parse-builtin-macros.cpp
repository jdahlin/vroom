/*
 * parse-builtin-macros.cpp: the macros that the language has of its own, those
 * of tokens and places.  The others are the library's (prelude.cpp).
 */
#include <string.h>

#include <array>

#include "parser.h"

namespace rust
{

/* reference.macros of the standard library that are not there yet */
static constexpr auto missing_macros = std::to_array<const char *>(
    {"asm", "env", "format", "global_asm", "include", "include_bytes",
     "include_str", "module_path", "option_env", "ready", "thread_local", "try",
     "vec"});

void Parser::unknown_macro(const Path &name)
{
    if (lenient || may_be_refused) {
        unsupported("a macro used here");
        return;
    }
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

static void append_number(OwnedArray<uint8_t> &out, Bits value)
{
    constexpr uint32_t base = 10;
    if (value >= base)
        append_number(out, value / base);
    out.append(static_cast<uint8_t>('0' + static_cast<uint32_t>(value % base)));
}

/* concat!(literals): a string */
Expression *Parser::concatenated(Expression *call, TokenKind end)
{
    call->kind = Expression::Kind::String;
    OwnedArray<uint8_t> text;
    while (!at(end) && !failed) {
        const Expression *e = expression();
        if (e->kind == Expression::Kind::Negate) {
            text.append('-');
            e = e->left;
        }
        switch (e->kind) {
        case Expression::Kind::String:
        case Expression::Kind::Float:
            for (uint8_t c : e->text)
                text.append(c);
            break;
        case Expression::Kind::Integer:
            append_number(text, e->value);
            break;
        case Expression::Kind::Character:
            append_utf8(text, static_cast<uint32_t>(e->value));
            break;
        case Expression::Kind::Bool:
            for (const char *c = spelled(e->value != 0); *c; c++)
                text.append(static_cast<uint8_t>(*c));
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
    call->offset = offset;
    offset->of = type();
    expect(TokenKind::Comma);
    OwnedArray<Expression *> parts;
    do {
        Expression *part = make(Expression::Kind::Field, current.at);
        parts.append(part);
        if (at(TokenKind::Integer)) {
            part->value = current.value;
            advance();
        } else if (at(TokenKind::Float)) {
            /* 0.1: lexed as a number */
            for (const char c : unit.text_at(current)) {
                if (c == '.') {
                    part = make(Expression::Kind::Field, current.at);
                    parts.append(part);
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
    } while (take(TokenKind::Dot));
    take(TokenKind::Comma);
    expect(end);
    offset->parts = unit.pool.list(parts);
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
    if (unit.is_named(macro, "offset_of"))
        return field_offset(call, end);
    if (unit.is_named(macro, "concat_idents") && scope->in_core) {
        OwnedArray<char> joined;
        while (at(TokenKind::Identifier) && !failed) {
            for (char c : std::string_view(
                     unit.text_of(current.name),
                     static_cast<size_t>(unit.length_of(current.name))))
                joined.append(c);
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
    if (!unit.is_named(macro, "file") && !unit.is_named(macro, "line") &&
        !unit.is_named(macro, "column"))
        return nullptr;
    /* (where the crate's own text has the call that led to this one) */
    Place place = unit.place_of(unit.outermost_call(call->at));
    if (unit.is_named(macro, "file")) {
        call->kind = Expression::Kind::String;
        OwnedArray<uint8_t> text;
        for (const char *c = place.source->path; *c; c++)
            text.append(static_cast<uint8_t>(*c));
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
    Name macro = name->last().name;
    Expression *call = make(Expression::Kind::Tuple, name->at);
    if (!may_be_built_in(unit, *name)) {
        unknown_macro(*name);
        stop();
        return call;
    }
    TokenKind end = tokens[closing(position)].kind;
    advance();
    if (Expression *made = token_macro(macro, end, call))
        return made;
    if (unit.is_named(macro, "cfg")) {
        call->kind = Expression::Kind::Bool;
        call->value = static_cast<uint64_t>(configuration());
        take(TokenKind::Comma);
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
