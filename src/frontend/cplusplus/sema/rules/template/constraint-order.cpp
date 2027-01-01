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
module;

#include <stdint.h>

module cplusplus;

import :internal;
import :rules_template;
import :context;

extern "C++" {

namespace cplusplus::sema
{

/* the constraints that order `t`.  [impl.clang]: not what the arguments of a
   constrained alias template it names require, which is no associated
   constraint of `t` ([temp.constr.decl]) */
static Optional<Expression> ordering_constraint(Template t)
{
    Optional<Expression> constraint = t.constraint();
    if (constraint && constraint->is_implied_requirement())
        return none_value;
    return constraint;
}

/* [temp.constr.normal]/1 */
uint32_t ConstraintOrder::normalize(Expression e, uint16_t depth,
                                    Optional<uint32_t> mapping)
{
    /* /1.1: "The normal form of an expression ( E ) is the normal form of
       E." (the tree has no parentheses); /1.2, /1.3 */
    if (auto parts = connective(e)) {
        /* (ordering_constraint) */
        if (parts->and_ && parts->left.is_implied_requirement())
            return normalize(parts->right, depth, mapping);
        if (parts->and_ && parts->right.is_implied_requirement())
            return normalize(parts->left, depth, mapping);
        uint32_t left = normalize(parts->left, depth, mapping);
        uint32_t right = normalize(parts->right, depth, mapping);
        /* (P and P, P or P: P) */
        if (left == right)
            return left;
        Form form{.kind = Form::Kind::Disjunction,
                  .left = left,
                  .right = right,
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
            if (Optional<uint32_t> inner = map(e, depth, mapping)) {
                /* (one form for every concept-id of the concept with those
                   arguments: concepts that name each other twice over would
                   otherwise double it at each) */
                for (const Normalized &made : normalized)
                    if (made.constraint == constraint.index() &&
                        made.mapping == *inner)
                        return made.form;
                normalizing.append(e.where());
                uint32_t form = normalize(constraint, concept_.depth(), inner);
                normalizing.resize(normalizing.size() - 1);
                /* (what has none says so for each constraint that asks) */
                if (!no_normal_form)
                    normalized.append({.constraint = constraint.index(),
                                       .mapping = *inner,
                                       .form = form});
                return form;
            }
        }
    }
    /* /1.5: "The normal form of any other expression E is the atomic
       constraint whose expression is E and whose parameter mapping is the
       identity mapping." */
    /* (identical atomic constraints are one form) */
    Form atom{.kind = Form::Kind::Atom, .atom = e.index(), .mapping = mapping};
    atom.left = atom_number(atom);
    Form &numbered = atoms[atom.left];
    if (numbered.right == forms.size())
        forms.append(atom);
    return numbered.right;
}

/* the arguments of the concept-id `e`, written in a template of `depth`
   whose parameters are `mapping`'s (none: one is invalid with them, for
   which "the program is ill-formed, no diagnostic is required", /1.4,
   reported) */
Optional<uint32_t> ConstraintOrder::map(Expression e, uint16_t depth,
                                        Optional<uint32_t> mapping)
{
    ScratchFrame<TemplateArgument> made(context.scratch);
    bool invalid = false;
    if (mapping) {
        const Mapping &outer = mappings[*mapping];
        Substitution substitution(
            context, e.where(), depth,
            CheckedSpan<const TemplateArgument>(arguments.data() + outer.first,
                                                outer.count));
        auto valid = substitution.substituted_complete_arguments(
            e.written_variable(), made);
        if (!valid) {
            no_normal_form = true;
            return none_value;
        }
        invalid = !*valid;
    } else {
        for (TemplateArgument argument :
             context.specialization(e.written_variable()).arguments())
            made.append(argument);
    }
    if (invalid) {
        context.ill_formed(e.where(), "temp.constr.normal",
                           "substitution into concept arguments failed while "
                           "normalizing the constraint");
        for (uint32_t i = normalizing.size(); i > 0; i--)
            context.note(normalizing[i - 1],
                         "while substituting into concept arguments here; "
                         "substitution failures not allowed in concept "
                         "arguments");
        no_normal_form = true;
        return none_value;
    }
    /* (the same arguments, one mapping) */
    TemplateRules rules(context);
    for (uint32_t m = 0; m < mappings.size(); m++) {
        bool same = mappings[m].count == made.size();
        for (uint32_t i = 0; same && i < made.size(); i++)
            same = rules.equivalent(arguments[mappings[m].first + i],
                                    made[i]) == Equivalence::Same;
        if (same)
            return m;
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
    Form numbered = atom;
    numbered.right = forms.size();
    atoms.append(numbered);
    return atoms.size() - 1;
}

/* `goal` met as far as it leaves no choice: an atom given its value, both
   operands of a conjunction to be true or of a disjunction false, any other
   kept in `choices`; false when an atom has the other value already (no
   recursion: constraints are as deep as they are wide) */
bool ConstraintOrder::require(Goal goal)
{
    uint32_t base = goals.size();
    goals.append(goal);
    bool possible = true;
    while (possible && goals.size() > base) {
        Goal next = goals[goals.size() - 1];
        goals.resize(goals.size() - 1);
        const Form &of = forms[next.form];
        if (of.kind == Form::Kind::Atom) {
            Truth wanted = truth(next.value);
            if (assigned[of.left] == Truth::Unknown) {
                assigned[of.left] = wanted;
                trail.append(of.left);
            }
            possible = assigned[of.left] == wanted;
            continue;
        }
        /* (once: forms share operands) */
        if (given(next))
            continue;
        required[next.form] |= bit(next.value);
        required_trail.append(next);
        if ((of.kind == Form::Kind::Conjunction) != next.value) {
            choices.append(next);
            continue;
        }
        goals.append({.form = of.right, .value = next.value});
        goals.append({.form = of.left, .value = next.value});
    }
    goals.resize(base);
    return possible;
}

/* each form's value by the atoms' (the operands of a form are made before
   it, so one pass in order) */
void ConstraintOrder::evaluate()
{
    for (uint32_t i = 0; i < forms.size(); i++) {
        const Form &of = forms[i];
        if (of.kind == Form::Kind::Atom) {
            values[i] = assigned[of.left];
            continue;
        }
        /* (the value of one operand that decides it) */
        Truth deciding = Truth::True;
        if (of.kind == Form::Kind::Conjunction)
            deciding = Truth::False;
        Truth left = values[of.left], right = values[of.right];
        if (left == deciding || right == deciding)
            values[i] = deciding;
        else if (left == Truth::Unknown || right == Truth::Unknown)
            values[i] = Truth::Unknown;
        else
            values[i] = left;
    }
}

/* whether one of the operands of `choice` has its value, or is to have it
   (whose own goals then see to that) */
bool ConstraintOrder::met(Goal choice) const
{
    const Form &of = forms[choice.form];
    Truth wanted = truth(choice.value);
    return values[of.left] == wanted || values[of.right] == wanted ||
           given({.form = of.left, .value = choice.value}) ||
           given({.form = of.right, .value = choice.value});
}

/* the choices that one operand can no longer meet made of the other, until
   none is left; false when one can be met by neither */
bool ConstraintOrder::propagate()
{
    for (bool changed = true; changed;) {
        changed = false;
        evaluate();
        for (uint32_t i = 0; i < choices.size() && !changed; i++) {
            Goal choice = choices[i];
            if (met(choice))
                continue;
            const Form &of = forms[choice.form];
            bool left = values[of.left] == Truth::Unknown;
            bool right = values[of.right] == Truth::Unknown;
            if (!left && !right)
                return false;
            if (left && right)
                continue;
            uint32_t open = of.right;
            if (left)
                open = of.left;
            uint32_t given = trail.size(), kept = choices.size();
            if (!require({.form = open, .value = choice.value}))
                return false;
            /* (a new value or choice: evaluated again) */
            changed = trail.size() != given || choices.size() != kept;
        }
    }
    return true;
}

/* whether the goals can all be met: each open choice tried by one operand
   and then by the other, after what they force (monotone forms: what is
   met stays met whatever the atoms left are).  Where the first failed, no
   solution has that operand's value, so the second goes without it */
bool ConstraintOrder::falsifiable()
{
    branches.resize(0);
    bool possible = propagate();
    for (;;) {
        if (possible) {
            uint32_t open = 0;
            while (open < choices.size() && met(choices[open]))
                open++;
            if (open == choices.size())
                return true;
            Goal choice = choices[open];
            branches.append({.choice = choice,
                             .trail = trail.size(),
                             .choices = choices.size(),
                             .required = required_trail.size()});
            possible = require({.form = forms[choice.form].left,
                                .value = choice.value}) &&
                       propagate();
            continue;
        }
        while (!branches.empty() && branches[branches.size() - 1].second)
            branches.resize(branches.size() - 1);
        if (branches.empty())
            return false;
        Branch &last = branches[branches.size() - 1];
        last.second = true;
        for (uint32_t i = last.trail; i < trail.size(); i++)
            assigned[trail[i]] = Truth::Unknown;
        trail.resize(last.trail);
        choices.resize(last.choices);
        forget(last.required);
        const Form &of = forms[last.choice.form];
        possible = require({.form = of.left, .value = !last.choice.value}) &&
                   require({.form = of.right, .value = last.choice.value}) &&
                   propagate();
    }
}

/*
 * [temp.constr.order]/1: "A constraint P subsumes a constraint Q if and
 * only if, for every disjunctive clause Pi in the disjunctive normal form
 * of P, Pi subsumes every conjunctive clause Qj in the conjunctive normal
 * form of Q", and those when an atom of Pi subsumes one of Qj.
 * Neither normal form is made (each can be exponential).  Without negation
 * that is: no choice of atoms satisfies P and not Q.  A conjunction Q is
 * subsumed operand by operand, and a disjunction P subsumes operand by
 * operand; otherwise the choice is searched for.
 */
bool ConstraintOrder::subsumes(uint32_t p, uint32_t q)
{
    while (assigned.size() < atoms.size())
        assigned.append(Truth::Unknown);
    while (values.size() < forms.size()) {
        values.append(Truth::Unknown);
        required.append(0);
    }
    seen.resize(forms.size());
    for (bool &one : seen)
        one = false;
    ScratchFrame<uint32_t> disjuncts(context.scratch);
    operands_of(p, Form::Kind::Disjunction, disjuncts);
    for (bool &one : seen)
        one = false;
    ScratchFrame<uint32_t> conjuncts(context.scratch);
    operands_of(q, Form::Kind::Conjunction, conjuncts);
    for (uint32_t wanted : conjuncts)
        for (uint32_t given : disjuncts) {
            if (given == wanted)
                continue;
            bool other = require({.form = given, .value = true}) &&
                         require({.form = wanted, .value = false}) &&
                         falsifiable();
            for (uint32_t atom : trail)
                assigned[atom] = Truth::Unknown;
            trail.resize(0);
            choices.resize(0);
            forget(0);
            if (other)
                return false;
        }
    return true;
}

/* the operands of `form`'s tree of `kind`, those of another kind, each
   once, in order */
void ConstraintOrder::operands_of(uint32_t form, Form::Kind kind,
                                  ScratchFrame<uint32_t> &operands)
{
    goals.resize(0);
    goals.append({.form = form});
    while (!goals.empty()) {
        uint32_t next = goals[goals.size() - 1].form;
        goals.resize(goals.size() - 1);
        if (seen[next])
            continue;
        seen[next] = true;
        if (forms[next].kind != kind) {
            operands.append(next);
            continue;
        }
        goals.append({.form = forms[next].right});
        goals.append({.form = forms[next].left});
    }
}

/* the requirements given after the first `kept`, taken back */
void ConstraintOrder::forget(uint32_t kept)
{
    for (uint32_t i = kept; i < required_trail.size(); i++)
        required[required_trail[i].form] = 0;
    required_trail.resize(kept);
}

/* [temp.constr.order]/2: "A declaration D1 is at least as constrained as
   a declaration D2 if D1 and D2 are both constrained declarations and
   D1's associated constraints subsume those of D2; or D2 has no
   associated constraints"; /3: "more constrained than another
   declaration D2 when D1 is at least as constrained as D2, and D2 is not
   at least as constrained as D1" */
bool ConstraintOrder::more_constrained(Template a, Template b)
{
    Optional<Expression> ca = ordering_constraint(a);
    Optional<Expression> cb = ordering_constraint(b);
    if (!ca)
        return false;
    if (!cb)
        return true;
    return ordered_before({.expression = *ca, .depth = a.depth()},
                          {.expression = *cb, .depth = b.depth()}) &&
           !no_normal_form;
}

/* whether `a` subsumes `b`, and `b` not `a`: of two constraints always the
   same, and of two overloads asked at each call */
bool ConstraintOrder::ordered_before(const Ordered &a, const Ordered &b)
{
    Context::ConstraintsOrdered key{.first = a.expression.index(),
                                    .second = b.expression.index(),
                                    .first_depth = a.depth,
                                    .second_depth = b.depth};
    Context::ConstraintsOrdered &known =
        context.constraints_ordered[(key.first.hashed() * 31 +
                                     key.second.hashed()) %
                                    context.constraints_ordered.size()];
    if (known.before && known.first == key.first &&
        known.second == key.second && known.first_depth == key.first_depth &&
        known.second_depth == key.second_depth)
        return *known.before;
    uint32_t p = normalize(a.expression, a.depth, none_value);
    uint32_t q = normalize(b.expression, b.depth, none_value);
    key.before = subsumes(p, q) && !subsumes(q, p);
    /* (what has no normal form is an error each time) */
    if (!no_normal_form)
        known = key;
    return *key.before;
}

bool ConstraintOrder::at_least_as_constrained(Template a, Template b)
{
    Optional<Expression> ca = ordering_constraint(a);
    Optional<Expression> cb = ordering_constraint(b);
    if (!cb)
        return true;
    if (!ca)
        return false;
    ComparedDepths compared(context, a.depth(), b.depth());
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
    /* (one friend, of two specializations of its class: one normal form) */
    if (*ca == *cb)
        return false;
    return ordered_before({.expression = *ca}, {.expression = *cb});
}

} // namespace cplusplus::sema

} // extern "C++"
