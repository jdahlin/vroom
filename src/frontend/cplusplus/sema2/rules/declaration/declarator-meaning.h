/*
 * declarator-meaning.h: what a declarator declares, [dcl.meaning].
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"
#include "attributes.h"

namespace cplusplus::sema2
{

/* [dcl.meaning]: what a declarator declares, so far a name or "D1 ( )", a
   function of no parameters */
struct DeclaratorMeaning {
    SyntaxElement id; /* [dcl.meaning]/1: the declarator-id */
    /* [dcl.meaning]/4: the type the declarator gives its declarator-id;
       a function's return type when `function` */
    Type type;
    bool function = false; /* [dcl.fct]/1 */
    /* [class.ctor]/1: a constructor, which the declarator-id names
       (SyntaxFact::Constructor) */
    bool names_constructor = false;
    /* [dcl.fct]/3: a function's parameter-type-list */
    FunctionParameters parameters;
    /* [dcl.fct]/1: its cv-qualifier-seq, or its ref-qualifier without
       one, as written */
    SyntaxElement object_cv_written;
    /* [dcl.meaning]/1: the attribute-specifier-seq after a declarator-id
       that no parameters-and-qualifiers follows: of the entity, whose
       kind its declaration decides (entity_attributes) */
    SyntaxElement attributes;
    /* [ext:gnu_attributes]: what the declarator's attributes, and once
       entity_attributes has read them the declaration's, ask of it */
    AttributeEffects effects;

    /* [dcl.attr.grammar]/5: what the declaration's leading attributes
       appertain to for this declarator: a function, or a variable (of a
       class: `member`, a data member when not static) */
    AttributeSubject declared(bool member, bool static_) const
    {
        if (function || type.as_function_type())
            return AttributeSubject::Function;
        if (member && !static_)
            return AttributeSubject::DataMember;
        return AttributeSubject::Variable;
    }
    /* [dcl.fct]/2: `type` is a trailing-return-type's */
    bool trailing_return = false;
    /* [class.conv.fct]/1: ... an ill-formed one's, of a conversion function */
    Optional<Type> conversion_return;
    /* [dcl.fct]/21, [temp.param]/17: it declares a parameter pack */
    bool pack = false;
    /* [dcl.decl]/4: a function's trailing requires-clause */
    Optional<Expression> trailing_requires_clause;
};

/* [dcl.attr.grammar]/5: the attributes of the entity a declarator
   declares: its declaration's `leading` ones, those among the
   decl-specifiers (`specified`), those after its declarator-id and those
   after its declarator, `gnu`: `meaning` with what they ask for in its
   effects, and a machine mode's type */
Analysed<DeclaratorMeaning>
entity_attributes(Context &context, SyntaxElement leading,
                  const AttributeEffects &specified, SyntaxElement gnu,
                  DeclaratorMeaning meaning, AttributeSubject subject);

/* [namespace.def]/7: `name`, which no function of the namespace
   `context.scope()` matches, is declared by an inline one of its set too,
   where one may */
[[gnu::cold, gnu::noinline]] Checked
decided_in_inline_set(Context &context, SyntaxElement id, Name name);

} // namespace cplusplus::sema2
