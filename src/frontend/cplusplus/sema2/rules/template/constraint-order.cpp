/*
 * constraint-order.cpp: [temp.constr.order] the partial ordering of
 * templates by their constraints, over their normal forms
 * ([temp.constr.normal]).
 *
 * A normal form is a tree of conjunctions and disjunctions over atomic
 * constraints.  An atomic constraint is an expression and its parameter
 * mapping ([temp.constr.atomic]/1): here the expression as its concept (or
 * the template itself) wrote it, and the arguments of the concept-id it
 * was reached through, in terms of the constrained template's parameters.
 */

#include "templates.h"
#include "constraint-order.h"
#include "../../context/unexpanded.h"

namespace cplusplus::sema2
{

/* [temp.constr.normal]/1 */
uint32_t ConstraintOrder::normalize(Expression e, uint16_t depth,
                                    Optional<uint32_t> mapping)
{
    /* /1.1: "The normal form of an expression ( E ) is the normal form of
       E." (the tree has no parentheses); /1.2, /1.3 */
    if (auto parts = connective(e)) {
        Form form{.kind = Form::Kind::Disjunction,
                  .left = normalize(parts->left, depth, mapping),
                  .right = normalize(parts->right, depth, mapping),
                  .atom = e.index(),
                  .mapping = mapping};
        if (parts->and_)
            form.kind = Form::Kind::Conjunction;
        forms.append(form);
        return forms.size() - 1;
    }
    /* /1.4: of a concept-id, the concept's own, its arguments substituted
       into the parameter mappings */
    if (e.kind() == ExpressionKind::VariableTemplateId) {
        Specialization written = context.specialization(e.written_variable());
        Template concept_ = written.of();
        Optional<Declaration> pattern = concept_.pattern();
        if (concept_.is_concept() && pattern && pattern->as_variable() &&
            pattern->as_variable()->initializer()) {
            Expression constraint = *pattern->as_variable()->initializer();
            if (Optional<uint32_t> inner = map(e, depth, mapping))
                return normalize(constraint, concept_.depth(), inner);
        }
    }
    /* /1.5: "The normal form of any other expression E is the atomic
       constraint whose expression is E and whose parameter mapping is the
       identity mapping." */
    Form atom{.kind = Form::Kind::Atom, .atom = e.index(), .mapping = mapping};
    atom.left = atom_number(atom);
    forms.append(atom);
    return forms.size() - 1;
}

/* the arguments of the concept-id `e`, written in a template of `depth`
   whose parameters are `mapping`'s (none: one is invalid with them, for
   which "the program is ill-formed, no diagnostic is required", /1.4) */
Optional<uint32_t> ConstraintOrder::map(Expression e, uint16_t depth,
                                        Optional<uint32_t> mapping)
{
    ScratchFrame<TemplateArgument> made(context.scratch);
    bool invalid = false;
    if (mapping) {
        Diagnostics::Trap trap(context);
        const Mapping &outer = mappings[*mapping];
        Substitution substitution(
            context, e.where(), depth,
            CheckedSpan<const TemplateArgument>(arguments.data() + outer.first,
                                                outer.count));
        auto valid =
            substitution.substituted_arguments(e.written_variable(), made);
        /* (refused, and reported: no second refusal for the arguments) */
        if (!valid && valid.unsupported())
            return none_value;
        invalid = !valid || !*valid;
    } else {
        for (TemplateArgument argument :
             context.specialization(e.written_variable()).arguments())
            made.append(argument);
    }
    if (invalid) {
        context.not_yet(e.where(), "temp.constr.normal",
                        "a concept-id whose arguments are invalid in the "
                        "constraint's normal form");
        return none_value;
    }
    mappings.append({.first = arguments.size(), .count = made.size()});
    for (TemplateArgument argument : made)
        arguments.append(argument);
    return mappings.size() - 1;
}

/* [temp.constr.atomic]/2: "Two atomic constraints, e1 and e2, are
   identical if they are formed from the same appearance of the same
   expression and if, given a hypothetical template A whose
   template-parameter-list consists of template-parameters corresponding
   and equivalent to those mapped by the parameter mappings of the
   expression, a template-id naming A whose template-arguments are the
   targets of the parameter mapping of e1 is the same as a template-id
   naming A whose template-arguments are the targets of the parameter
   mapping of e2" */
bool ConstraintOrder::identical(const Form &a, const Form &b)
{
    if (!(a.atom == b.atom))
        return false;
    if (!a.mapping || !b.mapping)
        return !a.mapping && !b.mapping;
    const Mapping &ma = mappings[*a.mapping];
    const Mapping &mb = mappings[*b.mapping];
    if (ma.count != mb.count)
        return false;
    /* ("those mapped": the ones the expression names) */
    UnexpandedPacks named;
    named.every = true;
    unexpanded_packs(context, context.expression(a.atom), named);
    OwnedArray<bool> mapped;
    for (uint32_t i = 0; i < ma.count; i++)
        mapped.append(false);
    for (const UnexpandedPack &one : named)
        if (one.parameter && one.parameter->index < ma.count)
            mapped[one.parameter->index] = true;
    TemplateRules rules(context);
    for (uint32_t i = 0; i < ma.count; i++)
        if (mapped[i] &&
            rules.equivalent(arguments[ma.first + i],
                             arguments[mb.first + i]) != Equivalence::Same)
            return false;
    return true;
}

/* the number of the atomic constraints identical to `atom`, or a new one's */
uint32_t ConstraintOrder::atom_number(const Form &atom)
{
    for (uint32_t i = 0; i < atoms.size(); i++)
        if (identical(atoms[i], atom))
            return i;
    atoms.append(atom);
    return atoms.size() - 1;
}

/* whether the form is satisfied when its atoms are as `assigned`, those
   without a value there `unknown` */
bool ConstraintOrder::satisfied(uint32_t form, bool unknown) const
{
    const Form &of = forms[form];
    switch (of.kind) {
    case Form::Kind::Atom:
        if (assigned[of.left] == Truth::Unknown)
            return unknown;
        return assigned[of.left] == Truth::True;
    case Form::Kind::Conjunction:
        return satisfied(of.left, unknown) && satisfied(of.right, unknown);
    case Form::Kind::Disjunction:
        break;
    }
    return satisfied(of.left, unknown) || satisfied(of.right, unknown);
}

/* the first atom of the form without a value (none: all have one) */
Optional<uint32_t> ConstraintOrder::unassigned(uint32_t form) const
{
    const Form &of = forms[form];
    if (of.kind == Form::Kind::Atom) {
        if (assigned[of.left] == Truth::Unknown)
            return of.left;
        return none_value;
    }
    if (auto found = unassigned(of.left))
        return found;
    return unassigned(of.right);
}

/*
 * [temp.constr.order]/1: "A constraint P subsumes a constraint Q if and
 * only if, for every disjunctive clause Pi in the disjunctive normal form
 * of P, Pi subsumes every conjunctive clause Qj in the conjunctive normal
 * form of Q", and those when an atom of Pi subsumes one of Qj.
 * Neither normal form is made (each can be exponential).  Without negation
 * that is: Q is satisfied by every choice of satisfied atoms that satisfies
 * P.  A choice that does not is searched for, atom by atom, leaving what
 * the values given so far decide.
 */
bool ConstraintOrder::entails(uint32_t p, uint32_t q)
{
    if (!satisfied(p, true) || satisfied(q, false))
        return true;
    if (satisfied(p, false) || !satisfied(q, true))
        return false;
    uint32_t atom = *unassigned(p);
    bool holds = true;
    for (Truth value : {Truth::False, Truth::True}) {
        assigned[atom] = value;
        holds = holds && entails(p, q);
    }
    assigned[atom] = Truth::Unknown;
    return holds;
}

bool ConstraintOrder::subsumes(uint32_t p, uint32_t q)
{
    while (assigned.size() < atoms.size())
        assigned.append(Truth::Unknown);
    return entails(p, q);
}

/* [temp.constr.order]/2: "A declaration D1 is at least as constrained as
   a declaration D2 if D1 and D2 are both constrained declarations and
   D1's associated constraints subsume those of D2; or D2 has no
   associated constraints"; /3: "more constrained than another
   declaration D2 when D1 is at least as constrained as D2, and D2 is not
   at least as constrained as D1" */
bool ConstraintOrder::more_constrained(Template a, Template b)
{
    Optional<Expression> ca = a.constraint();
    Optional<Expression> cb = b.constraint();
    if (!ca)
        return false;
    if (!cb)
        return true;
    uint32_t p = normalize(*ca, a.depth(), none_value);
    uint32_t q = normalize(*cb, b.depth(), none_value);
    return subsumes(p, q) && !subsumes(q, p);
}

bool ConstraintOrder::at_least_as_constrained(Template a, Template b)
{
    Optional<Expression> ca = a.constraint();
    Optional<Expression> cb = b.constraint();
    if (!cb)
        return true;
    if (!ca)
        return false;
    Restore<Optional<Context::Depths>> compared(context.equivalent_depths,
                                                context.equivalent_depths);
    if (a.depth() != b.depth())
        context.equivalent_depths =
            Context::Depths{.a = a.depth(), .b = b.depth()};
    /* (a's atoms are numbered first, so that b's are compared with them in
       the order of the depths) */
    uint32_t p = normalize(*ca, a.depth(), none_value);
    uint32_t q = normalize(*cb, b.depth(), none_value);
    return subsumes(p, q);
}

bool ConstraintOrder::more_constrained(Expression a, Expression b,
                                       uint16_t depth)
{
    uint32_t p = normalize(a, depth, none_value);
    uint32_t q = normalize(b, depth, none_value);
    return subsumes(p, q) && !subsumes(q, p);
}

Optional<Function>
ConstraintOrder::most_constrained(CheckedSpan<const Function> functions)
{
    Optional<Function> best;
    for (Function f : functions)
        if (!best || more_constrained(f, *best))
            best = f;
    /* (the order is partial: the last one taken against all) */
    for (Function f : functions)
        if (!(f == *best) && !more_constrained(*best, f))
            return none_value;
    return best;
}

int ConstraintOrder::compare(Function a, Function b)
{
    if ((!a.trailing_requires_clause() && !b.trailing_requires_clause()) ||
        a.specialization() || b.specialization() ||
        !a.parameters().same_types(b.parameters()))
        return 0;
    return static_cast<int>(more_constrained(b, a)) -
           static_cast<int>(more_constrained(a, b));
}

bool ConstraintOrder::more_constrained(Function a, Function b)
{
    Optional<Expression> ca = a.trailing_requires_clause();
    Optional<Expression> cb = b.trailing_requires_clause();
    if (!ca)
        return false;
    if (!cb)
        return true;
    uint32_t p = normalize(*ca, 0, none_value);
    uint32_t q = normalize(*cb, 0, none_value);
    return subsumes(p, q) && !subsumes(q, p);
}

} // namespace cplusplus::sema2
