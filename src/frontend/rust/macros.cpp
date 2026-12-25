/*
 * macros.cpp: what a macro's call becomes once a rule matched it, and which
 * macro a path names (reference.macros-by-example).
 */
#include "macros.h"

#include <string.h>

#include <array>

namespace rust
{

struct FragmentRow {
    const char *name;
    Fragment fragment;
};
static constexpr auto fragment_rows = std::to_array<FragmentRow>({
    {.name = "block", .fragment = Fragment::Block},
    {.name = "expr", .fragment = Fragment::Expression},
    {.name = "expr_2021", .fragment = Fragment::Expression},
    {.name = "ident", .fragment = Fragment::Identifier},
    {.name = "item", .fragment = Fragment::Item},
    {.name = "lifetime", .fragment = Fragment::Lifetime},
    {.name = "literal", .fragment = Fragment::Literal},
    {.name = "meta", .fragment = Fragment::Meta},
    {.name = "pat", .fragment = Fragment::Pattern},
    {.name = "pat_param", .fragment = Fragment::PatternAlternative},
    {.name = "path", .fragment = Fragment::Path},
    {.name = "stmt", .fragment = Fragment::Statement},
    {.name = "tt", .fragment = Fragment::TokenTree},
    {.name = "ty", .fragment = Fragment::Type},
    {.name = "vis", .fragment = Fragment::Visibility},
});

bool fragment_named(const Unit &unit, Name name, Fragment &found)
{
    for (const FragmentRow &row : fragment_rows)
        if (unit.is_named(name, row.name)) {
            found = row.fragment;
            return true;
        }
    return false;
}

bool opens(TokenKind kind)
{
    return kind == TokenKind::LeftParenthesis ||
           kind == TokenKind::LeftBracket || kind == TokenKind::LeftBrace ||
           kind == TokenKind::OpenGroup;
}

bool closes(TokenKind kind)
{
    return kind == TokenKind::RightParenthesis ||
           kind == TokenKind::RightBracket || kind == TokenKind::RightBrace ||
           kind == TokenKind::CloseGroup;
}

Name word_of(Unit &unit, const Token &token)
{
    if (token.kind == TokenKind::Identifier)
        return token.name;
    if (token.kind >= TokenKind::As)
        return unit.intern(token_spelling(token.kind));
    return {};
}

bool same_token(const Unit &unit, const Token &a, const Token &b)
{
    if (a.kind != b.kind || a.name != b.name)
        return false;
    switch (a.kind) {
    case TokenKind::Integer:
    case TokenKind::Float:
    case TokenKind::String:
    case TokenKind::ByteString:
    case TokenKind::CString:
    case TokenKind::Character:
    case TokenKind::Byte:
        return unit.text_at(a) == unit.text_at(b);
    case TokenKind::OpenGroup:
    case TokenKind::CloseGroup:
        return false;
    default:
        return true;
    }
}

static bool is_operator(TokenKind kind)
{
    return kind >= TokenKind::Comma && kind < TokenKind::As;
}

/* whether rustc writes a blank between two tokens that were written apart
   (or in two places) */
static bool has_space_between(const Token &a, const Token &b)
{
    const bool is_word = a.kind == TokenKind::Identifier;
    switch (b.kind) {
    case TokenKind::RightParenthesis:
    case TokenKind::RightBracket:
        return false;
    case TokenKind::Comma:
    case TokenKind::Semicolon:
    case TokenKind::Dot:
        return is_operator(a.kind);
    case TokenKind::Not:
        return !is_word;
    case TokenKind::LeftParenthesis:
        if (is_word || a.kind == TokenKind::Fn || a.kind == TokenKind::Pub ||
            a.kind == TokenKind::SelfType)
            return false;
        break;
    case TokenKind::LeftBracket:
        if (a.kind == TokenKind::Hash)
            return false;
        break;
    case TokenKind::RightBrace:
        return a.kind != TokenKind::LeftBrace;
    default:
        break;
    }
    if (a.kind == TokenKind::Dot)
        return is_operator(b.kind);
    return a.kind != TokenKind::LeftParenthesis &&
           a.kind != TokenKind::LeftBracket;
}

void append_text(const Unit &unit, const Token *tokens, uint32_t count,
                 OwnedArray<uint8_t> &out)
{
    const Token *before = nullptr;
    for (uint32_t i = 0; i < count; i++) {
        const Token &t = tokens[i];
        if (t.kind == TokenKind::OpenGroup || t.kind == TokenKind::CloseGroup)
            continue;
        bool is_joined = !before || (before->at.expansion == t.at.expansion &&
                                     before->at.at + before->length == t.at.at);
        /* (a fragment's last token is no operator of its own) */
        bool ends_fragment =
            i && tokens[i - 1].kind == TokenKind::CloseGroup &&
            (t.kind == TokenKind::Comma || t.kind == TokenKind::Semicolon);
        if (!is_joined && !ends_fragment && has_space_between(*before, t))
            out.append(' ');
        for (char c : unit.text_at(t))
            out.append(static_cast<uint8_t>(c));
        before = &t;
    }
}

/* ---- transcription ---- */

namespace
{

/* what a variable stands for: tokens, or in a repetition one more each time */
struct Match {
    List<Token> tokens;
    List<Match> each;
    bool repeats = false;
};

class Transcriber
{
  public:
    Transcriber(Unit &crate_unit, const MacroRules &called,
                const MacroRule &matched, Location call_at,
                OwnedArray<Token> &tokens)
        : unit(crate_unit), macro(called), rule(matched), call(call_at),
          out(tokens)
    {
    }
    bool run(const MatchEvent *last);

