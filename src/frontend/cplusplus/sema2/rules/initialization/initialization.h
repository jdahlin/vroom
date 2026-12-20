/*
 * initialization.h: the rules of [dcl.init] (doc/PLAN-sema2.md).
 */
#pragma once

#include "../../context/context.h"
#include "../../syntax/syntax.h"

namespace cplusplus::sema2
{

/* [dcl.init]/15: what copy-initialization initializes: a variable, a
   function's return object or a parameter from a call's argument, which
   names it in the diagnostic when no conversion exists: the
   declarator-id or the callee's identifier as written (its location and
   name are found only for a diagnostic: nothing is looked up on the way
   to success) */
struct InitializedEntity {
    enum class Kind : uint8_t { Variable, Return, Argument };
    Kind kind;
    SyntaxElement written;
};

class InitializationRules
{
  public:
    explicit InitializationRules(Context &context) : context(context)
    {
    }
    /* initializing `entity`: what a diagnostic of no conversion names */
    InitializationRules(Context &context, InitializedEntity entity)
        : context(context), entity(entity)
    {
    }
    /* [dcl.init]/15: "The initialization that occurs in the = form of a
       brace-or-equal-initializer or condition, as well as in argument
       passing, function return, ... is called copy-initialization":
       an object of type `destination` from the expression `initializer`;
       the value it is initialized with */
    /* [expr.const]/11: a prvalue that is a constant expression */
    /* (none: a call, whose constant evaluation is not analysed yet) */
    Analysed<bool> is_constant(Expression prvalue);
    /* [expr.const]/11: its value, when it is a constant expression */
    Analysed<Optional<uint64_t>> constant_value(Expression prvalue);
    Analysed<Expression> copy_initialize(Type destination,
                                         Expression initializer);
    /* [dcl.init.ref]/5: a reference of type `reference` bound to
       `initializer`: the glvalue it refers to */
    Analysed<Expression> bind_reference(ReferenceType reference,
                                        Expression initializer);

    /* [dcl.init]/16: an object of type `destination` from the initializer
       as written (a brace-or-equal-initializer or ( expression-list )) */
    Analysed<Expression> initialize(Type destination, SyntaxElement written);
    /* [conv.array], [conv.func], [conv.lval]: `e` as a prvalue, an array
       or a function as a pointer */
    Analysed<Expression> pointer_value(Expression e);

  private:
    Analysed<Expression> prvalue(Expression e);
    Analysed<Expression> converted_value(Type destination,
                                         Expression initializer);
    Analysed<Expression> pointer_conversion(Type declared, PointerType pointer,
                                            Expression initializer);
    /* [dcl.init]/17.9: no standard conversion sequence converts the
       initializer to the destination type, diagnosed as clang does */
    [[gnu::cold, gnu::noinline]] Failed no_conversion(Type destination,
                                                      Expression initializer);
    [[gnu::cold, gnu::noinline]] void
    function_mismatch(DiagnosticText &message, Type destination, Type source);
    /* [impl.clang] -Wconstant-conversion: a constant initializer whose
       value the integral conversion `converted` changes */
    [[gnu::cold, gnu::noinline]] void warn_changed_value(Type destination,
                                                         Expression initializer,
                                                         Expression converted);
    /* [expr.const]: the value of a constant expression, reporting what
       is not analysed yet (or, silent, giving no value for it) */
    enum class Report : uint8_t { Refusals, Nothing };
    Analysed<Optional<uint64_t>> evaluate(Expression prvalue, Report report);
    Analysed<Optional<uint64_t>>
    refuse(Report report, Location at, const char *subclause, const char *what);
    Context &context;
    InitializedEntity entity{.kind = InitializedEntity::Kind::Variable,
                             .written = {}};
};

} // namespace cplusplus::sema2
