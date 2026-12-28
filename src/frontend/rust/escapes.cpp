/*
 * escapes.cpp: the characters of a character, byte or string literal, their
 * escapes read (reference.tokens.literal).  What is wrong in one is said at
 * its place, all of them in a string, as rustc's literal escaper has them.
 */
module;

#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

uint32_t next_character(std::string_view text, size_t &from)
{
    const auto first = static_cast<uint8_t>(text[from++]);
    uint32_t more = 0;
    uint32_t value = first;
    if (first >= 0xf0) {
        more = 3;
        value = first & 7U;
    } else if (first >= 0xe0) {
        more = 2;
        value = first & 15U;
    } else if (first >= 0xc0) {
        more = 1;
        value = first & 31U;
    }
    for (; more && from < text.size(); more--, from++)
        value = value << 6 | (static_cast<uint8_t>(text[from]) & 63U);
    return value;
}

void append_utf8(OwnedArray<uint8_t> &bytes, uint32_t c)
{
    if (c < 0x80) {
        bytes.push_back(static_cast<uint8_t>(c));
        return;
    }
    if (c >= 0x10000) {
        bytes.push_back(static_cast<uint8_t>(0xf0 | c >> 18));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 12 & 63)));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 6 & 63)));
    } else if (c >= 0x800) {
        bytes.push_back(static_cast<uint8_t>(0xe0 | c >> 12));
        bytes.push_back(static_cast<uint8_t>(0x80 | (c >> 6 & 63)));
    } else {
        bytes.push_back(static_cast<uint8_t>(0xc0 | c >> 6));
    }
    bytes.push_back(static_cast<uint8_t>(0x80 | (c & 63)));
}

namespace
{

/* c's value as a digit, 16 if it is none */
uint32_t digit_of(uint32_t c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    if (c >= 'a' && c <= 'f')
        return c - 'a' + 10;
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return 16;
}

class Escapes
{
  public:
    Escapes(Unit &in, std::string_view inside, Location at,
            const LiteralForm &of, OwnedArray<uint8_t> &to)
        : unit(in), text(inside), place(at), form(of), bytes(to)
    {
    }
    uint32_t one();
    void all();
    bool is_wrong = false;

  private:
    /* what is wrong, of what begins at `from` */
    uint32_t refuse(size_t from, const char *what);
    /* ... of the last character that was read, which is said */
    uint32_t refuse_last(const char *what);
    uint32_t read();
    uint32_t escape();
    uint32_t number();
    uint32_t scalar();
    uint32_t plain(uint32_t c);
    void add(uint32_t c);

