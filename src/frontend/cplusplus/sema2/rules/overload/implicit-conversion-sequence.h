/*
 * implicit-conversion-sequence.h: [over.best.ics] Implicit conversion
 * sequences and [over.ics.rank] their ranking (doc/PLAN-sema2.md), ported
 * from sema/overload/: what overload resolution compares.  They only
 * classify: the chosen function's parameters are initialized from the
 * arguments by the initialization rules, after.
 */
#pragma once

#include "../conversion/standard-conversions.h"

namespace cplusplus::sema2
{

struct ConversionSequence {
    /* [over.best.ics]: none (the candidate is not viable,
       [over.match.viable]/3), a standard conversion sequence or an
       ellipsis conversion sequence ([over.ics.ellipsis]); user-defined
       ones need classes, which are refused before one is formed */
    enum class Form : uint8_t { Bad, Standard, Ellipsis };
    Form form = Form::Bad;
    /* the conversion of the third group of [conv]/1 or [conv.qual] the
       sequence makes, as the conversion rules classified it (Identity:
       none but lvalue transformations) */
    ConversionKind operation = ConversionKind::Identity;
    ConversionRank rank = ConversionRank::ExactMatch;
    /* the identity conversion: none but lvalue transformations
       ([over.ics.rank]/3.2.1) */
    bool identity = true;
    /* [conv.prom]/4: a promotion of an enumeration whose underlying type
       is fixed to that type ([over.ics.rank]/4.2) */
    bool to_fixed_underlying = false;
    /* [conv.bool] from a pointer ([over.ics.rank]/4.1) */
    bool pointer_to_bool = false;
    /* to cv void* ([conv.ptr]/2), with a qualification adjustment after
       it ([over.ics.rank]/3.2.1) */
    bool to_void_pointer = false;
    bool qualification_after = false;
    /* a reference binding ([over.ics.ref]): to an rvalue reference, to an
       rvalue (a temporary too), to a function lvalue */
    bool reference = false;
    bool rvalue_reference = false;
    bool binds_rvalue = false;
    bool function_lvalue = false;
    /* the type converted to: the parameter's, cv-unqualified, or the
       type a reference refers to */
    Type target = Type::fundamental(FundamentalType::Void);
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
    /* [over.match.funcs]/4: the implied object argument `object` (a
       glvalue of class type) to the implicit object parameter of the
       non-static member function `function`, "lvalue reference to cv X" */
    ConversionSequence implicit_object(Expression object, Function function);
    /* [over.ics.rank]: -1 when `a` is the better conversion sequence, 1
       when `b` is, 0 when they are indistinguishable */
    int compare(const ConversionSequence &a, const ConversionSequence &b);

  private:
    Analysed<ConversionSequence> standard(Expression argument, Type to);
    Analysed<ConversionSequence> reference(Expression argument,
                                           ReferenceType reference);
    Analysed<ConversionSequence> pointer(Expression argument, Type from,
                                         Type to, ConversionSequence s);
    int compare_standard(const ConversionSequence &a,
                         const ConversionSequence &b);
    /* [conv.fctptr]/1: `from` is a pointer to a noexcept function and
       `to` the pointer to the potentially-throwing one */
    bool function_pointer_convertible(Type from, Type to);
    Context &context;
};

} // namespace cplusplus::sema2
