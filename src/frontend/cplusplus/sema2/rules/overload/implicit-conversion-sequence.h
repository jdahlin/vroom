/*
 * implicit-conversion-sequence.h: [over.best.ics] Implicit conversion
 * sequences and [over.ics.rank] their ranking (doc/PLAN-sema2.md), ported
 * from sema/overload/: what overload resolution compares.  The
 * conversion rules classify each conversion (ConversionRules::sequence);
 * the chosen function's sequences are what initialization applies to the
 * arguments ([expr.call]/7), after.
 */
#pragma once

#include "../conversion/standard-conversions.h"

namespace cplusplus::sema2
{

/* [dcl.init.ref]/4: "T1 is a base class of T2": class `to` a base class of
   class `from` */
bool derived_to_base(Type from, Type to);

/* [impl.clang]: a string-literal converted to a pointer to
   its character type without const, which no standard conversion does and
   clang allows with a warning */
bool writable_string(Expression argument, Type to);

struct UserConversion;

struct ConversionSequence {
    /* [over.best.ics]: none (the candidate is not viable,
       [over.match.viable]/3), a standard conversion sequence, a
       user-defined one ([over.ics.user]: by a constructor or an
       aggregate's initialization; the ambiguous conversion sequence too)
       or an ellipsis conversion sequence ([over.ics.ellipsis]) */
    enum class Form : uint8_t { Bad, Standard, User, Ellipsis };
    Form form = Form::Bad;
    /* the conversion the sequence makes and its rank, as the conversion
       rules classified it: what initialization applies to the argument
       when the function is chosen */
    StandardConversion conversion;
    /* a reference binding ([over.ics.ref]): to an rvalue reference, to an
       rvalue (a temporary too), to a function lvalue */
    bool reference = false;
    bool rvalue_reference = false;
    bool binds_rvalue = false;
    bool function_lvalue = false;
    /* [over.ics.rank]/3.2.3: an implicit object parameter of a function
       declared without a ref-qualifier */
    bool plain_object = false;
    /* [over.match.best]/1: a static member function's implicit object
       argument: its sequence is neither better nor worse than another's */
    bool static_object = false;
    /* [dcl.init.ref]/5.4.2: the reference is bound to a temporary of the
       converted argument, not directly to it */
    bool temporary = false;
    /* [over.ics.user]/1: the constructor (none: an aggregate initialized,
       or an ambiguous conversion sequence) */
    Optional<Function> by;
    bool ambiguous = false;
    /* [over.ics.rank]/3.1: a list converted to a std::initializer_list */
    bool to_initializer_list = false;
    /* ... converted to an array: how many elements it initializes */
    Optional<uint64_t> listed;
    /* the type converted to: the parameter's, cv-unqualified, or the
       type a reference refers to */
    Type target = Type::fundamental(FundamentalType::Void);
    /* of the second standard conversion after a conversion function: the
       type it yields (otherwise two sequences convert one argument) */
    Optional<Type> source;

    /* the identity conversion: none but lvalue transformations
       ([over.ics.rank]/3.2.1) */
    bool identity() const
    {
        return conversion.operation == ConversionKind::Identity;
    }
};

class ConversionSequenceRules
{
  public:
    explicit ConversionSequenceRules(Context &context) : context(context)
    {
    }
    /* [over.best.ics]/3: "The implicit conversion sequence is the one
       required to convert the argument expression to the type of the
       parameter" */
    Analysed<ConversionSequence> implicit(Expression argument, Type parameter);
    /* [temp.inst]/2: the classes a conversion from `from` to `to`
       inspects, completed */
    Checked complete_inspected(Type from, Type to, Location at);
    /* [over.match.funcs]/4: the implied object argument `object` (a
       glvalue of class type) to the implicit object parameter of the
       non-static member function `function`, "lvalue reference to cv X" or
       of the ref-qualifier && "rvalue reference to cv X" */
    /* `introduction`: the using-declaration that brought `function` */
    ConversionSequence
    implicit_object(Expression object, Function function,
                    Optional<Declaration> introduction = none_value);
    /* [over.ics.rank]: -1 when `a` is the better conversion sequence, 1
       when `b` is, 0 when they are indistinguishable */
    int compare(const ConversionSequence &a, const ConversionSequence &b);
    /* [conv.fctptr]/1: `from` is a pointer to a noexcept function and
       `to` the pointer to the potentially-throwing one */
    bool function_pointer_convertible(Type from, Type to);
    /* [over.best.ics]/4: user-defined conversion sequences are considered */
    bool user_defined = true;
    /* [over.match.copy]/1.2 before C++17: the explicit conversion functions
       are candidates too, for the parameter of T's constructor that copies
       in the direct-initialization of a T */
    bool explicit_too = false;

  private:
    /* [over.ics.list]: `list`, a BracedList, to `to`, no reference
       (list-conversion-sequence.cpp) */
    Analysed<ConversionSequence> list(Expression list, Type to);
    Analysed<ConversionSequence> list_elements(Expression list, Type to,
                                               Type element, bool with_empty);
    Analysed<ConversionSequence> list_object(Expression list, Type to);
    /* [over.ics.user]: `argument` to `to` by a constructor or a conversion
       function; to a reference, one bound directly to the result of a
       conversion function */
    Analysed<ConversionSequence> user(Expression argument, Type to);
    static Analysed<ConversionSequence>
    by_user(const Analysed<UserConversion> &chosen);
    Analysed<ConversionSequence> standard(Expression argument, Type to);
    Analysed<ConversionSequence> reference(Expression argument,
                                           ReferenceType reference);
    static int compare_sources(const ConversionSequence &a,
                               const ConversionSequence &b);
    int compare_standard(const ConversionSequence &a,
                         const ConversionSequence &b);
    Context &context;
    /* [over.best.ics]/4: inside a user-defined conversion, where another
       is not considered */
    bool nested = false;
};

} // namespace cplusplus::sema2
