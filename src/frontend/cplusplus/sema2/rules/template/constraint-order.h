/*
 * constraint-order.h: [temp.constr.order] which of two templates is more
 * constrained (doc/PLAN-sema2.md, "Templates").
 */
#pragma once

#include "../../context/context.h"

namespace cplusplus::sema2
{

/* [temp.constr.op]/2, /3: a conjunction or disjunction of a
   constraint-expression, its operands, as Logical or (of a type-dependent
   operand) Dependent nodes keep them */
struct Connective {
    bool and_ = false;
    Expression left, right;
};
Optional<Connective> connective(Expression e);

class ConstraintOrder
{
  public:
    explicit ConstraintOrder(Context &context) : context(context)
    {
    }
    /* /3, of two templates whose parameters correspond */
    bool more_constrained(Template a, Template b);
    /* /2, of templates of any depths */
    bool at_least_as_constrained(Template a, Template b);
    /* ... of two functions that are no templates, by their trailing
       requires-clauses */
    bool more_constrained(Function a, Function b);
    /* ... of two constraint-expressions of templates of `depth` */
    bool more_constrained(Expression a, Expression b, uint16_t depth);
    /* [over.match.best]/2.6 of non-template functions "with the same
       parameter-type-lists": negative when `a` is the better, 0 for
       neither */
    int compare(Function a, Function b);
    /* the one of `functions` more constrained than each other; none when
       there is no such one */
    Optional<Function> most_constrained(CheckedSpan<const Function> functions);

  private:
    struct Form {
        enum class Kind : uint8_t { Atom, Conjunction, Disjunction };
        Kind kind = Kind::Atom;
        /* its operands; an atom's number */
        uint32_t left = 0, right = 0;
        ExpressionIndex atom;
        /* the arguments its expression's parameters stand for (none: they
           are the template's own) */
        Optional<uint32_t> mapping;
    };
    struct Mapping {
        uint32_t first = 0, count = 0;
    };
    uint32_t normalize(Expression e, uint16_t depth,
                       Optional<uint32_t> mapping);
    Optional<uint32_t> map(Expression e, uint16_t depth,
                           Optional<uint32_t> mapping);
    bool identical(const Form &a, const Form &b);
    bool subsumes(uint32_t p, uint32_t q);
    uint32_t atom_number(const Form &atom);
    bool satisfied(uint32_t form, bool unknown) const;
    Optional<uint32_t> unassigned(uint32_t form) const;
    bool entails(uint32_t p, uint32_t q);

    Context &context;
    OwnedArray<Form> forms;
    OwnedArray<Mapping> mappings;
    OwnedArray<TemplateArgument> arguments;
    /* the distinct atomic constraints, by number, and the values that the
       search of `entails` has given them */
    enum class Truth : uint8_t { Unknown, False, True };
    OwnedArray<Form> atoms;
    OwnedArray<Truth> assigned;
};

} // namespace cplusplus::sema2
