/*
 * parse-macros.cpp: macro_rules! definitions, a call's tokens matched against
 * them, and what a call becomes parsed where it stands
 * (reference.macros-by-example, .macros.invocation).
 */
module;

#include <algorithm>
#include <errno.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* ---- token trees ---- */

/* the delimiter that closes the one at `open` (tokenize: there is one) */
uint32_t Parser::closing(uint32_t open) const
{
    uint32_t open_ones = 0;
    for (uint32_t i = open; i < tokens.count; i++) {
        if (opens(tokens[i].kind))
            open_ones++;
        else if (closes(tokens[i].kind) && --open_ones == 0)
            return i;
    }
    return tokens.count - 1;
}

void Parser::go_to(uint32_t place)
{
    position = place;
    current = tokens[place];
}

/* past one token, or all from a delimiter to the one that closes it */
void Parser::skip_tree()
{
    if (opens(current.kind))
        go_to(closing(position));
    advance();
}

/* ---- definitions ---- */

static bool is_repetition(TokenKind kind)
{
    return kind == TokenKind::Star || kind == TokenKind::Plus ||
           kind == TokenKind::Question;
}

/* after $: ( ... ) separator? operator */
void Parser::macro_repetition(MacroNodes &out, Location dollar)
{
    depth++;
    if (is_too_deep()) {
        unsupported("a repetition nested this deep");
        depth--;
        return;
    }
    uint32_t start = out.nodes.size(), end = closing(position);
    MacroNode repeat;
    repeat.kind = MacroNode::Kind::Repeat;
    repeat.at = dollar;
    repeat.variable = out.variables.size();
    out.nodes.push_back(repeat);
    advance();
    macro_nodes(out, end);
    depth--;
    if (failed)
        return;
    advance();
    repeat.variables = out.variables.size() - repeat.variable;
    /* (`$( )?`; `$( )?*` has no meaning, so ? is never a separator) */
    if (!is_repetition(current.kind)) {
        repeat.has_separator = true;
        repeat.token = current;
        advance();
    }
    if (!is_repetition(current.kind)) {
        fail("*");
        return;
    }
    repeat.operation = current.kind;
    if (at(TokenKind::Question) && repeat.has_separator) {
        unit.error(current.at, nullptr,
                   "the `?` macro repetition operator does not take a "
                   "separator");
        stop();
        return;
    }
    advance();
    bool may_be_empty = true;
    for (uint32_t i = start + 1; i < out.nodes.size(); i++) {
        const MacroNode &n = out.nodes[i];
        may_be_empty = may_be_empty &&
                       ((n.kind == MacroNode::Kind::Variable &&
                         n.fragment == Fragment::Visibility) ||
                        (n.kind == MacroNode::Kind::Repeat &&
                         (n.operation != TokenKind::Plus || n.may_be_empty)));
        if (n.kind == MacroNode::Kind::Repeat)
            i = n.other;
    }
    repeat.may_be_empty = may_be_empty;
    if (may_be_empty && out.is_matcher && !repeat.has_separator) {
        unit.error(dollar, nullptr, "repetition matches empty token tree");
        stop();
        return;
    }
    repeat.other = out.nodes.size();
    out.nodes[start] = repeat;
    MacroNode end_node;
    end_node.kind = MacroNode::Kind::RepeatEnd;
    end_node.other = start;
    out.nodes.push_back(end_node);
}

/* $name in what a rule becomes, $name:fragment in its matcher.  false: a
   name that is none of the rule's, left to a macro it defines */
bool Parser::macro_variable(MacroNodes &out, Location dollar, Name name)
{
    MacroNode made;
    made.kind = MacroNode::Kind::Variable;
    made.at = dollar;
    made.token = current;
    made.token.name = name;
    const uint32_t count = out.variables.size();
    while (made.variable < count && out.variables[made.variable] != name)
        made.variable++;
    if (!out.is_matcher) {
        if (made.variable == count)
            return false;
        advance();
        out.nodes.push_back(made);
        return true;
    }
    if (made.variable != count) {
        unit.error(dollar, nullptr, "duplicate matcher binding");
        stop();
        return true;
    }
    out.variables.push_back(name);
    advance();
    const uint32_t edition = unit.edition_at(current.at, *scope);
    if (!take(TokenKind::Colon)) {
        unit.error(dollar, nullptr, "missing fragment specifier");
        stop();
        return true;
    }
    Name fragment = word_of(unit, current);
    if (!fragment_named(unit, fragment, made.fragment)) {
        unit.error(current.at, nullptr, "invalid fragment specifier `%.*s`",
                   unit.length_of(fragment), unit.text_of(fragment));
        stop();
        return true;
    }
    /* reference.macros-by-example.meta.edition2021, .edition2024 */
    if (unit.is_named(fragment, "pat") && edition < 2021)
        made.fragment = Fragment::PatternAlternative;
    made.is_older = edition < 2024 || unit.is_named(fragment, "expr_2021");
    advance();
    out.nodes.push_back(made);
    return true;
}

/* ${count($a)}, ${index()} and so on */
void Parser::macro_expression_of_variables(MacroNodes &out,
                                           const MacroNode &dollar)
{
    advance();
    MacroNode made = dollar;
    if (at_word("ignore"))
        made.kind = MacroNode::Kind::Ignored;
    else if (at_word("index"))
        made.kind = MacroNode::Kind::RoundNumber;
    else if (at_word("len"))
        made.kind = MacroNode::Kind::RoundCount;
    else if (at_word("count"))
        made.kind = MacroNode::Kind::TimesCount;
    else if (at_word("concat"))
        made.kind = MacroNode::Kind::Joined;
    else if (at_word("concat_str"))
        made.kind = MacroNode::Kind::JoinedText;
    else
        unsupported("a macro metavariable expression");
    const bool is_joined = made.kind == MacroNode::Kind::Joined ||
                           made.kind == MacroNode::Kind::JoinedText;
    if (is_joined)
        gate(current.at, "macro_metavar_expr_concat",
             "the `concat` meta-variable expression is unstable");
    else
        gate(dollar.at, "macro_metavar_expr",
             "meta-variable expressions are unstable");
    if (failed)
        return;
    advance();
    const uint32_t end = closing(position);
    expect(TokenKind::LeftParenthesis);
    MacroNodes written;
    for (const Name name : out.variables)
        written.variables.push_back(name);
    macro_nodes(written, end);
    if (failed)
        return;
    OwnedArray<MacroNode> parts;
    for (const MacroNode &n : written.nodes)
        if (n.kind == MacroNode::Kind::Variable ||
            n.token.kind != TokenKind::Comma)
            parts.push_back(n);
    /* (a level is last) */
    if (!is_joined && !parts.empty() &&
        parts[parts.size() - 1].token.kind == TokenKind::Integer) {
        made.level =
            static_cast<uint32_t>(parts[parts.size() - 1].token.literal->value);
        parts.pop_back();
    }
    const bool is_of_variable = made.kind == MacroNode::Kind::Ignored ||
                                made.kind == MacroNode::Kind::TimesCount;
    if (is_of_variable) {
        if (parts.size() != 1 || parts[0].kind != MacroNode::Kind::Variable) {
            fail("a macro variable");
            return;
        }
        made.variable = parts[0].variable;
        made.token = parts[0].token;
    } else if (is_joined) {
        made.parts = unit.pool.list(parts);
    } else if (!parts.empty()) {
        fail(")");
        return;
    }
    advance();
    expect(TokenKind::RightBrace);
    out.nodes.push_back(made);
}

