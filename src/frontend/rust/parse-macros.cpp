/*
 * parse-macros.cpp: macro_rules! definitions, a call's tokens matched against
 * them, and what a call becomes parsed where it stands
 * (reference.macros-by-example, .macros.invocation).
 */
#include <algorithm>

#include "parser.h"

namespace rust
{

/* ---- token trees ---- */

/* the delimiter that closes the one at `open` (tokenize: there is one) */
uint32_t Parser::closing(uint32_t open) const
{
    uint32_t nested = 0;
    for (uint32_t i = open; i < tokens.count; i++) {
        if (opens(tokens[i].kind))
            nested++;
        else if (closes(tokens[i].kind) && --nested == 0)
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
    out.nodes.append(repeat);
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
    out.nodes.append(end_node);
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
        out.nodes.append(made);
        return true;
    }
    if (made.variable != count) {
        unit.error(dollar, nullptr, "duplicate matcher binding");
        stop();
        return true;
    }
    out.variables.append(name);
    advance();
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
    advance();
    out.nodes.append(made);
    return true;
}

/* the tokens up to `end` as nodes */
void Parser::macro_nodes(MacroNodes &out, uint32_t end)
{
    while (position < end && !failed) {
        MacroNode token;
        token.token = current;
        token.at = current.at;
        if (!take(TokenKind::Dollar)) {
            advance();
            out.nodes.append(token);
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
            out.nodes.append(token);
            continue;
        }
        if (at(TokenKind::Dollar) || at(TokenKind::LeftBrace)) {
            unsupported("a macro metavariable expression");
            return;
        }
        Name name = word_of(unit, current);
        if (name && position < end && macro_variable(out, token.at, name))
            continue;
        if (out.is_matcher) {
            fail("a macro variable");
            return;
        }
        out.nodes.append(token);
    }
}

/* (matcher) => { what it becomes } */
MacroRule Parser::macro_rule()
{
    MacroRule rule;
    MacroNodes nodes;
    for (List<MacroNode> *of : {&rule.matcher, &rule.body}) {
        if (!opens(current.kind) || at(TokenKind::OpenGroup)) {
            fail("(");
            return rule;
        }
        nodes.is_matcher = of == &rule.matcher;
        nodes.nodes.resize(0);
        uint32_t end = closing(position);
        advance();
        macro_nodes(nodes, end);
        if (failed)
            return rule;
        advance();
        *of = unit.pool.list(nodes.nodes);
        if (nodes.is_matcher)
            expect(TokenKind::FatArrow);
    }
    rule.variables = nodes.variables.size();
    return rule;
}

void Parser::macro_definition(const Attributes &given)
{
    advance(); /* macro_rules */
    advance(); /* ! */
    auto *m = unit.pool.make<MacroRules>();
    m->at = current.at;
    m->scope = scope;
    m->before = textual;
    m->name = identifier();
    m->is_exported = given.is_exported;
    if (!opens(current.kind)) {
        fail("{");
        return;
    }
    bool braces = at(TokenKind::LeftBrace);
    uint32_t end = closing(position);
    advance();
    OwnedArray<MacroRule> rules;
    while (position < end && !failed) {
        rules.append(macro_rule());
        if (position < end)
            expect(TokenKind::Semicolon);
    }
    if (failed)
        return;
    advance();
    if (!braces)
        expect(TokenKind::Semicolon);
    m->rules = unit.pool.list(rules);
    textual = m;
    if (!given.is_exported)
        return;
    Definitions *d = unit.define(scope->root(), m->name);
    if (d->macro)
        unit.error(m->at, "E0428", "the name `%.*s` is defined multiple times",
                   unit.length_of(m->name), unit.text_of(m->name));
    d->macro = m;
}

/* ---- matching ---- */

/* ... with a fragment that another macro matched, which is one token
   (reference.macros-by-example.transcription.fragment) */
bool Parser::group_begins(Fragment wanted) const
{
    const Fragment given = current.fragment;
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
        return given != Fragment::Block;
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
            return is_literal || (is_type && !at_word("_"));
        }
    case Fragment::Identifier:
        return is_word && !at_word("_");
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
               at(TokenKind::Extern) || at(TokenKind::Dyn);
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
    case Fragment::Expression:
        expression();
        break;
    case Fragment::Item:
        attributes();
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
        if (at_item()) {
            skip_item();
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
        type();
        break;
    case Fragment::Visibility:
        visibility();
        break;
    default:
        skip_tree();
        break;
    }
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
    case Fragment::Block:
    case Fragment::Expression:
    case Fragment::Literal:
    case Fragment::Pattern:
    case Fragment::PatternAlternative:
    case Fragment::Path:
    case Fragment::Type:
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
    if (is_group)
        taken.append(group);
    if (position > from)
        taken.append(first);
    for (uint32_t i = from + 1; i < position; i++)
        taken.append(tokens[i]);
    if (current.at.at != tokens[position].at.at) {
        Token half = tokens[position];
        if (position == from)
            half = first;
        half.kind = first_half(half.kind);
        half.length = current.at.at - half.at.at;
        taken.append(half);
    }
    group.kind = TokenKind::CloseGroup;
    if (is_group)
        taken.append(group);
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
    now.append({});
    for (;;) {
        const bool at_end = position >= end;
        uint32_t complete = 0;
        next.resize(0);
        at_fragment.resize(0);
        while (!now.empty()) {
            MatchThread t = now[now.size() - 1];
            now.resize(now.size() - 1);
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
                    next.append({.node = t.node + 1, .last = t.last});
                break;
            case MacroNode::Kind::Variable:
                if (!at_end && begins(n.fragment))
                    at_fragment.append(t);
                break;
            case MacroNode::Kind::Repeat: {
                const MatchEvent *entered =
                    event_after(unit, t.last, Kind::Enter);
                if (n.operation != TokenKind::Plus)
                    now.append(
                        {.node = n.other + 1,
                         .last = event_after(unit, entered, Kind::Leave)});
                now.append(
                    {.node = t.node + 1,
                     .last = event_after(unit, entered, Kind::Iteration)});
                break;
            }
            case MacroNode::Kind::RepeatEnd: {
                const MacroNode &start = nodes[n.other];
                now.append({.node = t.node + 1,
                            .last = event_after(unit, t.last, Kind::Leave)});
                if (start.operation == TokenKind::Question)
                    break;
                MatchThread again{
                    .node = n.other + 1,
                    .last = event_after(unit, t.last, Kind::Iteration)};
                if (!start.has_separator)
                    now.append(again);
                else if (!at_end && same_token(unit, start.token, current))
                    next.append(again);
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
                now.append(t);
            continue;
        }
        const MatchThread &t = at_fragment[0];
        auto *made = unit.pool.make<MatchEvent>();
        made->before = t.last;
        made->tokens = matched_tokens(nodes[t.node].fragment);
        if (failed)
            return false;
        now.append({.node = t.node + 1, .last = made});
    }
}

/* ---- calls ---- */

/* a path, ! and a delimiter */
bool Parser::at_macro_call() const
{
    uint32_t n = 0;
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

Parser::Stream Parser::here() const
{
    return {.tokens = tokens, .position = position, .current = current};
}

void Parser::go_back(const Stream &to)
{
    tokens = to.tokens;
    position = to.position;
    current = to.current;
    if (failed)
        stop();
}

/* at the delimiter of a call of m: at the first token it becomes.  outside:
   what follows the call.  false: it cannot be expanded, which is reported */
bool Parser::expand(const MacroRules &called, const Path &name, Stream &outside)
{
    /* (edition-guide: panic macro consistency) */
    const MacroRules *used = &called;
    if (scope->edition < 2021 && called.scope == unit.core &&
        unit.is_named(called.name, "panic"))
        used = unit.definitions(unit.core, unit.intern("__panic_2015"))->macro;
    const MacroRules &m = *used;
    if (expansions >= scope->root()->recursion_limit) {
        unit.error(name.at, nullptr,
                   "recursion limit reached while expanding `%.*s!`",
                   unit.length_of(m.name), unit.text_of(m.name));
        stop();
        return false;
    }
    const uint32_t open = position, end = closing(position);
    uint32_t farthest = 0;
    for (const MacroRule &rule : m.rules) {
        go_to(open);
        advance();
        const MatchEvent *last = nullptr;
        bool matches = match_rule(rule, end, last);
        if (failed)
            return false;
        if (!matches) {
            farthest = std::max(farthest, position);
            continue;
        }
        OwnedArray<Token> made;
        if (!transcribe(unit, m, rule, last, name.at, made)) {
            stop();
            return false;
        }
        Token after = tokens[end];
        after.kind = TokenKind::End;
        made.append(after);
        go_to(end);
        advance();
        outside = here();
        tokens = unit.pool.list(made);
        go_to(0);
        expansions++;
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
        failed = true;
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

Expression *Parser::macro_expression(Path *name)
{
    advance();
    Expression *made = make(Expression::Kind::Tuple, name->at);
    if (matching) {
        skip_tree();
        return made;
    }
    const MacroRules *m = find_macro(unit, *name, textual);
    if (!m)
        return built_in_macro(name);
    Stream outside;
    if (!expand(*m, *name, outside))
        return made;
    made = expression();
    /* (`m!()` of a macro that writes `e;`) */
    take(TokenKind::Semicolon);
    leave(outside);
    made->is_parenthesized = true;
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
    const MacroRules *m = called_macro(*name);
    Stream outside;
    if (!m || !expand(*m, *name, outside))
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
    const MacroRules *m = called_macro(*name);
    Stream outside;
    if (!m || !expand(*m, *name, outside))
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
    const MacroRules *m = find_macro(unit, *name, textual);
    if (matching || !is_statement || (!m && !braces)) {
        go_back(before);
        return false;
    }
    if (m) {
        Stream outside;
        if (!expand(*m, *name, outside))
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
    out.append(s);
    return true;
}

/* a call among items or an impl's: at the first token it becomes.  false: it
   cannot be expanded, which is reported */
bool Parser::enter_item_macro(ItemMacro &call)
{
    Path *name = path(true);
    advance();
    call.needs_semicolon = !at(TokenKind::LeftBrace);
    if (unit.is_named(name->last().name, "compile_error")) {
        built_in_macro(name);
        return false;
    }
    const MacroRules *m = called_macro(*name);
    return m && expand(*m, *name, call.outside);
}

void Parser::leave_item_macro(const ItemMacro &call)
{
    leave(call.outside);
    if (call.needs_semicolon)
        expect(TokenKind::Semicolon);
}

} // namespace rust
