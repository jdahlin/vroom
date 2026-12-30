/*
 * quote.cpp: proc_macro::quote!, which the crate leaves to the compiler: what a
 * call becomes makes the tokens that the call is given, as `quote` in Rust's
 * library/proc_macro/src/quote.rs has it.  $a is a's tokens, $( )* and
 * $( ),* repeat, and $$ is a $.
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

/* the code is written as text, and a name of the call's own in it as $N */
class Quoter
{
  public:
    Quoter(Unit &crate_unit, Location call_at) : unit(crate_unit), call(call_at)
    {
    }
    bool run(const MacroRules &macro, List<Token> given,
             OwnedArray<Token> &out);

  private:
    void write(std::string_view piece);
    void write_number(uint32_t number);
    void write_string(std::string_view from);
    void variable(const Token &t);
    void begin(std::string_view kind);
    void punctuation(char c, bool is_joint);
    void group(const List<Token> &of, uint32_t from, uint32_t end);
    void tree(const List<Token> &of, uint32_t at);
    uint32_t repetition(const List<Token> &of, uint32_t at);
    void stream(const List<Token> &of);
    void fail(std::string_view why);
    static uint32_t closing(const List<Token> &of, uint32_t open);
    static void variables_in(const List<Token> &of, OwnedArray<Token> &out);

    Unit &unit;
    const Location call;
    OwnedArray<char> text;
    OwnedArray<Token> variables;
    bool failed = false;
};

void Quoter::write(std::string_view piece)
{
    for (const char c : piece)
        text.push_back(c);
}

void Quoter::write_number(uint32_t number)
{
    if (number >= 10)
        write_number(number / 10);
    text.push_back(static_cast<char>('0' + number % 10));
}

void Quoter::write_string(std::string_view from)
{
    uint32_t hashes = 1;
    for (size_t i = 0; i < from.size(); i++) {
        uint32_t behind = 0;
        while (i + behind < from.size() && from[i + behind] == '#')
            behind++;
        hashes = std::max(hashes, behind + 1);
    }
    text.push_back('r');
    for (uint32_t i = 0; i < hashes; i++)
        text.push_back('#');
    text.push_back('"');
    write(from);
    text.push_back('"');
    for (uint32_t i = 0; i < hashes; i++)
        text.push_back('#');
}

void Quoter::variable(const Token &t)
{
    text.push_back('$');
    write_number(variables.size());
    text.push_back(' ');
    variables.push_back(t);
}

void Quoter::fail(std::string_view why)
{
    if (!failed)
        unit.error(call, nullptr, "proc macro panicked: %.*s",
                   static_cast<int>(why.size()), why.data());
    failed = true;
}

uint32_t Quoter::closing(const List<Token> &of, uint32_t open)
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

static bool is_punctuation(const Token &t)
{
    return t.kind >= TokenKind::Comma && t.kind < TokenKind::As;
}

static bool is_word(const Token &t)
{
    return t.kind == TokenKind::Identifier || t.kind >= TokenKind::As;
}

/* the names behind a $ */
void Quoter::variables_in(const List<Token> &of, OwnedArray<Token> &out)
{
    for (uint32_t i = 0; i + 1 < of.count; i++)
        if (of[i].kind == TokenKind::Dollar && is_word(of[i + 1]))
            out.push_back(of[++i]);
}

void Quoter::begin(std::string_view kind)
{
    write("$crate::ToTokens::to_tokens(&$crate::TokenTree::");
    write(kind);
    text.push_back('(');
}

void Quoter::punctuation(char c, bool is_joint)
{
    begin("Punct");
    write("$crate::Punct::new('");
    if (c == '\'')
        text.push_back('\\');
    text.push_back(c);
    if (is_joint)
        write("', $crate::Spacing::Joint)), &mut ts);\n");
    else
        write("', $crate::Spacing::Alone)), &mut ts);\n");
}

/* what is between the delimiters from and end */
void Quoter::group(const List<Token> &of, uint32_t from, uint32_t end)
{
    begin("Group");
    std::string_view name = "None";
    if (of[from].kind == TokenKind::LeftParenthesis)
        name = "Parenthesis";
    else if (of[from].kind == TokenKind::LeftBrace)
        name = "Brace";
    else if (of[from].kind == TokenKind::LeftBracket)
        name = "Bracket";
    write("$crate::Group::new($crate::Delimiter::");
    write(name);
    write(", ");
    stream({.items = of.items + from + 1, .count = end - from - 1});
    write(")), &mut ts);\n");
}