/* the tokens up to `end` as nodes */
void Parser::macro_nodes(MacroNodes &out, uint32_t end)
{
    while (position < end && !failed) {
        MacroNode token;
        token.token = current;
        token.at = current.at;
        /* (a comment in a matcher matches nothing) */
        if (out.is_matcher && current.is_comment) {
            advance();
            continue;
        }
        if (!take(TokenKind::Dollar)) {
            const bool is_delimiter =
                opens(current.kind) || closes(current.kind);
            token.token.spacing = Spacing::Alone;
            if (is_delimiter && touches(current, ahead(1)))
                token.token.spacing = Spacing::Joint;
            advance();
            out.nodes.push_back(token);
            continue;
        }
        if (at(TokenKind::LeftParenthesis)) {
            macro_repetition(out, token.at);
            continue;
        }
        if (at(TokenKind::Crate)) {
            Token named = current;
            named.kind = TokenKind::DollarCrate;
            named.length += named.at.at - token.at.at;
            named.at = token.at;
            token.token = named;
            advance();
            out.nodes.push_back(token);
            continue;
        }
        if (at(TokenKind::LeftBrace) && !out.is_matcher) {
            macro_expression_of_variables(out, token);
            continue;
        }
        /* $$: a $ */
        if (at(TokenKind::Dollar) && !out.is_matcher) {
            gate(token.at, "macro_metavar_expr",
                 "meta-variable expressions are unstable");
            advance();
            out.nodes.push_back(token);
            continue;
        }
        Name name = word_of(unit, current);
        if (name && position < end && macro_variable(out, token.at, name))
            continue;
        /* (a `$` that ends what a delimiter holds is itself) */
        if (out.is_matcher && !closes(current.kind)) {
            fail("a macro variable");
            return;
        }
        out.nodes.push_back(token);
    }
}

/* (matcher) => { what it becomes }; item_macro()'s only rule has no =>.
   attr(matcher) (matcher) => { ... }, derive() (matcher) => { ... } */
MacroRule Parser::macro_rule(bool has_arrow)
{
    MacroRule rule;
    rule.at = current.at;
    MacroNodes nodes;
    if (opens(ahead(1).kind) && at_word("attr"))
        rule.use = MacroRule::Use::Attribute;
    else if (opens(ahead(1).kind) && at_word("derive"))
        rule.use = MacroRule::Use::Derive;
    if (rule.use == MacroRule::Use::Attribute)
        gate(current.at, "macro_attr",
             "`macro_rules!` attributes are unstable");
    if (rule.use == MacroRule::Use::Derive)
        gate(current.at, "macro_derive", "`macro_rules!` derives are unstable");
    if (rule.use != MacroRule::Use::Call) {
        advance();
        unit.has_attribute_macros = true;
    }
    nodes.is_matcher = true;
    if (rule.use == MacroRule::Use::Attribute) {
        MacroNode delimiter;
        delimiter.token = current;
        delimiter.token.kind = TokenKind::LeftParenthesis;
        delimiter.at = current.at;
        nodes.nodes.push_back(delimiter);
        rule_side(nodes);
        delimiter.token.kind = TokenKind::RightParenthesis;
        nodes.nodes.push_back(delimiter);
    } else if (rule.use == MacroRule::Use::Derive) {
        rule_side(nodes);
    }
    if (failed)
        return rule;
    rule_side(nodes);
    if (failed)
        return rule;
    if (has_arrow)
        expect(TokenKind::FatArrow);
    rule.matcher = unit.pool.list(nodes.nodes);
    nodes.nodes.clear();
    nodes.is_matcher = false;
    rule_side(nodes);
    rule.body = unit.pool.list(nodes.nodes);
    rule.variables = nodes.variables.size();
    return rule;
}

/* what is in the delimiters here, past them */
void Parser::rule_side(MacroNodes &out)
{
    if (!opens(current.kind) || at(TokenKind::OpenGroup)) {
        fail("(");
        return;
    }
    const uint32_t end = closing(position);
    advance();
    macro_nodes(out, end);
    if (!failed)
        advance();
}

void Parser::macro_definition(const Attributes &given)
{
    advance(); /* macro_rules */
    advance(); /* ! */
    auto *m = unit.pool.make<MacroRules>();
    m->at = current.at;
    m->scope = scope;
    m->before = textual;
    m->inside = nested;
    m->name = identifier();
    m->is_exported = given.is_exported;
    m->has_local_inner = given.has_local_inner;
    m->allowed = given.allowed;
    if (!opens(current.kind)) {
        fail("{");
        return;
    }
    bool braces = at(TokenKind::LeftBrace);
    uint32_t end = closing(position);
    m->tokens = unit.kept(tokens_between(position, end));
    unit.add_macro(m);
    advance();
    OwnedArray<MacroRule> rules;
    while (position < end && !failed) {
        rules.push_back(macro_rule(true));
        if (position < end)
            expect(TokenKind::Semicolon);
    }
    if (failed)
        return;
    advance();
    if (!braces)
        expect(TokenKind::Semicolon);
    m->rules = unit.pool.list(rules);
    /* (core's gca!, which says that it is the compiler's) */
    bool is_built_in = given.is_built_in;
    for (const MacroRules &one : unit.built_in_macros)
        is_built_in = is_built_in || (scope->in_core && one.name == m->name);
    if (is_built_in)
        return;
    textual = m;
    if (!scope->in_core && !matching)
        unit.own_macros.push_back(m);
    if (!given.is_exported)
        return;
    define_macro(scope->root(), m);
}

void Parser::define_macro(Module *in, const MacroRules *m)
{
    Definitions *d = unit.define(in, m->name);
    if (d->macro)
        unit.error(m->at, "E0428", "the name `%.*s` is defined multiple times",
                   unit.length_of(m->name), unit.text_of(m->name));
    d->macro = m;
}

/* `macro name(matcher) { body }`, or `macro name { rules }` with a
   comma between them.  An item of its module, and what it writes may name what
   is there */
