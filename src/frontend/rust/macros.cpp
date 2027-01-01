/*
 * macros.cpp: what a macro's call becomes once a rule matched it, and which
 * macro a path names (reference.macros-by-example).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>

module rust;

import :internal;

extern "C++" {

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
    {.name = "guard", .fragment = Fragment::Guard},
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

Name word_of(Unit &unit, const Token &token)
{
    if (token.kind == TokenKind::Identifier)
        return token.name;
    if (token.kind >= TokenKind::As)
        return unit.intern(token_spelling(token.kind));
    return {};
}

/* a name, or a keyword, which some are from an edition on only */
static bool is_word(const Token &t)
{
    return t.kind == TokenKind::Identifier ||
           (t.kind >= TokenKind::As && is_keyword(t.name));
}

bool same_token(const Unit &unit, const Token &a, const Token &b)
{
    if (is_word(a) && is_word(b))
        return a.name == b.name && a.is_raw == b.is_raw;
    if (a.kind != b.kind || a.name != b.name || a.is_raw != b.is_raw)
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
    void enter_round(const MacroNode &n, uint32_t number, List<Match> values,
                     List<Match> &inside);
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
    /* the repetitions around what is written, the innermost last */
    struct Rounds {
        uint32_t number = 0, count = 0;
    };
    OwnedArray<Rounds> around;
    /* this call's expansions: by the one that wrote the macro's token */
    OwnedArray<uint32_t> contexts;
    Pool matches; /* the lists of them, which end with this */
    bool failed = false;
};

List<Match> Transcriber::no_values()
{
    List<Match> made;
    made.count = rule.variables;
    made.items = static_cast<Match *>(
        matches.allocate(sizeof(Match) * (made.count + 1)));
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
            gone_through.push_back(no_values());
            gather(i + 1, n.other, gone_through[gone_through.size() - 1]);
        }
        next++; /* Leave */
        for (uint32_t v = n.variable; v < n.variable + n.variables; v++) {
            OwnedArray<Match> each;
            for (const List<Match> &one : gone_through)
                each.push_back(one[v]);
            values[v].each = matches.list(each);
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
        unit.expansions.push_back({});
    uint32_t made = unit.expansions.size();
    unit.expansions.push_back({.macro = &macro,
                               .outside = outside,
                               .call = call,
                               .is_opaque = macro.is_item});
    contexts.push_back(made);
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
    /* (one macro can double what it is given at each of its 128 levels: what
       one call becomes has a limit far below that of all a large crate's) */
    constexpr uint32_t most_tokens = 1U << 26, most_of_call = 1U << 20;
    if (failed)
        return;
    if (++unit.tokens_expanded > most_tokens || out.size() >= most_of_call) {
        unit.unsupported(call, "a crate whose macros write this much");
        failed = true;
        return;
    }
    out.push_back(t);
}

static bool names_variable(const MacroNode &n)
{
    return n.kind == MacroNode::Kind::Variable ||
           n.kind == MacroNode::Kind::Ignored ||
           n.kind == MacroNode::Kind::TimesCount;
}

/* how many repetitions a variable's matches are in */
static uint32_t depth_of(const Match &m)
{
    if (!m.repeats)
        return 0;
    uint32_t deepest = 0;
    for (const Match &each : m.each)
        deepest = std::max(deepest, depth_of(each));
    return deepest + 1;
}

/* the matches that are `level` repetitions in */
static uint32_t matches_at(const Match &m, uint32_t level)
{
    if (!level)
        return 1;
    uint32_t count = 0;
    for (const Match &each : m.each)
        count += matches_at(each, level - 1);
    return count;
}

static uint32_t times_of(const Match &m, uint32_t from_innermost)
{
    const uint32_t depth = depth_of(m);
    if (from_innermost >= depth)
        return 0;
    return matches_at(m, depth - from_innermost);
}