/* one that is no group */
void Quoter::tree(const List<Token> &of, uint32_t at)
{
    const Token &t = of[at];
    if (is_punctuation(t)) {
        const std::string_view all = token_spelling(t.kind);
        for (size_t i = 0; i < all.size(); i++) {
            Location end = t.at;
            end.at += t.length;
            const bool is_joint =
                i + 1 < all.size() ||
                (at + 1 < of.count && is_punctuation(of[at + 1]) &&
                 of[at + 1].at.at == end.at &&
                 of[at + 1].at.expansion == end.expansion);
            punctuation(all[i], is_joint);
        }
        return;
    }
    std::string_view name = unit.text_at(t);
    if (t.kind == TokenKind::DollarCrate)
        name = "$crate";
    const bool is_name = is_word(t) || t.kind == TokenKind::Lifetime ||
                         t.kind == TokenKind::DollarCrate;
    if (!is_name) {
        begin("Literal");
        write("{ let mut one = ");
        OwnedArray<char> comment;
        if (t.is_comment) {
            append_escaped(Unit::string_of(t), comment);
            name = {comment.data(), comment.size()};
        }
        write_string(name);
        write(".parse::<$crate::Literal>().unwrap(); "
              "one.set_span($crate::Span::def_site()); one }), &mut ts);\n");
        return;
    }
    if (name.starts_with('\'')) {
        punctuation('\'', true);
        name.remove_prefix(1);
    }
    begin("Ident");
    if (name.starts_with("r#")) {
        name.remove_prefix(2);
        write("$crate::Ident::new_raw(");
    } else {
        write("$crate::Ident::new(");
    }
    write_string(name);
    write(", $crate::Span::def_site())), &mut ts);\n");
}

/* at the group behind a $; what follows the repetition */
uint32_t Quoter::repetition(const List<Token> &of, uint32_t at)
{
    const uint32_t end = closing(of, at);
    const List<Token> inside{.items = of.items + at + 1, .count = end - at - 1};
    uint32_t next = end + 1;
    char separator = 0;
    if (next + 1 < of.count && of[next + 1].kind == TokenKind::Star &&
        touches(of[next], of[next + 1]) && is_punctuation(of[next]) &&
        !token_spelling(of[next].kind)[1])
        separator = token_spelling(of[next++].kind)[0];
    if (next >= of.count || of[next].kind != TokenKind::Star) {
        fail("`$(...)` must be followed by `*` in `quote!`");
        return of.count;
    }
    OwnedArray<Token> names;
    variables_in(inside, names);
    write("{ use $crate::ext::*; let mut _i = 0usize;\n"
          "let has_iter = $crate::ThereIsNoIteratorInRepetition;\n");
    for (const Token &name : names) {
        write("#[allow(unused_mut)] let (mut ");
        variable(name);
        write(", i) = ");
        variable(name);
        write(".quote_into_iter(); let has_iter = has_iter | i;\n");
    }
    write("let _: $crate::HasIterator = has_iter;\nwhile true {\n");
    for (const Token &name : names) {
        write("let ");
        variable(name);
        write(" = match ");
        variable(name);
        write(".next() { Some(_x) => $crate::RepInterp(_x), "
              "None => break };\n");
    }
    if (separator) {
        write("if _i > 0 { ");
        punctuation(separator, false);
        write("}\n");
    }
    write("_i += 1;\n$crate::ToTokens::to_tokens(&");
    stream(inside);
    write(", &mut ts);\n} }\n");
    return next + 1;
}

void Quoter::stream(const List<Token> &of)
{
    if (of.empty()) {
        write("$crate::TokenStream::new()");
        return;
    }
    write("{ let mut ts = $crate::TokenStream::new();\n");
    for (uint32_t i = 0; i < of.count && !failed; i++) {
        if (of[i].kind == TokenKind::Dollar) {
            if (++i == of.count) {
                fail("unexpected trailing `$` in `quote!`");
                return;
            }
            if (opens(of[i].kind)) {
                i = repetition(of, i) - 1;
                continue;
            }
            if (is_word(of[i])) {
                write("$crate::ToTokens::to_tokens(&");
                variable(of[i]);
                write(", &mut ts);\n");
                continue;
            }
            if (of[i].kind != TokenKind::Dollar) {
                fail("`$` must be followed by an ident or `$` or a repetition "
                     "group in `quote!`");
                return;
            }
        }
        if (!opens(of[i].kind)) {
            tree(of, i);
            continue;
        }
        const uint32_t end = closing(of, i);
        group(of, i, end);
        i = end;
    }
    write("ts }");
}

bool Quoter::run(const MacroRules &macro, List<Token> given,
                 OwnedArray<Token> &out)
{
    stream(given);
    if (failed)
        return false;
    if (unit.expansions.empty())
        unit.expansions.push_back({});
    Location own = call;
    own.expansion = unit.expansions.size();
    unit.expansions.push_back({.macro = &macro,
                               .outside = call.expansion,
                               .call = call,
                               .is_opaque = true});
    const uint32_t length = text.size();
    text.push_back('\0');
    const List<char> kept = unit.pool.list(text);
    OwnedArray<Token> made;
    if (!tokens_in_text(unit, {kept.items, length}, {}, made)) {
        fail("it makes no tokens");
        return false;
    }
    for (uint32_t i = 0; i < made.size(); i++) {
        Token t = made[i];
        t.at = own;
        t.length = 1;
        if (t.kind == TokenKind::Dollar) {
            const Token &next = made[++i];
            if (next.kind == TokenKind::Integer)
                t = variables[static_cast<uint32_t>(next.literal->value)];
            else
                t.kind = TokenKind::DollarCrate;
        }
        out.push_back(t);
    }
    return true;
}

} // namespace

bool quote(Unit &unit, const MacroRules &macro, List<Token> given,
           Location call, OwnedArray<Token> &out)
{
    return Quoter(unit, call).run(macro, given, out);
}

} // namespace rust

} // extern "C++"