void Parser::item_macro(Visibility visible, const Attributes &given)
{
    advance(); /* macro */
    auto *m = unit.pool.make<MacroRules>();
    m->at = current.at;
    m->scope = scope;
    m->is_item = true;
    m->inside = nested;
    m->is_exported = visible.is_public();
    m->allowed = given.allowed;
    m->name = identifier();
    /* (`{ k#name(...) }`: the compiler's own, found as one that nothing
       defines) */
    uint32_t body = position;
    if (given.implementable.declared) {
        m->implementable = unit.pool.make<Implementable>();
        *m->implementable = given.implementable;
        m->implementable->name = m->name;
        m->implementable->module = scope;
        keep_implementable(m->implementable);
    }
    if (at(TokenKind::LeftParenthesis))
        body = closing(position) + 1;
    const uint32_t body_end = closing(body);
    m->tokens = unit.kept(tokens_between(position, body_end));
    unit.add_macro(m);
    if ((scope->in_core || scope->root()->has_own_core) &&
        body_end == body + 1) {
        go_to(body_end);
        advance();
        m->is_quote = unit.is_named(m->name, "quote");
        if (m->is_quote)
            unit.define(scope, m->name)->macro = m;
        return;
    }
    for (uint32_t i = body; i < body_end; i++)
        if (scope->in_core && tokens[i].kind == TokenKind::Identifier &&
            is_forced(tokens[i].name) &&
            !unit.is_named(tokens[i].name, "k#field_of")) {
            go_to(body_end);
            advance();
            return;
        }
    OwnedArray<MacroRule> rules;
    if (at(TokenKind::LeftParenthesis)) {
        rules.push_back(macro_rule(false));
    } else {
        const uint32_t end = closing(position);
        expect(TokenKind::LeftBrace);
        while (position < end && !failed) {
            rules.push_back(macro_rule(true));
            if (!take(TokenKind::Comma))
                take(TokenKind::Semicolon);
        }
        advance();
    }
    if (failed)
        return;
    m->rules = unit.pool.list(rules);
    if (!scope->in_core && !matching)
        unit.own_macros.push_back(m);
    define_macro(scope, m);
}

/* ---- matching ---- */

/* an item or a statement that a macro has matched */
static bool is_whole_item(const Token &t)
{
    return t.kind == TokenKind::OpenGroup &&
           (t.fragment == Fragment::Item || t.fragment == Fragment::Statement);
}

/* ... with a fragment that another macro matched, which is one token
   (reference.macros-by-example.transcription.fragment) */
bool Parser::group_begins(Fragment wanted) const
{
    const Fragment given = current.fragment;
    const bool is_whole =
        given == Fragment::Item || given == Fragment::Statement;
    switch (wanted) {
    case Fragment::Expression:
        return given == Fragment::Expression || given == Fragment::Literal ||
               given == Fragment::Block || given == Fragment::Path;
    case Fragment::Literal: {
        if (given != Fragment::Expression)
            return given == Fragment::Literal;
        uint32_t n = 1;
        if (ahead(n).kind == TokenKind::Minus)
            n++;
        Token first = ahead(n);
        bool is_literal = (first.kind >= TokenKind::Integer &&
                           first.kind <= TokenKind::Byte) ||
                          first.kind == TokenKind::True ||
                          first.kind == TokenKind::False;
        return is_literal && ahead(n + 1).kind == TokenKind::CloseGroup;
    }
    case Fragment::Type:
        return given == Fragment::Type || given == Fragment::Path;
    case Fragment::Block:
        return given == Fragment::Block || given == Fragment::Expression ||
               given == Fragment::Literal;
    case Fragment::Meta:
    case Fragment::Path:
    case Fragment::Pattern:
    case Fragment::PatternAlternative:
        return given != Fragment::Block && !is_whole;
    case Fragment::Visibility:
        return !is_whole;
    case Fragment::Identifier:
    case Fragment::Lifetime:
        return false;
    default:
        return true;
    }
}

/* whether a fragment may start with the current token: the rule is given up
   if not; what then does not parse is an error
   (reference.macros-by-example.transcription.fragment) */
bool Parser::begins(Fragment fragment) const
{
    const bool is_word =
        at(TokenKind::Identifier) || current.kind >= TokenKind::As;
    bool is_literal = false, is_type = false;
    switch (current.kind) {
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::CString:
    case TokenKind::Character:
    case TokenKind::Byte:
        is_literal = true;
        break;
    case TokenKind::Less:
    case TokenKind::ShiftLeft:
    case TokenKind::PathSeparator:
    case TokenKind::And:
    case TokenKind::AndAnd:
    case TokenKind::Star:
    case TokenKind::Not:
    case TokenKind::LeftParenthesis:
    case TokenKind::LeftBracket:
    case TokenKind::Lifetime:
    case TokenKind::Identifier:
    case TokenKind::Crate:
    case TokenKind::DollarCrate:
    case TokenKind::SelfValue:
    case TokenKind::SelfType:
    case TokenKind::Super:
        is_type = true;
        break;
    default:
        break;
    }
    if (at(TokenKind::OpenGroup))
        return group_begins(fragment);
    switch (fragment) {
    case Fragment::Block:
        return at(TokenKind::LeftBrace);
    case Fragment::Guard:
        return at(TokenKind::If);
    case Fragment::Expression:
        switch (current.kind) {
        case TokenKind::Minus:
        case TokenKind::Or:
        case TokenKind::OrOr:
        case TokenKind::DotDot:
        case TokenKind::DotDotDot:
        case TokenKind::DotDotEqual:
        case TokenKind::LeftBrace:
        case TokenKind::Hash:
        case TokenKind::Async:
        case TokenKind::Break:
        case TokenKind::Const:
        case TokenKind::Continue:
        case TokenKind::True:
        case TokenKind::False:
        case TokenKind::For:
        case TokenKind::If:
        case TokenKind::Loop:
        case TokenKind::Match:
        case TokenKind::Move:
        case TokenKind::Return:
        case TokenKind::Static:
        case TokenKind::Unsafe:
        case TokenKind::While:
            return true;
        default:
            return is_literal || is_type;
        }
    case Fragment::Identifier:
        return (is_word && !at_word("_")) || at(TokenKind::DollarCrate);
    case Fragment::Lifetime:
        return at(TokenKind::Lifetime);
    case Fragment::Literal:
        return is_literal || at(TokenKind::Minus) || at(TokenKind::True) ||
               at(TokenKind::False);
    case Fragment::Meta:
    case Fragment::Path:
        return is_word || at(TokenKind::PathSeparator) ||
               at(TokenKind::DollarCrate) ||
               (fragment == Fragment::Path &&
                (at(TokenKind::Less) || at(TokenKind::ShiftLeft)));
    case Fragment::Pattern:
        if (at(TokenKind::Or))
            return true;
        [[fallthrough]];
    case Fragment::PatternAlternative:
        return is_literal || is_word || at(TokenKind::DollarCrate) ||
               at(TokenKind::LeftParenthesis) || at(TokenKind::LeftBracket) ||
               at(TokenKind::And) || at(TokenKind::AndAnd) ||
               at(TokenKind::Minus) || at(TokenKind::DotDot) ||
               at(TokenKind::DotDotEqual) || at(TokenKind::PathSeparator) ||
               at(TokenKind::Less) || at(TokenKind::ShiftLeft);
    case Fragment::Type:
        return is_type || at(TokenKind::For) || at(TokenKind::Impl) ||
               at(TokenKind::Fn) || at(TokenKind::Unsafe) ||
               at(TokenKind::Extern) || at(TokenKind::Dyn) ||
               at(TokenKind::Question);
    case Fragment::Visibility:
        return is_type || is_word || at(TokenKind::Comma);
    default:
        return !closes(current.kind);
    }
}