/* `inside` of a repetition's round: the variables n names there */
void Transcriber::enter_round(const MacroNode &n, uint32_t number,
                              List<Match> values, List<Match> &inside)
{
    if (names_variable(n) && values[n.variable].repeats)
        inside[n.variable] = values[n.variable].each[number];
    for (const MacroNode &part : n.parts)
        enter_round(part, number, values, inside);
}

void Transcriber::repeat(const MacroNode &start, uint32_t from,
                         List<Match> values)
{
    const MacroNode *first = nullptr;
    uint32_t times = 0;
    OwnedArray<const MacroNode *> named;
    for (uint32_t i = from + 1; i < start.other; i++) {
        named.push_back(&rule.body[i]);
        for (const MacroNode &part : rule.body[i].parts)
            named.push_back(&part);
    }
    for (const MacroNode *n : named) {
        if (failed || !names_variable(*n) || !values[n->variable].repeats)
            continue;
        uint32_t count = values[n->variable].each.count;
        if (first && count != times) {
            unit.error(written(n->at), nullptr,
                       "meta-variable `%.*s` repeats %u times, but `%.*s` "
                       "repeats %u times",
                       unit.length_of(first->token.name),
                       unit.text_of(first->token.name), times,
                       unit.length_of(n->token.name),
                       unit.text_of(n->token.name), count);
            failed = true;
        }
        first = n;
        times = count;
    }
    if (!first && !failed) {
        unit.error(written(start.at), nullptr,
                   "attempted to repeat an expression containing no syntax "
                   "variables matched as repeating at this depth");
        failed = true;
    }
    const uint32_t depth = around.size();
    around.push_back({.count = times});
    for (uint32_t round = 0; round < times && !failed; round++) {
        around[depth].number = round;
        if (round && start.has_separator) {
            Token separator = start.token;
            separator.at = written(separator.at);
            append(separator);
        }
        List<Match> inside = matches.list(values.items, values.count);
        for (uint32_t i = from + 1; i < start.other; i++)
            enter_round(rule.body[i], round, values, inside);
        write(from + 1, start.other, inside);
    }
    around.resize(depth);
}

/* a usize */
void Transcriber::number(const MacroNode &n, uint32_t value)
{
    Token t = n.token;
    t.kind = TokenKind::Integer;
    t.name = {};
    t.literal = unit.pool.made(Literal{.value = value});
    t.at = written(n.at);
    append(t);
}

