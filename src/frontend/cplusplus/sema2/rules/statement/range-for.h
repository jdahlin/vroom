/*
 * range-for.h: [stmt.ranged] the statement a range-based for statement is
 * equivalent to, made once its for-range-initializer has a type: where it
 * is written, or at instantiation.
 */
#pragma once

#include "../../context/context.h"
#include "../declaration/declarations.h"

namespace cplusplus::sema2
{

/* The statement's own scope is entered before begin(), the loop's body's
   before element(); the statement controlled is analysed (or substituted)
   between element() and statement() */
class RangeForRules
{
  public:
    RangeForRules(Context &context, Location where)
        : context(context), where(where)
    {
    }
    /* the variables range, begin and end, of the for-range-initializer
       `initializer`, the condition and the increment */
    Checked begin(Expression initializer);
    /* whether the statement over `initializer` waits for instantiation: its
       begin() or end() has a return type deduced from a templated body */
    Analysed<bool> ends_wait(Expression initializer);
    /* the for-range-declaration's variable, initialized with *begin */
    Analysed<Variable> element(const NamedDeclaration &declared);
    /* [dcl.struct.bind]: ... that of an identifier-list, `declared` the type
       it is declared with */
    Checked bindings(Location at, Type declared,
                     const ScratchFrame<DeclarationRules::BoundName> &names);
    /* the whole, of `init` (the init-statement) and `body`; the variables
       are those of the scope entered before element() */
    Statement statement(Location at, Optional<Statement> init, Statement body);

  private:
    Analysed<Variable> exposition(Expression initializer, Type type);
    Checked array_ends(Expression object, ArrayType array);
    Expression element_size(Location at, Type element);
    Checked class_ends(Expression object, Class c);
    Checked associated_ends(Expression object);
    Analysed<Expression> member_end(Name name, LookupResult found);
    Analysed<Expression> associated_end(Name name);
    Checked ends(Analysed<Expression> begin_expr,
                 Analysed<Expression> end_expr);
    Expression named(Variable variable);

    Context &context;
    /* where the for-range-initializer is: the place of what is made of it */
    Location where;
    Optional<Variable> range, first, last;
    Optional<Expression> condition, increment;
};

} // namespace cplusplus::sema2
