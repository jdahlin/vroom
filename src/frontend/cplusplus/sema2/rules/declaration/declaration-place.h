/*
 * declaration-place.h: what a declaration is written in, [temp.pre].
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

class DeferredMembers;

/* [dcl.spec.auto]/2: a function parameter's placeholder */
struct PlaceholderParameter {
    SyntaxElement placeholder;
    bool pack = false;
};

/* [dcl.fct]/18: the placeholders of the function template whose declarator is
   analysed, and its template parameters, the last of them those invented for
   the placeholders of its parameters, `clause` */
struct AbbreviatedHead {
    SyntaxElement clause;
    const ScratchFrame<PlaceholderParameter> &placeholders;
    ScratchFrame<TemplateParameter> &parameters;
};

/* [temp.pre]: the template-heads and `template <>`s around a declaration.  An
   operation is given its own and never changes it: what it finds inside another
   head is an operation of its own.  A class's members and a function's body
   start from the defaults */
struct DeclarationPlace {
    /* [temp.mem]/1: the template-heads, the innermost first */
    Optional<const TemplateHeads &> heads;
    /* [dcl.fct]/18: the innermost's, of an abbreviated function template */
    Optional<const AbbreviatedHead &> abbreviated;
    /* [temp.expl.spec]/17: the "template <>"s of an explicit specialization,
       and the outermost of them */
    uint32_t specialization_heads = 0;
    SyntaxElement specialization_head;
    /* ... which declares a member template of a class template's
       specialization */
    bool specializes_member_template = false;
    /* [temp.explicit]/4: an explicit instantiation's, whose
       elaborated-type-specifier has a simple-template-id */
    bool explicit_instantiation = false;
    /* [temp.friend]/5: the first of the template-heads before the one of the
       member template declared (none: it is the only one) */
    SyntaxElement first_member_head;
    /* [class.mem]/6: in a class being defined: what waits for the outermost
       of them to be complete */
    Optional<DeferredMembers &> deferred;
};

} // namespace cplusplus::sema2
