/*
 * constraint-order.h: [temp.constr.order] which of two templates is more
 * constrained (doc/PLAN-sema.md, "Templates").
 */
#pragma once

namespace cplusplus::sema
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
        /* its operands; an atom's number, and in `atoms` its form */
        uint32_t left = 0, right = 0;
        ExpressionIndex atom;
        /* the arguments its expression's parameters stand for (none: they
           are the template's own) */
        Optional<uint32_t> mapping;
    };
    struct Mapping {
        uint32_t first = 0, count = 0;
    };
    /* the normal form made of a concept's constraint with a mapping */
    struct Normalized {
        ExpressionIndex constraint;
        uint32_t mapping = 0, form = 0;
    };
    /* (a constraint compared has none: it is not ordered) */
    bool no_normal_form = false;
    /* the concept-ids whose concepts are being normalized */
    OwnedArray<Location> normalizing;
    /* a constraint, of a template of `depth` */
    struct Ordered {
        Expression expression;
        uint16_t depth = 0;
    };
    bool ordered_before(const Ordered &a, const Ordered &b);
    uint32_t normalize(Expression e, uint16_t depth,
                       Optional<uint32_t> mapping);
    Optional<uint32_t> map(Expression e, uint16_t depth,
                           Optional<uint32_t> mapping);
    bool identical(const Form &a, const Form &b);
    bool subsumes(uint32_t p, uint32_t q);
    uint32_t atom_number(const Form &atom);
    enum class Truth : uint8_t { Unknown, False, True };
    /* that a form is to have a value */
    struct Goal {
        uint32_t form = 0;
        bool value = false;
    };
    /* a choice being tried: what was given before it, and whether its
       second operand is the one tried now */
    struct Branch {
        Goal choice;
        uint32_t trail = 0, choices = 0, required = 0;
        bool second = false;
    };
    static Truth truth(bool value)
    {
        if (value)
            return Truth::True;
        return Truth::False;
    }
    static uint8_t bit(bool value)
    {
        if (value)
            return 2;
        return 1;
    }
    bool given(Goal goal) const
    {
        return required[goal.form] & bit(goal.value);
    }
    /* [temp.constr.order]: the search for atoms' values that satisfy one
       form and not another */
    bool require(Goal goal);
    void forget(uint32_t kept);
    void operands_of(uint32_t form, Form::Kind kind,
                     ScratchFrame<uint32_t> &operands);
    void evaluate();
    bool propagate();
    bool met(Goal choice) const;
    bool falsifiable();

    Context &context;
    OwnedArray<Form> forms;
    OwnedArray<Mapping> mappings;
    OwnedArray<TemplateArgument> arguments;
    OwnedArray<Normalized> normalized;
    /* the distinct atomic constraints, by number, and the values that the
       search has given them; the atoms given one, in order; per form the
       values required of it (a bit each), and those given, in order; the
       goals that either operand can meet; each form's value by the
       atoms' */
    OwnedArray<Form> atoms;
    OwnedArray<Truth> assigned;
    OwnedArray<uint32_t> trail;
    OwnedArray<uint8_t> required;
    OwnedArray<Goal> required_trail;
    OwnedArray<Goal> choices;
    /* (`require`'s and `operands_of`'s work, and `falsifiable`'s) */
    OwnedArray<Goal> goals;
    OwnedArray<Branch> branches;
    OwnedArray<Truth> values;
    /* the forms `operands_of` has passed */
    OwnedArray<bool> seen;
};

} // namespace cplusplus::sema
