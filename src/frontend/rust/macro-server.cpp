/*
 * macro-server.cpp: what a compiler is to rustc's crate proc_macro: the other
 * end of its bridge (library/proc_macro/src/bridge/mod.rs: with_api!, whose
 * order the numbers of Method have).  A number is little-endian, a usize 8
 * bytes; a text or list is its length and its elements; an enum's value is its
 * variant's number and fields.  A token stream or a span is a number that this
 * end gives out, for as long as the call lasts.
 *
 * The order of Method, Tree and LiteralKind, and how each is written, follow
 * the bridge of the Rust project's proc_macro, whose authors license it under
 * the MIT licence or the Apache License 2.0; no code of it is here.  The errors
 * of this front end have the wording of rustc's, which is theirs too.
 */
module;

#include <algorithm>
#include <array>
#include <ctype.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

enum class Method : uint8_t {
    TrackVariable,
    TrackPath,
    LiteralFromText,
    Diagnostic,
    StreamDrop,
    StreamClone,
    StreamIsEmpty,
    StreamExpand,
    StreamFromText,
    StreamToText,
    StreamFromTree,
    StreamOfTrees,
    StreamOfStreams,
    StreamIntoTrees,
    SpanDebug,
    SpanParent,
    SpanSource,
    SpanRange,
    SpanStart,
    SpanEnd,
    SpanLine,
    SpanColumn,
    SpanFile,
    SpanLocalFile,
    SpanJoin,
    SpanPart,
    SpanResolvedAt,
    SpanText,
    SpanSave,
    SpanRecover,
    IdentifierFromText,
    Count,
};

/* how an identifier is written: a, r#a, k#a */
enum class Written : uint8_t { Plain, Raw, Forced };

enum class Tree : uint8_t { Group, Punctuation, Identifier, Literal };

/* in the bridge's order: the raw ones are followed by a count of #s */
enum class LiteralKind : uint8_t {
    Byte,
    Character,
    Integer,
    Float,
    String,
    RawString,
    ByteString,
    RawByteString,
    CString,
    RawCString,
    Wrong,
};

/* what a literal is written with around its text */
struct LiteralSpelling {
    std::string_view prefix;
    char quote = 0;
    bool is_raw = false;
};
static constexpr auto literal_forms = std::to_array<LiteralSpelling>({
    {.prefix = "b", .quote = '\''},
    {.quote = '\''},
    {},
    {},
    {.quote = '"'},
    {.prefix = "r", .quote = '"', .is_raw = true},
    {.prefix = "b", .quote = '"'},
    {.prefix = "br", .quote = '"', .is_raw = true},
    {.prefix = "c", .quote = '"'},
    {.prefix = "cr", .quote = '"', .is_raw = true},
    {},
});

/* Parenthesis, Brace, Bracket, None */
static constexpr auto openers =
    std::to_array<TokenKind>({TokenKind::LeftParenthesis, TokenKind::LeftBrace,
                              TokenKind::LeftBracket, TokenKind::OpenGroup});

struct Span {
    Location at;
    uint32_t length = 0;
};

struct MacroProgram {
    const char *path = nullptr; /* (with a slash) */
    port::ChildProcess process;
    int connection = -1; /* -1: it has not been started */
    Module *crate = nullptr;
    /* whose variables it has */
    List<Variable> variables;
    /* what Span::save_span keeps: from one call to the next */
    OwnedArray<Span> saved;
};

bool tokens_in_text(Unit &unit, std::string_view text, Tokenizing how,
                    OwnedArray<Token> &out, Name *why)
{
    const uint32_t before = unit.hushed;
    unit.quiet++;
    unit.first_hushed = why;
    const uint32_t source =
        unit.add_source("<macro>", text.data(), text.size());
    const List<Token> made = tokens_of(unit, source, how);
    const uint32_t base = unit.sources[source].base;
    unit.sources.resize(source);
    unit.quiet--;
    unit.first_hushed = nullptr;
    for (uint32_t i = 0; i < made.count; i++) {
        const Token &t = made[i];
        if (t.kind == TokenKind::End)
            break;
        Token one = t;
        one.spacing = Spacing::Alone;
        if (made[i + 1].kind != TokenKind::End && touches(t, made[i + 1]))
            one.spacing = Spacing::Joint;
        one.at.at = t.at.at - base;
        const bool is_literal = t.kind >= TokenKind::Integer &&
                                t.kind <= TokenKind::Byte && !t.is_comment;
        if (t.is_comment)
            one.written = unit.intern(
                std::string_view(text.data() + one.at.at, t.length));
        if (is_literal || t.is_raw || t.kind == TokenKind::Lifetime)
            one.written = unit.intern(
                std::string_view(text.data() + one.at.at, t.length));
        out.push_back(one);
    }
    return unit.hushed == before;
}

namespace
{

/* a message that is written */
struct Writer {
    OwnedArray<uint8_t> bytes;

    void byte(uint8_t value)
    {
        bytes.push_back(value);
    }
    template <class T> void variant(T value)
    {
        byte(static_cast<uint8_t>(value));
    }
    void number(uint32_t value)
    {
        for (uint32_t i = 0; i < sizeof value; i++)
            byte(static_cast<uint8_t>(value >> (8 * i)));
    }
    void size(uint64_t value)
    {
        number(static_cast<uint32_t>(value));
        number(static_cast<uint32_t>(value >> 32));
    }
    void text(std::string_view value)
    {
        size(value.size());
        for (const char c : value)
            byte(static_cast<uint8_t>(c));
    }
    void some()
    {
        byte(0);
    }
    void none()
    {
        byte(1);
    }
    void good()
    {
        byte(0);
    }
    void wrong()
    {
        byte(1);
    }
};

/* one that is read; past its end there are zeros, and it is broken */
class Reader
{
  public:
    explicit Reader(List<uint8_t> message) : bytes(message)
    {
    }
    bool is_broken = false;