/* ${concat(a, $b, "c")}: an identifier; ${concat_str(...)}: a string */
void Transcriber::join(const MacroNode &n, List<Match> values)
{
    OwnedArray<uint8_t> joined;
    for (const MacroNode &part : n.parts) {
        List<Token> tokens = unit.pool.list(&part.token, 1);
        if (part.kind == MacroNode::Kind::Variable)
            tokens = values[part.variable].tokens;
        for (const Token &t : tokens) {
            if (t.kind == TokenKind::OpenGroup ||
                t.kind == TokenKind::CloseGroup)
                continue;
            std::string_view text = unit.text_at(t);
            if (t.kind == TokenKind::String)
                text = Unit::string_of(t);
            else if (const Name word = word_of(unit, t))
                text = {unit.text_of(word),
                        static_cast<size_t>(unit.length_of(word))};
            for (const char c : text)
                joined.push_back(static_cast<uint8_t>(c));
        }
    }
    Token t = n.token;
    /* (a name is not copied) */
    t.literal = unit.pool.made(Literal{.text = unit.pool.list(joined)});
    t.kind = TokenKind::String;
    if (n.kind == MacroNode::Kind::Joined) {
        const std::string_view name = Unit::string_of(t);
        t.kind = TokenKind::Identifier;
        t.name = unit.intern(name);
        t.literal = &no_literal;
    }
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
        } else if (n.kind == MacroNode::Kind::RoundNumber ||
                   n.kind == MacroNode::Kind::RoundCount) {
            if (n.level >= around.size()) {
                unit.error(written(n.at), nullptr,
                           "this is in no more than %u repetitions",
                           around.size());
                failed = true;
                return;
            }
            const Rounds &of = around[around.size() - 1 - n.level];
            uint32_t value = of.count;
            if (n.kind == MacroNode::Kind::RoundNumber)
                value = of.number;
            number(n, value);
        } else if (n.kind == MacroNode::Kind::TimesCount) {
            number(n, times_of(values[n.variable], n.level));
        } else if (n.kind == MacroNode::Kind::Joined ||
                   n.kind == MacroNode::Kind::JoinedText) {
            join(n, values);
        } else if (values[n.variable].repeats) {
            unit.error(written(n.at), nullptr,
                       "variable `%.*s` is still repeating at this depth",
                       unit.length_of(n.token.name),
                       unit.text_of(n.token.name));
            failed = true;
        } else {
            List<Token> matched = values[n.variable].tokens;
            /* (a `vis` that is empty: seen by the next macro's `vis`, where
               nothing else says that one is there) */
            if (matched.count == 2 && matched[1].kind == TokenKind::CloseGroup)
                matched = {};
            for (const Token &t : matched)
                append(t);
            if (matched.empty() && i + 1 < to &&
                rule.body[i + 1].kind == MacroNode::Kind::Token &&
                closes(rule.body[i + 1].token.kind)) {
                Token t = n.token;
                t.at = written(n.at);
                t.fragment = Fragment::Visibility;
                t.kind = TokenKind::OpenGroup;
                append(t);
                t.kind = TokenKind::CloseGroup;
                append(t);
            }
        }
    }
}

bool Transcriber::run(const MatchEvent *last)
{
    for (const MatchEvent *e = last; e; e = e->before)
        events.push_back(e);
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
    const MacroRules *built_in(const Module *m, Name name) const;
    const MacroRules *of_path(const Path &path, const MacroRules *textual);
    void givers(const Module *m, Name name, OwnedArray<MacroGiver> &out);
    /* ... of those that other crates see */
    const MacroRules *exported(const Module *crate, Name name);
    /* the module a path's first `segments` segments name, or null */
    const Module *module(const Path &path, uint32_t segments);
    /* the `use`s that find something are not for nothing */
    bool marks = false;

  private:
    const MacroRules *imported(const Module *m, Name name, bool only_public);
    const MacroRules *imported_by(const Import &i, Name name, bool only_public);
    const Module *submodule(const Module *m, Name name);
    const Module *found_by(const Import &i, const Module *m) const;
    const Module *module_of(const Import &i, uint32_t segments);
    const Module *crate_named(const Module *scope, Name name) const;

    /* What is looked for now, and what was found nowhere.  Modules that `use`
       each other lead back to what is asked already, which is not asked once
       more: nothing found then is only so on that way (is_cut), and is
       remembered once there were too many ways */
    struct Asked {
        enum class Kind : uint8_t { Module, Path, Macro, ExportedMacro };
        const void *in = nullptr; /* a module, or an Import with that path */
        const Module *from = nullptr;
        uint32_t name = 0; /* a path: how many segments */
        Kind kind = Kind::Module;
        uint64_t hashed() const
        {
            const uint64_t both = std::bit_cast<uintptr_t>(in) * 31 +
                                  std::bit_cast<uintptr_t>(from);
            return both * 31 + name * 4 + static_cast<uint64_t>(kind);
        }
        bool operator==(const Asked &) const = default;
    };
    /* false: there is nothing to be found.  Else ends() has to follow */
    bool begins(const Asked &question);
    void ends(bool is_found);

    const Unit &unit;
    /* the module whose `use a::*` is followed: it gives what is visible there */
    const Module *seen_from = nullptr;
    bool is_seen(const Import &i) const
    {
        return !seen_from || sees(seen_from, i.visibility);
    }
    uint32_t steps = 0;
    bool is_cut = false;
    struct Open {
        Asked question;
        bool was_cut = false;
    };
    OwnedArray<Open> asked;
    OwnedSet<Asked> nowhere;
};

