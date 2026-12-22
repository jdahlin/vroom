/*
 * user-conversion.h: [class.conv] which user-defined conversion converts an
 * object (doc/PLAN-sema2.md): the conversion functions of its class and
 * the converting constructors of the class it is converted to, chosen by
 * overload resolution ([over.match.copy], [over.match.conv],
 * [over.match.ref]), and the call of the function chosen.
 */
#pragma once

#include "implicit-conversion-sequence.h"

namespace cplusplus::sema2
{

/* the user-defined conversion chosen, if one is viable; several of which
   none is best are ambiguous */
struct UserConversion {
    Optional<Function> function;
    bool ambiguous = false;
    /* [over.match.best]/2.2: "the standard conversion sequence from the
       return type of F1 to the destination type" (a constructor's: the
       identity) */
    ConversionSequence second;
};

/* [dcl.init.ref]/5.4.1: `f` is a conversion function of an lvalue (of an
   object, [impl.clang]: of whatever type) */
bool yields_lvalue(Function f);

class UserConversionRules
{
  public:
    /* `direct`: for direct-initialization, which considers the explicit
       ones too ([class.conv.fct]/2) */
    UserConversionRules(Context &context, bool direct)
        : context(context), direct(direct)
    {
    }
    /* [over.match.copy]: an object of class `to` from `a`, of another
       class or of none */
    Analysed<UserConversion> to_class(Expression a, Type to);
    /* [over.match.conv]: an object of type `to`, no class, from `a`, an
       object of a class */
    Analysed<UserConversion> to_value(Expression a, Type to);
    /* [over.match.ref]: the lvalue ([dcl.init.ref]/5.1.2), or the rvalue or
       function lvalue (/5.3.2), `to` is bound to directly, from `a`, an
       object of a class not reference-related to the type `to` refers to */
    Analysed<UserConversion> to_reference(Expression a, ReferenceType to);
    /* the conversion functions the object `a` of a class is converted by: a
       call of `f`, chosen */
    Analysed<Expression> converted(Expression a, Function f);
    /* [conv]/5: `a`, of a class, "contextually implicitly converted" to an
       integral or enumeration type: "the entity is searched for non-explicit
       conversion functions whose return type is cv T or reference to cv T
       such that T is allowed by the context.  There shall be exactly one
       such T."; none when no function yields such a type */
    struct ToIntegral {
        Optional<Expression> value;
        /* two of them, or (clang's words) an explicit one alone */
        bool several = false;
        Optional<Type> explicit_;
    };
    Analysed<ToIntegral> to_integral(Expression a);
    /* [over.call.object]/2: `a`, of a class, by its one non-explicit
       conversion function to a pointer or reference to function, whose
       "surrogate call function" is the only one a call finds; none: it has
       no such conversion function */
    Analysed<Optional<Expression>> to_function(Expression a);
    /* what a call of the conversion function `f` for `a` yields: its type and
       value category are what is read, it is no call of the program's */
    Analysed<Expression> result(Expression a, Function f);
    /* the type a conversion function yields, reference or not, cv apart */
    static Type yielded(Context &context, Function f);
    /* [class.conv.fct]/4: the conversion functions of `c`, and those of its
       base classes its own do not hide: functions and templates */
    Checked visible(Class c, OwnedArray<Declaration> &out);

  private:
    struct Candidate {
        Function function;
        ConversionSequence first;
        ConversionSequence second;
        bool by_constructor = false;
        /* (none is best among the constructors) */
        bool ambiguous = false;
    };
    enum class Yields : uint8_t { Value, Lvalue, Rvalue };
    /* the conversion functions of `a`'s class that yield what a standard
       conversion sequence converts to `to`, appended to `candidates` */
    Checked functions(Expression a, Type to, Yields yields,
                      OwnedArray<Candidate> &candidates);
    Analysed<UserConversion> best(const OwnedArray<Candidate> &candidates);
    Analysed<bool> better(const Candidate &a, const Candidate &b);
    Checked deduced_return(Location at, Function f);
    Context &context;
    bool direct;
};

} // namespace cplusplus::sema2
