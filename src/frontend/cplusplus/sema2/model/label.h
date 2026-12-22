/*
 * label.h: [stmt.label] a function's labels (doc/PLAN-sema2.md).
 */
#pragma once

#include "location.h"
#include "scope.h"

namespace cplusplus::sema2
{

/* [stmt.label]/1: "The scope of a label is the function in which it
   appears.", of one a __label__ declares its block ([ext:gnu_local_labels]):
   labels are found apart from every other name ("Labels have their own
   name space and do not interfere with other identifiers") */
class Label : public Handle<LabelIndex>
{
    SEMA2_HANDLE_OPTIONAL(Label)
    Label(const Storage &storage, LabelIndex record)
        : Handle<LabelIndex>(storage, record)
    {
    }
    Name name() const;
    /* where it is declared: the labeled statement, or before that the
       first use of it */
    Location where() const;
    /* the scope its labeled statement is in; none: not met (yet) */
    Optional<Scope> scope() const;
    /* the declarations made before its labeled statement precede this */
    DeclarationIndex declared_before() const;
    /* a goto, an asm goto or && names it */
    bool is_used() const;
    /* [ext:gnu_labels_as_values]: && names it */
    bool address_taken() const;
};

} // namespace cplusplus::sema2
