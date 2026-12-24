/*
 * parse-format.cpp: a format string's pieces (std::fmt's grammar).
 */
#include "parser.h"

namespace rust
{

class FormatParser
{
  public:
    FormatParser(Unit &crate_unit, Module *written_in, const Token &of,
                 const OwnedArray<Name> &by, OwnedArray<Expression *> &to)
        : unit(crate_unit), scope(written_in), string(of), names(by),
          arguments(to)
    {
    }
    List<FormatPiece> run();
    const char *refused = nullptr;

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
    uint32_t number();
    void argument(FormatPiece &piece);
    void flags(FormatPiece &piece);
    uint32_t named(uint32_t start, uint32_t length);
    void finish_text();

    Unit &unit;
    Module *scope;
    const Token &string;
    const OwnedArray<Name> &names;
    OwnedArray<Expression *> &arguments;
    OwnedArray<FormatPiece> pieces;
    OwnedArray<uint8_t> text;
    uint32_t at = 0;
    uint32_t next_argument = 0;
    bool failed = false;
};

uint32_t FormatParser::number()
{
    uint32_t value = 0;
    constexpr uint32_t largest = 10000;
    while (is_digit(peek()) && value < largest)
        value = value * 10 + static_cast<uint32_t>(string.text[at++] - '0');
    return value;
}

void FormatParser::finish_text()
{
    if (text.empty())
        return;
    FormatPiece piece;
    piece.at = string.at;
    piece.text = unit.pool.list(text);
    pieces.append(piece);
    text.resize(0);
}

/* the argument called so: name = value, or the variable of the name */
uint32_t FormatParser::named(uint32_t start, uint32_t length)
{
    const char *spelled =
        static_cast<const char *>(static_cast<const void *>(string.text.items));
    Name name = unit.intern(spelled + start, length);
    for (uint32_t i = 0; i < names.size(); i++)
        if (names[i] == name)
            return i;
    auto *e = unit.pool.make<Expression>();
    e->kind = Expression::Kind::Path;
    e->at = string.at;
    e->path = unit.pool.make<Path>();
    e->path->at = string.at;
    e->path->scope = scope;
    PathSegment s{.name = name, .at = string.at};
    e->path->segments = unit.pool.list(&s, 1);
    arguments.append(e);
    return arguments.size() - 1;
}

/* [[fill]align][+][#][0][width][.precision][type] */
void FormatParser::flags(FormatPiece &piece)
{
    char second = peek(1);
    if (second == '<' || second == '^' || second == '>') {
        piece.fill = peek();
        piece.align = second;
        at += 2;
    } else if (peek() == '<' || peek() == '^' || peek() == '>') {
        piece.align = peek();
        at++;
    }
    piece.plus = take('+');
    piece.alternate = take('#');
    piece.zero = take('0');
    if (is_digit(peek()))
        piece.width = number();
    if (take('.'))
        piece.precision = static_cast<int32_t>(number());
    piece.debug = take('?');
    if (peek() == 'x' || peek() == 'X' || peek() == 'o' || peek() == 'b')
        piece.base = static_cast<char>(string.text[at++]);
    if (piece.debug && piece.alternate) {
        refused = "`{:#?}`";
        failed = true;
    }
}

void FormatParser::argument(FormatPiece &piece)
{
    piece.is_argument = true;
    piece.at = string.at;
    uint32_t start = at;
    if (is_digit(peek())) {
        piece.argument = number();
    } else {
        while (peek() && peek() != ':' && peek() != '}')
            at++;
        if (at > start)
            piece.argument = named(start, at - start);
        else
            piece.argument = next_argument++;
    }
    if (take(':'))
        flags(piece);
    if (!take('}') && !failed) {
        refused = "this format specification";
        failed = true;
    }
}

List<FormatPiece> FormatParser::run()
{
    auto given = arguments.size();
    while (at < string.text.count && !failed) {
        char c = peek();
        at++;
        if ((c == '{' || c == '}') && peek() == c) {
            text.append(static_cast<uint8_t>(c));
            at++;
        } else if (c == '}') {
            unit.error(string.at, nullptr,
                       "invalid format string: unmatched `}` found");
            failed = true;
        } else if (c == '{') {
            finish_text();
            FormatPiece piece;
            argument(piece);
            pieces.append(piece);
        } else {
            text.append(static_cast<uint8_t>(c));
        }
    }
    finish_text();
    for (uint32_t i = 0; i < arguments.size() && !failed; i++) {
        bool used = false;
        for (const FormatPiece &p : pieces)
            used = used || (p.is_argument && p.argument == i);
        if (!used && i < given) {
            unit.error(arguments[i]->at, nullptr, "argument never used");
            failed = true;
        }
    }
    for (const FormatPiece &p : pieces)
        if (!failed && p.is_argument && p.argument >= arguments.size()) {
            unit.error(string.at, nullptr,
                       "the format string has more `{}` than arguments");
            failed = true;
        }
    if (failed)
        return {};
    return unit.pool.list(pieces);
}

List<FormatPiece> parse_format(Unit &unit, Module *scope, const Token &string,
                               const OwnedArray<Name> &names,
                               OwnedArray<Expression *> &arguments,
                               const char *&refused)
{
    FormatParser parser(unit, scope, string, names, arguments);
    List<FormatPiece> pieces = parser.run();
    refused = parser.refused;
    return pieces;
}

} // namespace rust
