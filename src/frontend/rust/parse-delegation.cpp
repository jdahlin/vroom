/*
 * parse-delegation.cpp: reuse a::b as c { ... }; reuse a::{b, c}; and in an
 * impl reuse Trait::*; reuse impl Trait for S { ... } (feature fn_delegation).
 * delegation.cpp makes the functions' signatures and bodies.
 */
module;

#include <stdint.h>

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* reuse Trait::* { ... } in an impl: as many functions as the trait has that
   the impl does not define */
struct GlobDelegation {
    Location at;
    Location starts;
    Path *path = nullptr; /* the trait, or <T as Trait> without segments */
    Impl *impl = nullptr;
    Visibility visibility;
    bool has_block = false;
    UnreadBody block;
};

/* `reuse` is a word but before a path or an impl */
bool Parser::at_delegation() const
{
    if (!at_word("reuse"))
        return false;
    const Token &next = ahead(1);
    switch (next.kind) {
    case TokenKind::Identifier:
    case TokenKind::SelfValue:
    case TokenKind::SelfType:
    case TokenKind::Super:
    case TokenKind::Crate:
    case TokenKind::DollarCrate:
    case TokenKind::Less:
    case TokenKind::ShiftLeft:
    case TokenKind::Impl:
        return true;
    case TokenKind::OpenGroup:
        return next.fragment == Fragment::Path;
    case TokenKind::Unsafe:
        return ahead(2).kind == TokenKind::Impl;
    case TokenKind::Const:
        return ahead(2).kind == TokenKind::Impl ||
               (ahead(2).kind == TokenKind::Unsafe &&
                ahead(3).kind == TokenKind::Impl);
    default:
        return false;
    }
}

void Parser::begin_delegation()
{
    gate(current.at, "fn_delegation",
         "functions delegation is not yet fully implemented");
    advance();
}

/* the function `name` that calls prefix::s */
Function *Parser::delegate(const Path &prefix, const PathSegment &s,
                           const PathSegment &name, const Delegates &of)
{
    auto *f = unit.pool.make<Function>();
    f->module = scope;
    f->name = name.name;
    f->at = name.at;
    f->starts = of.at;
    f->visibility = of.visibility;
    f->impl = of.impl;
    f->trait = of.trait;
    f->is_constant = are_constant && (of.impl || of.trait);
    auto *d = unit.pool.make<Delegation>();
    d->at = of.at;
    d->path = unit.pool.make<Path>();
    *d->path = prefix;
    OwnedArray<PathSegment> segments;
    for (const PathSegment &one : prefix.segments)
        segments.push_back(one);
    segments.push_back(s);
    d->path->segments = unit.pool.list(segments);
    f->delegation = d;
    unit.delegated.push_back(f);
    return f;
}

/* from `reuse` on */
void Parser::delegations(const Delegates &of, OwnedArray<Function *> &out)
{
    begin_delegation();
    if (at(TokenKind::Impl) || at(TokenKind::Unsafe) || at(TokenKind::Const)) {
        unit.error(of.at, nullptr,
                   "implementation is not supported in `trait`s or `impl`s");
        skip_item();
        return;
    }
    Path *prefix = unit.pool.make<Path>();
    prefix->at = current.at;
    prefix->scope = scope;
    OwnedArray<PathSegment> segments;
    const Location starts = current.at;
    bool is_list = false, is_glob = false;
    if (at(TokenKind::OpenGroup)) {
        prefix = path(true);
        for (const PathSegment &s : prefix->segments)
            segments.push_back(s);
        if (take(TokenKind::PathSeparator))
            is_list = at(TokenKind::LeftBrace) || at(TokenKind::Star);
    } else {
        begin_path(*prefix);
        do {
            is_list = at(TokenKind::LeftBrace) || at(TokenKind::Star);
            if (!is_list)
                segments.push_back(segment(true));
        } while (!is_list && take(TokenKind::PathSeparator));
    }
    OwnedArray<Function *> made;
    if (is_list && take(TokenKind::Star)) {
        is_glob = true;
        prefix->segments = unit.pool.list(segments);
    } else if (is_list) {
        prefix->segments = unit.pool.list(segments);
        advance();
        if (at(TokenKind::RightBrace))
            unit.error(of.at, nullptr,
                       "empty list delegation is not supported");
        while (!at(TokenKind::RightBrace) && !at(TokenKind::End)) {
            const PathSegment s = segment(true);
            PathSegment name = s;
            if (take(TokenKind::As)) {
                name.at = current.at;
                name.name = identifier();
            }
            made.push_back(delegate(*prefix, s, name, of));
            if (!take(TokenKind::Comma))
                break;
        }
        expect(TokenKind::RightBrace);
    } else if (!segments.empty()) {
        const PathSegment s = segments.back();
        segments.pop_back();
        prefix->segments = unit.pool.list(segments);
        PathSegment name = s;
        if (take(TokenKind::As)) {
            name.at = current.at;
            name.name = identifier();
        }
        made.push_back(delegate(*prefix, s, name, of));
    }
    if (is_glob) {
        if (prefix->of && !prefix->as_trait)
            unit.error(starts, nullptr,
                       "qualified path without a trait in glob delegation");
        else if (!of.impl)
            unit.error(starts, nullptr,
                       "glob delegation is only supported in impls");
        delegate_all(of, *prefix);
        return;
    }
    if (at(TokenKind::LeftBrace)) {
        for (Function *f : made) {
            f->delegation->block = unit.pool.make<Block>();
            read_later({.into = f->delegation->block, .function = f});
        }
        skip_tree();
    } else {
        expect(TokenKind::Semicolon);
    }
    for (Function *f : made)
        out.push_back(f);
}

