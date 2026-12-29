/*
 * parse-implementable.cpp: #[eii(name)] fn f(); (feature extern_item_impls):
 * a function or static that another item, of any crate, is the body or the
 * value of.  `name` is an attribute from there on, a macro without rules, that
 * marks what implements f.  implementable.cpp looks at what they fit.
 */
module;

module rust;

import :internal;

extern "C++" {

namespace rust
{

/* behind `eii`: (name), or the item's own name */
void Parser::declares_implementable(Attributes &given, Location at,
                                    bool is_unsafe)
{
    if (given.implementable.at.at) {
        unit.error(at, nullptr, "`#[eii]` can only be specified once");
        skip_attribute_arguments();
        return;
    }
    given.implementable = {.at = at, .is_unsafe = is_unsafe};
    if (take(TokenKind::LeftParenthesis)) {
        given.implementable.name = identifier();
        expect(TokenKind::RightParenthesis);
    }
}

/* at an attribute, behind its `unsafe(`: whether it is what an #[eii] made */
bool Parser::implements(Attributes &given, bool is_unsafe)
{
    if (!unit.has_implementables || !at(TokenKind::Identifier))
        return false;
    const Stream before = here();
    const Path *name = path(true);
    const MacroRules *m = nullptr;
    if (!failed)
        m = find_macro(unit, *name, textual);
    if (!m || !m->implementable) {
        go_back(before);
        return false;
    }
    OwnedArray<Implementation> all;
    for (const Implementation &one : given.implements)
        all.push_back(one);
    Implementation made{.of = m->implementable,
                        .at = before.current.at,
                        .is_unsafe = is_unsafe};
    if (at(TokenKind::LeftParenthesis) &&
        ahead(1).kind != TokenKind::RightParenthesis &&
        unit.is_named(ahead(1).name, "default") &&
        ahead(2).kind == TokenKind::RightParenthesis) {
        skip_tree();
        made.is_default = true;
    } else if (!at(TokenKind::RightBracket) &&
               !at(TokenKind::RightParenthesis)) {
        const Name called = m->name;
        unit.error(made.at, nullptr,
                   "`#[%.*s]` expected no arguments or a single argument: "
                   "`#[%.*s(default)]`",
                   unit.length_of(called), unit.text_of(called),
                   unit.length_of(called), unit.text_of(called));
        skip_attribute_arguments();
    }
    all.push_back(made);
    given.implements = unit.pool.list(all);
    return true;
}

/* before the item: whether it is of a kind that may have them */
void Parser::refuse_implementable(const Attributes &given, Around around)
{
    if ((!given.implementable.at.at && given.implements.empty()) || matching ||
        failed || given.is_left_out)
        return;
    if (given.implementable.declared) {
        if (!at_word("macro") && !at_word_token(1, "macro"))
            unit.error(given.implementable.at, nullptr,
                       "`#[eii_declaration(...)]` is only valid on macros");
        return;
    }
    const bool is_free = scope->nearest() == scope;
    const bool is_static =
        at(TokenKind::Static) || ahead(1).kind == TokenKind::Static ||
        (at(TokenKind::Pub) &&
         tokens[item_end() - 1].kind == TokenKind::Semicolon &&
         !at_function() && ahead(1).kind != TokenKind::Const);
    const bool is_member = around == Around::Trait ||
                           around == Around::InherentImpl ||
                           around == Around::TraitImpl;
    if (is_member || (!at_function() && !is_static)) {
        misplaced_implementable(given);
        return;
    }
    if (given.implementable.at.at && !is_free)
        unit.error(given.implementable.at, nullptr,
                   "`#[eii]` can only be used on functions inside a module");
    if (given.implementable.at.at && is_static && !given.implementable.name)
        unit.error(given.implementable.at, nullptr,
                   "`#[eii]` requires the name as an explicit argument when "
                   "used on a static");
}

void Parser::misplaced_implementable(const Attributes &given)
{
    if (given.implementable.at.at)
        unit.error(given.implementable.at, nullptr,
                   "`#[eii]` is only valid on functions and statics");
    for (const Implementation &one : given.implements)
        unit.error(one.at, nullptr,
                   "`#[%.*s]` is only valid on functions and statics",
                   unit.length_of(one.of->name), unit.text_of(one.of->name));
}

/* behind `eii_declaration`: (f) or (f, "unsafe"), where the macro is the
   attribute of the foreign function f */
void Parser::names_implementable(Attributes &given, Location where)
{
    Implementable made{.at = where};
    const bool is_list = take(TokenKind::LeftParenthesis);
    bool is_good = is_list && at(TokenKind::Identifier);
    if (is_good)
        made.declared = identifier();
    if (is_good && take(TokenKind::Comma)) {
        made.is_unsafe = at(TokenKind::String);
        const Location second = current.at;
        const bool ends = ahead(1).kind == TokenKind::RightParenthesis;
        if (ends && !made.is_unsafe) {
            unit.error(second, nullptr,
                       "expected this argument to be \"unsafe\"");
            advance();
        } else {
            is_good = ends && made.is_unsafe;
            if (is_good)
                advance();
        }
    }
    if (!is_good)
        unit.error(where, nullptr,
                   "`#[eii_declaration(...)]` expects a list of one or two "
                   "elements");
    while (is_list && !closes(current.kind) && !at(TokenKind::End))
        skip_tree();
    if (is_list)
        expect(TokenKind::RightParenthesis);
    else
        skip_attribute_arguments();
    given.implementable = made;
}

void Parser::keep_implementable(Implementable *made)
{
    unit.implementables.push_back(made);
    unit.has_implementables = true;
}

/* f or c, which is there: with its attribute, and for what it implements */
Implementable *Parser::implementable(const Attributes &given, Function *f,
                                     Constant *c)
{
    for (Implementation one : given.implements) {
        one.function = f;
        one.constant = c;
        unit.implementations.push_back(one);
    }
    if (!given.implementable.at.at)
        return nullptr;
    auto *made = unit.pool.make<Implementable>();
    *made = given.implementable;
    made->function = f;
    made->constant = c;
    if (!made->name && f)
        made->name = f->name;
    keep_implementable(made);
    auto *m = unit.pool.make<MacroRules>();
    m->name = made->name;
    m->at = made->at;
    m->scope = scope;
    m->is_item = true;
    m->inside = nested;
    m->is_exported = true;
    m->implementable = made;
    if (made->name)
        define_macro(scope, m);
    return made;
}

} // namespace rust

} // extern "C++"
