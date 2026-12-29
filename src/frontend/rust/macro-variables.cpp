/*
 * macro-variables.cpp: the lint meta_variable_misuse: a macro's variables
 * against its matchers, before any call of it, and those of the macros that it
 * defines.
 */
module;

#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

namespace
{

/* a variable of a matcher, within `operations`, the outermost first */
struct Binder {
    Name name;
    List<TokenKind> operations;
};

class VariableCheck
{
  public:
    VariableCheck(Unit &of, const List<MacroNode> &all,
                  const VariableCheck *around)
        : unit(of), nodes(all), outer(around)
    {
    }
    void matcher(uint32_t from, uint32_t to);
    void body(const List<MacroNode> &all, uint32_t from, uint32_t to);

  private:
    using Kind = MacroNode::Kind;

    /* the variable at i; nothing: none.  next: what is behind it */
    Name variable(uint32_t i, uint32_t to, uint32_t &next) const;
    bool is(uint32_t i, uint32_t to, TokenKind kind) const;
    /* where the group that i opens is closed */
    uint32_t closing(uint32_t i, uint32_t to) const;
    const Binder *binder(Name name) const;
    void bind(Name name, Location at);
    void use(Name name, Location at);
    uint32_t nested(uint32_t i, uint32_t to);
    void compare(const Binder &b, const OwnedArray<TokenKind> &found, Name name,
                 Location at);

    Unit &unit;
    List<MacroNode> nodes;
    /* the macro that defines this one */
    const VariableCheck *outer;
    OwnedArray<Binder> binders;
    /* the repetitions around what is looked at */
    OwnedArray<TokenKind> operations;
};

bool VariableCheck::is(uint32_t i, uint32_t to, TokenKind kind) const
{
    return i < to && nodes[i].kind == Kind::Token &&
           nodes[i].token.kind == kind;
}

Name VariableCheck::variable(uint32_t i, uint32_t to, uint32_t &next) const
{
    next = i + 1;
    if (nodes[i].kind == Kind::Variable)
        return nodes[i].token.name;
    /* (what the macro around it does not have is as it is written) */
    if (!is(i, to, TokenKind::Dollar) || !is(i + 1, to, TokenKind::Identifier))
        return {};
    next = i + 2;
    return nodes[i + 1].token.name;
}

uint32_t VariableCheck::closing(uint32_t i, uint32_t to) const
{
    uint32_t depth = 0;
    for (; i < to; i++) {
        if (nodes[i].kind != Kind::Token)
            continue;
        if (opens(nodes[i].token.kind))
            depth++;
        else if (closes(nodes[i].token.kind) && !--depth)
            return i;
    }
    return to;
}

const Binder *VariableCheck::binder(Name name) const
{
    for (const Binder &b : binders)
        if (b.name == name)
            return &b;
    return nullptr;
}

void VariableCheck::bind(Name name, Location at)
{
    if (binder(name)) {
        unit.lint(Lint::MetaVariableMisuse, at, "duplicate matcher binding");
        return;
    }
    for (const VariableCheck *around = outer; around; around = around->outer)
        if (around->binder(name)) {
            use(name, at);
            return;
        }
    binders.push_back({.name = name, .operations = unit.pool.list(operations)});
}

void VariableCheck::compare(const Binder &b, const OwnedArray<TokenKind> &found,
                            Name name, Location at)
{
    for (uint32_t i = 0; i < b.operations.count; i++) {
        if (i >= found.size()) {
            unit.lint(Lint::MetaVariableMisuse, at,
                      "variable `%.*s` is still repeating at this depth",
                      unit.length_of(name), unit.text_of(name));
            return;
        }
        if (found[i] != b.operations[i]) {
            unit.lint(Lint::MetaVariableMisuse, at,
                      "meta-variable repeats with different Kleene operator");
            return;
        }
    }
}

void VariableCheck::use(Name name, Location at)
{
    const VariableCheck *owner = this;
    uint32_t depth = 1;
    while (owner && !owner->binder(name)) {
        owner = owner->outer;
        depth++;
    }
    if (!owner) {
        unit.lint(Lint::MetaVariableMisuse, at, "unknown macro variable `%.*s`",
                  unit.length_of(name), unit.text_of(name));
        return;
    }
    /* the repetitions from its own macro's body on, the outermost first */
    OwnedArray<TokenKind> found;
    for (uint32_t n = depth; n; n--) {
        const VariableCheck *one = this;
        for (uint32_t i = 1; i < n; i++)
            one = one->outer;
        for (const TokenKind operation : one->operations)
            found.push_back(operation);
    }
    compare(*owner->binder(name), found, name, at);
}

void VariableCheck::matcher(uint32_t from, uint32_t to)
{
    for (uint32_t i = from; i < to;) {
        if (nodes[i].kind == Kind::Repeat) {
            operations.push_back(nodes[i].operation);
        } else if (nodes[i].kind == Kind::RepeatEnd) {
            operations.pop_back();
        }
        uint32_t next = i;
        const Location at = nodes[i].at;
        if (const Name name = variable(i, to, next))
            bind(name, at);
        i = next;
    }
}

/* `macro_rules! name { (...) => { ... } ... }` from i on; behind it */
uint32_t VariableCheck::nested(uint32_t i, uint32_t to)
{
    uint32_t open = i + 3;
    if (is(i + 2, to, TokenKind::Dollar))
        open++;
    if (open >= to || nodes[open].kind != Kind::Token ||
        !opens(nodes[open].token.kind))
        return i + 1;
    const uint32_t end = closing(open, to);
    uint32_t at = open + 1;
    while (at < end && nodes[at].kind == Kind::Token &&
           opens(nodes[at].token.kind)) {
        const uint32_t matched = closing(at, end);
        if (!is(matched + 1, end, TokenKind::FatArrow) || matched + 2 >= end ||
            nodes[matched + 2].kind != Kind::Token ||
            !opens(nodes[matched + 2].token.kind))
            break;
        const uint32_t behind = closing(matched + 2, end);
        VariableCheck inner(unit, nodes, this);
        inner.matcher(at + 1, matched);
        inner.body(nodes, matched + 3, behind);
        at = behind + 1;
        if (is(at, end, TokenKind::Semicolon))
            at++;
    }
    return end;
}

void VariableCheck::body(const List<MacroNode> &all, uint32_t from, uint32_t to)
{
    nodes = all;
    for (uint32_t i = from; i < to;) {
        if (is(i, to, TokenKind::Identifier) &&
            unit.is_named(nodes[i].token.name, "macro_rules") &&
            is(i + 1, to, TokenKind::Not)) {
            i = nested(i, to);
            continue;
        }
        if (nodes[i].kind == Kind::Repeat) {
            operations.push_back(nodes[i].operation);
        } else if (nodes[i].kind == Kind::RepeatEnd) {
            operations.pop_back();
        }
        uint32_t next = i;
        const Location at = nodes[i].at;
        if (const Name name = variable(i, to, next))
            use(name, at);
        i = next;
    }
}

} // namespace

void check_macro_variables(Unit &unit)
{
    if (!unit.may_deny(Lint::MetaVariableMisuse))
        return;
    for (const MacroRules *m : unit.own_macros)
        for (const MacroRule &rule : m->rules) {
            VariableCheck check(unit, rule.matcher, nullptr);
            check.matcher(0, rule.matcher.count);
            check.body(rule.body, 0, rule.body.count);
        }
}

} // namespace rust

} // extern "C++"
