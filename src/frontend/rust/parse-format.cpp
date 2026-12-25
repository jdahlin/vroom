/*
 * parse-format.cpp: format_args! (std::fmt's grammar): the format string's
 * pieces, and the fmt::Arguments they and the arguments are.
 */
#include <stdio.h>

#include <array>

#include "parser.h"

namespace rust
{

namespace
{

/* a width or precision: none, a number, or the argument that says it */
struct FormatCount {
    enum class Kind : uint8_t { Implied, Is, Argument };
    Kind kind = Kind::Implied;
    uint32_t value = 0;
};

/* `{...}`: an argument and how to write it, and the text before it */
struct FormatPiece {
    List<uint8_t> text;
    uint32_t argument = 0;
    uint32_t fill = ' ';
    const char *align = "Unknown";
    /* Formatter::flags: by FlagV1's order */
    uint32_t flags = 0;
    FormatCount width, precision;
    const char *trait = "Display";
    bool is_plain() const
    {
        return fill == ' ' && *align == 'U' && !flags &&
               width.kind == FormatCount::Kind::Implied &&
               precision.kind == FormatCount::Kind::Implied;
    }
};

namespace format_flag
{
constexpr uint32_t Plus = 1, Minus = 2, Alternate = 4, Zero = 8,
                   DebugLower = 16, DebugUpper = 32;
} // namespace format_flag

struct TraitRow {
    std::string_view name;
    const char *trait;
    uint32_t flags = 0;
};
constexpr auto traits = std::to_array<TraitRow>({
    {.name = "", .trait = "Display"},
    {.name = "?", .trait = "Debug"},
    {.name = "x?", .trait = "Debug", .flags = format_flag::DebugLower},
    {.name = "X?", .trait = "Debug", .flags = format_flag::DebugUpper},
    {.name = "x", .trait = "LowerHex"},
    {.name = "X", .trait = "UpperHex"},
    {.name = "o", .trait = "Octal"},
    {.name = "b", .trait = "Binary"},
    {.name = "e", .trait = "LowerExp"},
    {.name = "E", .trait = "UpperExp"},
    {.name = "p", .trait = "Pointer"},
});

} // namespace

class FormatParser
{
  public:
    FormatParser(Parser &of, const Token &format, const OwnedArray<Name> &by,
                 OwnedArray<Expression *> &to)
        : parser(of), unit(of.unit), string(format), names(by), arguments(to)
    {
    }
    /* false: an error was reported */
    bool run();

    OwnedArray<FormatPiece> pieces;
    /* behind the last argument */
    OwnedArray<uint8_t> text;

  private:
    /* the byte n further on, 0 past the end */
    char peek(uint32_t n = 0) const
    {
        if (at + n >= string.text.count)
            return 0;
        return static_cast<char>(string.text[at + n]);
    }
    bool take(char c)
    {
        if (peek() != c)
            return false;
        at++;
        return true;
    }
    static bool is_digit(char c)
    {
        return c >= '0' && c <= '9';
    }
    static bool is_name(char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' ||
               is_digit(c) || static_cast<unsigned char>(c) >= 0x80;
    }
    uint32_t character(uint32_t from, uint32_t &length) const;
    uint32_t number();
    void argument(FormatPiece &piece);
    void flags(FormatPiece &piece);
    FormatCount count();
    uint32_t named(uint32_t start, uint32_t length);
    void fail(const char *why);