bool MacroSearch::begins(const Asked &question)
{
    constexpr uint32_t deepest = 400;
    if (nowhere.contains(question))
        return false;
    bool is_open = asked.size() >= deepest;
    for (const Open &open : asked)
        is_open = is_open || open.question == question;
    if (is_open) {
        is_cut = true;
        return false;
    }
    steps++;
    asked.push_back({.question = question, .was_cut = is_cut});
    is_cut = false;
    return true;
}

void MacroSearch::ends(bool is_found)
{
    constexpr uint32_t most_steps = 1000;
    const Open open = asked.back();
    asked.pop_back();
    if (!is_found && (!is_cut || steps > most_steps))
        nowhere.insert(open.question);
    is_cut = is_cut || open.was_cut;
}

const MacroRules *MacroSearch::in_module(const Module *m, Name name)
{
    if (const Definitions *d = unit.definitions(m, name))
        if (d->macro) {
            /* (`use m as name;`, m in scope where that is written) */
            for (const Import *i = m->first_import; i && marks;
                 i = i->next_in_module)
                i->is_used = i->is_used || (!i->all && i->name == name);
            return d->macro;
        }
    if (const MacroRules *found = imported(m, name, false))
        return found;
    return built_in(m, name);
}

const MacroRules *MacroSearch::built_in(const Module *m, Name name) const
{
    if (m == unit.core || m == unit.standard)
        for (const MacroRules &made : unit.built_in_macros)
            if (made.name == name)
                return &made;
    return nullptr;
}

void MacroSearch::givers(const Module *m, Name name,
                         OwnedArray<MacroGiver> &out)
{
    bool is_named = false;
    for (const Import *i = m->first_import; i; i = i->next_in_module)
        if (!i->all && i->name == name)
            if (const MacroRules *found = imported_by(*i, name, false)) {
                out.push_back({.macro = found, .inside = i->inside});
                is_named = true;
            }
    if (const Definitions *d = unit.definitions(m, name))
        if (d->macro && !is_named)
            out.push_back({.macro = d->macro, .inside = d->macro->inside});
    for (const Import *i = m->first_import; i; i = i->next_in_module)
        if (i->all)
            if (const MacroRules *found = imported_by(*i, name, false))
                out.push_back(
                    {.macro = found, .is_glob = true, .inside = i->inside});
}

/* (of a module: what other crates may use it for) */
const MacroRules *MacroSearch::exported(const Module *crate, Name name)
{
    const Definitions *d = unit.definitions(crate, name);
    if (d && d->macro && d->macro->is_exported) {
        /* (its own, or `pub use m as name;`) */
        bool is_public =
            d->macro->scope == crate ||
            (d->macro->name == name && d->macro->scope->root() == crate);
        for (const Import *i = crate->first_import; i; i = i->next_in_module)
            is_public =
                is_public || (i->name == name && i->visibility.is_public());
        if (is_public)
            return d->macro;
    }
    if (const MacroRules *found = imported(crate, name, true))
        return found;
    return built_in(crate, name);
}