    bool is_next(Method method) const
    {
        return at < bytes.count && bytes[at] == static_cast<uint8_t>(method);
    }
    uint8_t byte()
    {
        if (at >= bytes.count) {
            is_broken = true;
            return 0;
        }
        return bytes[at++];
    }
    uint32_t number()
    {
        uint32_t made = 0;
        for (uint32_t i = 0; i < sizeof made; i++)
            made |= static_cast<uint32_t>(byte()) << (8 * i);
        return made;
    }
    /* of what the message has */
    uint32_t size()
    {
        const uint64_t low = number();
        const uint64_t made = low | static_cast<uint64_t>(number()) << 32;
        if (made > bytes.count) {
            is_broken = true;
            return 0;
        }
        return static_cast<uint32_t>(made);
    }
    std::string_view text()
    {
        const uint32_t length = size();
        if (length > bytes.count - at) {
            is_broken = true;
            return {};
        }
        at += length;
        return {static_cast<const char *>(
                    static_cast<const void *>(bytes.items + at - length)),
                length};
    }
    bool is_some()
    {
        return byte() == 0;
    }

  private:
    List<uint8_t> bytes;
    uint32_t at = 0;
};

/* one call */
class Server
{
  public:
    Server(Unit &crate_unit, const Module &calling, const MacroRules &called,
           Location call_at)
        : unit(crate_unit), user(calling), macro(called),
          program(*called.program), call(call_at)
    {
    }
    bool run(List<Token> first, List<Token> given, uint32_t call_length,
             OwnedArray<Token> &out);

  private:
    void answer(Reader &asked, Writer &out);
    void answer_stream(Method method, Reader &asked, Writer &out);
    void answer_span(Method method, Reader &asked, Writer &out);
    bool has_ended();
    MacroAnswers::Key key_of(List<Token> first, List<Token> given) const;
    void answer(Reader &asked, Writer &out, bool &is_needed);
    bool read_result(Reader &said, OwnedArray<Token> &out);
    bool replay(std::string_view messages, OwnedArray<Token> &out);

    /* ---- what the program knows by numbers, the first of which is 1 ---- */
    uint32_t number_of(List<Token> stream);
    uint32_t number_of(Span span);
    List<Token> stream(Reader &asked);
    Span span(Reader &asked);

    /* ---- tokens as trees ---- */
    uint32_t write_tree(const List<Token> &of, uint32_t at, Writer &out);
    void write_trees(const List<Token> &of, Writer &out);
    static void write_word(std::string_view name, bool is_raw, Writer &out);
    void write_literal(const Token &t, Writer &out);
    void write_punctuation(const List<Token> &of, uint32_t at, Writer &out);

    /* ---- trees as tokens: `pending` is text that is not read yet ---- */
    void read_tree(Reader &asked, OwnedArray<Token> &out);
    void read_literal(Reader &asked);
    void note(Span at);
    void add(char c);
    void add(std::string_view text);
    void finish(OwnedArray<Token> &out);
    bool tokens_in(std::string_view text, OwnedArray<Token> &out,
                   Name *why = nullptr);
    void join(OwnedArray<Token> &out, const Token &t);
    void write_literal_from(std::string_view text, Writer &out);

    const SourceText &source_of(Span at) const
    {
        return *unit.place_of_source(at.at);
    }
    std::string_view text_of(Span at) const;
    void diagnostic(Reader &asked, bool is_outer);