    Parser &parser;
    Unit &unit;
    const Token &string;
    const OwnedArray<Name> &names;
    OwnedArray<Expression *> &arguments;
    uint32_t at = 0;
    uint32_t next_argument = 0;
    bool failed = false;
};

void FormatParser::fail(const char *why)
{
    if (!failed)
        unit.error(string.at, nullptr, "invalid format string: %s", why);
    failed = true;
}

/* the UTF-8 one at `from` */
uint32_t FormatParser::character(uint32_t from, uint32_t &length) const
{
    const auto first = static_cast<unsigned char>(peek(from));
    length = 1;
    if (first < 0xc0)
        return first;
    length = 2;
    if (first >= 0xf0)
        length = 4;
    else if (first >= 0xe0)
        length = 3;
    uint32_t c = first & (0x7fu >> length);
    for (uint32_t i = 1; i < length; i++)
        c = c << 6 | (static_cast<unsigned char>(peek(from + i)) & 0x3fu);
    return c;
}

uint32_t FormatParser::number()
{
    uint64_t value = 0;
    while (is_digit(peek())) {
        value = value * 10 + static_cast<uint32_t>(string.text[at++] - '0');
        if (value > UINT16_MAX) {
            fail("integer is too large");
            return 0;
        }
    }
    return static_cast<uint32_t>(value);
}

/* the argument called so: name = value, or the variable of the name */
uint32_t FormatParser::named(uint32_t start, uint32_t length)
{
    const char *spelled =
        static_cast<const char *>(static_cast<const void *>(string.text.items));
    const Name name = unit.intern(spelled + start, length);
    for (uint32_t i = 0; i < names.size(); i++)
        if (names[i] == name)
            return i;
    for (uint32_t i = names.size(); i < arguments.size(); i++)
        if (arguments[i]->path->last().name == name)
            return i;
    arguments.push_back(parser.name_expression(name, string.at));
    return arguments.size() - 1;
}

/* count := argument '$' | integer */
FormatCount FormatParser::count()
{
    const uint32_t start = at;
    if (is_digit(peek())) {
        const uint32_t value = number();
        if (take('$'))
            return {.kind = FormatCount::Kind::Argument, .value = value};
        return {.kind = FormatCount::Kind::Is, .value = value};
    }
    while (is_name(peek()))
        at++;
    if (at > start && take('$'))
        return {.kind = FormatCount::Kind::Argument,
                .value = named(start, at - start - 1)};
    at = start;
    return {};
}

/* [[fill]align][sign]['#']['0'][width]['.' precision]type */
void FormatParser::flags(FormatPiece &piece)
{
    uint32_t length = 0;
    const uint32_t first = character(0, length);
    char align = peek(length);
    if (first && (align == '<' || align == '^' || align == '>')) {
        piece.fill = first;
        at += length + 1;
    } else {
        align = peek();
        if (align == '<' || align == '^' || align == '>')
            at++;
    }
    if (align == '<')
        piece.align = "Left";
    else if (align == '^')
        piece.align = "Center";
    else if (align == '>')
        piece.align = "Right";
    if (take('+'))
        piece.flags |= format_flag::Plus;
    else if (take('-'))
        piece.flags |= format_flag::Minus;
    if (take('#'))
        piece.flags |= format_flag::Alternate;
    /* ({:0$}: the first argument is the width) */
    if (peek() == '0' && peek(1) != '$') {
        at++;
        piece.flags |= format_flag::Zero;
    }
    piece.width = count();
    if (take('.')) {
        if (take('*'))
            piece.precision = {.kind = FormatCount::Kind::Argument,
                               .value = next_argument++};
        else
            piece.precision = count();
    }
    const uint32_t start = at;
    while (is_name(peek()) || peek() == '?')
        at++;
    const char *spelled =
        static_cast<const char *>(static_cast<const void *>(string.text.items));
    const std::string_view name(spelled + start, at - start);
    for (const TraitRow &row : traits)
        if (row.name == name) {
            piece.trait = row.trait;
            piece.flags |= row.flags;
            return;
        }
    if (!failed)
        unit.error(string.at, nullptr, "unknown format trait `%.*s`",
                   static_cast<int>(name.size()), name.data());
    failed = true;
}

void FormatParser::argument(FormatPiece &piece)
{
    const uint32_t start = at;
    bool is_next = false;
    if (is_digit(peek())) {
        piece.argument = number();
    } else {
        while (is_name(peek()))
            at++;
        is_next = at == start;
        if (!is_next)
            piece.argument = named(start, at - start);
    }
    while (take(' ')) {
    }
    if (take(':'))
        flags(piece);
    /* ({:.*} takes the precision first) */
    if (is_next)
        piece.argument = next_argument++;
    while (take(' ')) {
    }
    if (!take('}'))
        fail("expected `}`");
}

bool FormatParser::run()
{
    const uint32_t given = arguments.size();
    while (at < string.text.count && !failed) {
        const char c = peek();
        at++;
        if ((c == '{' || c == '}') && peek() == c) {
            text.push_back(static_cast<uint8_t>(c));
            at++;
        } else if (c == '}') {
            fail("unmatched `}` found");
        } else if (c == '{') {
            FormatPiece piece;
            piece.text = unit.pool.list(text);
            text.clear();
            argument(piece);
            pieces.push_back(piece);
        } else {
            text.push_back(static_cast<uint8_t>(c));
        }
    }
    OwnedArray<bool> used;
    used.resize(arguments.size());
    bool is_missing = false;
    for (const FormatPiece &p : pieces) {
        OwnedArray<uint32_t> uses;
        uses.push_back(p.argument);
        for (const FormatCount &n : {p.width, p.precision})
            if (n.kind == FormatCount::Kind::Argument)
                uses.push_back(n.value);
        for (uint32_t i : uses) {
            if (i < arguments.size())
                used[i] = true;
            else
                is_missing = true;
        }
    }
    if (is_missing && !failed) {
        unit.error(string.at, nullptr,
                   "the format string has more `{}` than arguments");
        failed = true;
    }
    for (uint32_t i = 0; i < given && !failed; i++)
        if (!used[i]) {
            unit.error(arguments[i]->at, nullptr, "argument never used");
            failed = true;
        }
    return !failed;
}

/* ---- the expression ---- */

Expression *Parser::name_expression(Name name, Location where)
{
    Expression *e = make(Expression::Kind::Path, where);
    e->path = unit.pool.make<Path>();
    e->path->at = where;
    e->path->scope = scope;
    PathSegment s{.name = name, .at = where};
    e->path->segments = unit.pool.list(&s, 1);
    return e;
}

/* $crate::a::b of the library, "a::b" given */
Path *Parser::library_path(std::string_view text, Location where)
{
    auto *p = unit.pool.make<Path>();
    p->at = where;
    p->scope = scope;
    p->macro_crate = unit.core;
    OwnedArray<PathSegment> segments;
    segments.push_back({.name = unit.intern("crate"), .at = where});
    while (!text.empty()) {
        const size_t end = std::min(text.find("::"), text.size());
        segments.push_back(
            {.name = unit.intern(text.data(), static_cast<uint32_t>(end)),
             .at = where});
        text.remove_prefix(std::min(end + 2, text.size()));
    }
    p->segments = unit.pool.list(segments);
    return p;
}

Expression *Parser::library_call(std::string_view path, Location where,
                                 const OwnedArray<Expression *> &arguments)
{
    Expression *call = make(Expression::Kind::Call, where);
    call->left = make(Expression::Kind::Path, where);
    call->left->path = library_path(path, where);
    call->items = unit.pool.list(arguments);
    return call;
}

Expression *Parser::borrowed(Expression *e)
{
    Expression *made = make(Expression::Kind::Borrow, e->at);
    made->left = e;
    return made;
}

/* &[a, b] */
Expression *Parser::borrowed_array(const OwnedArray<Expression *> &elements,
                                   Location where)
{
    Expression *array = make(Expression::Kind::Array, where);
    array->items = unit.pool.list(elements);
    return borrowed(array);
}

Expression *Parser::number_expression(Bits value, Location where)
{
    Expression *e = make(Expression::Kind::Integer, where);
    e->value = value;
    return e;
}

Expression *Parser::string_expression(List<uint8_t> text, Location where)
{
    Expression *e = make(Expression::Kind::String, where);
    e->text = text;
    return e;
}

/* rt::v1::Argument { position, format: FormatSpec { ... } } */
class FormatSpecs
{
  public:
    FormatSpecs(Parser &of, Location where) : parser(of), at(where)
    {
    }
    Expression *of(const FormatPiece &piece, uint32_t position,
                   const OwnedArray<uint32_t> &counts)
    {
        Expression *fill = parser.make(Expression::Kind::Character, at);
        fill->value = piece.fill;
        Expression *align = parser.make(Expression::Kind::Path, at);
        std::array<char, 40> name{};
        snprintf(name.data(), name.size(), "fmt::rt::v1::Alignment::%s",
                 piece.align);
        align->path = parser.library_path(name.data(), at);
        const std::array fields = {
            field("fill", fill), field("align", align),
            field("flags", parser.number_expression(piece.flags, at)),
            field("precision", count(piece.precision, counts)),
            field("width", count(piece.width, counts))};
        Expression *spec = parser.make(Expression::Kind::Struct, at);
        spec->path = parser.library_path("fmt::rt::v1::FormatSpec", at);
        spec->fields = parser.unit.pool.list(fields.data(), 5);
        const std::array outer = {
            field("position", parser.number_expression(position, at)),
            field("format", spec)};
        Expression *made = parser.make(Expression::Kind::Struct, at);
        made->path = parser.library_path("fmt::rt::v1::Argument", at);
        made->fields = parser.unit.pool.list(outer.data(), 2);
        return made;
    }