/* past one fragment */
void Parser::fragment(Fragment fragment)
{
    switch (fragment) {
    case Fragment::Block:
        block();
        break;
    case Fragment::Guard:
        expect(TokenKind::If);
        condition();
        break;
    case Fragment::Expression:
        expression();
        break;
    case Fragment::Item:
        attributes();
        if (is_whole_item(current) && current.fragment == Fragment::Item) {
            skip_tree();
            break;
        }
        if (at(TokenKind::Const) && ahead(1).kind == TokenKind::LeftBrace) {
            advance();
            skip_tree();
            break;
        }
        if (!at_item() && !at_macro_call())
            fail("an item");
        skip_item();
        break;
    case Fragment::Literal: {
        take(TokenKind::Minus);
        if (!at_pattern_literal() || at(TokenKind::Minus))
            fail("a literal");
        skip_tree();
        break;
    }
    case Fragment::Meta:
        if (!take(TokenKind::Unsafe))
            path(true);
        if (take(TokenKind::Equal))
            expression();
        else if (opens(current.kind))
            skip_tree();
        break;
    case Fragment::Pattern:
        pattern();
        break;
    case Fragment::PatternAlternative:
        pattern_alternative();
        break;
    case Fragment::Path:
        path(false);
        break;
    case Fragment::Statement:
        attributes();
        if (is_whole_item(current)) {
            skip_tree();
        } else if (at_item()) {
            skip_item();
        } else if (take(TokenKind::Semicolon)) {
            break;
        } else if (take(TokenKind::Let)) {
            pattern();
            if (take(TokenKind::Colon))
                type();
            if (take(TokenKind::Equal))
                expression();
            if (take(TokenKind::Else))
                block();
        } else {
            expression();
        }
        break;
    case Fragment::Type:
        bare_object(*type());
        break;
    case Fragment::Visibility:
        visibility();
        break;
    default:
        skip_tree();
        break;
    }
}

/* ---- items and statements that were matched ---- */

/* the statement that begins at tokens[n] is a `let` */
static bool is_let(const List<Token> &tokens, uint32_t n)
{
    uint32_t depth = 0;
    for (; n < tokens.count; n++) {
        const TokenKind kind = tokens[n].kind;
        if (kind == TokenKind::OpenGroup || kind == TokenKind::Hash)
            continue;
        if (opens(kind))
            depth++;
        else if (closes(kind) && depth)
            depth--;
        else if (!depth)
            return kind == TokenKind::Let;
    }
    return false;
}

/* A matched item or statement is one token to the macros it is handed to, and
   its own tokens to everything else: tokens[from..to) with only those left
   whole that are in a macro's call */
static void unwrap(const List<Token> &tokens, uint32_t from, uint32_t to,
                   OwnedArray<Token> &out)
{
    struct Group {
        bool is_unwrapped = false, is_let = false, is_statement = false;
    };
    OwnedArray<Group> open;
    uint32_t in_call = 0; /* delimiters since the call's */
    for (uint32_t i = from; i < to; i++) {
        const Token &t = tokens[i];
        if (in_call) {
            in_call += opens(t.kind);
            in_call -= closes(t.kind);
            out.push_back(t);
            continue;
        }
        /* m!(..), and macro_rules! m(..) */
        uint32_t bang = i;
        if (i >= from + 3 && tokens[i - 1].kind == TokenKind::Identifier)
            bang = i - 1;
        const bool is_call = bang >= from + 2 &&
                             tokens[bang - 1].kind == TokenKind::Not &&
                             tokens[bang - 2].kind == TokenKind::Identifier;
        if (opens(t.kind) && t.kind != TokenKind::OpenGroup && is_call) {
            in_call = 1;
        } else if (t.kind == TokenKind::OpenGroup) {
            open.push_back({.is_unwrapped = is_whole_item(t),
                            .is_let = t.fragment == Fragment::Statement &&
                                      is_let(tokens, i),
                            .is_statement = t.fragment == Fragment::Statement});
            if (open.back().is_unwrapped)
                continue;
        } else if (t.kind == TokenKind::CloseGroup && !open.empty()) {
            const Group group = open.back();
            open.pop_back();
            /* (a `let` is over where its fragment is) */
            Token end = t;
            end.kind = TokenKind::Semicolon;
            end.fragment = {};
            const bool is_ended = i + 1 < tokens.count &&
                                  tokens[i + 1].kind == TokenKind::Semicolon;
            /* (... and so is another statement: `$s f()`) */
            const bool is_followed = group.is_statement && i + 1 < to &&
                                     !closes(tokens[i + 1].kind) &&
                                     out.back().kind != TokenKind::RightBrace &&
                                     out.back().kind != TokenKind::Semicolon;
            if (!is_ended && (group.is_let || is_followed))
                out.push_back(end);
            if (group.is_unwrapped)
                continue;
        }
        out.push_back(t);
    }
}

/* at the delimiter of a call of a macro that has no rules, whose arguments have
   such an item: the same call without.  outside: at the delimiter */
bool Parser::enter_unwrapped(Stream &outside)
{
    if (!unit.has_whole_items)
        return false;
    const uint32_t from = position, end = closing(position);
    OwnedArray<Token> made;
    made.push_back(tokens[from]);
    unwrap(tokens, from + 1, end, made);
    if (made.size() == end - from)
        return false;
    made.push_back(tokens[end]);
    Token after = tokens[end];
    after.kind = TokenKind::End;
    made.push_back(after);
    outside = here();
    tokens = unit.text(made);
    go_to(0);
    return true;
}

/* >> taken as two: what the first is */
static TokenKind first_half(TokenKind kind)
{
    switch (kind) {
    case TokenKind::ShiftRight:
    case TokenKind::ShiftRightEqual:
    case TokenKind::GreaterEqual:
        return TokenKind::Greater;
    case TokenKind::ShiftLeft:
        return TokenKind::Less;
    case TokenKind::AndAnd:
        return TokenKind::And;
    case TokenKind::OrOr:
        return TokenKind::Or;
    default:
        return kind;
    }
}