    Unit &unit;
    const Module &user; /* where the call is */
    const MacroRules &macro;
    MacroProgram &program;
    const Location call;
    Span call_site; /* the call, as what is written for it is looked up */
    OwnedArray<List<Token>> streams;
    Pool streamed; /* their tokens */
    OwnedArray<Span> spans;
    struct Mark {
        uint32_t from = 0;
        Span span;
    };
    OwnedArray<char> pending;
    OwnedArray<Mark> marks;
    /* the last that was added is punctuation that what follows belongs to */
    bool is_joint = false;
};

uint32_t Server::number_of(List<Token> stream)
{
    streams.push_back(stream);
    return streams.size();
}

uint32_t Server::number_of(Span span)
{
    spans.push_back(span);
    return spans.size();
}

List<Token> Server::stream(Reader &asked)
{
    const uint32_t number = asked.number();
    if (number && number <= streams.size())
        return streams[number - 1];
    asked.is_broken = true;
    return {};
}

Span Server::span(Reader &asked)
{
    const uint32_t number = asked.number();
    if (number && number <= spans.size())
        return spans[number - 1];
    asked.is_broken = true;
    return {.at = call};
}

/* ---- tokens as trees ---- */

static Span span_of(const Token &t)
{
    return {.at = t.at, .length = t.length};
}

static uint32_t closing(const List<Token> &of, uint32_t open)
{
    uint32_t depth = 0;
    for (uint32_t i = open; i < of.count; i++) {
        if (opens(of[i].kind))
            depth++;
        else if (closes(of[i].kind) && --depth == 0)
            return i;
    }
    return of.count - 1;
}

static bool is_punctuation(TokenKind kind)
{
    return kind >= TokenKind::Comma && kind < TokenKind::As;
}

void Server::write_punctuation(const List<Token> &of, uint32_t at, Writer &out)
{
    const Token &t = of[at];
    const std::string_view text = token_spelling(t.kind);
    for (uint32_t i = 0; i < text.size(); i++) {
        bool is_joined = i + 1 < text.size();
        if (!is_joined && at + 1 < of.count && !t.is_comment)
            is_joined =
                touches(t, of[at + 1]) && is_punctuation(of[at + 1].kind);
        Span span = span_of(t);
        if (span.length == text.size()) {
            span.at.at += i;
            span.length = 1;
        }
        out.variant(Tree::Punctuation);
        out.byte(static_cast<uint8_t>(text[i]));
        out.byte(static_cast<uint8_t>(is_joined));
        out.number(number_of(span));
    }
}

void Server::write_word(std::string_view name, bool is_raw, Writer &out)
{
    Written as = Written::Plain;
    if (is_raw)
        as = Written::Raw;
    if (name.starts_with("k#")) {
        as = Written::Forced;
        name.remove_prefix(2);
    }
    out.text(name);
    out.variant(as);
}

void Server::write_literal(const Token &t, Writer &out)
{
    std::string_view text = unit.text_at(t);
    OwnedArray<char> comment;
    if (t.is_comment) {
        append_escaped(Unit::string_of(t), comment);
        text = {comment.data(), comment.size()};
    }
    std::string_view suffix;
    if (t.suffix)
        suffix = unit.written(t.suffix);
    text.remove_suffix(std::min(suffix.size(), text.size()));
    LiteralKind kind = LiteralKind::Integer;
    if (t.kind == TokenKind::Float)
        kind = LiteralKind::Float;
    uint8_t hashes = 0;
    const size_t start = text.find_first_of("'\"");
    if (t.kind != TokenKind::Float && t.kind != TokenKind::Integer &&
        start != std::string_view::npos) {
        std::string_view prefix(text.data(), start);
        while (prefix.ends_with('#')) {
            prefix.remove_suffix(1);
            hashes++;
        }
        for (size_t i = 0; i < literal_forms.size(); i++)
            if (literal_forms[i].quote == text[start] &&
                literal_forms[i].prefix == prefix)
                kind = static_cast<LiteralKind>(i);
        text.remove_prefix(start + 1);
        text.remove_suffix(std::min<size_t>(hashes + 1U, text.size()));
    }
    out.variant(Tree::Literal);
    out.variant(kind);
    if (literal_forms[static_cast<size_t>(kind)].is_raw)
        out.byte(hashes);
    out.text(text);
    if (suffix.empty()) {
        out.none();
    } else {
        out.some();
        out.text(suffix);
    }
    out.number(number_of(span_of(t)));
}

/* the tree at `at`; what follows it.  A lifetime is two, as an operator of
   several characters is more than one */
uint32_t Server::write_tree(const List<Token> &of, uint32_t at, Writer &out)
{
    const Token &t = of[at];
    if (opens(t.kind)) {
        const uint32_t end = closing(of, at);
        const Token &last = of[end];
        out.variant(Tree::Group);
        for (size_t i = 0; i < openers.size(); i++)
            if (openers[i] == t.kind)
                out.byte(static_cast<uint8_t>(i));
        out.some();
        out.number(number_of({.items = of.items + at + 1,
                              .count = std::max(end, at + 1) - at - 1}));
        out.number(number_of(span_of(t)));
        out.number(number_of(span_of(last)));
        Span whole = span_of(t);
        if (last.at.expansion == t.at.expansion && last.at.at > t.at.at)
            whole.length = last.at.at + last.length - t.at.at;
        out.number(number_of(whole));
        return end + 1;
    }
    if (is_punctuation(t.kind)) {
        write_punctuation(of, at, out);
        return at + 1;
    }
    if (t.kind == TokenKind::Lifetime) {
        std::string_view name = unit.written(t.name);
        if (name.starts_with('\''))
            name.remove_prefix(1);
        out.variant(Tree::Punctuation);
        out.byte('\'');
        out.byte(1);
        out.number(number_of(span_of(t)));
        out.variant(Tree::Identifier);
        write_word(name, t.is_raw, out);
        out.number(number_of(span_of(t)));
        return at + 1;
    }
    const bool is_word =
        t.kind == TokenKind::Identifier || t.kind >= TokenKind::As;
    if (!is_word && t.kind != TokenKind::DollarCrate) {
        write_literal(t, out);
        return at + 1;
    }
    out.variant(Tree::Identifier);
    if (is_word)
        write_word(unit.written(word_of(unit, t)), t.is_raw, out);
    else
        write_word("$crate", false, out);
    out.number(number_of(span_of(t)));
    return at + 1;
}

void Server::write_trees(const List<Token> &of, Writer &out)
{
    uint64_t count = 0;
    for (uint32_t i = 0; i < of.count; i++) {
        count++;
        if (opens(of[i].kind))
            i = closing(of, i);
        else if (is_punctuation(of[i].kind))
            count += strlen(token_spelling(of[i].kind)) - 1;
        else if (of[i].kind == TokenKind::Lifetime)
            count++;
    }
    out.size(count);
    for (uint32_t i = 0; i < of.count;)
        i = write_tree(of, i, out);
}

/* ---- trees as tokens ---- */

void Server::add(char c)
{
    pending.push_back(c);
}

void Server::add(std::string_view text)
{
    for (const char c : text)
        pending.push_back(c);
}

/* what is added next is of `at` */
void Server::note(Span at)
{
    if (!is_joint && !pending.empty())
        pending.push_back(' ');
    is_joint = false;
    marks.push_back({.from = pending.size(), .span = at});
}

bool Server::tokens_in(std::string_view text, OwnedArray<Token> &out, Name *why)
{
    return tokens_in_text(unit, text,
                          {.edition = program.crate->edition,
                           .may_have_frontmatter = false,
                           .keeps_documentation = true},
                          out, why);
}

/* a token behind those there: with the last, if that is joint and they are one
   token */
void Server::join(OwnedArray<Token> &out, const Token &t)
{
    if (out.empty() || out[out.size() - 1].spacing != Spacing::Joint) {
        out.push_back(t);
        return;
    }
    Token &last = out[out.size() - 1];
    const bool is_quote = last.kind == TokenKind::Lifetime && !last.name;
    if (!is_quote && !(is_punctuation(last.kind) && is_punctuation(t.kind))) {
        out.push_back(t);
        return;
    }
    const std::string_view first = unit.text_at(last), second = unit.text_at(t);
    const char *both = unit.pool.text(first.data(), first.size(), second.data(),
                                      second.size(), "");
    OwnedArray<Token> made;
    const bool is_good = tokens_in({both, first.size() + second.size()}, made);
    if (!is_good || made.size() != 1) {
        out.push_back(t);
        return;
    }
    made[0].at = last.at;
    made[0].length = last.length;
    made[0].spacing = t.spacing;
    last = made[0];
}

/* the pending text is read: each token is where its tree was */
void Server::finish(OwnedArray<Token> &out)
{
    const bool ends_joint = std::exchange(is_joint, false);
    if (pending.empty())
        return;
    const uint32_t length = pending.size();
    pending.push_back('\0');
    const List<char> text = unit.pool.list(pending);
    OwnedArray<Token> made;
    tokens_in({text.items, length}, made);
    uint32_t mark = 0;
    for (uint32_t i = 0; i < made.size(); i++) {
        Token &t = made[i];
        if (i + 1 == made.size() && ends_joint)
            t.spacing = Spacing::Joint;
        while (mark + 1 < marks.size() && marks[mark + 1].from <= t.at.at)
            mark++;
        t.at = marks[mark].span.at;
        t.length = std::max(marks[mark].span.length, 1U);
        join(out, t);
    }
    pending.clear();
    marks.clear();
}

void Server::read_literal(Reader &asked)
{
    const auto kind =
        std::min<size_t>(asked.byte(), static_cast<size_t>(LiteralKind::Wrong));
    const LiteralSpelling &form = literal_forms[kind];
    uint8_t hashes = 0;
    if (form.is_raw)
        hashes = asked.byte();
    const std::string_view text = asked.text();
    std::string_view suffix;
    if (asked.is_some())
        suffix = asked.text();
    note(span(asked));
    add(form.prefix);
    for (uint32_t i = 0; i < hashes; i++)
        add('#');
    if (form.quote)
        add(form.quote);
    add(text);
    if (form.quote)
        add(form.quote);
    for (uint32_t i = 0; i < hashes; i++)
        add('#');
    add(suffix);
}

void Server::read_tree(Reader &asked, OwnedArray<Token> &out)
{
    switch (static_cast<Tree>(asked.byte())) {
    case Tree::Group: {
        finish(out);
        const auto delimiter =
            std::min<size_t>(asked.byte(), openers.size() - 1);
        List<Token> inside;
        if (asked.is_some())
            inside = stream(asked);
        const Span open = span(asked), close = span(asked);
        span(asked);
        Token t;
        t.kind = openers[delimiter];
        t.at = open.at;
        t.length = std::max(open.length, 1U);
        t.fragment = Fragment::TokenTree;
        /* (to the parser there is no group of these) */
        t.is_raw = t.kind == TokenKind::OpenGroup;
        t.spacing = Spacing::Alone;
        out.push_back(t);
        for (const Token &one : inside)
            out.push_back(one);
        t.kind = static_cast<TokenKind>(static_cast<uint32_t>(t.kind) + 1);
        t.at = close.at;
        t.length = std::max(close.length, 1U);
        out.push_back(t);
        return;
    }
    case Tree::Punctuation: {
        const auto c = static_cast<char>(asked.byte());
        const bool was_joint = asked.byte() != 0;
        /* (these two begin a comment, or end none) */
        if (!pending.empty() && pending[pending.size() - 1] == '/' &&
            (c == '/' || c == '*'))
            is_joint = false;
        const Span at = span(asked);
        if (c == '\'') {
            finish(out);
            Token t;
            t.kind = TokenKind::Lifetime;
            t.at = at.at;
            t.length = std::max(at.length, 1U);
            t.spacing = Spacing::Joint;
            t.written = unit.intern("'");
            out.push_back(t);
            return;
        }
        note(at);
        add(c);
        is_joint = was_joint;
        return;
    }
    case Tree::Identifier: {
        const std::string_view name = asked.text();
        const auto written = static_cast<Written>(asked.byte());
        const Span at = span(asked);
        if (name == "$crate") {
            finish(out);
            Token t;
            t.kind = TokenKind::DollarCrate;
            t.at = at.at;
            t.length = std::max(at.length, 1U);
            out.push_back(t);
            return;
        }
        /* (a joint one before it is a lifetime's) */
        if (!pending.empty() && pending[pending.size() - 1] != '\'')
            is_joint = false;
        note(at);
        if (written == Written::Raw)
            add("r#");
        else if (written == Written::Forced)
            add("k#");
        add(name);
        return;
    }
    case Tree::Literal:
        is_joint = false;
        read_literal(asked);
        return;
    }
    asked.is_broken = true;
}

/* ---- what is asked ---- */

/* the text there, if the program's source has it */
std::string_view Server::text_of(Span at) const
{
    const SourceText &source = source_of(at);
    const uint32_t from = at.at.at - source.base;
    if (from > source.length)
        return {};
    return {source.text + from, std::min(at.length, source.length - from)};
}

void Server::write_literal_from(std::string_view text, Writer &out)
{
    const char *kept = unit.pool.text(text.data(), text.size(), "", 0, "");
    const std::string_view all(kept, text.size());
    OwnedArray<Token> made;
    const bool is_good = tokens_in(all, made);
    const bool is_negative = made.size() == 2 && all.starts_with('-') &&
                             (made[1].kind == TokenKind::Integer ||
                              made[1].kind == TokenKind::Float);
    const uint32_t last = made.size() - 1;
    if (!is_good || (made.size() != 1 && !is_negative) ||
        made[last].is_comment || made[last].kind < TokenKind::Integer ||
        made[last].kind > TokenKind::Byte ||
        made[last].length + last != all.size()) {
        out.wrong();
        out.text("not a literal");
        return;
    }
    Token t = made[last];
    if (is_negative)
        t.written = unit.intern(all);
    t.at = call;
    Writer tree;
    write_literal(t, tree);
    out.good();
    for (uint32_t i = 1; i < tree.bytes.size(); i++) /* (not that it is one) */
        out.byte(tree.bytes[i]);
}

/* a Diagnostic: what it says, at its first span */
void Server::diagnostic(Reader &asked, bool is_outer)
{
    enum class Level : uint8_t { Error, Warning, Note, Help };
    const auto level = static_cast<Level>(asked.byte());
    const std::string_view message = asked.text();
    Span at{.at = call};
    const uint32_t count = asked.size();
    for (uint32_t i = 0; i < count && !asked.is_broken; i++) {
        const Span one = span(asked);
        if (!i)
            at = one;
    }
    const auto length = static_cast<int>(message.size());
    if (level == Level::Error)
        unit.error(at.at, nullptr, "%.*s", length, message.data());
    else if (is_outer && level == Level::Warning)
        unit.warn(at.at, message);
    const uint32_t children = asked.size();
    for (uint32_t i = 0; i < children && !asked.is_broken; i++)
        diagnostic(asked, false);
}

void Server::answer_stream(Method method, Reader &asked, Writer &out)
{
    OwnedArray<Token> made;
    switch (method) {
    case Method::StreamDrop:
        stream(asked);
        return;
    case Method::StreamClone:
        out.number(number_of(stream(asked)));
        return;
    case Method::StreamIsEmpty:
        out.byte(static_cast<uint8_t>(stream(asked).empty()));
        return;
    case Method::StreamExpand:
        stream(asked);
        out.wrong();
        return;
    case Method::StreamFromText: {
        const std::string_view text = asked.text();
        const char *kept = unit.pool.text(text.data(), text.size(), "", 0, "");
        Name why;
        if (!tokens_in({kept, text.size()}, made, &why)) {
            out.wrong();
            out.text(unit.written(why));
            return;
        }
        out.good();
        for (Token &t : made) {
            t.at = call_site.at;
            t.length = call_site.length;
        }
        break;
    }
    case Method::StreamToText: {
        const List<Token> of = stream(asked);
        OwnedArray<uint8_t> text;
        append_text(unit, of.items, of.count, text);
        out.size(text.size());
        for (const uint8_t c : text)
            out.byte(c);
        return;
    }
    case Method::StreamFromTree:
        read_tree(asked, made);
        break;
    case Method::StreamOfTrees: {
        if (asked.is_some())
            for (const Token &t : stream(asked))
                join(made, t);
        const uint32_t count = asked.size();
        for (uint32_t i = 0; i < count && !asked.is_broken; i++)
            read_tree(asked, made);
        break;
    }
    case Method::StreamOfStreams: {
        if (asked.is_some())
            for (const Token &t : stream(asked))
                join(made, t);
        const uint32_t count = asked.size();
        for (uint32_t i = 0; i < count && !asked.is_broken; i++)
            for (const Token &t : stream(asked))
                join(made, t);
        break;
    }
    case Method::StreamIntoTrees:
        write_trees(stream(asked), out);
        return;
    default:
        asked.is_broken = true;
        return;
    }
    finish(made);
    out.number(number_of(streamed.list(made)));
}

void Server::answer_span(Method method, Reader &asked, Writer &out)
{
    if (method == Method::SpanRecover) {
        const uint32_t number = asked.number();
        asked.number();
        Span found{.at = call};
        if (number < program.saved.size())
            found = program.saved[number];
        out.number(number_of(found));
        return;
    }
    Span of = span(asked);
    const uint32_t from = of.at.at - source_of(of).base;
    switch (method) {
    case Method::SpanDebug: {
        std::array<char, 64> text{};
        snprintf(text.data(), text.size(), "#%u bytes(%u..%u)", of.at.expansion,
                 from, from + of.length);
        out.text(text.data());
        return;
    }
    case Method::SpanParent:
        if (!of.at.expansion) {
            out.none();
            return;
        }
        out.some();
        out.number(number_of({.at = unit.expansions[of.at.expansion].call}));
        return;
    case Method::SpanSource:
        while (of.at.expansion)
            of = {.at = unit.expansions[of.at.expansion].call};
        out.number(number_of(of));
        return;
    case Method::SpanRange:
        out.size(from);
        out.size(from + of.length);
        return;
    case Method::SpanEnd:
        of.at.at += of.length;
        [[fallthrough]];
    case Method::SpanStart:
        of.length = 0;
        out.number(number_of(of));
        return;
    case Method::SpanLine:
        out.size(unit.place_of(of.at).line);
        return;
    case Method::SpanColumn:
        out.size(unit.place_of(of.at).column);
        return;
    case Method::SpanLocalFile:
        out.some();
        [[fallthrough]];
    case Method::SpanFile:
        out.text(source_of(of).path);
        return;
    case Method::SpanJoin: {
        const Span other = span(asked);
        if (&source_of(of) != &source_of(other)) {
            out.none();
            return;
        }
        const uint32_t end =
            std::max(of.at.at + of.length, other.at.at + other.length);
        of.at.at = std::min(of.at.at, other.at.at);
        of.length = end - of.at.at;
        out.some();
        out.number(number_of(of));
        return;
    }
    case Method::SpanPart: {
        /* Included, Excluded, Unbounded */
        uint32_t begins = 0, ends = of.length;
        const uint8_t first = asked.byte();
        if (first < 2)
            begins = asked.size() + first;
        const uint8_t last = asked.byte();
        if (last < 2)
            ends = asked.size() + 1 - last;
        if (begins > ends || ends > of.length) {
            out.none();
            return;
        }
        of.at.at += begins;
        of.length = ends - begins;
        out.some();
        out.number(number_of(of));
        return;
    }
    case Method::SpanResolvedAt:
        of.at.expansion = span(asked).at.expansion;
        out.number(number_of(of));
        return;
    case Method::SpanText:
        out.some();
        out.text(text_of(of));
        return;
    case Method::SpanSave:
        out.size(program.saved.size());
        program.saved.push_back(of);
        return;
    default:
        asked.is_broken = true;
        return;
    }
}

void Server::answer(Reader &asked, Writer &out)
{
    const auto method = static_cast<Method>(asked.byte());
    out.good(); /* (this end does not panic) */
    if (method >= Method::StreamDrop && method <= Method::StreamIntoTrees) {
        answer_stream(method, asked, out);
        return;
    }
    if (method >= Method::SpanDebug && method <= Method::SpanRecover) {
        answer_span(method, asked, out);
        return;
    }
    switch (method) {
    case Method::TrackVariable:
        asked.text();
        if (asked.is_some())
            asked.text();
        return;
    case Method::TrackPath:
        asked.text();
        return;
    case Method::LiteralFromText:
        write_literal_from(asked.text(), out);
        return;
    case Method::Diagnostic:
        diagnostic(asked, true);
        return;
    case Method::IdentifierFromText: {
        const std::string_view text = asked.text();
        const char *kept = unit.pool.text(text.data(), text.size(), "", 0, "");
        OwnedArray<Token> made;
        if (tokens_in({kept, text.size()}, made) && made.size() == 1 &&
            word_of(unit, made[0]) && made[0].length == text.size()) {
            out.good();
            out.text(text);
        } else {
            out.wrong();
        }
        return;
    }
    default:
        asked.is_broken = true;
        return;
    }
}

/* ---- the call ---- */

static bool receive_message(const MacroProgram &program,
                            OwnedArray<uint8_t> &to)
{
    std::array<uint8_t, sizeof(uint32_t)> length{};
    if (!port::connection_receive(program.connection, length.data(),
                                  length.size()))
        return false;
    /* (a program that is broken) */
    constexpr uint32_t most = 1U << 30;
    const uint32_t count = common::vbytes_load_u32(length.data());
    if (count > most)
        return false;
    to.resize(count);
    return port::connection_receive(program.connection, to.data(), count);
}

static bool send_message(const MacroProgram &program, const Writer &message)
{
    std::array<uint8_t, sizeof(uint32_t)> length{};
    common::vbytes_store_u32(length.data(), message.bytes.size());
    return port::connection_send(program.connection, length.data(),
                                 length.size()) &&
           port::connection_send(program.connection, message.bytes.data(),
                                 message.bytes.size());
}

/* the list of its macros, from a program that says it is one of macros.  Any
   other says something else, or nothing until it is given up */
static bool receive_list(const MacroProgram &program, OwnedArray<uint8_t> &list)
{
    constexpr uint32_t longest = 20; /* seconds */
    static constexpr std::string_view greeting = "macros-2";
    port::connection_limit(program.connection, longest);
    /* (as long as the answer, for one that says what it is told) */
    const std::array<uint8_t, greeting.size()> begins{};
    std::array<char, greeting.size()> answer{};
    if (!port::connection_send(program.connection, begins.data(),
                               begins.size()) ||
        !port::connection_receive(program.connection, answer.data(),
                                  answer.size()) ||
        std::string_view(answer.data(), answer.size()) != greeting ||
        !receive_message(program, list))
        return false;
    port::connection_limit(program.connection, 0);
    /* a kind, and a name that ends in a zero byte, each.  'h' and 'u' are of
       the macro before them */
    bool is_name = false, is_right = true, has_macro = false;
    for (const uint8_t c : list) {
        if (is_name) {
            is_name = c != 0;
            continue;
        }
        const bool is_macro = c == 'a' || c == 'b' || c == 'd';
        has_macro = has_macro || is_macro;
        is_right = is_right && (is_macro || c == 'e' ||
                                (has_macro && (c == 'h' || c == 'u')));
        is_name = true;
    }
    return is_right && !is_name;
}

/* the program, started.  false: it cannot be, which is said */
static bool start_program(Unit &unit, MacroProgram &program,
                          OwnedArray<uint8_t> &list)
{
    if (!port::process_start_connected(program.path, unit.directory,
                                       &program.process, &program.connection)) {
        unit.say("couldn't run `%s`", program.path);
        return false;
    }
    if (receive_list(program, list))
        return true;
    unit.say("`%s` is no program of procedural macros "
             "(--crate-type=proc-macro makes one)",
             program.path);
    return false;
}

/* what env::var() has as a macro runs is of the crate that calls it */
static bool variables_send(MacroProgram &program, const Module &user)
{
    if (program.variables.items == user.variables.items)
        return true;
    program.variables = user.variables;
    Writer message;
    for (const Variable &v : user.variables) {
        for (const char c : v.name)
            message.bytes.push_back(static_cast<uint8_t>(c));
        message.bytes.push_back('=');
        for (const char c : std::string_view(v.value))
            message.bytes.push_back(static_cast<uint8_t>(c));
        message.bytes.push_back(0);
    }
    constexpr std::array<uint8_t, sizeof(uint32_t)> which = {
        UINT8_MAX, UINT8_MAX, UINT8_MAX, UINT8_MAX};
    return port::connection_send(program.connection, which.data(),
                                 which.size()) &&
           send_message(program, message);
}

/* reported: the program is gone */
bool Server::has_ended()
{
    unit.error(call, nullptr,
               "the program of the procedural macro `%.*s` ended",
               unit.length_of(macro.name), unit.text_of(macro.name));
    return false;
}

/* The compiler that is asked about the call later has read other files before
   the crate's, so a place is one in its file */
MacroAnswers::Key Server::key_of(List<Token> first, List<Token> given) const
{
    Writer all;
    all.text(unit.written(program.crate->name));
    all.number(macro.number);
    for (const List<Token> &tokens : {first, given}) {
        all.number(tokens.count);
        for (const Token &t : tokens) {
            const SourceText &source = source_of(span_of(t));
            all.variant(t.kind);
            all.variant(t.fragment);
            all.variant(t.spacing);
            all.byte(static_cast<uint8_t>(t.is_comment));
            all.byte(static_cast<uint8_t>(t.is_raw));
            all.number(t.at.at - source.base);
            all.number(t.length);
            all.text(unit.text_at(t));
            /* (one that a macro of rules has made is not in a file) */
            for (const uint8_t c : t.literal->text)
                all.byte(c);
        }
    }
    all.number(call.at - source_of({.at = call}).base);
    MacroAnswers::Key key{};
    common::digest_blake3(all.bytes.data(), all.bytes.size(), key.data(),
                          key.size());
    return key;
}

/* ... is_needed: what is asked after it is only right if this was */
void Server::answer(Reader &asked, Writer &out, bool &is_needed)
{
    const uint32_t before =
        streams.size() + spans.size() + program.saved.size();
    const bool is_said = asked.is_next(Method::Diagnostic);
    answer(asked, out);
    is_needed = is_said ||
                streams.size() + spans.size() + program.saved.size() != before;
}

/* the last message: what the call became.  false: it has failed */
bool Server::read_result(Reader &said, OwnedArray<Token> &out)
{
    if (said.byte()) {
        static constexpr auto kinds = std::to_array<const char *>(
            {"proc macro", "custom attribute", "proc-macro derive"});
        std::string_view why;
        const char *before = "";
        if (said.is_some()) {
            why = said.text();
            before = ": ";
        }
        unit.error(call, nullptr, "%s panicked%s%.*s",
                   kinds[static_cast<size_t>(macro.use)], before,
                   static_cast<int>(why.size()), why.data());
        return false;
    }
    if (said.is_some())
        for (const Token &t : stream(said)) {
            const bool is_group = t.kind == TokenKind::OpenGroup ||
                                  t.kind == TokenKind::CloseGroup;
            if (!is_group || !t.is_raw)
                out.push_back(t);
        }
    return !said.is_broken;
}

/* the call as it was when the crate was compiled: its messages, the last of
   which is the result */
bool Server::replay(std::string_view messages, OwnedArray<Token> &out)
{
    while (messages.size() > sizeof(uint32_t)) {
        const uint32_t size = common::vbytes_load_u32(messages.data());
        messages.remove_prefix(sizeof(uint32_t));
        if (size > messages.size())
            return false;
        OwnedArray<uint8_t> message;
        for (const char c : messages.substr(0, size))
            message.push_back(static_cast<uint8_t>(c));
        messages.remove_prefix(size);
        Reader reader({.items = message.data(), .count = message.size()});
        if (messages.empty())
            return read_result(reader, out);
        Writer unasked;
        answer(reader, unasked);
        if (reader.is_broken)
            return false;
    }
    return false;
}

bool Server::run(List<Token> first, List<Token> given, uint32_t call_length,
                 OwnedArray<Token> &out)
{
    if (unit.expansions.empty())
        unit.expansions.push_back({});
    /* def_site, call_site, mixed_site */
    std::array<Span, 3> sites{};
    for (size_t i = 0; i < sites.size(); i++) {
        sites[i].at = {.at = call.at, .expansion = unit.expansions.size()};
        unit.expansions.push_back({.macro = &macro,
                                   .outside = call.expansion,
                                   .call = call,
                                   .is_opaque = i == 0,
                                   .is_transparent = i == 1});
    }
    uint32_t length = call_length;
    const SourceText &source = source_of({.at = call});
    while (!call_length && call.at - source.base + length < source.length &&
           (isalnum(static_cast<unsigned char>(
                source.text[call.at - source.base + length])) ||
            source.text[call.at - source.base + length] == '_'))
        length++;
    Writer input;
    for (Span &site : sites) {
        site.length = std::max(length, 1U);
        input.number(number_of(site));
    }
    call_site = sites[1];
    if (macro.use == MacroUse::Attribute)
        input.number(number_of(first));
    input.number(number_of(given));
    MacroAnswers *const answers = unit.answers;
    MacroAnswers::Key key{};
    if (answers) {
        key = key_of(first, given);
        const uint32_t streams_before = streams.size(),
                       spans_before = spans.size(), out_before = out.size();
        if (const std::string_view known = answers->find(key); !known.empty()) {
            if (replay(known, out))
                return true;
            streams.resize(streams_before);
            spans.resize(spans_before);
            out.resize(out_before);
        }
    }
    const bool is_kept =
        answers && answers->is_kept() && user.root() == unit.root;
    if (OwnedArray<uint8_t> list;
        program.connection < 0 && !start_program(unit, program, list))
        return false;
    if (!variables_send(program, *user.root()))
        return has_ended();
    std::array<uint8_t, sizeof(uint32_t)> which{};
    common::vbytes_store_u32(which.data(), macro.number);
    if (!port::connection_send(program.connection, which.data(),
                               which.size()) ||
        !send_message(program, input))
        return has_ended();
    OwnedArray<uint8_t> message, messages;
    for (;;) {
        uint8_t is_done = 0;
        if (!port::connection_receive(program.connection, &is_done, 1) ||
            !receive_message(program, message))
            return has_ended();
        Reader reader({.items = message.data(), .count = message.size()});
        bool is_needed = true;
        if (!is_done) {
            Writer answered;
            answer(reader, answered, is_needed);
            if (reader.is_broken || !send_message(program, answered))
                return has_ended();
        }
        if (is_kept && is_needed) {
            std::array<uint8_t, sizeof(uint32_t)> size{};
            common::vbytes_store_u32(size.data(), message.size());
            messages.append_range(size);
            messages.append_range(message);
        }
        if (!is_done)
            continue;
        const bool is_right = read_result(reader, out);
        if (is_kept && is_right)
            answers->keep(key, messages);
        return is_right;
    }
}

} // namespace

