/*
 * built-in-candidates.h: [over.built] the built-in operators as candidates
 * for operands of class type, which conversion functions convert
 * (doc/PLAN-sema2.md).
 *
 * /1: "These candidate functions participate in the operator overload
 * resolution process as described in [over.match.oper] and are used for no
 * other purpose."  The subclause lists them for every type; those formed
 * here are the ones that can be the best.
 */
#pragma once

#include "user-conversion.h"

#include <array>

namespace cplusplus::sema2
{

class BuiltInCandidates
{
  public:
    /* the operands `left op right`; `right` none: a unary operator (a
       postfix ++ or -- has the operand 0) */
    BuiltInCandidates(Context &context, PreprocessingOpOrPunc op,
                      Expression left, Optional<Expression> right)
        : context(context), op(op), left(left), right(right), ranking(context)
    {
    }
    /* the best of them */
    struct Chosen {
        /* a parameter type an operand; void: no candidate is viable */
        std::array<Type, 2> types;
        bool ambiguous;
    };
    Analysed<Chosen> best();
    /* [over.match.oper]/11: "If a built-in candidate is selected by overload
       resolution, the operands of class type are converted to the types of
       the corresponding parameters of the selected operation function,
       except that the second standard conversion sequence of a user-defined
       conversion sequence ([over.ics.user]) is not applied." `operand`,
       the first when `first` */
    Analysed<Expression> converted(const Chosen &chosen, Expression operand,
                                   bool first);

  private:
    /* what an operand gives the candidates, each type once */
    struct Operand {
        /* the promoted arithmetic types it converts to best */
        OwnedArray<Type> arithmetic;
        OwnedArray<Type> pointers;
        OwnedArray<Type> member_pointers;
        /* [ext:gnu_vector_size] */
        OwnedArray<Type> vectors;
        OwnedArray<Type> enumerations;
        /* references to the arithmetic and pointer objects it designates */
        OwnedArray<Type> objects;
        bool null_pointer = false;
        /* every promoted arithmetic type may be as good a match: from a
           conversion function template, or from several conversion functions,
           whose conversions do not compare ([over.best.ics]/10) */
        bool any_arithmetic = false;
    };
    using Candidate = std::array<Type, 2>;
    Checked types_of(Expression operand, Operand &types);
    void add_types(Expression value, Operand &types);
    void add_promoted(Operand &types);
    void add(Type first, Type second);
    void unary(const Operand &operand);
    void binary(const Operand &l, const Operand &r);
    void same_type(const Operand &l, const Operand &r);
    void pointer_types(const Operand &l, const Operand &r,
                       ScratchFrame<Type> &types);
    void pointer_arithmetic(const Operand &l, const Operand &r, bool assigns);
    void member_access(const Operand &l, const Operand &r);
    void conditional(const Operand &l, const Operand &r);
    Context &context;
    PreprocessingOpOrPunc op;
    Expression left;
    Optional<Expression> right;
    ConversionSequenceRules ranking;
    OwnedArray<Candidate> candidates;
};

} // namespace cplusplus::sema2
