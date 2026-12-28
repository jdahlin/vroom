/*
 * print-tokens.cpp: tokens as text the way rustc writes them, for stringify!
 * and for the programs of procedural macros: the blanks of
 * compiler/rustc_ast_pretty/src/pprust/state.rs, and lines that are broken as
 * in Derek C. Oppen, "Prettyprinting", TOPLAS 2(4), 1980 (pp.rs there).
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

namespace rust
{

namespace
{

bool is_operator(TokenKind kind)
{
    return kind >= TokenKind::Comma && kind < TokenKind::As;
}

bool is_word(TokenKind kind)
{
    return kind == TokenKind::Identifier || kind >= TokenKind::As;
}

/* whether a blank is between two tokens that were written apart */
bool has_space_between(const Token &a, const Token &b)
{
    const bool is_name = a.kind == TokenKind::Identifier;
    switch (b.kind) {
    case TokenKind::Comma:
    case TokenKind::Semicolon:
    case TokenKind::Dot:
        return is_operator(a.kind);
    case TokenKind::Not:
        return !is_name;
    case TokenKind::LeftParenthesis:
        if (is_name || a.kind == TokenKind::Fn || a.kind == TokenKind::Pub ||
            a.kind == TokenKind::SelfType)
            return false;
        break;
    case TokenKind::LeftBracket:
        if (a.kind == TokenKind::Hash)
            return false;
        break;
    default:
        break;
    }
    if (a.kind == TokenKind::Dot)
        return is_operator(b.kind);
    return true;
}

class TokenPrinter
{
  public:
    TokenPrinter(const Unit &crate_unit, OwnedArray<uint8_t> &text)
        : unit(crate_unit), out(text)
    {
    }
    void run(const Token *tokens, uint32_t count);

  private:
    /* a piece of text, a blank where a line may be broken, and the begin and
       end of a box, in which all blanks are broken if one is, or only those
       that must be */
    struct Piece {
        enum class Kind : uint8_t { Text, Break, Begin, End };
        Kind kind = Kind::Text;
        bool breaks_all = false;
        bool is_forced = false; /* the line ends here */
        int32_t indentation = 0;
        uint32_t from = 0, length = 0; /* of `text` */
        /* what is on the line if it is not broken here */
        uint32_t size = 0;
    };
    struct Frame {
        bool fits = false, breaks_all = false;
        uint32_t indentation = 0;
    };
    static constexpr uint32_t margin = 78, least_space = 60, step = 4,
                              endless = 0xffff;

    void add(Piece::Kind kind, int32_t inside = 0, bool breaks_all = false)
    {
        pieces.push_back(
            {.kind = kind, .breaks_all = breaks_all, .indentation = inside});
    }
    void add_token(const Token &t);
    void measure();
    void write();
    void write_break(const Piece &p);

    const Unit &unit;
    OwnedArray<uint8_t> &out;
    OwnedArray<uint8_t> text;
    OwnedArray<Piece> pieces;
    OwnedArray<Frame> frames;
    int32_t space = static_cast<int32_t>(margin);
    uint32_t indentation = 0;
    uint32_t pending = 0;
};

void TokenPrinter::add_token(const Token &t)
{
    const uint32_t from = text.size();
    std::string_view all = unit.text_at(t);
    if (t.is_comment)
        all = comment_text(unit, t);
    for (const char c : all)
        text.push_back(static_cast<uint8_t>(c));
    pieces.push_back({.from = from, .length = text.size() - from});
}