  private:
    void gather(uint32_t from, uint32_t to, List<Match> values);
    void write(uint32_t from, uint32_t to, List<Match> values);
    void repeat(const MacroNode &start, uint32_t from, List<Match> values);
    void append(const Token &t);
    void number(const MacroNode &n, uint32_t value);
    void join(const MacroNode &n, List<Match> values);
    uint32_t context(uint32_t outside);
    Location written(Location at);
    List<Match> no_values();

    Unit &unit;
    const MacroRules &macro;
    const MacroRule &rule;
    const Location call;
    OwnedArray<Token> &out;
    /* the match's events in their order, and the next */
    OwnedArray<const MatchEvent *> events;
    uint32_t next = 0;
    /* of the innermost repetition */
    uint32_t round = 0, rounds = 0;
    /* this call's expansions: by the one that wrote the macro's token */
    OwnedArray<uint32_t> contexts;
    bool failed = false;
};

List<Match> Transcriber::no_values()
{
    List<Match> made;
    made.count = rule.variables;
    made.items =
        static_cast<Match *>(unit.pool.take(sizeof(Match) * (made.count + 1)));
    for (Match &m : made)
        m = {};
    return made;
}

/* the matcher's nodes from..to went through the next events */
void Transcriber::gather(uint32_t from, uint32_t to, List<Match> values)
{
    for (uint32_t i = from; i < to; i++) {
        const MacroNode &n = rule.matcher[i];
        if (n.kind == MacroNode::Kind::Variable)
            values[n.variable].tokens = events[next++]->tokens;
        if (n.kind != MacroNode::Kind::Repeat)
            continue;
        next++; /* Enter */
        OwnedArray<List<Match>> gone_through;
        while (events[next]->kind == MatchEvent::Kind::Iteration) {
            next++;
            gone_through.append(no_values());
            gather(i + 1, n.other, gone_through[gone_through.size() - 1]);
        }
        next++; /* Leave */
        for (uint32_t v = n.variable; v < n.variable + n.variables; v++) {
            OwnedArray<Match> each;
            for (const List<Match> &one : gone_through)
                each.append(one[v]);
            values[v].each = unit.pool.list(each);
            values[v].repeats = true;
        }
        i = n.other;
    }
}

uint32_t Transcriber::context(uint32_t outside)
{
    for (uint32_t made : contexts)
        if (unit.expansions[made].outside == outside)
            return made;
    if (unit.expansions.empty())
        unit.expansions.append({});
    uint32_t made = unit.expansions.size();
    unit.expansions.append({.macro = &macro, .outside = outside, .call = call});
    contexts.append(made);
    return made;
}

/* a place in the macro, as this call's */
Location Transcriber::written(Location at)
{
    at.expansion = context(at.expansion);
    return at;
}

void Transcriber::append(const Token &t)
{
    /* (one macro can double what it is given at each of its 128 levels) */
    constexpr uint32_t most_tokens = 1U << 22;
    if (failed)
        return;
    if (++unit.tokens_expanded > most_tokens) {
        unit.unsupported(call, "a crate whose macros write this much");
        failed = true;
        return;
    }
    out.append(t);
}

static bool names_variable(const MacroNode &n)
{
    return n.kind == MacroNode::Kind::Variable ||
           n.kind == MacroNode::Kind::Ignored;
}

void Transcriber::repeat(const MacroNode &start, uint32_t from,
                         List<Match> values)
{
    const MacroNode *first = nullptr;
    uint32_t times = 0;
    for (uint32_t i = from + 1; i < start.other && !failed; i++) {
        const MacroNode &n = rule.body[i];
        if (!names_variable(n) || !values[n.variable].repeats)
            continue;
        uint32_t count = values[n.variable].each.count;
        if (first && count != times) {
            unit.error(written(n.at), nullptr,
                       "meta-variable `%.*s` repeats %u times, but `%.*s` "
                       "repeats %u times",
                       unit.length_of(first->token.name),
                       unit.text_of(first->token.name), times,
                       unit.length_of(n.token.name), unit.text_of(n.token.name),
                       count);
            failed = true;
        }
        first = &n;
        times = count;
    }
    if (!first && !failed) {
        unit.error(written(start.at), nullptr,
                   "attempted to repeat an expression containing no syntax "
                   "variables matched as repeating at this depth");
        failed = true;
    }
    const uint32_t outer_round = round, outer_rounds = rounds;
    rounds = times;
    for (round = 0; round < times && !failed; round++) {
        if (round && start.has_separator) {
            Token separator = start.token;
            separator.at = written(separator.at);
            append(separator);
        }
        List<Match> inside = unit.pool.list(values.items, values.count);
        for (uint32_t i = from + 1; i < start.other; i++) {
            const MacroNode &n = rule.body[i];
            if (names_variable(n) && values[n.variable].repeats)
                inside[n.variable] = values[n.variable].each[round];
        }
        write(from + 1, start.other, inside);
    }
    round = outer_round;
    rounds = outer_rounds;
}

/* a usize */
void Transcriber::number(const MacroNode &n, uint32_t value)
{
    Token t = n.token;
    t.kind = TokenKind::Integer;
    t.name = {};
    t.value = value;
    t.at = written(n.at);
    append(t);
}

/* ${concat(a, $b)} */
void Transcriber::join(const MacroNode &n, List<Match> values)
{
    OwnedArray<char> joined;
    for (const MacroNode &part : n.parts) {
        List<Token> tokens = unit.pool.list(&part.token, 1);
        if (part.kind == MacroNode::Kind::Variable)
            tokens = values[part.variable].tokens;
        for (const Token &t : tokens)
            if (t.name)
                for (int i = 0; i < unit.length_of(t.name); i++)
                    joined.append(unit.text_of(t.name)[i]);
    }
    Token t = n.token;
    t.kind = TokenKind::Identifier;
    t.name = unit.intern(joined.data(), joined.size());
    t.at = written(n.at);
    append(t);
}

void Transcriber::write(uint32_t from, uint32_t to, List<Match> values)
{
    for (uint32_t i = from; i < to && !failed; i++) {
        const MacroNode &n = rule.body[i];
        if (n.kind == MacroNode::Kind::Repeat) {
            repeat(n, i, values);
            i = n.other;
        } else if (n.kind == MacroNode::Kind::Token) {
            Token t = n.token;
            t.at = written(t.at);
            append(t);
        } else if (n.kind == MacroNode::Kind::Ignored) {
            continue;
        } else if (n.kind == MacroNode::Kind::RoundNumber) {
            number(n, round);
        } else if (n.kind == MacroNode::Kind::RoundCount) {
            number(n, rounds);
        } else if (n.kind == MacroNode::Kind::TimesCount) {
            number(n, values[n.variable].each.count);
        } else if (n.kind == MacroNode::Kind::Joined) {
            join(n, values);
        } else if (values[n.variable].repeats) {
            unit.error(written(n.at), nullptr,
                       "variable `%.*s` is still repeating at this depth",
                       unit.length_of(n.token.name),
                       unit.text_of(n.token.name));
            failed = true;
        } else {
            for (const Token &t : values[n.variable].tokens)
                append(t);
        }
    }
}

bool Transcriber::run(const MatchEvent *last)
{
    for (const MatchEvent *e = last; e; e = e->before)
        events.append(e);
    uint32_t count = events.size();
    for (uint32_t i = 0; i < count / 2; i++) {
        const MatchEvent *other = events[i];
        events[i] = events[count - 1 - i];
        events[count - 1 - i] = other;
    }
    List<Match> values = no_values();
    gather(0, rule.matcher.count, values);
    write(0, rule.body.count, values);
    return !failed;
}

/* ---- names ---- */

/* the macros and modules paths name before the crate is all read: what
   names.cpp binds then is not there yet, so each `use` is followed here */
class MacroSearch
{
  public:
    explicit MacroSearch(const Unit &crate_unit) : unit(crate_unit)
    {
    }
    const MacroRules *in_module(const Module *m, Name name);
    /* ... of those that other crates see */
    const MacroRules *exported(const Module *crate, Name name);
    /* the module a path's first `segments` segments name, or null */
    const Module *module(const Path &path, uint32_t segments);