/* what the `use`s of m give the name */
const MacroRules *MacroSearch::imported(const Module *m, Name name,
                                        bool only_public)
{
    if (!m->first_import)
        return nullptr;
    Asked::Kind kind = Asked::Kind::Macro;
    if (only_public)
        kind = Asked::Kind::ExportedMacro;
    if (!begins({.in = m, .from = seen_from, .name = name.id, .kind = kind}))
        return nullptr;
    const MacroRules *found = nullptr;
    /* (one that is named hides those of a `*`, and is found sooner) */
    for (const Import *i = m->first_import; i && !found; i = i->next_in_module)
        if (!i->all && i->name == name && is_seen(*i))
            found = imported_by(*i, name, only_public);
    for (const Import *i = m->first_import; i && !found; i = i->next_in_module)
        if (i->all && is_seen(*i))
            found = imported_by(*i, name, only_public);
    ends(found != nullptr);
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
    else if (i.path->last().name != i.name)
        of = i.in; /* use a as b; */
    if (!of || (i.all && of == i.in))
        return nullptr;
    if (!i.all)
        name = i.path->last().name;
    /* (`pub use a::*` does not give what a has for its crate only) */
    const MacroRules *found = nullptr;
    /* (nor what is private there) */
    const Module *outer = seen_from;
    seen_from = nullptr;
    if (i.all)
        seen_from = i.in;
    if (only_public)
        found = exported(of, name);
    else
        found = in_module(of, name);
    seen_from = outer;
    /* (use env as get;) */
    if (!found && !i.all && i.path->segments.count == 1 && !i.path->is_global &&
        !i.in->in_core && unit.core)
        found = in_module(unit.core, name);
    if (found && marks)
        i.is_used = true;
    return found;
}

const Module *MacroSearch::found_by(const Import &i, const Module *m) const
{
    if (m && marks)
        i.is_used = true;
    return m;
}

const Module *MacroSearch::submodule(const Module *m, Name name)
{
    for (const Module *inner = m->first_inner; inner; inner = inner->next_inner)
        if (inner->name == name)
            return inner;
    if (const Definitions *d = unit.definitions(m, name))
        if (d->submodule)
            return d->submodule;
    if (!m->first_import ||
        !begins({.in = m, .from = seen_from, .name = name.id}))
        return nullptr;
    const Module *found = nullptr;
    for (const Import *i = m->first_import; i; i = i->next_in_module)
        if (!found && !i->all && i->name == name && is_seen(*i))
            found = found_by(*i, module_of(*i, i->path->segments.count));
    for (const Import *i = m->first_import; i; i = i->next_in_module) {
        if (found || !i->all || !is_seen(*i))
            continue;
        const Module *of = module_of(*i, i->path->segments.count);
        if (!of || of == m)
            continue;
        const Module *outer = seen_from;
        seen_from = i->in;
        found = found_by(*i, submodule(of, name));
        seen_from = outer;
    }
    ends(found != nullptr);
    return found;
}

/* the module that the first segments of its path name; not of one that is
   looked for on the way there: a `use std::a::*` does not say what std is */
const Module *MacroSearch::module_of(const Import &i, uint32_t segments)
{
    if (!begins({.in = &i, .name = segments, .kind = Asked::Kind::Path}))
        return nullptr;
    /* (its path is looked up where it is written) */
    const Module *outer = seen_from;
    seen_from = nullptr;
    const Module *found = module(*i.path, segments);
    seen_from = outer;
    ends(found != nullptr);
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
    const Module *const asking = path.scope->root();
    const Module *m = nullptr;
    uint32_t next = 1;
    if (path.is_crate) {
        if (const Definitions *d = unit.extern_named(path.scope, first))
            m = d->submodule;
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
        const Module *outer = m;
        if (!unit.is_named(name, "super")) {
            m = submodule(m, name);
            /* (`use l::a`, where l has a macro a and a module for itself) */
            if (m && m->parent == outer && outer->root() != asking &&
                !outer->in_core && !m->visibility.is_public())
                m = nullptr;
            /* ($crate::core: what an `extern crate` would name) */
            if (!m && outer == outer->root() && !outer->in_core)
                m = crate_named(outer, name);
        } else if (m->parent)
            m = m->parent->nearest();
        else
            m = nullptr;
    }
    return m;
}