/* each blank's size and each box's: up to the next blank that is not in it */
void TokenPrinter::measure()
{
    OwnedArray<uint32_t> open;
    OwnedArray<uint32_t> starts;
    uint32_t width = 0;
    for (uint32_t i = 0; i <= pieces.size(); i++) {
        if (i == pieces.size() || pieces[i].kind == Piece::Kind::Break) {
            uint32_t depth = 0, left = open.size();
            for (; left; left--) {
                Piece &p = pieces[open[left - 1]];
                if (p.kind == Piece::Kind::End) {
                    depth++;
                    continue;
                }
                const bool begins = p.kind == Piece::Kind::Begin;
                if (begins && !depth)
                    break;
                p.size = width - starts[left - 1];
                if (begins)
                    depth--;
                else if (!depth) {
                    left--;
                    break;
                }
            }
            open.resize(left);
            starts.resize(left);
            if (i == pieces.size())
                return;
        }
        if (pieces[i].kind == Piece::Kind::Text) {
            width += pieces[i].length;
            continue;
        }
        open.push_back(i);
        starts.push_back(width);
        if (pieces[i].is_forced)
            width += endless;
        else if (pieces[i].kind == Piece::Kind::Break)
            width++;
    }
}

void TokenPrinter::write_break(const Piece &p)
{
    Frame in;
    if (!frames.empty())
        in = frames[frames.size() - 1];
    const bool fits =
        in.fits || (!in.breaks_all && static_cast<int32_t>(p.size) <= space);
    if (fits && !p.is_forced) {
        pending++;
        space--;
        return;
    }
    out.push_back('\n');
    pending = indentation + static_cast<uint32_t>(p.indentation);
    space = std::max(static_cast<int32_t>(margin - pending),
                     static_cast<int32_t>(least_space));
}

void TokenPrinter::write()
{
    for (const Piece &p : pieces) {
        switch (p.kind) {
        case Piece::Kind::Break:
            write_break(p);
            break;
        case Piece::Kind::Begin: {
            const bool fits = static_cast<int32_t>(p.size) <= space;
            frames.push_back({.fits = fits,
                              .breaks_all = p.breaks_all,
                              .indentation = indentation});
            if (!fits)
                indentation += static_cast<uint32_t>(p.indentation);
            break;
        }
        case Piece::Kind::End:
            indentation = frames[frames.size() - 1].indentation;
            frames.resize(frames.size() - 1);
            break;
        case Piece::Kind::Text:
            for (; pending; pending--)
                out.push_back(' ');
            for (uint32_t i = 0; i < p.length; i++)
                out.push_back(text[p.from + i]);
            space -= static_cast<int32_t>(p.length);
            break;
        }
    }
}

void TokenPrinter::run(const Token *tokens, uint32_t count)
{
    const Token *before = nullptr;
    bool ends_fragment = false, ends_line = false;
    /* of each open delimiter: whether it has a blank behind it, as the closing
       one then has before it */
    OwnedArray<bool> spaced;
    for (uint32_t i = 0; i < count; i++) {
        const Token &t = tokens[i];
        if (t.kind == TokenKind::CloseGroup) {
            ends_fragment = true;
            continue;
        }
        if (t.kind == TokenKind::OpenGroup)
            continue;
        const bool begins = opens(t.kind), ends = closes(t.kind);
        const bool is_brace =
            t.kind == TokenKind::LeftBrace || t.kind == TokenKind::RightBrace;
        const bool is_empty = before && opens(before->kind);
        if (ends) {
            if (!spaced.empty())
                add(Piece::Kind::End);
            if (!spaced.empty() && spaced[spaced.size() - 1])
                add(Piece::Kind::Break, -static_cast<int32_t>(step));
        } else if (before && !is_empty && !ends_line) {
            /* (what a fragment ends with is not what is before t) */
            Token fragment;
            fragment.kind = TokenKind::CloseGroup;
            bool is_apart = false;
            if (ends_fragment)
                is_apart = has_space_between(fragment, t);
            else
                is_apart =
                    !touches(*before, t) && has_space_between(*before, t);
            if (is_apart)
                add(Piece::Kind::Break);
        }
        if (begins && is_brace)
            add(Piece::Kind::Begin, static_cast<int32_t>(step), true);
        add_token(t);
        if (begins) {
            const bool is_spaced =
                is_brace && i + 1 < count &&
                tokens[i + 1].kind != TokenKind::RightBrace &&
                !touches(t, tokens[i + 1]);
            if (is_spaced)
                add(Piece::Kind::Break);
            add(Piece::Kind::Begin);
            spaced.push_back(is_spaced);
        }
        if (ends && !spaced.empty()) {
            if (is_brace)
                add(Piece::Kind::End);
            spaced.resize(spaced.size() - 1);
        }
        before = &t;
        ends_fragment = ends_line = false;
        if (!t.is_comment)
            continue;
        pieces.push_back({.kind = Piece::Kind::Break, .is_forced = true});
        ends_line = comment_text(unit, t).starts_with("//");
        while (tokens[i].kind != TokenKind::RightBracket)
            i++;
        before = &tokens[i];
    }
    measure();
    write();
}

} // namespace

