/*
 * case-match.h: [stmt.switch] which label of a switch a value of its
 * condition goes to: what constant evaluation and lowering both ask.
 */
#pragma once

#include "common/constant-arithmetic.h"
#include "context.h"

namespace cplusplus::sema2
{

/* [stmt.switch]/5: a visitor of each_case (model/statement.h): the label
   `known`, of the condition's type, matches (a GNU case range too), and the
   default label */
struct CaseMatch {
    const Context &context;
    FundamentalType type = FundamentalType::None;
    ConstantValue known;
    Optional<Statement> matched, fallback;

    void operator()(Statement label)
    {
        if (label.is_default()) {
            fallback = label;
            return;
        }
        ConstantValue low = *label.case_value();
        ConstantValue high = label.case_last().value_or(low);
        if (at_most(low, known) && at_most(known, high))
            matched = label;
    }
    bool at_most(ConstantValue x, ConstantValue y) const
    {
        return context.binary_value(BinaryOperator::LessEqual, x, type, y, type)
                   .value.low != 0;
    }
    /* where control goes; none: past the switch */
    Optional<Statement> target() const
    {
        if (matched)
            return matched;
        return fallback;
    }
};

} // namespace cplusplus::sema2