    Unit &unit;
    std::string_view text;
    Location place;
    LiteralForm form;
    OwnedArray<uint8_t> &bytes;
    size_t at = 0;
    size_t last = 0;      /* where the last character that was read is */
    size_t start = 0;     /* where the backslash is */
    bool is_byte = false; /* \xff: not a character of its value */
};

uint32_t Escapes::refuse(size_t from, const char *what)
{
    Location where = place;
    where.at += static_cast<uint32_t>(from);
    unit.error(where, nullptr, "%s", what);
    is_wrong = true;
    return 0;
}

uint32_t Escapes::refuse_last(const char *what)
{
    Location where = place;
    where.at += static_cast<uint32_t>(last);
    size_t from = last;
    const uint32_t c = next_character(text, from);
    is_wrong = true;
    switch (c) {
    case '\n':
        unit.error(where, nullptr, "%s: `\\n`", what);
        break;
    case '\r':
        unit.error(where, nullptr, "%s: `\\r`", what);
        break;
    case '\t':
        unit.error(where, nullptr, "%s: `\\t`", what);
        break;
    default:
        if (c < ' ' || c >= 0x7f)
            unit.error(where, nullptr, "%s: `\\u{%x}`", what, c);
        else
            unit.error(where, nullptr, "%s: `%c`", what, static_cast<int>(c));
        break;
    }
    return 0;
}

uint32_t Escapes::read()
{
    last = at;
    return next_character(text, at);
}

/* \x41 */
uint32_t Escapes::number()
{
    uint32_t value = 0;
    for (uint32_t i = 0; i < 2; i++) {
        if (at >= text.size())
            return refuse(start, "numeric character escape is too short");
        const uint32_t digit = digit_of(read());
        if (digit > 15)
            return refuse_last("invalid character in numeric character escape");
        value = value * 16 + digit;
    }
    if (value > 0x7f && !form.of_bytes && !form.is_c)
        return refuse(start, "out of range hex escape");
    is_byte = true;
    return value;
}

/* \u{41} */
uint32_t Escapes::scalar()
{
    if (at >= text.size() || text[at] != '{')
        return refuse(start, "incorrect unicode escape sequence");
    at++;
    if (at < text.size() && text[at] == '_')
        return refuse(at++, "invalid start of unicode escape: `_`");
    uint32_t value = 0, digits = 0;
    for (;;) {
        if (at >= text.size())
            return refuse(start, "unterminated unicode escape");
        const uint32_t c = read();
        if (c == '}')
            break;
        if (c == '_')
            continue;
        const uint32_t digit = digit_of(c);
        if (digit > 15)
            return refuse_last("invalid character in unicode escape");
        if (++digits <= 6)
            value = value * 16 + digit;
    }
    if (!digits)
        return refuse(start, "empty unicode escape");
    if (digits > 6)
        return refuse(start, "overlong unicode escape");
    if (value > 0x10ffff || (value >= 0xd800 && value < 0xe000))
        return refuse(start, "invalid unicode character escape");
    if (form.of_bytes)
        return refuse(start, "unicode escape in byte string");
    return value;
}

/* what is after a backslash */
uint32_t Escapes::escape()
{
    if (at >= text.size())
        return refuse(start, "invalid trailing slash in literal");
    const uint32_t c = read();
    switch (c) {
    case 'n':
        return '\n';
    case 'r':
        return '\r';
    case 't':
        return '\t';
    case '0':
        return 0;
    case '\\':
    case '\'':
    case '"':
        return c;
    case 'x':
        return number();
    case 'u':
        return scalar();
    default:
        if (form.of_bytes)
            return refuse_last("unknown byte escape");
        return refuse_last("unknown character escape");
    }
}

/* c, which no backslash is before */
uint32_t Escapes::plain(uint32_t c)
{
    if (c == '\r' && form.is_raw)
        return refuse(last, "bare CR not allowed in raw string");
    if (c == '\r' && !form.is_one)
        return refuse(last, "bare CR not allowed in string, use `\\r` instead");
    if (c < 0x80 || !form.of_bytes)
        return c;
    if (form.is_one)
        return refuse(last, "non-ASCII character in byte literal");
    if (form.is_raw)
        return refuse(last, "non-ASCII character in raw byte string literal");
    return refuse(last, "non-ASCII character in byte string literal");
}

void Escapes::add(uint32_t c)
{
    if (form.is_c && !c && !is_wrong)
        refuse(start, "null characters in C string literals are not supported");
    if (form.of_bytes || (is_byte && form.is_c))
        bytes.push_back(static_cast<uint8_t>(c));
    else
        append_utf8(bytes, c);
}

void Escapes::all()
{
    while (at < text.size()) {
        start = at;
        is_byte = false;
        /* (a char is signed on x86-64 and unsigned on arm64) */
        const auto byte = static_cast<uint8_t>(text[at]);
        if (byte >= ' ' && byte < 0x80 && byte != '\\') {
            bytes.push_back(byte);
            at++;
            continue;
        }
        const uint32_t c = read();
        if (c == '\\' && !form.is_raw && at < text.size() && text[at] == '\n') {
            /* a line's end after a backslash: the blanks after it too */
            while (at < text.size() && (text[at] == ' ' || text[at] == '\n' ||
                                        text[at] == '\t' || text[at] == '\r'))
                at++;
        } else if (c == '\\' && !form.is_raw) {
            add(escape());
        } else {
            add(plain(c));
        }
    }
}

uint32_t Escapes::one()
{
    if (text.empty())
        return refuse(0, "empty character literal");
    uint32_t value = read();
    const char *what = "character constant must be escaped";
    if (form.of_bytes)
        what = "byte constant must be escaped";
    if (value == '\\')
        value = escape();
    else if (value == '\n' || value == '\t' || value == '\'')
        value = refuse_last(what);
    else if (value == '\r')
        value = refuse(last, "character constant must be escaped: `\\r`");
    else
        value = plain(value);
    if (!is_wrong && at < text.size())
        return refuse(0, "character literal may only contain one codepoint");
    return value;
}

} // namespace

uint32_t unescaped(Unit &unit, std::string_view inside, Location at,
                   const LiteralForm &form, OwnedArray<uint8_t> &bytes,
                   bool &is_wrong)
{
    Escapes in(unit, inside, at, form, bytes);
    uint32_t value = 0;
    if (form.is_one)
        value = in.one();
    else
        in.all();
    is_wrong = is_wrong || in.is_wrong;
    return value;
}

} // namespace rust

} // extern "C++"