bool call_macro(Unit &unit, const Module &user, const MacroRules &m,
                List<Token> first, List<Token> given, Location call,
                uint32_t length, OwnedArray<Token> &out)
{
    return Server(unit, user, m, call).run(first, given, length, out);
}

bool start_macros(Unit &unit, const char *path, Module *root)
{
    auto *program = unit.pool.make<MacroProgram>();
    program->crate = root;
    OwnedArray<uint8_t> list;
    const char *run = path;
    /* (a name without a slash is looked for among the programs) */
    if (!strchr(path, '/'))
        run = unit.pool.text("./", 2, path, strlen(path), "");
    program->path = run;
    unit.macro_programs.push_back(program);
    if (!start_program(unit, *program, list))
        return false;
    SourceText file{.path = run};
    std::array<char, 4096> joined{};
    const char *directory = unit.directory;
    if (!directory)
        directory = ".";
    if (port::vpath_join(directory, run, joined.data(), joined.size()))
        file.note_file(joined.data());
    unit.program_files.push_back(file);
    const List<uint8_t> all = unit.pool.list(list);
    std::string_view rest(
        static_cast<const char *>(static_cast<const void *>(all.items)),
        all.count);
    MacroRules *last = nullptr;
    uint32_t number = 0;
    while (!rest.empty()) {
        const char kind = rest[0];
        rest.remove_prefix(1);
        const std::string_view text(rest.data(),
                                    std::min(rest.find('\0'), rest.size()));
        rest.remove_prefix(std::min(text.size() + 1, rest.size()));
        if (kind == 'e') {
            const int edition = atoi(text.data());
            if (is_edition(edition))
                root->edition = static_cast<uint32_t>(edition);
            continue;
        }
        const Name name = unit.intern(text);
        if (kind == 'h' || kind == 'u') {
            List<Name> *names = &last->helpers;
            if (kind == 'u')
                names = &last->allowed;
            OwnedArray<Name> more;
            for (const Name before : *names)
                more.push_back(before);
            more.push_back(name);
            *names = unit.pool.list(more);
            continue;
        }
        last = unit.pool.make<MacroRules>();
        last->name = name;
        last->scope = root;
        last->is_exported = true;
        last->program = program;
        last->number = number++;
        if (kind == 'a')
            last->use = MacroUse::Attribute;
        else if (kind == 'd')
            last->use = MacroUse::Derive;
        unit.define(root, name)->macro = last;
        unit.add_macro(last);
    }
    unit.has_attribute_macros = true;
    return true;
}

void end_macros(Unit &unit)
{
    for (MacroProgram *program : unit.macro_programs) {
        if (program->connection < 0)
            continue;
        port::connection_close(program->connection);
        port::process_kill(&program->process);
    }
    unit.macro_programs.clear();
}

void forget_macros(Unit &unit)
{
    for (MacroProgram *program : unit.macro_programs) {
        program->process = {};
        program->connection = -1;
        program->variables = {};
    }
}

} // namespace rust

} // extern "C++"