/* the tokens of the fragment here, past it */
List<Token> Parser::matched_tokens(Fragment kind)
{
    Token first = current;
    uint32_t from = position;
    bool was_matching = matching, was_no_struct = no_struct;
    matching = true;
    no_struct = false;
    fragment(kind);
    matching = was_matching;
    no_struct = was_no_struct;
    if (failed)
        return {};
    bool is_group = false;
    switch (kind) {
    case Fragment::Literal:
        /* (one token is itself, for an `extern $abi`) */
        is_group = position > from + 1 && first.kind != TokenKind::OpenGroup;
        break;
    case Fragment::Block:
    case Fragment::Expression:
    case Fragment::Pattern:
    case Fragment::PatternAlternative:
    case Fragment::Path:
    case Fragment::Type:
    case Fragment::Item:
    case Fragment::Statement:
        /* (one already, handed on, is not wrapped again) */
        is_group =
            first.kind != TokenKind::OpenGroup || closing(from) + 1 != position;
        break;
    default:
        break;
    }
    OwnedArray<Token> taken;
    Token group;
    group.kind = TokenKind::OpenGroup;
    group.fragment = kind;
    group.at = first.at;
    unit.has_whole_items =
        unit.has_whole_items || (is_group && is_whole_item(group));
    if (is_group)
        taken.push_back(group);
    if (position > from)
        taken.push_back(first);
    for (uint32_t i = from + 1; i < position; i++)
        taken.push_back(tokens[i]);
    Token whole = tokens[position];
    if (position == from)
        whole = first;
    /* (one `>`, or both of a `>>=`) */
    for (; whole.at.at < current.at.at; whole.at.at++) {
        Token half = whole;
        half.kind = first_half(whole.kind);
        half.length = 1;
        taken.push_back(half);
    }
    for (Token &t : taken)
        if (t.is_comment)
            t = as_attribute(unit, t);
    group.kind = TokenKind::CloseGroup;
    if (is_group)
        taken.push_back(group);
    else if (!taken.empty() && taken[taken.size() - 1].kind != group.kind) {
        Token &end = taken[taken.size() - 1];
        const bool keeps = kind == Fragment::TokenTree && touches(end, current);
        end.spacing = Spacing::Alone;
        if (keeps)
            end.spacing = Spacing::Joint;
    }
    return unit.pool.list(taken);
}

namespace
{

/* one way the call's tokens so far go through a matcher */
struct MatchThread {
    uint32_t node = 0;
    const MatchEvent *last = nullptr;
};

} // namespace

static const MatchEvent *event_after(Unit &unit, const MatchEvent *before,
                                     MatchEvent::Kind kind)
{
    auto *made = unit.pool.make<MatchEvent>();
    made->kind = kind;
    made->before = before;
    return made;
}

/* the call's tokens up to `end` through the rule's matcher, every way at once
   as rustc does: at a fragment there may be only one, since it is parsed.
   false: they do not match, or `failed` */
bool Parser::match_rule(const MacroRule &rule, uint32_t end,
                        const MatchEvent *&last)
{
    using Kind = MatchEvent::Kind;
    const List<MacroNode> &nodes = rule.matcher;
    OwnedArray<MatchThread> now, next, at_fragment;
    now.push_back({});
    for (;;) {
        const bool at_end = position >= end;
        uint32_t complete = 0;
        next.clear();
        at_fragment.clear();
        while (!now.empty()) {
            MatchThread t = now[now.size() - 1];
            now.pop_back();
            if (t.node == nodes.count) {
                if (at_end) {
                    complete++;
                    last = t.last;
                }
                continue;
            }
            const MacroNode &n = nodes[t.node];
            switch (n.kind) {
            case MacroNode::Kind::Token:
                if (!at_end && same_token(unit, n.token, current))
                    next.push_back({.node = t.node + 1, .last = t.last});
                break;
            case MacroNode::Kind::Variable:
                /* (`_` and `const { }` since 2024) */
                if (n.is_older && n.fragment == Fragment::Expression &&
                    (at(TokenKind::Const) || at_word("_")))
                    break;
                if (!at_end && begins(n.fragment))
                    at_fragment.push_back(t);
                break;
            case MacroNode::Kind::Repeat: {
                const MatchEvent *entered =
                    event_after(unit, t.last, Kind::Enter);
                if (n.operation != TokenKind::Plus)
                    now.push_back(
                        {.node = n.other + 1,
                         .last = event_after(unit, entered, Kind::Leave)});
                now.push_back(
                    {.node = t.node + 1,
                     .last = event_after(unit, entered, Kind::Iteration)});
                break;
            }
            case MacroNode::Kind::Ignored:
            case MacroNode::Kind::RoundNumber:
            case MacroNode::Kind::RoundCount:
            case MacroNode::Kind::TimesCount:
            case MacroNode::Kind::Joined:
            case MacroNode::Kind::JoinedText:
                break; /* (no matcher has one) */
            case MacroNode::Kind::RepeatEnd: {
                const MacroNode &start = nodes[n.other];
                now.push_back({.node = t.node + 1,
                               .last = event_after(unit, t.last, Kind::Leave)});
                if (start.operation == TokenKind::Question)
                    break;
                MatchThread again{
                    .node = n.other + 1,
                    .last = event_after(unit, t.last, Kind::Iteration)};
                if (!start.has_separator)
                    now.push_back(again);
                else if (!at_end && same_token(unit, start.token, current))
                    next.push_back(again);
                break;
            }
            }
        }
        if (at_end && complete <= 1)
            return complete == 1;
        if (!at_end && next.empty() && at_fragment.empty())
            return false;
        /* (`$($(a)*)*`: twice as many ways for each token) */
        constexpr uint32_t most_threads = 10000;
        if (at_end || next.size() > most_threads || at_fragment.size() > 1 ||
            (!at_fragment.empty() && !next.empty())) {
            unit.error(current.at, nullptr,
                       "local ambiguity: more than one way to match this "
                       "macro call");
            stop();
            return false;
        }
        if (at_fragment.empty()) {
            advance();
            for (const MatchThread &t : next)
                now.push_back(t);
            continue;
        }
        const MatchThread &t = at_fragment[0];
        auto *made = unit.pool.make<MatchEvent>();
        made->before = t.last;
        made->tokens = matched_tokens(nodes[t.node].fragment);
        if (failed)
            return false;
        now.push_back({.node = t.node + 1, .last = made});
    }
}

/* ---- calls ---- */

/* a path, ! and a delimiter */
bool Parser::at_macro_call() const
{
    uint32_t n = 0;
    /* ($p! { ... }, of a $p:path) */
    if (at(TokenKind::OpenGroup) && current.fragment == Fragment::Path)
        return at_bang(closing(position) - position + 1);
    if (at(TokenKind::PathSeparator))
        n++;
    for (;;) {
        TokenKind kind = ahead(n).kind;
        if (kind != TokenKind::Identifier && kind != TokenKind::Crate &&
            kind != TokenKind::DollarCrate && kind != TokenKind::SelfValue &&
            kind != TokenKind::Super)
            return false;
        n++;
        if (ahead(n).kind != TokenKind::PathSeparator)
            break;
        n++;
    }
    return at_bang(n);
}

