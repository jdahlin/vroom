/* late-bodies.cpp - the functions whose bodies are read when they are used: the
 * library's, and those of the crates that the compiled one uses.  A program
 * calls few of them.  The items in a body are its own, but for some that matter
 * outside of it: an impl for a type that is not of the body, or a symbol that a
 * link looks for.  A body that may have such ones is read with the crate, and one
 * of the library's with any. */
module;

#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>
#include <utility>

module rust;

import :internal;

extern "C++" {

namespace rust
{

void Unit::add_macro(MacroRules *m)
{
    NameEntry &of = entry(m->name);
    m->same_name = of.last_macro;
    of.last_macro = m;
    of.writes_items.reset();
    of.writes_outside.reset();
}

namespace
{

class ItemSearch
{
  public:
    explicit ItemSearch(Unit &of) : unit(of)
    {
    }
    bool among(const List<Token> &all, uint32_t first, uint32_t last)
    {
        for (uint32_t i = first; i < last; i++)
            if (is_item(all, i, last))
                return true;
        return false;
    }

  private:
    Unit &unit;

    bool is_item(const List<Token> &all, uint32_t at, uint32_t last);
    bool is_of_macro(Name name);
};

/* (`fn` may be a type, too: then it is read for nothing) */
bool ItemSearch::is_item(const List<Token> &all, uint32_t at, uint32_t last)
{
    const bool is_first = at == 0, is_last = at + 1 >= last;
    switch (all[at].kind) {
    case TokenKind::Use:
    case TokenKind::Fn:
    case TokenKind::Impl:
    case TokenKind::Struct:
    case TokenKind::Enum:
    case TokenKind::Trait:
    case TokenKind::Static:
    case TokenKind::Type:
    case TokenKind::Mod:
    case TokenKind::Extern:
        return true;
    case TokenKind::Const:
        /* (not `const { }` and `*const T`) */
        return is_last || (all[at + 1].kind != TokenKind::LeftBrace &&
                           (is_first || all[at - 1].kind != TokenKind::Star));
    case TokenKind::Identifier:
        if (is_last)
            return false;
        /* (`union A { }`, `macro a() { }`) */
        if (all[at + 1].kind == TokenKind::Identifier)
            return unit.is_named(all[at].name, "union") ||
                   unit.is_named(all[at].name, "macro");
        return all[at + 1].kind == TokenKind::Not && at + 2 < last &&
               opens(all[at + 2].kind) &&
               ((!is_first && all[at - 1].kind == TokenKind::Dollar) ||
                is_of_macro(all[at].name));
    default:
        return false;
    }
}

/* whether a call of a macro of the name may write items */
bool ItemSearch::is_of_macro(Name name)
{
    if (unit.is_named(name, "include"))
        return true;
    /* (while its own are looked at, those that call it say nothing new) */
    if (const std::optional<bool> known = unit.entry(name).writes_items)
        return *known;
    unit.entry(name).writes_items = false;
    bool found = !unit.entry(name).last_macro;
    if (found)
        for (const MacroRules &one : unit.built_in_macros)
            found = found && one.name != name;
    for (const MacroRules *m = unit.entry(name).last_macro; m && !found;
         m = m->same_name)
        found = m->program || among(m->tokens, 0, m->tokens.count);
    unit.entry(name).writes_items = found;
    return found;
}

/* whether a body has items that matter outside of it */
class OutsideSearch
{
  public:
    explicit OutsideSearch(Unit &of) : unit(of)
    {
    }
    bool among(const List<Token> &all, uint32_t first, uint32_t last);

  private:
    Unit &unit;
    OwnedSet<uint32_t> own; /* the names of the body's types and traits */

    bool matters(const List<Token> &all, uint32_t at, uint32_t last);
    bool is_for_outside(const List<Token> &all, uint32_t at,
                        uint32_t last) const;
    bool is_of_macro(Name name);
    bool is_linked(Name name) const;
};

bool OutsideSearch::among(const List<Token> &all, uint32_t first, uint32_t last)
{
    for (uint32_t i = first; i + 1 < last; i++) {
        const TokenKind kind = all[i].kind;
        const bool declares = kind == TokenKind::Struct ||
                              kind == TokenKind::Enum ||
                              kind == TokenKind::Trait ||
                              (kind == TokenKind::Identifier &&
                               unit.is_named(all[i].name, "union"));
        if (declares && all[i + 1].kind == TokenKind::Identifier)
            own.insert(all[i + 1].name.id);
    }
    for (uint32_t i = first; i < last; i++)
        if (matters(all, i, last))
            return true;
    return false;
}

/* an impl, whose header names nothing of the body's: it may be for any type.
   (`a: impl B` is no item) */
bool OutsideSearch::is_for_outside(const List<Token> &all, uint32_t at,
                                   uint32_t last) const
{
    if (at) {
        const Token &before = all[at - 1];
        const bool begins = closes(before.kind) || opens(before.kind) ||
                            before.kind == TokenKind::Semicolon ||
                            before.kind == TokenKind::Unsafe ||
                            (before.kind == TokenKind::Identifier &&
                             unit.is_named(before.name, "default"));
        if (!begins || before.kind == TokenKind::LeftParenthesis)
            return false;
    }
    for (uint32_t i = at; i < last && all[i].kind != TokenKind::LeftBrace; i++)
        if (all[i].kind == TokenKind::Identifier &&
            own.contains(all[i].name.id))
            return false;
    return true;
}

/* an attribute for what is linked, or for a name that the crate has */
bool OutsideSearch::is_linked(Name name) const
{
    for (const char *one : {"no_mangle", "export_name", "link_section",
                            "macro_export", "global_allocator", "lang"})
        if (unit.is_named(name, one))
            return true;
    return false;
}

bool OutsideSearch::matters(const List<Token> &all, uint32_t at, uint32_t last)
{
    const bool is_last = at + 1 >= last;
    switch (all[at].kind) {
    case TokenKind::Impl:
        return is_for_outside(all, at, last);
    case TokenKind::Mod:
        return true;
    case TokenKind::Extern:
        return is_last || all[at + 1].kind == TokenKind::Crate;
    case TokenKind::Identifier:
        if (is_linked(all[at].name))
            return true;
        if (is_last)
            return false;
        if (all[at + 1].kind == TokenKind::Identifier)
            return unit.is_named(all[at].name, "macro");
        return all[at + 1].kind == TokenKind::Not && at + 2 < last &&
               opens(all[at + 2].kind) &&
               ((at && all[at - 1].kind == TokenKind::Dollar) ||
                is_of_macro(all[at].name));
    default:
        return false;
    }
}

/* whether what a macro of the name writes may matter */
bool OutsideSearch::is_of_macro(Name name)
{
    if (unit.is_named(name, "include"))
        return true;
    if (const std::optional<bool> known = unit.entry(name).writes_outside)
        return *known;
    unit.entry(name).writes_outside = false;
    bool found = !unit.entry(name).last_macro;
    if (found)
        for (const MacroRules &one : unit.built_in_macros)
            found = found && one.name != name;
    for (const MacroRules *m = unit.entry(name).last_macro; m && !found;
         m = m->same_name)
        found = m->program ||
                OutsideSearch(unit).among(m->tokens, 0, m->tokens.count);
    unit.entry(name).writes_outside = found;
    return found;
}

} // namespace

LateItems::LateItems(Unit &of) : unit(of)
{
    swap();
}

LateItems::~LateItems()
{
    swap();
    /* (Program::inherent_type goes through them) */
    for (Impl *i : typed_impls)
        unit.typed_impls.push_back(i);
}

void LateItems::swap()
{
    std::swap(unit.functions, functions);
    std::swap(unit.adts, adts);
    std::swap(unit.constants, constants);
    std::swap(unit.impls, impls);
    std::swap(unit.refusals, refusals);
    std::swap(unit.typed_impls, typed_impls);
    std::swap(unit.traits, traits);
    std::swap(unit.aliases, aliases);
    std::swap(unit.modules, modules);
    std::swap(unit.imports, imports);
    std::swap(unit.use_trees, use_trees);
    std::swap(unit.refused_imports, refused_imports);
    std::swap(unit.named, named);
}

/* the last token of the body, the first behind a constant's value, or where the
   tokens end */
static uint32_t end_of(const UnreadBody &body)
{
    const bool is_value = body.kind == UnreadBody::Kind::Constant;
    uint32_t depth = 0, last = body.position;
    for (; last < body.tokens.count; last++) {
        const TokenKind kind = body.tokens[last].kind;
        if (is_value && !depth &&
            (kind == TokenKind::Semicolon || kind == TokenKind::Where))
            break;
        if (opens(kind))
            depth++;
        else if (closes(kind) && !--depth && !is_value)
            break;
    }
    return last;
}

/* the body with its own tokens, which outlive the crate's */
const UnreadBody *kept_body(Unit &unit, const UnreadBody &body)
{
    auto *made = unit.pool.make<UnreadBody>();
    *made = body;
    const uint32_t last = end_of(body), count = last + 1 - body.position;
    made->has_items = ItemSearch(unit).among(body.tokens, body.position, last);
    if (!unit.texts)
        return made;
    made->position = 0;
    made->tokens = unit.pool.list(body.tokens.items + body.position, count + 1);
    /* (what follows it is not its own) */
    made->tokens.items[count].kind = TokenKind::End;
    return made;
}

bool is_read_late(Unit &unit, const UnreadBody &body)
{
    /* (what is returned by an `async fn` is where its body ends) */
    if (body.scope->is_compiled(unit.root) || body.scope->is_block ||
        (body.function && body.function->coroutine != Coroutine::None))
        return false;
    /* (the library's are few and short) */
    if (body.constant && (body.scope->in_core || body.constant->is_block ||
                          body.constant->implementable))
        return false;
    const uint32_t last = end_of(body);
    if (body.contract || last + 1 >= body.tokens.count)
        return false;
    /* (the library's object has the functions that its bodies have, too) */
    if (body.scope->in_core &&
        ItemSearch(unit).among(body.tokens, body.position, last))
        return false;
    if (!body.scope->in_core &&
        OutsideSearch(unit).among(body.tokens, body.position, last))
        return false;
    for (uint32_t i = body.position; i < last; i++)
        if (body.tokens[i].kind == TokenKind::Identifier)
            unit.note_crate(body.scope, body.tokens[i].name);
    return true;
}

} // namespace rust

} // extern "C++"
