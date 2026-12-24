/*
 * parse-builtin-macros.cpp: the macros that the language or core has of its
 * own: printing, panics, assertions, and those of tokens and places.
 */
#include <stdio.h>
#include <string.h>

#include <array>

#include "parser.h"

namespace rust
{

struct MacroRow {
    const char *name;
    Macro macro;
    /* a panic's message before the arguments', and without any */
    const char *prefix;
    const char *alone;
    /* there only with debug assertions */
    bool only_debug = false;
};

static constexpr auto macro_rows = std::to_array<MacroRow>({
    {.name = "print",
     .macro = Macro::Print,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "println",
     .macro = Macro::PrintLine,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "eprint",
     .macro = Macro::ErrorPrint,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "eprintln",
     .macro = Macro::ErrorPrintLine,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "panic",
     .macro = Macro::Panic,
     .prefix = "",
     .alone = "explicit panic"},
    {.name = "unreachable",
     .macro = Macro::Panic,
     .prefix = "internal error: entered unreachable code: ",
     .alone = "internal error: entered unreachable code"},
    {.name = "todo",
     .macro = Macro::Panic,
     .prefix = "not yet implemented: ",
     .alone = "not yet implemented"},
    {.name = "unimplemented",
     .macro = Macro::Panic,
     .prefix = "not implemented: ",
     .alone = "not implemented"},
    {.name = "assert",
     .macro = Macro::Assert,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "assert_eq",
     .macro = Macro::AssertEqual,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "assert_ne",
     .macro = Macro::AssertNotEqual,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "debug_assert",
     .macro = Macro::Assert,
     .prefix = nullptr,
     .alone = nullptr,
     .only_debug = true},
    {.name = "debug_assert_eq",
     .macro = Macro::AssertEqual,
     .prefix = nullptr,
     .alone = nullptr,
     .only_debug = true},
    {.name = "debug_assert_ne",
     .macro = Macro::AssertNotEqual,
     .prefix = nullptr,
     .alone = nullptr,
     .only_debug = true},
    {.name = "write",
     .macro = Macro::Write,
     .prefix = nullptr,
     .alone = nullptr},
    {.name = "writeln",
     .macro = Macro::WriteLine,
     .prefix = nullptr,
     .alone = nullptr},
});

static FormatPiece text_piece(Unit &unit, const char *text, size_t length)
{
    FormatPiece piece;
    piece.text = unit.pool.list(
        static_cast<const uint8_t *>(static_cast<const void *>(text)),
        static_cast<uint32_t>(length));
    return piece;
}

Expression *Parser::panic_with(Expression *call, const char *text)
{
    FormatPiece piece = text_piece(unit, text, strlen(text));
    call->format = unit.pool.list(&piece, 1);
    return call;
}

/* "format", arguments: the pieces and items of call */
Expression *Parser::format_arguments(Expression *call)
{
    Token string = current;
    Expression *format = nullptr;
    if (at(TokenKind::String))
        advance();
    else
        format = expression(); /* concat!(...), a macro's $f:expr */
    if (format && format->kind != Expression::Kind::String) {
        if (!failed)
            unit.error(string.at, nullptr,
                       "format argument must be a string literal");
        stop();
        return call;
    }
    if (format) {
        string.text = format->text;
        string.at = format->at;
    }
    OwnedArray<Expression *> arguments;
    OwnedArray<Name> names;
    while (take(TokenKind::Comma) && !at(TokenKind::RightParenthesis) &&
           !at(TokenKind::RightBracket) && !at(TokenKind::RightBrace)) {
        Name name;
        if (at(TokenKind::Identifier) && ahead(1).kind == TokenKind::Equal) {
            name = identifier();
            advance();
        }
        names.append(name);
        arguments.append(expression());
    }
    const char *refused = nullptr;
    call->format = parse_format(unit, scope, string, names, arguments, refused);
    if (refused && scope->in_core)
        unsupported(refused);
    else if (refused)
        unit.unsupported(string.at, refused);
    call->items = unit.pool.list(arguments);
    return call;
}

/* reference.macros of the standard library that are not there yet */
static constexpr auto missing_macros = std::to_array<const char *>(
    {"addr_of", "addr_of_mut", "asm", "dbg", "env", "format", "format_args",
     "global_asm", "include", "include_bytes", "include_str", "module_path",
     "option_env", "ready", "thread_local", "try", "vec"});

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
    for (const MacroRow &row : macro_rows)
        is_known = is_known || unit.is_named(macro, row.name);
    if (is_known && may_be_built_in(unit, name))
        unit.error(name.at, nullptr,
                   "the macro `%.*s!` is not supported here yet",
                   unit.length_of(macro), unit.text_of(macro));
    else
        unit.error(name.at, nullptr, "cannot find macro `%.*s` in this scope",
                   unit.length_of(macro), unit.text_of(macro));
}