/* ! and a delimiter, n tokens on */
bool Parser::at_bang(uint32_t n) const
{
    return ahead(n).kind == TokenKind::Not && opens(ahead(n + 1).kind);
}

Stream Parser::here() const
{
    return {.tokens = tokens,
            .position = position,
            .current = current,
            .nested = nested,
            .beside = beside,
            .inside = inside};
}

/* what is read now is what a call became */
void Parser::nest()
{
    expansions++;
    unit.nestings.push_back(nested);
    nested = unit.nestings.size() - 1;
}

void Parser::note_call(const Path &name)
{
    if (!matching && !failed && !scope->in_core)
        unit.macro_calls.push_back(
            {.path = &name, .textual = textual, .inside = nested});
}

void Parser::go_back(const Stream &to)
{
    tokens = to.tokens;
    position = to.position;
    current = to.current;
    nested = to.nested;
    beside = to.beside;
    inside = to.inside;
    if (failed)
        stop();
}

/* at the delimiter of cfg_select! { a => { ... } _ => { ... } }: at the first
   token of what the first predicate that holds has.  outside: as expand()'s */
bool Parser::enter_selection(const Path &name, Stream &outside)
{
    Stream given;
    if (enter_unwrapped(given)) {
        if (!enter_selection(name, outside))
            return false;
        const Stream chosen = here();
        go_back(given);
        skip_tree();
        outside = here();
        tokens = chosen.tokens;
        go_to(0);
        return true;
    }
    const uint32_t end = closing(position);
    advance();
    uint32_t from = 0, to = 0;
    while (position < end && !failed) {
        bool holds = true;
        if (at_word("_"))
            advance();
        else
            holds = configuration();
        expect(TokenKind::FatArrow);
        const uint32_t start = position;
        if (at(TokenKind::LeftBrace)) {
            skip_tree();
            if (holds && !from) {
                from = start + 1;
                to = position - 1;
            }
            take(TokenKind::Comma);
            continue;
        }
        /* (where the expression ends: what is chosen is parsed by the caller) */
        const bool was_matching = std::exchange(matching, true);
        expression();
        matching = was_matching;
        if (holds && !from) {
            from = start;
            to = position;
        }
        const bool was_block =
            tokens[position - 1].kind == TokenKind::RightBrace;
        if (!take(TokenKind::Comma) && !was_block)
            break;
    }
    if (!from && !failed)
        unit.error(name.at, nullptr,
                   "none of the predicates in this `cfg_select` evaluated to "
                   "true");
    if (!from || failed) {
        stop();
        return false;
    }
    OwnedArray<Token> made;
    for (uint32_t i = from; i < to; i++)
        made.push_back(tokens[i]);
    Token after = tokens[end];
    after.kind = TokenKind::End;
    made.push_back(after);
    go_to(end);
    advance();
    outside = here();
    tokens = unit.text(made);
    go_to(0);
    nest();
    return true;
}

/* trace_macros!(true), log_syntax!(a b): what they print is not */
bool Parser::traces(const Path &name) const
{
    const Name called = compiler_macro(unit, name, textual);
    return unit.is_named(called, "trace_macros") ||
           unit.is_named(called, "log_syntax");
}

bool Parser::is_selection(const Path &name) const
{
    return unit.is_named(compiler_macro(unit, name, textual), "cfg_select");
}

bool Parser::is_inclusion(const Path &name) const
{
    return unit.is_named(compiler_macro(unit, name, textual), "include");
}

/* "file" of an include!, include_str! or include_bytes! at its delimiter, and
   what follows the call; false: it cannot be read, which is reported */
bool Parser::included_file(uint32_t &file, bool is_raw)
{
    const TokenKind end = tokens[closing(position)].kind;
    advance();
    const Location where = current.at;
    const Expression *name = expression();
    take(TokenKind::Comma);
    expect(end);
    if (failed)
        return false;
    /* (beside the file that the crate's own text of the call is in) */
    const char *of = unit.place_of(unit.outermost_call(where)).source->path;
    const char *said =
        static_cast<const char *>(static_cast<const void *>(name->text.items));
    size_t length = Unit::directory_length(of);
    if (Unit::is_absolute({said, name->text.count}))
        length = 0;
    const char *path = unit.pool.text(of, length, said, name->text.count, "");
    if (unit.load(path, file, is_raw)) {
        unit.sources[file].crate = scope->root();
        return true;
    }
    unit.error(where, nullptr, "couldn't read `%s`: %s", path, strerror(errno));
    stop();
    return false;
}

/* at the delimiter of include!("file"): at the file's first token */
bool Parser::enter_file(const Path &name, bool are_items, Stream &outside)
{
    if (expansions >= scope->root()->recursion_limit) {
        unit.error(name.at, nullptr,
                   "recursion limit reached while expanding `include!`");
        stop();
        return false;
    }
    uint32_t file = 0;
    if (!included_file(file, false))
        return false;
    outside = here();
    beside = inside = directory_of(unit, unit.sources[file].path);
    tokens = tokens_of(
        unit, file,
        {.edition = scope->edition, .may_have_frontmatter = are_items});
    go_to(0);
    nest();
    return true;
}

/* a call of a macro that a rule or a predicate says what becomes of */
bool Parser::enter_call(const Path &name, Stream &outside)
{
    note_call(name);
    const MacroRules *m = find_macro(unit, name, textual);
    if (!m && is_selection(name))
        return enter_selection(name, outside);
    if (!m && is_inclusion(name))
        return enter_file(name, false, outside);
    if (!m)
        m = called_macro(name);
    if (m && !matching && !failed)
        unit.require_stable(*scope, name.at, *m);
    return m && expand(*m, name, outside);
}

static const MacroRules *before_2021(Unit &unit, const char *macro)
{
    const Name name = unit.intern(macro);
    const Definitions *d = nullptr;
    if (unit.standard)
        d = unit.definitions(unit.standard, name);
    if (!d || !d->macro)
        d = unit.definitions(unit.core, name);
    return d->macro;
}

/* at the delimiter of a call of m: at the first token it becomes.  outside:
   what follows the call.  false: it cannot be expanded, which is reported */