/* behind reuse Trait::*, or the header of reuse impl Trait for S */
void Parser::delegate_all(const Delegates &of, const Path &prefix)
{
    auto *all = unit.pool.make<GlobDelegation>();
    all->at = of.at;
    all->starts = prefix.at;
    all->path = unit.pool.make<Path>();
    *all->path = prefix;
    all->impl = of.impl;
    all->visibility = of.visibility;
    all->has_block = at(TokenKind::LeftBrace);
    all->block = unread({});
    all->block.tokens = unit.kept(tokens);
    if (all->has_block)
        skip_tree();
    else
        expect(TokenKind::Semicolon);
    if (of.impl && (!prefix.of || prefix.as_trait))
        unit.delegates_all.push_back(all);
}

void Parser::expand_delegation(const GlobDelegation &all, const Trait &t,
                               OwnedArray<Function *> &out)
{
    are_constant = all.impl->is_constant;
    const Delegates of{
        .at = all.at, .visibility = all.visibility, .impl = all.impl};
    for (const Constant *wanted : t.constants) {
        bool is_there = false;
        for (const Constant *own : all.impl->constants)
            is_there = is_there || own->name == wanted->name;
        if (!is_there)
            refuse_other(all, t, wanted->name, "constant");
    }
    for (const Alias *wanted : t.types) {
        bool is_there = false;
        for (const Alias *own : all.impl->types)
            is_there = is_there || own->name == wanted->name;
        if (!is_there)
            refuse_other(all, t, wanted->name, "type");
    }
    for (const Function *wanted : t.functions) {
        const Function *before = nullptr;
        for (const Function *own : all.impl->functions)
            if (own->name == wanted->name)
                before = own;
        if (before && before->delegation && before->delegation->is_of_glob)
            duplicate_member(*all.impl, *before, all.at);
        if (before)
            continue;
        const PathSegment s{.name = wanted->name, .at = all.starts};
        Function *f = delegate(*all.path, s, s, of);
        f->delegation->is_of_glob = true;
        if (all.has_block) {
            f->delegation->block = unit.pool.make<Block>();
            read_later({.into = f->delegation->block, .function = f});
        }
        out.push_back(f);
    }
}

/* what of the trait is no function, and is not in the impl either */
void Parser::refuse_other(const GlobDelegation &all, const Trait &t, Name name,
                          const char *what)
{
    unit.error(all.at, "E0324",
               "item `%.*s` is an associated method, which doesn't match its "
               "trait `%.*s`",
               unit.length_of(name), unit.text_of(name), unit.length_of(t.name),
               unit.text_of(t.name));
    unit.error(all.at, "E0423",
               "expected function, found associated %s `%.*s::%.*s`", what,
               unit.length_of(t.name), unit.text_of(t.name),
               unit.length_of(name), unit.text_of(name));
}

/* another function of f's name is in the impl */
void Parser::duplicate_member(const Impl &i, const Function &f, Location where)
{
    const char *code = "E0592";
    if (i.trait_path)
        code = "E0201";
    unit.error(where, code, "duplicate definitions with name `%.*s`:",
               unit.length_of(f.name), unit.text_of(f.name));
}

void expand_delegations(Unit &unit)
{
    OwnedArray<UnreadBody> bodies;
    /* (a block may have others in it) */
    for (uint32_t i = 0; i < unit.delegates_all.size(); i++) {
        const GlobDelegation &all = *unit.delegates_all[i];
        const Path *path = all.path;
        if (path->of)
            path = path->as_trait;
        const Trait *t = unit.trait_of_path(*path);
        if (!t) {
            const PathSegment &s = path->last();
            if (path->segments.count > 1 || all.impl->trait_path == path ||
                unit.resolve(*path, 1, Namespace::Type, false).found)
                unit.refuse_trait(*path, all.impl->generics);
            else
                unit.error(s.at, "E0433",
                           "cannot find module or crate `%.*s` in this scope",
                           unit.length_of(s.name), unit.text_of(s.name));
            continue;
        }
        if (t->functions.empty() && t->types.empty() && t->constants.empty())
            unit.error(all.at, nullptr,
                       "empty glob delegation is not supported");
        OwnedArray<Function *> made;
        for (Function *f : all.impl->functions)
            made.push_back(f);
        Parser(unit, bodies, all.block).expand_delegation(all, *t, made);
        all.impl->functions = unit.pool.list(made);
        read_bodies(unit, bodies);
        bodies.clear();
    }
}

} // namespace rust

} // extern "C++"