/* debug_assert!(...): if cfg!(debug_assertions) { assert!(...) } */
Expression *Parser::unless_optimized(Expression *call)
{
    Expression *made = make(Expression::Kind::If, call->at);
    made->left = make(Expression::Kind::Bool, call->at);
    made->left->value = static_cast<uint64_t>(unit.has_debug_assertions);
    made->third = make(Expression::Kind::Block, call->at);
    auto *b = unit.pool.make<Block>();
    b->at = call->at;
    b->scope = scope;
    b->tail = call;
    made->third->block = b;
    return made;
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
        call->text =
            text_piece(unit, place.source->path, strlen(place.source->path))
                .text;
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
    Expression *call = make(Expression::Kind::Macro, name->at);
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
    /* matches!(e, p): match e { p => true, _ => false } */
    if (unit.is_named(macro, "matches")) {
        call->kind = Expression::Kind::Match;
        call->left = expression();
        expect(TokenKind::Comma);
        std::array<Arm, 2> arms;
        arms[0].pattern = pattern();
        if (take(TokenKind::If))
            arms[0].guard = expression();
        arms[0].body = make(Expression::Kind::Bool, call->at);
        arms[0].body->value = 1;
        arms[1].pattern = unit.pool.make<Pattern>();
        arms[1].pattern->at = call->at;
        arms[1].body = make(Expression::Kind::Bool, call->at);
        take(TokenKind::Comma);
        expect(end);
        call->arms = unit.pool.list(arms.data(), 2);
        return call;
    }
    const MacroRow *row = nullptr;
    for (const MacroRow &r : macro_rows)
        if (unit.is_named(macro, r.name))
            row = &r;
    if (!row) {
        if (!failed)
            unknown_macro(*name);
        stop();
        return call;
    }
    call->macro = row->macro;
    switch (row->macro) {
    case Macro::Panic:
        if (at(end)) {
            panic_with(call, row->alone);
        } else {
            format_arguments(call);
            FormatPiece prefix =
                text_piece(unit, row->prefix, strlen(row->prefix));
            OwnedArray<FormatPiece> pieces;
            pieces.append(prefix);
            for (const FormatPiece &p : call->format)
                pieces.append(p);
            call->format = unit.pool.list(pieces);
        }
        break;
    case Macro::Assert: {
        uint32_t from = position;
        call->left = expression();
        OwnedArray<uint8_t> text;
        for (const char *c = "assertion failed: "; *c; c++)
            text.append(static_cast<uint8_t>(*c));
        append_text(unit, tokens.items + from, position - from, text);
        FormatPiece piece;
        piece.text = unit.pool.list(text);
        call->format = unit.pool.list(&piece, 1);
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    }
    case Macro::AssertEqual:
    case Macro::AssertNotEqual:
        call->left = expression();
        expect(TokenKind::Comma);
        call->right = expression();
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    case Macro::Write:
    case Macro::WriteLine:
        call->left = expression();
        if (take(TokenKind::Comma) && !at(end))
            format_arguments(call);
        break;
    default:
        if (!at(end))
            format_arguments(call);
        break;
    }
    expect(end);
    if (row->only_debug)
        return unless_optimized(call);
    return call;
}

} // namespace rust