/* whether nothing is between a token and the one that follows it */
bool touches(const Token &a, const Token &b)
{
    if (is_word(a.kind) && is_word(b.kind))
        return false;
    if (a.spacing != Spacing::OfPlace)
        return a.spacing == Spacing::Joint;
    return a.at.expansion == b.at.expansion && a.at.at + a.length == b.at.at;
}

/* of the # that a comment begins with */
std::string_view comment_text(const Unit &unit, const Token &t)
{
    if (t.written)
        return unit.written(t.written);
    const SourceText &source = *unit.place_of_source(t.at);
    return {source.text + (t.at.at - source.base), t.length};
}

/* one of the #[doc = r"..."] that a comment is behind a macro's matcher */
Token as_attribute(Unit &unit, const Token &t)
{
    Token made = t;
    made.is_comment = false;
    made.spacing = Spacing::Alone;
    made.written = {};
    if (t.kind == TokenKind::Hash || t.kind == TokenKind::Not)
        made.spacing = Spacing::Joint;
    if (t.kind != TokenKind::String)
        return made;
    const std::string_view text = Unit::string_of(t);
    uint32_t hashes = 0;
    for (size_t i = 0; i < text.size(); i++) {
        if (text[i] != '"')
            continue;
        uint32_t behind = 1;
        while (i + behind < text.size() && text[i + behind] == '#')
            behind++;
        hashes = std::max(hashes, behind);
    }
    OwnedArray<char> raw;
    raw.push_back('r');
    for (uint32_t i = 0; i < hashes; i++)
        raw.push_back('#');
    raw.push_back('"');
    for (const char c : text)
        raw.push_back(c);
    raw.push_back('"');
    for (uint32_t i = 0; i < hashes; i++)
        raw.push_back('#');
    const List<char> kept = unit.pool.list(raw);
    made.written = unit.intern(kept.items, kept.count);
    return made;
}

/* a comment's text as the string that it is to a macro, with its quotes */
void append_escaped(std::string_view text, OwnedArray<char> &out)
{
    static constexpr std::string_view plain("\0\t\r\n\\'\"", 7),
        letters("0trn\\'\"");
    static constexpr std::string_view digits("0123456789abcdef");
    out.push_back('"');
    for (const char c : text) {
        const size_t at = plain.find(c);
        const auto code = static_cast<uint8_t>(c);
        if (at != std::string_view::npos) {
            out.push_back('\\');
            out.push_back(letters[at]);
        } else if (code < ' ' || code == 0x7f) {
            for (const char part : std::string_view("\\u{"))
                out.push_back(part);
            if (code >= digits.size())
                out.push_back(digits[code / digits.size()]);
            out.push_back(digits[code % digits.size()]);
            out.push_back('}');
        } else {
            out.push_back(c);
        }
    }
    out.push_back('"');
}

void append_text(const Unit &unit, const Token *tokens, uint32_t count,
                 OwnedArray<uint8_t> &out)
{
    TokenPrinter(unit, out).run(tokens, count);
}

} // namespace rust

} // extern "C++"