  private:
    const MacroRules *imported(const Module *m, Name name, bool only_public);
    const MacroRules *imported_by(const Import &i, Name name, bool only_public);
    const Module *submodule(const Module *m, Name name);
    const Module *module_of(const Import &i, uint32_t segments);
    const Module *crate_named(const Module *scope, Name name) const;
    /* (modules that `use` each other) */
    bool gives_up()
    {
        constexpr uint32_t most_steps = 2000;
        return ++steps > most_steps;
    }

    const Unit &unit;
    uint32_t steps = 0, depth = 0;
    OwnedArray<const Import *> followed;
};

const MacroRules *MacroSearch::in_module(const Module *m, Name name)
{
    if (const Definitions *d = unit.definitions(m, name))
        if (d->macro)
            return d->macro;
    return imported(m, name, false);
}

/* (of a module: what other crates may use it for) */
const MacroRules *MacroSearch::exported(const Module *crate, Name name)
{
    const Definitions *d = unit.definitions(crate, name);
    if (d && d->macro && d->macro->is_exported) {
        /* (its own, or `pub use m as name;`) */
        bool is_public =
            d->macro->name == name && d->macro->scope->root() == crate;
        for (const Import *i = crate->first_import; i; i = i->next_in_module)
            is_public =
                is_public || (i->name == name && i->visibility.is_public());
        if (is_public)
            return d->macro;
    }
    return imported(crate, name, true);
}

/* what the `use`s of m give the name */
const MacroRules *MacroSearch::imported(const Module *m, Name name,
                                        bool only_public)
{
    constexpr uint32_t deepest = 50;
    if (depth >= deepest)
        return nullptr;
    depth++;
    const MacroRules *found = nullptr;
    /* (one that is named hides those of a `*`, and is found sooner) */
    for (const Import *i = m->first_import; i && !found; i = i->next_in_module)
        if (!i->all && i->name == name && !gives_up())
            found = imported_by(*i, name, only_public);
    for (const Import *i = m->first_import; i && !found; i = i->next_in_module)
        if (i->all && !gives_up())
            found = imported_by(*i, name, only_public);
    depth--;
    return found;
}

const MacroRules *MacroSearch::imported_by(const Import &i, Name name,
                                           bool only_public)
{
    if (only_public && !i.visibility.is_public())
        return nullptr;
    const uint32_t segments = i.path->segments.count;
    const Module *of = nullptr;
    if (i.all)
        of = module_of(i, segments);
    else if (segments > 1)
        of = module_of(i, segments - 1);
    if (!of || (i.all && of == i.in))
        return nullptr;
    if (!i.all)
        name = i.path->last().name;
    /* (`pub use a::*` does not give what a has for its crate only) */
    if (only_public)
        return exported(of, name);
    return in_module(of, name);
}

const Module *MacroSearch::submodule(const Module *m, Name name)
{
    for (const Module *inner = m->first_inner; inner; inner = inner->next_inner)
        if (inner->name == name)
            return inner;
    if (const Definitions *d = unit.definitions(m, name))
        if (d->submodule)
            return d->submodule;
    constexpr uint32_t deepest = 50;
    if (depth >= deepest)
        return nullptr;
    depth++;
    const Module *found = nullptr;
    for (const Import *i = m->first_import; i; i = i->next_in_module)
        if (!found && !i->all && i->name == name && !gives_up())
            found = module_of(*i, i->path->segments.count);
    for (const Import *i = m->first_import; i; i = i->next_in_module) {
        if (found || !i->all || gives_up())
            continue;
        const Module *of = module_of(*i, i->path->segments.count);
        if (of && of != m)
            found = submodule(of, name);
    }
    depth--;
    return found;
}

/* the module that the first segments of its path name; not of one that is
   looked for on the way there: a `use std::a::*` does not say what std is */
const Module *MacroSearch::module_of(const Import &i, uint32_t segments)
{
    for (const Import *open : followed)
        if (open == &i)
            return nullptr;
    followed.append(&i);
    const Module *found = module(*i.path, segments);
    followed.resize(followed.size() - 1);
    return found;
}

const Module *MacroSearch::crate_named(const Module *scope, Name name) const
{
    if (const Definitions *d = unit.crate_named(scope, name))
        return d->submodule;
    return nullptr;
}

const Module *MacroSearch::module(const Path &path, uint32_t segments)
{
    if (path.of || !segments)
        return nullptr;
    const Name first = path.segments[0].name;
    const Module *m = nullptr;
    uint32_t next = 1;
    if (path.is_crate) {
        m = submodule(unit.externs_of(path.scope), first);
    } else if (path.is_global) {
        /* (as Unit::resolve) */
        if (path.scope->edition == 2015)
            m = submodule(path.scope->root(), first);
        if (!m)
            m = crate_named(path.scope, first);
    } else if (unit.is_named(first, "crate")) {
        m = path.crate();
    } else if (unit.is_named(first, "self")) {
        m = path.scope->nearest();
    } else if (unit.is_named(first, "super")) {
        m = path.scope->nearest();
        next = 0;
    } else {
        for (const Module *in = path.scope; in && !m; in = in->parent) {
            m = submodule(in, first);
            if (!in->is_block)
                break;
        }
        if (!m)
            m = crate_named(path.scope, first);
    }
    for (; m && next < segments; next++) {
        const Name name = path.segments[next].name;
        if (!unit.is_named(name, "super"))
            m = submodule(m, name);
        else if (m->parent)
            m = m->parent->nearest();
        else
            m = nullptr;
    }
    return m;
}

} // namespace

bool transcribe(Unit &unit, const MacroRules &macro, const MacroRule &rule,
                const MatchEvent *last, Location call, OwnedArray<Token> &out)
{
    return Transcriber(unit, macro, rule, call, out).run(last);
}

const MacroRules *find_macro(const Unit &unit, const Path &path,
                             const MacroRules *textual)
{
    if (path.of)
        return nullptr;
    MacroSearch search(unit);
    const Name name = path.last().name;
    if (path.segments.count > 1 || path.is_global) {
        const Module *m = search.module(path, path.segments.count - 1);
        if (!m)
            return nullptr;
        if (m->root() != path.scope->root() && !m->in_core)
            return search.exported(m, name);
        return search.in_module(m, name);
    }
    for (const MacroRules *m = textual; m; m = m->before)
        if (m->name == name)
            return m;
    for (const Module *m = path.scope; m; m = m->parent) {
        if (const MacroRules *found = search.in_module(m, name))
            return found;
        if (!m->is_block)
            break;
    }
    /* (`macro` items' own names are looked up where they are written) */
    const uint32_t in = path.segments[0].at.expansion;
    if (in && unit.expansions[in].macro->is_item)
        for (const Module *m = unit.expansions[in].macro->scope; m;
             m = m->parent) {
            if (const MacroRules *found = search.in_module(m, name))
                return found;
            if (!m->is_block)
                break;
        }
    for (const MacroCrate *c = path.scope->root()->macro_crates; c;
         c = c->before) {
        bool is_named = !c->has_names;
        for (const Name wanted : c->names)
            is_named = is_named || wanted == name;
        if (is_named)
            if (const MacroRules *found = search.exported(c->crate, name))
                return found;
    }
    /* (std has a println! of its own, once its files are read) */
    std::array<const Module *, 3> libraries = {unit.standard, unit.alloc,
                                               unit.core};
    if (path.scope->in_core)
        libraries = {unit.core, unit.alloc, unit.standard};
    for (const Module *m : libraries)
        if (m)
            if (const MacroRules *found = search.in_module(m, name))
                return found;
    return nullptr;
}

const MacroRules *exported_macro(const Unit &unit, const Module *crate,
                                 Name name)
{
    return MacroSearch(unit).exported(crate, name);
}

bool may_be_built_in(const Unit &unit, const Path &path)
{
    if (path.segments.count == 1)
        return !path.is_global;
    const Module *m = MacroSearch(unit).module(path, path.segments.count - 1);
    return m && m->in_core;
}

bool imports_macro(const Unit &unit, const Import &i)
{
    return !i.all && MacroSearch(unit).in_module(i.in, i.name);
}

} // namespace rust