bool Parser::expand(const MacroRules &called, const Path &name, Stream &outside)
{
    /* (edition-guide: panic macro consistency) */
    const MacroRules *used = &called;
    const bool is_cores = called.scope == unit.core;
    const bool is_of_library =
        is_cores || (unit.standard && called.scope == unit.standard);
    if (scope->edition < 2021 && is_of_library &&
        unit.is_named(called.name, "panic")) {
        const Name library = name.segments[0].name;
        const char *before = "__panic_2015";
        if (is_cores && name.segments.count > 1 &&
            unit.is_named(library, "core"))
            before = "__core_panic_2015";
        if (is_cores && name.segments.count == 1 &&
            scope->root()->has_no_standard)
            before = "__core_panic_2015";
        used = before_2021(unit, before);
    }
    /* (`unreachable!("{}")`, `unreachable!(a)`) */
    if (scope->edition < 2021 && is_cores &&
        unit.is_named(called.name, "unreachable"))
        used = before_2021(unit, "__unreachable_2015");
    const uint32_t end = closing(position);
    const List<Token> given{.items = tokens.items + position,
                            .count = end - position};
    OwnedArray<Token> made;
    if (!expand_rules(*used, MacroRule::Use::Call, end, name.at, made))
        return false;
    go_to(end);
    advance();
    outside = here();
    tokens = unit.text(made);
    if (constants_read)
        calls_read.push_back({.given = given, .made = tokens});
    go_to(0);
    nest();
    return true;
}

MatchPool::MatchPool(Unit &of) : unit(of), is_outermost(!of.is_matching)
{
    if (!is_outermost)
        return;
    unit.is_matching = true;
    unit.outside = std::exchange(unit.pool, Pool());
}

void MatchPool::end()
{
    if (!is_outermost)
        return;
    is_outermost = false;
    unit.is_matching = false;
    matched = std::exchange(unit.pool, std::move(unit.outside));
}

MatchPool::~MatchPool()
{
    end();
}

/* expand_rules() of a procedural macro */
bool Parser::run_program(const MacroRules &m, uint32_t end, Location call,
                         OwnedArray<Token> &made)
{
    const uint32_t first = position + 1;
    if (m.is_quote)
        return quote(unit, m,
                     {.items = tokens.items + first, .count = end - first},
                     call, made);
    uint32_t length = 0;
    const Token &last = tokens[end];
    if (m.use == MacroUse::Call && last.at.expansion == call.expansion &&
        last.at.at > call.at)
        length = last.at.at + last.length - call.at;
    if (m.use != MacroUse::Attribute)
        return call_macro(unit, *scope, m, {},
                          {.items = tokens.items + first, .count = end - first},
                          call, length, made);
    const uint32_t behind = closing(first);
    return call_macro(
        unit, *scope, m,
        {.items = tokens.items + first + 1, .count = behind - first - 1},
        {.items = tokens.items + behind + 1, .count = end - behind - 1}, call,
        length, made);
}

/* the first rule of that use that what is behind the delimiter here, up to the
   one at end, matches: what it writes, with an End */
bool Parser::expand_rules(const MacroRules &m, MacroRule::Use use, uint32_t end,
                          Location call, OwnedArray<Token> &made)
{
    if (expansions >= scope->root()->recursion_limit) {
        unit.error(call, nullptr,
                   "recursion limit reached while expanding `%.*s!`",
                   unit.length_of(m.name), unit.text_of(m.name));
        stop();
        return false;
    }
    const uint32_t open = position;
    if (m.program || m.is_quote) {
        const Stream given = here();
        Stream outside;
        uint32_t last = end;
        if (enter_unwrapped(outside))
            last = tokens.count - 2;
        const bool has_run = run_program(m, last, call, made);
        go_back(given);
        if (!has_run) {
            stop();
            return false;
        }
        Token after = tokens[end];
        after.kind = TokenKind::End;
        made.push_back(after);
        return true;
    }
    uint32_t farthest = 0;
    for (const MacroRule &rule : m.rules) {
        if (rule.use != use)
            continue;
        go_to(open);
        advance();
        const MatchEvent *last = nullptr;
        MatchPool pool(unit);
        bool matches = match_rule(rule, end, last);
        pool.end();
        if (failed)
            return false;
        if (!matches) {
            farthest = std::max(farthest, position);
            continue;
        }
        if (unit.has_levels && !m.scope->in_core)
            unit.used_rules.push_back(&rule);
        if (!transcribe(unit, m, rule, last, call, made)) {
            stop();
            return false;
        }
        if (unit.has_whole_items) {
            OwnedArray<Token> written = std::exchange(made, {});
            unwrap({.items = written.data(), .count = written.size()}, 0,
                   written.size(), made);
        }
        Token after = tokens[end];
        after.kind = TokenKind::End;
        made.push_back(after);
        return true;
    }
    if (farthest >= end || !farthest) {
        unit.error(tokens[end].at, nullptr,
                   "unexpected end of macro invocation: no rule of `%.*s!` "
                   "ends here",
                   unit.length_of(m.name), unit.text_of(m.name));
    } else {
        std::string_view found = unit.text_at(tokens[farthest]);
        if (tokens[farthest].kind == TokenKind::OpenGroup)
            found = "a macro's fragment";
        unit.error(tokens[farthest].at, nullptr,
                   "no rules of `%.*s!` expected the token `%.*s`",
                   unit.length_of(m.name), unit.text_of(m.name),
                   static_cast<int>(found.size()), found.data());
    }
    stop();
    return false;
}

/* what a call became is read: on with what follows the call */
void Parser::leave(const Stream &outside)
{
    if (!failed && !at(TokenKind::End)) {
        std::string_view found = unit.text_at(current);
        unit.error(current.at, nullptr,
                   "macro expansion ignores `%.*s` and any tokens following",
                   static_cast<int>(found.size()), found.data());
        failed = !recovers();
    }
    expansions--;
    go_back(outside);
}

/* the macro of a call where only the crate's own can be, after its ! */
const MacroRules *Parser::called_macro(const Path &name)
{
    const MacroRules *m = find_macro(unit, name, textual);
    if (!m && !failed) {
        unknown_macro(name);
        stop();
    }
    return m;
}

/* whether what is here has attributes, and they leave it out */
bool Parser::is_left_out_here()
{
    if (!at(TokenKind::Hash))
        return false;
    const Stream before = here();
    const bool was_matching = std::exchange(matching, true);
    const Attributes given = attributes(Around::Expression);
    matching = was_matching;
    go_back(before);
    return given.is_left_out;
}

/* a call that ends a block, whose value that is; nullptr: it becomes what a
   #[cfg] leaves out, and there is none */
Expression *Parser::last_call(Path *name)
{
    advance();
    Stream outside;
    if (!enter_call(*name, outside))
        return make(Expression::Kind::Tuple, name->at);
    Expression *made = nullptr;
    if (is_left_out_here()) {
        go_to(tokens.count - 1);
        leave(outside);
        return nullptr;
    }
    const Stream before = here();
    Path *inner = nullptr;
    if (at_macro_call())
        inner = path(true);
    if (inner && tokens[closing(position + 1) + 1].kind == TokenKind::End &&
        find_macro(unit, *inner, textual)) {
        made = last_call(inner);
        leave(outside);
        return made;
    }
    go_back(before);
    return called_expression(*name, outside);
}