  private:
    FieldValue field(const char *name, Expression *value)
    {
        return {.name = parser.unit.intern(name), .at = at, .value = value};
    }
    /* counts: where the arguments that say one are */
    Expression *count(const FormatCount &n, const OwnedArray<uint32_t> &counts)
    {
        if (n.kind == FormatCount::Kind::Implied) {
            Expression *e = parser.make(Expression::Kind::Path, at);
            e->path = parser.library_path("fmt::rt::v1::Count::Implied", at);
            return e;
        }
        const char *path = "fmt::rt::v1::Count::Is";
        uint32_t value = n.value;
        if (n.kind == FormatCount::Kind::Argument) {
            path = "fmt::rt::v1::Count::Param";
            value = counts[n.value];
        }
        OwnedArray<Expression *> items;
        items.push_back(parser.number_expression(value, at));
        return parser.library_call(path, at, items);
    }

    Parser &parser;
    Location at;
};

/* "format", arguments: Arguments::new_v1(&["a", "b"],
                                          &[ArgumentV1::new(&x, Trait::fmt)]).
   An argument used more than once, or not in its order, is the variable's of
   a match around it: it is evaluated once (reference.macros.format-args) */
Expression *Parser::format_arguments(Location call, bool ends_line)
{
    Expression *failure = make(Expression::Kind::Tuple, call);
    Token string = current;
    if (at(TokenKind::String)) {
        advance();
    } else {
        const Expression *format = expression(); /* concat!(...), $f:expr */
        if (format->kind != Expression::Kind::String) {
            if (!failed)
                unit.error(string.at, nullptr,
                           "format argument must be a string literal");
            stop();
            return failure;
        }
        string.text = format->text;
        string.at = format->at;
    }
    OwnedArray<Expression *> arguments;
    OwnedArray<Name> names;
    while (take(TokenKind::Comma) && !at(TokenKind::RightParenthesis) &&
           !at(TokenKind::RightBracket) && !at(TokenKind::RightBrace) &&
           !at(TokenKind::End)) {
        Name name;
        if (at(TokenKind::Identifier) && ahead(1).kind == TokenKind::Equal) {
            name = identifier();
            advance();
        }
        names.push_back(name);
        arguments.push_back(expression());
    }
    if (failed)
        return failure;
    FormatParser format(*this, string, names, arguments);
    if (!format.run())
        return failure;
    if (ends_line)
        format.text.push_back('\n');

    OwnedArray<Expression *> texts;
    for (const FormatPiece &p : format.pieces)
        texts.push_back(string_expression(p.text, string.at));
    if (!format.text.empty())
        texts.push_back(
            string_expression(unit.pool.list(format.text), string.at));

    /* what is written: an argument by a trait, or as a count (no trait) */
    struct Written {
        uint32_t argument;
        const char *trait;
    };
    OwnedArray<Written> written;
    OwnedArray<uint32_t> positions, counts;
    counts.resize(arguments.size());
    bool is_plain = true;
    for (const FormatPiece &p : format.pieces) {
        uint32_t found = written.size();
        for (uint32_t i = 0; i < written.size(); i++)
            if (written[i].argument == p.argument &&
                written[i].trait == p.trait)
                found = std::min(found, i);
        is_plain = is_plain && p.is_plain() && found == written.size();
        positions.push_back(found);
        if (found == written.size())
            written.push_back({.argument = p.argument, .trait = p.trait});
    }
    for (const FormatPiece &p : format.pieces)
        for (const FormatCount &n : {p.width, p.precision})
            if (n.kind == FormatCount::Kind::Argument) {
                counts[n.value] = written.size();
                written.push_back({.argument = n.value, .trait = nullptr});
            }
    bool in_order = written.size() == arguments.size();
    for (uint32_t i = 0; i < written.size(); i++)
        in_order = in_order && written[i].argument == i;

    const Name variable = unit.intern("args");
    OwnedArray<Expression *> values;
    for (const Written &w : written) {
        const Location where = arguments[w.argument]->at;
        OwnedArray<Expression *> items;
        if (in_order) {
            items.push_back(borrowed(arguments[w.argument]));
        } else {
            Expression *field = make(Expression::Kind::Field, where);
            field->left = name_expression(variable, call);
            field->value = w.argument;
            items.push_back(field);
        }
        if (!w.trait) {
            values.push_back(
                library_call("fmt::ArgumentV1::from_usize", where, items));
            continue;
        }
        std::array<char, 32> name{};
        snprintf(name.data(), name.size(), "fmt::%s::fmt", w.trait);
        Expression *function = make(Expression::Kind::Path, where);
        function->path = library_path(name.data(), where);
        items.push_back(function);
        values.push_back(library_call("fmt::ArgumentV1::new", where, items));
    }
    OwnedArray<Expression *> parts;
    parts.push_back(borrowed_array(texts, call));
    parts.push_back(borrowed_array(values, call));
    const char *maker = "fmt::Arguments::new_v1";
    if (!is_plain) {
        maker = "fmt::Arguments::new_v1_formatted";
        OwnedArray<Expression *> specs;
        for (uint32_t i = 0; i < format.pieces.size(); i++)
            specs.push_back(FormatSpecs(*this, call)
                                .of(format.pieces[i], positions[i], counts));
        parts.push_back(borrowed_array(specs, call));
    }
    Expression *made = library_call(maker, call, parts);
    if (in_order)
        return made;
    Expression *match = make(Expression::Kind::Match, call);
    match->left = make(Expression::Kind::Tuple, call);
    for (Expression *&argument : arguments)
        argument = borrowed(argument);
    match->left->items = unit.pool.list(arguments);
    Arm arm;
    arm.pattern = unit.pool.make<Pattern>();
    arm.pattern->kind = Pattern::Kind::Binding;
    arm.pattern->at = arm.pattern->name_at = call;
    arm.pattern->name = variable;
    arm.body = made;
    match->arms = unit.pool.list(&arm, 1);
    return match;
}

} // namespace rust