const MacroRules *MacroSearch::of_path(const Path &path,
                                       const MacroRules *textual)
{
    if (path.of)
        return nullptr;
    marks = !path.scope->in_core;
    const Name name = path.last().name;
    if (path.segments.count > 1 || path.is_global) {
        const Module *m = module(path, path.segments.count - 1);
        if (path.segments.count == 1 && path.scope->edition == 2015)
            m = path.scope->root();
        if (!m)
            return nullptr;
        if (m->root() != path.scope->root() && !m->in_core)
            return exported(m, name);
        return in_module(m, name);
    }
    /* (`macro` items' own names, and a procedural macro's, are looked up where
       they are written) */
    const uint32_t in = unit.site(path.segments[0].at.expansion);
    const bool is_opaque = in && unit.expansions[in].is_opaque;
    const bool is_of_program = is_opaque && unit.expansions[in].macro->program;
    const uint32_t writer = path.segments[0].at.expansion;
    if (writer && unit.expansions[writer].macro->has_local_inner) {
        const Module *crate = unit.expansions[writer].macro->scope->root();
        if (const MacroRules *found = in_module(crate, name))
            return found;
    }
    for (const MacroRules *m = textual; m; m = m->before) {
        const bool is_seen =
            !is_of_program ||
            (m->at.expansion && unit.expansions[m->at.expansion].macro ==
                                    unit.expansions[in].macro);
        if (m->name == name && is_seen)
            return m;
    }
    for (const Module *m = path.scope; m && !is_of_program; m = m->parent) {
        if (const MacroRules *found = in_module(m, name))
            return found;
        if (!m->is_block)
            break;
    }
    if (is_opaque)
        for (const Module *m = unit.expansions[in].macro->scope; m;
             m = m->parent) {
            if (const MacroRules *found = in_module(m, name))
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
            if (const MacroRules *found = exported(c->crate, name))
                return found;
    }
    /* (std has a println! of its own, once its files are read) */
    std::array<const Module *, 3> libraries = {unit.standard, unit.alloc,
                                               unit.core};
    if (path.scope->in_core)
        libraries = {unit.core, unit.alloc, unit.standard};
    for (const Module *m : libraries)
        if (m)
            if (const MacroRules *found = in_module(m, name))
                return found;
    return nullptr;
}

} // namespace

const MacroRules *find_macro(const Unit &unit, const Path &path,
                             const MacroRules *textual)
{
    const MacroRules *found = MacroSearch(unit).of_path(path, textual);
    if (found && found->is_built_in)
        return nullptr;
    return found;
}

void define_built_in_macros(Unit &unit)
{
    OwnedArray<MacroRules> made;
    for (const char *name :
         {"asm",           "cfg",           "cfg_select",   "column",
          "compile_error", "concat",        "concat_bytes", "env",
          "file",          "format_args",   "gca",          "global_asm",
          "include",       "include_bytes", "include_str",  "line",
          "log_syntax",    "module_path",   "naked_asm",    "option_env",
          "stringify",     "trace_macros"})
        made.push_back({.name = unit.intern(name),
                        .scope = unit.core,
                        .is_exported = true,
                        .is_built_in = true});
    unit.built_in_macros = unit.pool.list(made);
}

Name compiler_macro(const Unit &unit, const Path &path,
                    const MacroRules *textual)
{
    const MacroRules *found = MacroSearch(unit).of_path(path, textual);
    if (found && found->is_built_in)
        return found->name;
    if (!found && may_be_built_in(unit, path))
        return path.last().name;
    return {};
}

bool transcribe(Unit &unit, const MacroRules &macro, const MacroRule &rule,
                const MatchEvent *last, Location call, OwnedArray<Token> &out)
{
    return Transcriber(unit, macro, rule, call, out).run(last);
}

const MacroRules *exported_macro(const Unit &unit, const Module *crate,
                                 Name name)
{
    return MacroSearch(unit).exported(crate, name);
}

void macro_givers(const Unit &unit, const Module *m, Name name,
                  OwnedArray<MacroGiver> &out)
{
    MacroSearch(unit).givers(m, name, out);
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

} // extern "C++"