Expression *Parser::macro_expression(Path *name)
{
    advance();
    Expression *made = make(Expression::Kind::Tuple, name->at);
    if (matching) {
        skip_tree();
        return made;
    }
    if (!find_macro(unit, *name, textual) && !is_selection(*name) &&
        !is_inclusion(*name)) {
        const uint32_t errors = unit.errors;
        const Stream open = here();
        made = built_in_macro(name);
        if (resume(open))
            advance();
        if (unit.errors != errors && recovers())
            made = wrong_expression(name->at);
        return made;
    }
    Stream outside;
    if (!enter_call(*name, outside))
        return made;
    return called_expression(*name, outside);
}

/* what the call of `name` that was entered became */
Expression *Parser::called_expression(const Path &name, Stream &outside)
{
    Expression *made = expression();
    /* (`m!()` of a macro that writes `e;`) */
    take(TokenKind::Semicolon);
    if (failed && recovers()) {
        failed = false;
        made = wrong_expression(name.at);
        go_to(tokens.count - 1);
    }
    /* (what else is in a file is said to be of no use) */
    if (!failed && !at(TokenKind::End) && is_inclusion(name) &&
        !find_macro(unit, name, textual)) {
        unit.lint(Lint::IncompleteInclude, name.at,
                  "include macro expected single expression in source");
        for (FoundLint &found : unit.found_lints)
            if (found.lint == Lint::IncompleteInclude && !found.shown.at)
                found.shown = current.at;
        go_to(tokens.count - 1);
    }
    leave(outside);
    made->is_parenthesized = true;
    return made;
}

/* core's own: pattern_type!(T is 1..), pattern_type!(T is !null): a T here, and
   the struct around it has only those values */
TypeSyntax *Parser::pattern_type()
{
    const TokenKind end = tokens[closing(position)].kind;
    advance();
    TypeSyntax *made = type();
    if (!at_word("is"))
        fail("is");
    advance();
    if (take(TokenKind::Not)) {
        identifier(); /* null */
        has_nonzero = true;
    } else {
        field_values = pattern();
    }
    expect(end);
    return made;
}

TypeSyntax *Parser::macro_type(Path *name)
{
    advance();
    auto *made = unit.pool.make<TypeSyntax>();
    made->at = name->at;
    if (matching) {
        skip_tree();
        return made;
    }
    if (unit.is_named(name->last().name, "pattern_type")) {
        const MacroRules *own = find_macro(unit, *name, textual);
        if (!own || own->scope->in_core)
            return pattern_type();
    }
    Stream outside;
    if (!enter_call(*name, outside))
        return made;
    made = type();
    leave(outside);
    return made;
}

Pattern *Parser::macro_pattern(Path *name)
{
    advance();
    auto *made = unit.pool.make<Pattern>();
    made->at = name->at;
    if (matching) {
        skip_tree();
        return made;
    }
    if (unit.is_named(name->last().name, "deref") &&
        !find_macro(unit, *name, textual)) {
        const TokenKind close = tokens[closing(position)].kind;
        advance();
        made->kind = Pattern::Kind::Dereferenced;
        made->element = pattern();
        expect(close);
        return made;
    }
    if (!find_macro(unit, *name, textual) && !is_selection(*name) &&
        !is_inclusion(*name)) {
        made->kind = Pattern::Kind::Literal;
        made->first = built_in_macro(name);
        return made;
    }
    Stream outside;
    if (!enter_call(*name, outside))
        return made;
    made = pattern();
    leave(outside);
    return made;
}

/* a call that is a statement: the statements it becomes, in this block.
   false: it is an expression, or begins one */
bool Parser::macro_statement(OwnedArray<Statement> &out, Expression *&tail)
{
    if (!at_macro_call())
        return false;
    const Stream before = here();
    Statement s;
    s.at = current.at;
    Path *name = path(true);
    advance();
    const bool braces = at(TokenKind::LeftBrace);
    const TokenKind after = tokens[closing(position) + 1].kind;
    /* (m!() that ends a block is an expression; one that ends what a call
       became is a statement, as that call was) */
    const bool is_statement =
        after == TokenKind::Semicolon || after == TokenKind::End ||
        (braces && after != TokenKind::Dot && after != TokenKind::Question);
    if (matching && braces && is_statement) {
        skip_tree();
        return true;
    }
    const bool becomes_tokens =
        find_macro(unit, *name, textual) || is_selection(*name);
    if (!matching && after == TokenKind::RightBrace && !is_statement &&
        find_macro(unit, *name, textual)) {
        go_back(before);
        tail = last_call(path(true));
        return true;
    }
    if (matching || !is_statement || (!becomes_tokens && !braces)) {
        go_back(before);
        return false;
    }
    if (becomes_tokens) {
        Stream outside;
        if (!enter_call(*name, outside))
            return true;
        while (!at(TokenKind::End))
            statement(out, s.value);
        leave(outside);
        if (!s.value) {
            if (!take(TokenKind::Semicolon))
                last_is_tail(out, tail);
            return true;
        }
    } else {
        s.value = built_in_macro(name);
    }
    if (at(TokenKind::RightBrace) || at(TokenKind::End)) {
        tail = s.value;
        return true;
    }
    s.has_semicolon = take(TokenKind::Semicolon);
    out.push_back(s);
    return true;
}

/* a call among items or an impl's: at the first token it becomes.  false: it
   cannot be expanded, which is reported */
bool Parser::enter_item_macro(ItemMacro &call)
{
    Path *name = path(true);
    advance();
    call.needs_semicolon = !at(TokenKind::LeftBrace);
    const Stream open = here();
    if (unit.is_named(compiler_macro(unit, *name, textual), "compile_error")) {
        built_in_macro(name);
        return false;
    }
    if (unit.is_named(compiler_macro(unit, *name, textual), "global_asm")) {
        global_assembly(name);
        if (call.needs_semicolon && !failed)
            expect(TokenKind::Semicolon);
        return false;
    }
    if (traces(*name)) {
        skip_tree();
        if (call.needs_semicolon)
            expect(TokenKind::Semicolon);
        return false;
    }
    bool is_in = false;
    if (!find_macro(unit, *name, textual) && is_inclusion(*name))
        is_in = enter_file(*name, true, call.outside);
    else
        is_in = enter_call(*name, call.outside);
    if (!is_in && resume_behind(open))
        take(TokenKind::Semicolon);
    return is_in;
}

void Parser::leave_item_macro(const ItemMacro &call)
{
    if (recovers())
        failed = false;
    leave(call.outside);
    if (call.needs_semicolon)
        expect(TokenKind::Semicolon);
}

} // namespace rust

} // extern "C++"
