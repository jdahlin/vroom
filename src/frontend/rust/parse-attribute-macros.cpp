/*
 * parse-attribute-macros.cpp: macro_rules! with `attr` and `derive` rules
 * (RFC 3697, RFC 3698): #[name(...)] and #[derive(name)], which are given the
 * tokens of the item behind them.
 */
#include "parser.h"

namespace rust
{

/* the macro the path here names, past it, if it has a rule for the use; else
   null, and nothing is read */
const MacroRules *Parser::attribute_macro(MacroRule::Use use)
{
    if (!unit.has_attribute_macros ||
        (!at(TokenKind::Identifier) && !at(TokenKind::PathSeparator) &&
         !at(TokenKind::Crate) && !at(TokenKind::SelfValue) &&
         !at(TokenKind::Super)))
        return nullptr;
    const Stream before = here();
    const Path *name = path(true);
    const MacroRules *m = nullptr;
    if (!failed)
        m = find_macro(unit, *name, textual);
    if (m)
        for (const MacroRule &rule : m->rules)
            if (rule.use == use)
                return m;
    go_back(before);
    return nullptr;
}

/* at an attribute, without its #[ ]: whether it is a macro's.  A second one is
   among the tokens that the first is given */
bool Parser::item_attribute(Attributes &given)
{
    AttributeMacro made;
    made.at = current.at;
    made.macro = attribute_macro(MacroRule::Use::Attribute);
    if (!made.macro)
        return false;
    if (opens(current.kind)) {
        OwnedArray<Token> arguments;
        const uint32_t end = closing(position);
        for (uint32_t i = position + 1; i < end; i++)
            arguments.push_back(tokens[i]);
        made.arguments = unit.pool.list(arguments);
        skip_tree();
    }
    if (!given.macro.macro)
        given.macro = made;
    return true;
}

/* at an item with an attribute that is a macro's, or behind one that derives
   by it: at the first token the call becomes.  outside: what follows the
   item.  false: it cannot be expanded, which is reported */
bool Parser::enter_attribute(const Attributes &given, const AttributeMacro &by,
                             Stream &outside)
{
    const bool derives = by.use == MacroRule::Use::Derive;
    if (!derives) {
        const bool was_matching = matching;
        matching = true;
        skip_item();
        matching = was_matching;
    }
    OwnedArray<Token> call;
    Token delimiter = tokens[by.from];
    delimiter.at = by.at;
    delimiter.kind = TokenKind::LeftParenthesis;
    call.push_back(delimiter); /* (expand_rules() begins behind one) */
    if (!derives) {
        call.push_back(delimiter);
        for (const Token &t : by.arguments)
            call.push_back(t);
        delimiter.kind = TokenKind::RightParenthesis;
        call.push_back(delimiter);
    }
    for (uint32_t i = given.begins; i < position; i++) {
        bool is_given = i < by.from || i >= by.to;
        for (const AttributeMacro &other : given.derived_by)
            if (derives && i >= other.from && i < other.to)
                is_given = false;
        if (is_given)
            call.push_back(tokens[i]);
    }
    delimiter.kind = TokenKind::End;
    call.push_back(delimiter);
    outside = here();
    tokens = unit.pool.list(call);
    go_to(0);
    OwnedArray<Token> made;
    if (!expand_rules(*by.macro, by.use, tokens.count - 1, by.at, made)) {
        go_back(outside);
        return false;
    }
    tokens = unit.pool.list(made);
    go_to(0);
    nest();
    return true;
}

/* an item with its attributes, and what macros make of it */
void Parser::attributed_item()
{
    const Attributes given = attributes(Around::Module);
    Stream outside;
    if (given.is_left_out || matching) {
        item(given);
        return;
    }
    if (given.macro.macro) {
        if (!enter_attribute(given, given.macro, outside))
            return;
        while (!at(TokenKind::End))
            attributed_item();
        leave(outside);
        return;
    }
    item(given);
    for (const AttributeMacro &by : given.derived_by) {
        if (failed || !enter_attribute(given, by, outside))
            return;
        while (!at(TokenKind::End))
            attributed_item();
        leave(outside);
    }
}

} // namespace rust
