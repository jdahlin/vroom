/* late-bodies.cpp - the functions whose bodies are read when they are used: the
 * library's, and those of the crates that the compiled one uses.  A program
 * calls few of them.  What items are in a body has to be known with the crate's,
 * so one that may have any is read with it. */
module;

#include <array>
#include <optional>
#include <stddef.h>
#include <stdint.h>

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

} // namespace

/* the last token of the body, or where the tokens end */
static uint32_t end_of(const UnreadBody &body)
{
    uint32_t depth = 0, last = body.position;
    for (; last < body.tokens.count; last++) {
        const TokenKind kind = body.tokens[last].kind;
        if (opens(kind))
            depth++;
        else if (closes(kind) && !--depth)
            break;
    }
    return last;
}

/* the body with its own tokens, which outlive the crate's */
const UnreadBody *kept_body(Unit &unit, const UnreadBody &body)
{
    auto *made = unit.pool.make<UnreadBody>();
    *made = body;
    if (!unit.texts)
        return made;
    const uint32_t last = end_of(body), count = last + 1 - body.position;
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
        body.function->coroutine != Coroutine::None)
        return false;
    const uint32_t last = end_of(body);
    if (body.contract || last + 1 >= body.tokens.count ||
        ItemSearch(unit).among(body.tokens, body.position, last))
        return false;
    for (uint32_t i = body.position; i < last; i++)
        if (body.tokens[i].kind == TokenKind::Identifier)
            unit.note_crate(body.scope, body.tokens[i].name);
    return true;
}

} // namespace rust

} // extern "C++"
