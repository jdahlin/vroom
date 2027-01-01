/*
 * check-expressions.cpp: the types of expressions, and coercions
 * (reference.expressions, .coercions).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string.h>
#include <string_view>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* ---- coercions ---- */

void Checker::adjust(Expression *e, Adjustment how, Type *to)
{
    e->adjustment = how;
    e->adjusted = to;
}

/* from, which is to be made the object `to`: `!`, if it is an unknown type that
   only one says (Box::new(x) as a Box<dyn Error>, where x is a `!`) */
Type *Checker::said_before_object(Type *from, Type *to)
{
    from = TypeTable::known(from);
    if (from->is(Type::Kind::Unknown) && from->unknown == Type::Unknown::Any &&
        TypeTable::known(to)->is(Type::Kind::Object))
        return said_by_never(from);
    return from;
}

/* e, a struct around a pointer, as `to`, the same around one to an array's
   slice or to an object: Box<[T; 2]> as Box<[T]>, Pin<Box<T>> as
   Pin<Box<dyn A>> */
bool Checker::coerce_struct(Expression *e, Type *from, Type *to)
{
    if (!from->is(Type::Kind::Adt) || !to->is(Type::Kind::Adt) ||
        from->adt != to->adt || !program.is_coercible(*from))
        return false;
    const size_t mark = types.mark();
    for (uint32_t i = 1; i < from->arguments.count; i++)
        if (!types.unify(from->arguments[i], to->arguments[i])) {
            types.undo(mark);
            return false;
        }
    Type *element = settled(from->arguments[0]);
    Type *wanted = settled(to->arguments[0]);
    if (element->is(Type::Kind::Reference) &&
        wanted->is(Type::Kind::Reference) &&
        element->is_mutable == wanted->is_mutable) {
        element = settled(element->element);
        wanted = settled(wanted->element);
    }
    if (coerce_struct(e, element, wanted)) {
        adjust(e, Adjustment::Unsize, to);
        return true;
    }
    if (unsizes(e, element, wanted, to))
        return true;
    types.undo(mark);
    return false;
}

/* e, a pointer to a `from`, as one of type `whole` to a `to` without a size: an
   array as a slice, a value as an object, or a struct that ends in one as the
   same that ends in the other */
bool Checker::unsizes(Expression *e, Type *from, Type *to, Type *whole)
{
    from = settled(from);
    to = settled(to);
    from = said_before_object(from, to);
    const size_t mark = types.mark();
    /* (a parameter: where T: Unsize<U>, or T: Unsize<[u8]>) */
    if (program.unsize_trait && from != to &&
        (to->is(Type::Kind::Parameter) || from->is(Type::Kind::Parameter))) {
        const std::array<Type *, 2> both = {from, to};
        const Bound *by = nullptr;
        if (program.match_bounds({.trait = program.unsize_trait,
                                  .arguments = unit.pool.list(both.data(), 2)},
                                 false, by) == Match::One) {
            adjust(e, Adjustment::Unsize, whole);
            return true;
        }
        if (to->is(Type::Kind::Parameter))
            return false;
    }
    if (to->is(Type::Kind::Slice) && from->is(Type::Kind::Array)) {
        if (types.unify(from->element, to->element)) {
            adjust(e, Adjustment::Unsize, whole);
            return true;
        }
        types.undo(mark);
        return false;
    }
    if (!from->is(Type::Kind::Adt) || !to->is(Type::Kind::Adt))
        return coerce_to_object(e, from, to, whole);
    const Type *old = program.unsized_tail(from);
    if (from->adt != to->adt || from == to || !program.unsized_tail(to) ||
        (old && !old->is(Type::Kind::Object)))
        return false;
    for (uint32_t i = 0; i < from->arguments.count; i++) {
        const bool is_unsized = program.unsized_tail(to->arguments[i]);
        if (!is_unsized && types.unify(from->arguments[i], to->arguments[i]))
            continue;
        if (program.only_in_tail(*from, i))
            continue;
        types.undo(mark);
        return false;
    }
    const Variant &v = from->adt->variants[0];
    const uint32_t last = v.fields.count - 1;
    if (unsizes(e, program.field_type(from, v, last),
                program.field_type(to, v, last), whole))
        return true;
    types.undo(mark);
    return false;
}

/* e, a reference or pointer to a value of type `from`, as one to the object
   `to`; false: the type cannot be one, which is reported if it has not the
   trait */
bool Checker::coerce_to_object(Expression *e, Type *from, Type *to, Type *whole)
{
    if (!to->is(Type::Kind::Object) || from->is_open())
        return false;
    if (from->is(Type::Kind::Object)) {
        /* (dyn A as dyn B, where trait A: B) */
        const size_t mark = types.mark();
        for (const Trait *one : to->autos)
            if (!program.object_has(*from, *one))
                return false;
        if (from != to && !to->trait) {
            adjust(e, Adjustment::Unsize, whole);
            return true;
        }
        Type *const wanted = types.without_autos(to);
        if (from != to && types.unify(types.without_autos(from), wanted)) {
            adjust(e, Adjustment::Unsize, whole);
            return true;
        }
        types.undo(mark);
        OwnedArray<TraitRef> supers;
        program.object_supers(from, supers);
        bool found = false;
        for (const TraitRef &super : supers) {
            if (found || super.trait != to->trait)
                continue;
            found = types.unify(program.object_of_super(*from, super), wanted);
            if (!found)
                types.undo(mark);
        }
        if (found)
            adjust(e, Adjustment::Unsize, whole);
        return found;
    }
    adjust(e, Adjustment::Unsize, whole);
    Unmet missing{.trait = program.standard_ref(*program.sized_trait, from)};
    bool holds = !program.unsized_tail(from);
    if (holds && to->trait) {
        const TraitRef wanted = program.principal_of(*to, from);
        missing.trait = wanted;
        holds = program.satisfies(wanted, true) != Match::None;
        const List<ObjectType> names = program.object_types(*to->trait);
        for (uint32_t i = 0; i < names.count && holds; i++) {
            missing.trait = program.owner_of(wanted, names[i]);
            missing.binding = names[i].name;
            missing.wanted = to->arguments[to->trait->generics.count + i];
            Type *got =
                program.associated_type(missing.trait, {.name = names[i].name});
            holds = got && types.unify(got, missing.wanted);
        }
    }
    drop_kept();
    for (const Trait *one : to->autos) {
        const TraitRef wanted = program.standard_ref(*one, from);
        if (!holds || program.satisfies(wanted, true) != Match::None)
            continue;
        missing = {.trait = wanted};
        holds = false;
    }
    place_kept(e->at);
    if (!holds)
        unsatisfied(e->at, missing);
    return true;
}

/* &from as &to: a mutable reference as a shared one, &&T as &T, an array as
   a slice */
bool Checker::coerce_reference(Expression *e, Type *from, Type *to)
{
    if (to->is_mutable && !from->is_mutable)
        return false;
    size_t mark = types.mark();
    Type *element = TypeTable::known(from->element);
    Type *wanted = TypeTable::known(to->element);
    if (unsizes(e, element, wanted, to))
        return true;
    if (types.unify(element, wanted)) {
        adjust(e, Adjustment::None, to);
        return true;
    }
    types.undo(mark);
    uint32_t count = 0;
    while (element->is(Type::Kind::Reference)) {
        if (to->is_mutable && !element->is_mutable)
            return false;
        element = TypeTable::known(element->element);
        count++;
        if (types.unify(element, wanted)) {
            adjust(e, Adjustment::Read, to);
            e->adjusted_count = count;
            return true;
        }
        types.undo(mark);
    }
    OwnedArray<DereferenceStep> steps;
    for (;;) {
        Type *callee = nullptr;
        element = dereferenced(element, to->is_mutable, callee);
        if (!element)
            return false;
        if (steps.size() >= most_dereferences) {
            endless_dereference(e->at);
            return false;
        }
        steps.push_back({.reads = count, .callee = callee});
        count = 0;
        bool good = types.unify(element, wanted);
        while (!good && element->is(Type::Kind::Reference)) {
            types.undo(mark);
            if (to->is_mutable && !element->is_mutable)
                return false;
            element = settled(element->element);
            count++;
            good = types.unify(element, wanted);
        }
        if (!good) {
            types.undo(mark);
            continue;
        }
        adjust(e, Adjustment::Dereference, to);
        e->steps = unit.pool.list(steps);
        e->adjusted_count = count;
        return true;
    }
}

/* e, a place of the type from, is copied where a value is wanted, and lent for
   as long as the copy is there: from is Reborrow (feature reborrow) */
bool Checker::is_lent_whole(const Expression &e, Type *from) const
{
    const Trait *reborrow = program.reborrow_trait;
    if (!reborrow || !reborrow->first_impl || !from->is(Type::Kind::Adt) ||
        !is_place(&e))
        return false;
    return program.satisfies(program.standard_ref(*reborrow, from), false) ==
               Match::One &&
           !program.needs_drop(from);
}

/* e as `to`, which its type is CoerceShared to */
bool Checker::coerce_shared(Expression *e, Type *from, Type *to)
{
    const Trait *share = program.share_trait;
    if (!share || !share->first_impl || !from->is(Type::Kind::Adt) ||
        !to->is(Type::Kind::Adt))
        return false;
    const TraitRef wanted = program.open_ref(*share, from);
    const size_t mark = types.mark();
    if (!types.unify(wanted.arguments[1], to) ||
        program.satisfies(wanted, true) == Match::None) {
        types.undo(mark);
        return false;
    }
    e->is_reborrowed = is_lent_whole(*e, from);
    adjust(e, Adjustment::Share, to);
    return true;
}

bool Checker::coerce(Expression *e, Type *to)
{
    Type *from = TypeTable::known(e->type);
    to = TypeTable::known(to);
    /* (what an associated type is, or refers to, says whether e is
       dereferenced first) */
    if (!program.projections.empty() || !program.open_constants.empty()) {
        from = settled(from);
        if (from->is(Type::Kind::Reference))
            settled(from->element);
        to = settled(to);
        if (to->is(Type::Kind::Reference))
            settled(to->element);
    }
    /* (convert(&a), an U where A: Convert<U>, as a *const T: it may be the
       `*mut T` that becomes one; or a function's own type as a pointer) */
    if (from->is_open() && ((to->is(Type::Kind::Pointer) && !to->is_mutable) ||
                            to->is(Type::Kind::Function)))
        from = settled(from);
    /* (as what a Vec has, which an impl may say: v.extend(names)) */
    if (from->is(Type::Kind::Reference) && to->is(Type::Kind::Reference) &&
        !TypeTable::known(to->element)->is_open())
        settled(from->element);
    const bool is_lent =
        from->is(Type::Kind::Reference) &&
        (to->is(Type::Kind::Reference) || to->is(Type::Kind::Pointer));
    e->is_reborrowed = is_lent && from->is_mutable;
    e->is_lent_again = is_lent && !from->is_mutable;
    if (from->is(Type::Kind::Adt) && to->is(Type::Kind::Adt) &&
        from->adt == to->adt)
        e->is_reborrowed = is_lent_whole(*e, from);
    if (from == to)
        return true;
    if (from->is(Type::Kind::Never)) {
        adjust(e, Adjustment::Diverges, to);
        return true;
    }
    /* (NonNull::from(&mut a) as a NonNull<[u8]>: what it is made of says the
       one it is first) */
    if (from->is(Type::Kind::Adt) && from->has_unknown &&
        to->is(Type::Kind::Adt) && from->adt == to->adt &&
        !to->arguments.empty() &&
        TypeTable::known(to->arguments[0])->is_unsized() &&
        program.is_coercible(*from)) {
        settle();
        said_before_object(from->arguments[0], to->arguments[0]);
    }
    if (from->is(Type::Kind::Reference) && to->is(Type::Kind::Reference))
        return coerce_reference(e, from, to);
    if ((from->is(Type::Kind::Reference) || from->is(Type::Kind::Pointer)) &&
        to->is(Type::Kind::Pointer)) {
        if (to->is_mutable && !from->is_mutable)
            return false;
        Type *element = TypeTable::known(from->element);
        Type *wanted = TypeTable::known(to->element);
        if (unsizes(e, element, wanted, to))
            return true;
        if (!types.unify(element, wanted))
            return false;
        adjust(e, Adjustment::None, to);
        return true;
    }
    if (from->is(Type::Kind::Definition) && to->is(Type::Kind::Function)) {
        SignatureTypes signature = program.signature_of(from);
        Convention convention = from->function->convention();
        /* (reference.attributes.codegen.target_feature: a safe one is an
           unsafe fn but where its features are given) */
        if (!to->convention.is_unsafe && (from->function->features & ~features))
            return false;
        convention.is_unsafe = convention.is_unsafe || to->convention.is_unsafe;
        if (!types.unify(types.function(signature.parameters, signature.result,
                                        convention),
                         to))
            return false;
        adjust(e, Adjustment::FunctionValue, to);
        return true;
    }
    if (from->is(Type::Kind::Closure) && !from->is_coroutine() &&
        to->is(Type::Kind::Function)) {
        /* (whether it captures anything is known later) */
        const ClosureType &c = *from->closure;
        if (!types.unify(
                types.function(c.parameters, c.result,
                               {.is_unsafe = to->convention.is_unsafe}),
                to))
            return false;
        adjust(e, Adjustment::FunctionValue, to);
        return true;
    }
    if (from->is(Type::Kind::Function) && to->is(Type::Kind::Function) &&
        to->convention.is_unsafe && !from->convention.is_unsafe) {
        Convention convention = from->convention;
        convention.is_unsafe = true;
        if (!types.unify(
                types.function(from->arguments, from->element, convention), to))
            return false;
        adjust(e, Adjustment::None, to);
        return true;
    }
    if (types.unify(e->type, to))
        return true;
    return coerce_struct(e, from, to) || coerce_shared(e, from, to);
}

void Checker::demand(Expression *e, Type *to)
{
    const uint32_t errors = unit.errors;
    if (e->is_ascribed) {
        check(e, to);
        if (!types.unify(e->type, to))
            mismatch(e->at, to, e->type);
        return;
    }
    if (e->kind == Expression::Kind::Block || e->kind == Expression::Kind::If ||
        e->kind == Expression::Kind::Match ||
        e->kind == Expression::Kind::Loop) {
        /* (their parts are coerced, each where it is) */
        expressions.push_back(e);
        e->adjustment = Adjustment::None;
        e->adjusted = nullptr;
        depth++;
        switch (e->kind) {
        case Expression::Kind::Block: {
            e->type = check_block_expression(*e, to, true);
            break;
        }
        case Expression::Kind::If:
            e->type = check_if(e, to, true);
            break;
        case Expression::Kind::Match:
            e->type = check_match(e, to, true);
            break;
        default:
            e->type = check_loop(e, to, true);
            break;
        }
        depth--;
        if (TypeTable::known(e->type)->is(Type::Kind::Never))
            ended = true;
    } else {
        check(e, to);
    }
    /* (a block whose tail is not one has been reported) */
    if (!coerce(e, to) &&
        (unit.errors == errors || e->kind != Expression::Kind::Block))
        mismatch(e->at, to, e->type);
}

/* ---- places ---- */

bool Checker::is_place(const Expression *e) const
{
    switch (e->kind) {
    case Expression::Kind::Path:
        return e->local || (e->constant && e->constant->is_static);
    case Expression::Kind::Dereference:
    case Expression::Kind::Index:
        return true;
    case Expression::Kind::Field:
        return e->peeled || is_place(e->left);
    default:
        return false;
    }
}

/* what t's impl of Deref leads to, by a call of `callee`; null: it has none */
Type *Checker::dereferenced(Type *t, bool is_mutable, Type *&callee)
{
    callee = nullptr;
    if (program.is_box(*t))
        return settled(t->arguments[0]);
    const Trait *wanted = program.dereference_trait;
    const char *name = "deref";
    if (is_mutable) {
        wanted = program.dereference_mutable_trait;
        name = "deref_mut";
    }
    if (!wanted ||
        (!t->is(Type::Kind::Adt) && !t->is(Type::Kind::Parameter) &&
         !t->is(Type::Kind::Opaque) && !t->is(Type::Kind::Object)) ||
        !program.satisfies(t, *wanted))
        return nullptr;
    callee = instance(program.method_named(*wanted, name, t));
    Type *result_type = settled(program.signature_of(callee).result);
    return settled(result_type->element);
}

void Checker::endless_dereference(Location at)
{
    unit.error(at, "E0055",
               "reached the recursion limit while auto-dereferencing");
}

/* e, whose type is a t behind `peeled` references, as *e if t is a Deref */
bool Checker::dereference(Expression *&e, uint32_t &peeled, Type *&t)
{
    Type *callee = nullptr;
    Type *target = dereferenced(t, false, callee);
    if (!target)
        return false;
    uint32_t count = 0;
    for (const Expression *of = e; of->is_implicit; of = of->left)
        count++;
    if (count >= most_dereferences) {
        endless_dereference(e->at);
        return false;
    }
    auto *made = unit.pool.make<Expression>();
    made->kind = Expression::Kind::Dereference;
    made->at = e->at;
    made->is_implicit = true;
    made->left = e;
    made->peeled = peeled;
    made->callee = callee;
    made->type = t = target;
    expressions.push_back(made);
    e = made;
    peeled = 0;
    return true;
}

/* e as it is written: it is checked again */
void Checker::without_implicit(Expression *&e)
{
    while (e->is_implicit)
        e = e->left;
}

/* reference.expressions.mut: e is written to, or borrowed as &mut.  Here only
   what a trait has to give for it is asked; the rest is check_moves' */
void Checker::require_mutable(Expression *e, Location at, bool is_assigned)
{
    const char *code = "E0596", *how = "borrow";
    const char *as = " as mutable";
    if (is_assigned) {
        code = "E0594";
        how = "assign to";
        as = "";
    }
    switch (e->kind) {
    case Expression::Kind::Dereference:
        if (e->callee) {
            Type *of = settled(used_type(e->left));
            for (uint32_t i = 0; i < e->peeled; i++)
                of = settled(of->element);
            if (!dereferenced(of, true, e->callee)) {
                Spelled spelled(types, of);
                unit.error(at, code,
                           "cannot %s data in a dereference of `%s`%s", how,
                           spelled.c_str(), as);
                return;
            }
            is_assigned = false;
        } else {
            const Type *through = TypeTable::known(used_type(e->left));
            for (uint32_t i = 0; i < e->peeled; i++)
                through = TypeTable::known(through->element);
            if (!program.is_box(*through))
                return;
        }
        [[fallthrough]];
    case Expression::Kind::Field:
    case Expression::Kind::Index:
        if (e->kind == Expression::Kind::Index && e->callee) {
            if (!index_mutable(e)) {
                Spelled spelled(types,
                                TypeTable::known(e->callee->arguments[0]));
                unit.error(at, code, "cannot %s data in an index of `%s`%s",
                           how, spelled.c_str(), as);
                return;
            }
            is_assigned = false;
        }
        if (!e->peeled && is_place(e->left))
            require_mutable(e->left, at, is_assigned);
        return;
    default:
        return;
    }
}

Type *Checker::peel(Type *t, uint32_t &peeled)
{
    t = required(t);
    while (t->is(Type::Kind::Reference)) {
        t = required(t->element);
        peeled++;
    }
    return t;
}

/* ---- operators ---- */

/* whether the language itself has the operators of t */
static bool has_operators(const Type &t)
{
    return t.is_number() || t.is(Type::Kind::Bool) || t.is(Type::Kind::Never) ||
           t.is(Type::Kind::Unknown);
}

static bool is_open_operand(const Type &t)
{
    return t.is(Type::Kind::Unknown) && t.unknown == Type::Unknown::Any;
}

/* the type of an operator that an impl of t for the left operand defines, by
   what the right one is if there are several; null: there is none
   (reference.expressions.operator-expr.arithmetic-logical) */
Type *Checker::check_operator_trait(Expression *e, const Trait &t)
{
    TraitRef wanted = program.open_ref(t, used_type(e->left));
    Match match = program.satisfies(wanted, true);
    bool has_right = wanted.arguments.count > 1;
    if (match == Match::None) {
        if (has_right)
            check(e->right, nullptr);
        return nullptr;
    }
    if (has_right) {
        Type *right = wanted.arguments[1];
        if (match == Match::Several) {
            check(e->right, nullptr);
            if (!types.unify(e->right->type, right))
                mismatch(e->right->at, right, e->right->type);
            if (program.satisfies(wanted, true) == Match::None)
                return nullptr;
        } else {
            demand(e->right, right);
        }
    }
    e->callee = instance(types.definition(t.functions[0], wanted.arguments));
    return program.signature_of(e->callee).result;
}

/* a number read through references: &a + 1 */
void Checker::read_operand(Expression *e)
{
    uint32_t count = 0;
    Type *t = peel(used_type(e), count);
    if (count && (t->is_number() || t->is(Type::Kind::Bool) ||
                  t->is(Type::Kind::Unknown))) {
        adjust(e, Adjustment::Read, t);
        e->adjusted_count = count;
    }
}

/* left == right of different types, by the impl there is for them; false:
   there is none */
bool Checker::check_comparison(Expression *e)
{
    const Trait *t = program.compare_trait;
    uint32_t at = 1 + static_cast<uint32_t>(e->op) -
                  static_cast<uint32_t>(Operator::Less);
    if (e->op == Operator::Equal || e->op == Operator::NotEqual) {
        t = program.equal_trait;
        at = static_cast<uint32_t>(e->op) -
             static_cast<uint32_t>(Operator::Equal);
    }
    std::array<Type *, 2> arguments = {e->left->type, e->right->type};
    TraitRef wanted{.trait = t,
                    .arguments = {.items = arguments.data(), .count = 2}};
    if (settled(arguments[0])->is_open() || settled(arguments[1])->is_open() ||
        program.satisfies(wanted, true) == Match::None)
        return false;
    e->callee = instance(types.definition(t->functions[at], wanted.arguments));
    return true;
}

/* two numbers of the same kind are said to be mismatched too */
void Checker::refuse_operands(const Expression *e, Type *left, Type *right)
{
    left = TypeTable::known(left);
    right = TypeTable::known(right);
    if (left->is_number() && right->is_number() &&
        left->is_integral() == right->is_integral())
        mismatch(e->right->at, left, right);
    const char *assigns = "";
    if (e->kind == Expression::Kind::CompoundAssign)
        assigns = "=";
    unit.error(e->at, "E0277", "no implementation for `%s %s%s %s`",
               Spelled(types, left).c_str(), operator_spelling(e->op), assigns,
               Spelled(types, right).c_str());
}

/* what is on the right is only wanted to be one type if there is one impl */
void Checker::refuse_comparison(Expression *e, Type *left)
{
    const Trait *t = program.compare_trait;
    if (e->op == Operator::Equal || e->op == Operator::NotEqual)
        t = program.equal_trait;
    left = TypeTable::known(left);
    const Type *right = TypeTable::known(e->right->type);
    std::array<Type *, 2> arguments = {left, types.unknown()};
    const TraitRef any{.trait = t,
                       .arguments = {.items = arguments.data(), .count = 2}};
    const Match found = program.satisfies(any, false);
    if (found == Match::None) {
        finish_operator(e);
        return;
    }
    if (found == Match::One || (left->is_number() && right->is_number()))
        mismatch(e->right->at, left, e->right->type);
    if (found == Match::Several)
        unit.error(e->at, "E0277", "can't compare `%s` with `%s`",
                   Spelled(types, left).c_str(),
                   Spelled(types, e->right->type).c_str());
}

/* 2.0 * v, x += v: a number on the left, and an impl of t for a right operand
   that is none */
bool Checker::check_right_operand(Expression *e, const Trait &t, Type *left)
{
    uint32_t count = 0;
    if (has_operators(*peel(e->right->type, count)))
        return false;
    std::array<Type *, 2> arguments = {left, e->right->type};
    TraitRef wanted{.trait = &t,
                    .arguments = {.items = arguments.data(), .count = 2}};
    if (program.satisfies(wanted, true) == Match::None)
        return false;
    e->callee = instance(types.definition(t.functions[0], wanted.arguments));
    return true;
}

/* what is wanted on the right of a comparison with a left: what the one impl
   there is compares it with (A<T> == A<U>), if left has arguments */
Type *Checker::compared_with(const Expression &e, Type *left)
{
    uint32_t count = 0;
    Type *of = peel(types.resolve(left, false), count);
    const Trait *t = program.compare_trait;
    if (e.op == Operator::Equal || e.op == Operator::NotEqual)
        t = program.equal_trait;
    if (!t || !of->is(Type::Kind::Adt) || of->arguments.empty() ||
        of->has_unknown)
        return left;
    const TraitRef wanted = program.open_ref(*t, of);
    if (program.satisfies(wanted, true) != Match::One)
        return left;
    Type *right = types.resolve(wanted.arguments[1], false);
    if (right->is_open())
        return left;
    /* (&A == &B, by A == B) */
    for (left = TypeTable::known(left); count--;
         left = TypeTable::known(left->element))
        right = types.reference(right, left->is_mutable);
    return right;
}

/* whether what is right of a comparison is not known, and left has impls to be
   compared with several types: ident == i, of `Vec::new()`'s i */
bool Checker::may_compare_others(const Expression &e, Type *left)
{
    uint32_t of_left = 0, of_right = 0;
    Type *of = peel(left, of_left);
    if (!is_open_operand(*peel(e.right->type, of_right)) ||
        of_left != of_right || !of->is(Type::Kind::Adt))
        return false;
    const Trait *t = program.compare_trait;
    if (e.op == Operator::Equal || e.op == Operator::NotEqual)
        t = program.equal_trait;
    return t &&
           program.satisfies(program.open_ref(*t, of), false) == Match::Several;
}

/* e's operands, whose types are known */
void Checker::compare(Expression *e)
{
    Type *left = e->left->type;
    if (TypeTable::known(left)->is(Type::Kind::Never))
        return;
    const size_t mark = types.mark();
    if (types.unify(e->right->type, left))
        return;
    types.undo(mark);
    if (!check_comparison(e) && !coerce(e->right, left))
        refuse_comparison(e, left);
}

Type *Checker::check_binary(Expression *e)
{
    /* (p as *const _ == q: q says what it points to) */
    Type *hint = nullptr;
    if (operator_compares(e->op) && e->left->kind == Expression::Kind::Cast)
        hint = types.pointer(types.unknown(), false);
    Type *left = check(e->left, hint);
    if (operator_compares(e->op)) {
        /* (a call's associated type is known once its parameters are) */
        if (TypeTable::known(left)->is(Type::Kind::Unknown))
            left = settled(left);
        /* (a.collect::<Vec<_>>() == b: b does not say what `_` is, a does) */
        if (TypeTable::known(left)->is(Type::Kind::Adt) &&
            types.resolve(left, false)->has_unknown)
            settle();
        check(e->right, compared_with(*e, left));
        /* (what follows may say what the left one is: key == "a", and then
           map.insert(key, value)) */
        if ((TypeTable::known(left)->is_open() &&
             TypeTable::known(e->right->type)->is(Type::Kind::Reference)) ||
            may_compare_others(*e, left))
            open_comparisons.push_back(e);
        else
            compare(e);
        return types.boolean;
    }
    const Trait &t = *program.operators[static_cast<size_t>(e->op)];
    left = settled(left);
    if (is_asked_of_impl(left)) {
        check(e->right, nullptr);
        open_operators.push_back({.of = e, .result = types.unknown()});
        return open_operators.back().result;
    }
    uint32_t count = 0;
    if (!has_operators(*peel(left, count)))
        return operator_result(e, t);
    /* (2.0 * v: what the right one is decides) */
    hint = left;
    /* (nor does the left one say that -1 is no number of its type) */
    const bool is_negative = e->right->kind == Expression::Kind::Negate &&
                             e->right->left->kind == Expression::Kind::Integer;
    if (count || operator_shifts(e->op) || is_negative)
        hint = nullptr;
    check(e->right, hint);
    if (check_right_operand(e, t, left))
        return program.signature_of(e->callee).result;
    read_operand(e->left);
    left = used_type(e->left);
    read_operand(e->right);
    if (operator_shifts(e->op) || TypeTable::known(left)->is(Type::Kind::Never))
        return left;
    Type *right = used_type(e->right);
    if (TypeTable::known(right)->is(Type::Kind::Never))
        adjust(e->right, Adjustment::Diverges, left);
    else if (!types.unify(left, right))
        refuse_operands(e, left, right);
    return left;
}

/* whether t is what an impl says that is not known yet, as that of `big >> 1`
   by the type of the 1: it is no reason to take + 2 for a number's */
bool Checker::is_asked_of_impl(Type *t) const
{
    t = TypeTable::known(t);
    if (!is_open_operand(*t))
        return false;
    for (const Projection &p : program.projections)
        if (TypeTable::known(p.result) == t)
            return true;
    for (const OpenOperator &other : open_operators)
        if (TypeTable::known(other.result) == t)
            return true;
    return false;
}

/* an operator whose left operand is known by now, and both were checked */
void Checker::settle_operator(const OpenOperator &one)
{
    Expression *e = one.of;
    const Trait &t = *program.operators[static_cast<size_t>(e->op)];
    Type *made = used_type(e->left);
    uint32_t count = 0;
    if (!has_operators(*peel(made, count))) {
        const TraitRef wanted = program.open_ref(t, made);
        const size_t mark = types.mark();
        /* (one impl alone: the right operand is coerced to what it takes) */
        if (wanted.arguments.count > 1 &&
            program.satisfies(wanted, true) == Match::One &&
            coerce(e->right, wanted.arguments[1])) {
            e->callee =
                instance(types.definition(t.functions[0], wanted.arguments));
            made = program.signature_of(e->callee).result;
        } else {
            types.undo(mark);
            std::array<Type *, 2> arguments = {made, e->right->type};
            TraitRef both{.trait = &t,
                          .arguments = {.items = arguments.data(), .count = 2}};
            /* (finish_operator reports it if there is none) */
            if (program.satisfies(both, true) != Match::None) {
                e->callee =
                    instance(types.definition(t.functions[0], both.arguments));
                made = program.signature_of(e->callee).result;
            }
        }
    } else if (check_right_operand(e, t, made)) {
        made = program.signature_of(e->callee).result;
    } else {
        read_operand(e->left);
        read_operand(e->right);
        made = used_type(e->left);
        if (!operator_shifts(e->op) && !types.unify(made, used_type(e->right)))
            refuse_operands(e, made, used_type(e->right));
    }
    if (!types.unify(one.result, made))
        mismatch(e->at, one.result, made);
}

/* false: the left operand of none is known */
bool Checker::settle_operators(bool is_last)
{
    OwnedArray<OpenOperator> all;
    for (const OpenOperator &one : open_operators)
        all.push_back(one);
    open_operators.clear();
    bool is_any = false;
    for (const OpenOperator &one : all) {
        if (!is_last && is_open_operand(*TypeTable::known(one.of->left->type)))
            open_operators.push_back(one);
        else {
            settle_operator(one);
            is_any = true;
        }
    }
    return is_any;
}

/* the type of an operator the language does not have for its operands: an
   impl's, or it is reported */
Type *Checker::operator_result(Expression *e, const Trait &t)
{
    if (Type *made = check_operator_trait(e, t))
        return made;
    /* (finish_operator reports it) */
    return used_type(e->left);
}

/* a temporary's field, which may be assigned to too */
static bool is_part_of_value(const Expression &e)
{
    return e.kind == Expression::Kind::Field;
}

Type *Checker::check_assignment(Expression *e)
{
    if (e->left->kind == Expression::Kind::Path && !e->left->path->of &&
        unit.is_named(e->left->path->last().name, "_")) {
        /* `_ = e` */
        check(e->right, nullptr);
        e->field = 1;
        return types.unit_type;
    }
    e->field = 0;
    e->left->is_assigned = true;
    const uint32_t failures = unit.failures();
    check(e->left, nullptr);
    if (e->left->variant && e->left->variant->shape == Variant::Shape::Unit) {
        /* `S = e`: a pattern that takes nothing */
        demand(e->right, e->left->type);
        e->field = 1;
        return types.unit_type;
    }
    if (!is_place(e->left) && !is_part_of_value(*e->left)) {
        if (unit.failures() == failures)
            unit.error(e->at, "E0070", "invalid left-hand side of assignment");
    } else if (is_place(e->left) && !e->left->local) {
        /* (a variable that is not `mut` may be given one value: moves.cpp) */
        require_mutable(e->left, e->left->at, true);
    }
    demand(e->right, e->left->type);
    return types.unit_type;
}

Type *Checker::check_compound(Expression *e)
{
    const uint32_t failures = unit.failures();
    Type *left = check(e->left, nullptr);
    if (!is_place(e->left) && !is_part_of_value(*e->left) &&
        unit.failures() == failures)
        unit.error(e->at, "E0067",
                   "invalid left-hand side of a compound assignment");
    const bool is_builtin = has_operators(*settled(left));
    if (is_place(e->left) && !(is_builtin && e->left->local))
        require_mutable(e->left, e->left->at, is_builtin);
    if (!is_builtin) {
        operator_result(e, *program.assigning[static_cast<size_t>(e->op)]);
        return types.unit_type;
    }
    Type *wanted = left;
    if (operator_shifts(e->op))
        wanted = nullptr;
    check(e->right, wanted);
    if (check_right_operand(e, *program.assigning[static_cast<size_t>(e->op)],
                            left))
        return types.unit_type;
    read_operand(e->right);
    if (wanted && !types.unify(wanted, used_type(e->right)))
        refuse_operands(e, wanted, used_type(e->right));
    return types.unit_type;
}

Type *Checker::check_cast(Expression *e, Type *wanted)
{
    Type *to = TypeTable::known(written_type(*e->annotation));
    /* (f(p as *const _): f says what it points to, or another argument of f,
       not p) */
    if (wanted)
        wanted = TypeTable::known(wanted);
    /* e as _: what is wanted says it all, but nothing of e (-1 as _) */
    if (to->is(Type::Kind::Unknown)) {
        Type *from = TypeTable::known(check(e->left, nullptr));
        if (wanted && !wanted->is(Type::Kind::Never) && types.unify(to, wanted))
            to = wanted;
        /* (a closure's result, which is wanted later) */
        if (TypeTable::known(to)->is(Type::Kind::Unknown) &&
            !from->is(Type::Kind::Unknown) && !from->is_number()) {
            open_casts.push_back({.value = e->left, .to = to});
            return to;
        }
        if (!from->is(Type::Kind::Unknown) && !from->is_number())
            coerce_cast(e->left, to);
        return to;
    }
    if (wanted && to->is(Type::Kind::Pointer) &&
        (wanted->is(Type::Kind::Pointer) ||
         wanted->is(Type::Kind::Reference))) {
        size_t mark = types.mark();
        if (!types.unify(to->element, wanted->element))
            types.undo(mark);
        else if (TypeTable::known(to->element)->is_open()) {
            check(e->left, types.usize);
            open_casts.push_back({.value = e->left, .to = to});
            return to;
        }
    }
    /* (Box::new(a) as Box<_>, of what uses it: a `dyn A`, or a's own) */
    if (to->is(Type::Kind::Adt) && to->arguments.count &&
        TypeTable::known(to->arguments[0])->is(Type::Kind::Unknown)) {
        check(e->left, nullptr);
        open_casts.push_back({.value = e->left, .to = to});
        return to;
    }
    Type *expected = to;
    if (to->is(Type::Kind::Character))
        expected = types.u8;
    else if (to->is(Type::Kind::Pointer))
        expected = types.usize;
    /* (f(x) as u8 says nothing of what f returns, nor of what the branches of
       an `if`, `match` or `loop` give, wherever in blocks that is) */
    const Expression *value = e->left;
    while (value) {
        const Expression *inner = nullptr;
        switch (value->kind) {
        case Expression::Kind::Negate:
        case Expression::Kind::Not:
            inner = value->left;
            break;
        case Expression::Kind::Block:
            inner = value->block->tail;
            break;
        case Expression::Kind::Call:
        case Expression::Kind::MethodCall:
        case Expression::Kind::Cast:
        case Expression::Kind::If:
        case Expression::Kind::Match:
        case Expression::Kind::Loop:
            expected = nullptr;
            break;
        default:
            break;
        }
        value = inner;
    }
    Type *from = TypeTable::known(check(e->left, expected));
    /* (&[T; n] as *const _: to the array or to its elements, as what uses it
       says; v.as_ptr() as *const u8, before what v has is known: it says
       nothing of that, if anything else does) */
    bool is_later = false;
    if (to->is(Type::Kind::Pointer) && from->is(Type::Kind::Reference))
        is_later = TypeTable::known(from->element)->is(Type::Kind::Array) &&
                   TypeTable::known(to->element)->is(Type::Kind::Unknown);
    if (to->is(Type::Kind::Pointer) && from->is(Type::Kind::Pointer))
        is_later = TypeTable::known(from->element)->is(Type::Kind::Unknown) ||
                   TypeTable::known(to->element)->is(Type::Kind::Unknown);
    if (is_later) {
        open_casts.push_back({.value = e->left, .to = to});
        return to;
    }
    /* (a number's type is not decided by what it is cast to) */
    if (!from->is(Type::Kind::Unknown) && !from->is_number())
        coerce_cast(e->left, to);
    return to;
}

/* what a cast does as a coercion, if it is one */
void Checker::coerce_cast(Expression *value, Type *to)
{
    size_t mark = types.mark();
    if (coerce(value, to))
        return;
    types.undo(mark);
    adjust(value, Adjustment::None, nullptr);
    const Type *from = TypeTable::known(value->type);
    /* (`Some as usize`: the function's address) */
    if (value->is_constructor && from->is(Type::Kind::Closure) &&
        (to->is(Type::Kind::Integer) || to->is(Type::Kind::Pointer))) {
        const ClosureType &c = *from->closure;
        static_cast<void>(
            coerce(value, types.function(c.parameters, c.result, {})));
        return;
    }
    /* (&[T; n] as *const _) */
    if (from->is(Type::Kind::Reference) && to->is(Type::Kind::Pointer)) {
        const Type *array = TypeTable::known(from->element);
        /* (a number's type is not decided by what it is cast to) */
        if (array->is(Type::Kind::Array) &&
            TypeTable::known(to->element)->is(Type::Kind::Unknown))
            static_cast<void>(types.unify(array->element, to->element));
    }
}

/* ---- parts of values ---- */

/* whether t itself has the field that e names, and it may be named there */
bool Checker::has_field(const Type &t, const Expression &e) const
{
    if (t.is(Type::Kind::Tuple))
        return !e.name && e.value < t.arguments.count;
    if (!t.is(Type::Kind::Adt) || t.adt->is_enum)
        return false;
    const Variant &v = t.adt->variants[0];
    for (uint32_t i = 0; i < v.fields.count; i++)
        if (names_field(v, i, e))
            return sees(environment.module, v.fields[i].visibility);
    return false;
}

/* a.f, where f is a method that is not called.  false: there is none */
bool Checker::refuse_method_value(Expression &e)
{
    Expression called = e;
    PathSegment named{.name = e.name, .at = e.at};
    called.method = &named;
    const size_t mark = types.mark();
    without_implicit(e.left);
    called.peeled = 0;
    is_probing = true;
    out_of_scope = nullptr;
    private_method = nullptr;
    const bool is_method = find_method(&called, e.left->type);
    is_probing = false;
    types.undo(mark);
    if (!is_method)
        return false;
    const Spelled of(types, TypeTable::known(e.left->type));
    unit.error(e.at, "E0615",
               "attempted to take value of method `%.*s` on type `%s`",
               unit.length_of(e.name), unit.text_of(e.name), of.c_str());
    return true;
}

Type *Checker::check_field(Expression *e)
{
    without_implicit(e->left);
    e->peeled = 0;
    Type *whole = check(e->left, nullptr);
    Type *t = peel(whole, e->peeled);
    while (!has_field(*t, *e) && dereference(e->left, e->peeled, t))
        t = peel(t, e->peeled);
    if (t->is(Type::Kind::Tuple) && !e->name) {
        if (e->value < t->arguments.count) {
            e->field = static_cast<uint32_t>(e->value);
            return t->arguments[e->field];
        }
    } else if (t->is(Type::Kind::Adt) && !t->adt->is_enum) {
        const Variant &v = t->adt->variants[0];
        for (uint32_t i = 0; i < v.fields.count; i++) {
            if (!names_field(v, i, *e))
                continue;
            e->field = i;
            require_field(e->at, "E0616", v, v.fields[i]);
            if (t->adt->is_union && !e->is_assigned)
                require_unsafe(e->at, "access to union field");
            return program.field_type(t, v, i);
        }
    } else if (t->is_open()) {
        needs_annotation(*e->left);
        return types.unknown();
    }
    if (!e->name || !refuse_method_value(*e))
        program.no_field(*e, t);
    return types.unknown();
}

/* a[i] of a t by an impl of Index; null: there is none */
Type *Checker::index_by_trait(Expression *e, Type *t)
{
    const Trait *index = program.index_trait;
    if (!index)
        return nullptr;
    if (t->is(Type::Kind::Array))
        t = types.slice(t->element);
    TraitRef wanted = program.open_ref(*index, t);
    const size_t mark = types.mark();
    if (!types.unify(wanted.arguments[1], e->right->type) ||
        program.satisfies(wanted, true) == Match::None) {
        types.undo(mark);
        /* (the only impl says what the index is coerced to) */
        wanted = program.open_ref(*index, t);
        if (program.satisfies(wanted, true) != Match::One ||
            TypeTable::known(wanted.arguments[1])->is_open() ||
            !coerce(e->right, wanted.arguments[1])) {
            types.undo(mark);
            return nullptr;
        }
    }
    e->callee =
        instance(types.definition(index->functions[0], wanted.arguments));
    Type *reference = settled(program.signature_of(e->callee).result);
    return settled(reference->element);
}

/* e, of an impl of Index, is written to; false: there is no IndexMut */
bool Checker::index_mutable(Expression *e)
{
    const Trait *index = program.index_mutable_trait;
    if (!index)
        return false;
    const TraitRef wanted{.trait = index, .arguments = e->callee->arguments};
    if (program.satisfies(wanted, true) == Match::None)
        return false;
    e->callee =
        instance(types.definition(index->functions[0], wanted.arguments));
    return true;
}

/* an end of a range that is of a t's elements */
void Checker::demand_index(Expression *e, const Type &t)
{
    if (!e)
        return;
    const uint32_t failures = unit.failures();
    Type *index = settled(check(e, types.usize));
    if (unit.failures() != failures || coerce(e, types.usize))
        return;
    Spelled spelled(types, types.slice(t.element)), by(types, index);
    unit.error(e->at, "E0277",
               "the type `%s` cannot be indexed by a range of `%s`",
               spelled.c_str(), by.c_str());
}

/* a[i], a place; a[i..j], a slice's; both the language's own for a usize and
   an array or a slice (reference.expressions.array.index) */
Type *Checker::check_index(Expression *e)
{
    without_implicit(e->left);
    e->peeled = 0;
    e->callee = nullptr;
    Type *t = peel(check(e->left, nullptr), e->peeled);
    const bool is_range = e->right->kind == Expression::Kind::Range;
    Type *index = nullptr;
    for (;;) {
        const bool has_elements =
            t->is(Type::Kind::Array) || t->is(Type::Kind::Slice);
        if (has_elements && is_range && !index) {
            Expression *range = e->right;
            expressions.push_back(range);
            range->type = types.unit_type;
            range->adjusted = nullptr;
            range->adjustment = Adjustment::None;
            demand_index(range->left, *t);
            demand_index(range->right, *t);
            return types.slice(t->element);
        }
        const bool may_index =
            has_elements || t->is(Type::Kind::Str) ||
            (program.index_trait &&
             program.satisfies(program.open_ref(*program.index_trait, t),
                               false) != Match::None);
        if (!may_index && dereference(e->left, e->peeled, t)) {
            t = peel(t, e->peeled);
            continue;
        }
        if (!index) {
            Type *expected = nullptr;
            if (has_elements)
                expected = types.usize;
            index = check(e->right, expected);
            if (types.resolve(index, false)->has_unknown)
                settle();
            index = settled(index);
        }
        if (has_elements &&
            (index->is(Type::Kind::Never) || index->is(Type::Kind::Integer) ||
             index->is(Type::Kind::Unknown)) &&
            coerce(e->right, types.usize))
            return t->element;
        if (Type *element = index_by_trait(e, t))
            return element;
        if (has_elements || t->is(Type::Kind::Str)) {
            Spelled spelled(types, t), by(types, e->right->type);
            unit.error(e->right->at, "E0277",
                       "the type `%s` cannot be indexed by `%s`",
                       spelled.c_str(), by.c_str());
            return types.unknown();
        }
        if (!dereference(e->left, e->peeled, t))
            break;
        t = peel(t, e->peeled);
    }
    Spelled spelled(types, t);
    unit.error(e->at, "E0608", "cannot index into a value of type `%s`",
               spelled.c_str());
    return types.unknown();
}

/* a range that is a value: Range<T>, RangeInclusive<T>, RangeFrom<T>, ... */
Type *Checker::check_range(Expression *e, Type *expected)
{
    if (!e->right && e->is_inclusive) {
        unit.error(e->at, "E0586", "inclusive range with no end");
        return types.unknown();
    }
    if (!e->left && !e->right)
        return types.adt(program.lang_adt("RangeFull"), {});
    Type *element = nullptr;
    if (expected) {
        expected = TypeTable::known(expected);
        if (expected->is(Type::Kind::Adt) && expected->arguments.count == 1)
            element = expected->arguments[0];
    }
    const char *name = "RangeFrom";
    if (e->left) {
        element = check(e->left, element);
    } else {
        element = check(e->right, element);
        name = "RangeTo";
    }
    if (e->left && e->right) {
        name = "Range";
        check(e->right, element);
        if (!types.unify(element, e->right->type))
            mismatch(e->right->at, element, e->right->type);
    }
    if (e->is_inclusive && e->left)
        name = "RangeInclusive";
    else if (e->is_inclusive)
        name = "RangeToInclusive";
    /* (core::range's, which are Copy and no iterators) */
    if (unit.has_newer_library && (e->left || e->is_inclusive) &&
        unit.has_feature(*environment.module->root(), "new_range"))
        name = unit.pool.text(name, strlen(name), "Copy", 4, "");
    return types.adt(program.lang_adt(name), {.items = &element, .count = 1});
}

Type *Checker::check_tuple(Expression *e, Type *expected)
{
    if (expected)
        expected = TypeTable::known(expected);
    bool fits = expected && expected->is(Type::Kind::Tuple) &&
                expected->arguments.count == e->items.count;
    OwnedArray<Type *> elements;
    for (uint32_t i = 0; i < e->items.count; i++) {
        if (fits) {
            demand(e->items[i], expected->arguments[i]);
            elements.push_back(expected->arguments[i]);
        } else {
            /* (`(return, 1)`: what else is said of it) */
            Type *element = check(e->items[i], nullptr);
            if (TypeTable::known(element)->is(Type::Kind::Never)) {
                element = types.unknown();
                adjust(e->items[i], Adjustment::Diverges, element);
            }
            elements.push_back(element);
        }
    }
    return types.tuple(unit.pool.list(elements));
}

/* [a, b], [a; n] */
Type *Checker::check_array(Expression *e, Type *expected)
{
    Type *element = nullptr;
    if (expected) {
        expected = TypeTable::known(expected);
        if (expected->is(Type::Kind::Array) || expected->is(Type::Kind::Slice))
            element = expected->element;
    }
    if (e->kind == Expression::Kind::Repeat) {
        if (element)
            demand(e->left, element);
        else
            element = check(e->left, nullptr);
        Type *made =
            types.array(element, program.repeat_of(*e->right, environment));
        /* (that it is copied may say what it is) */
        if (program.copy_trait && e->left->kind != Expression::Kind::Constant &&
            types.resolve(element, false)->has_unknown)
            open_repeats.push_back(made);
        return made;
    }
    /* (`[_; 2]` of two functions' names: a pointer is what both are) */
    Type *wanted = element;
    if (element && TypeTable::known(element)->is(Type::Kind::Unknown))
        element = nullptr;
    Join j{.type = element, .is_demanded = element != nullptr};
    for (Expression *item : e->items)
        join(j, item, element);
    if (e->items.empty() && !element)
        j.type = types.unknown();
    /* (`[return]`: what else is said of it) */
    if (!element && !j.type)
        j.type = types.unknown();
    if (wanted && !element && !types.unify(wanted, joined(j)))
        mismatch(e->at, wanted, j.type);
    return types.array(joined(j), e->items.count);
}

/* const { }: no code of the function's, whose variables it may not use
   (reference.expressions.block.const) */
Type *Checker::check_constant_block(Expression *e, Type *expected)
{
    Type *outer_result = result;
    OpenLoop *outer_loops = loops, *outer_around = loops_around;
    if (loops)
        loops_around = loops;
    Type *outer_closure = std::exchange(closure, nullptr);
    const size_t was_outside = outside_constant;
    const bool was_ended = ended;
    result = nullptr;
    loops = nullptr;
    outside_constant = scope.size();
    const Constness was_from = std::exchange(called_from, Constness::Always);
    Type *t = check(e->left, expected);
    result = outer_result;
    loops = outer_loops;
    loops_around = outer_around;
    closure = outer_closure;
    outside_constant = was_outside;
    called_from = was_from;
    ended = was_ended;
    return t;
}

Type *Checker::check_struct(Expression *e, Type *expected)
{
    Type *t = nullptr;
    const uint32_t failures = unit.failures();
    e->variant = variant_of_path(*e->path, Namespace::Type, t);
    if (!e->variant) {
        if (unit.failures() == failures)
            unit.error(e->at, "E0422", "cannot find struct or variant `%.*s`",
                       unit.length_of(e->path->last().name),
                       unit.text_of(e->path->last().name));
        for (const FieldValue &f : e->fields)
            check(f.value, nullptr);
        return types.unknown();
    }
    if (expected && !program.unsized_tail(TypeTable::known(expected))) {
        size_t mark = types.mark();
        if (!types.unify(t, expected))
            types.undo(mark);
    }
    const Variant &v = *e->variant;
    if (is_open_to(*environment.module, *v.adt, v.is_open))
        unit.error(e->at, "E0639",
                   "cannot create what is non-exhaustive with a struct "
                   "expression");
    if (v.adt->is_union && (e->fields.count != 1 || e->left))
        unit.error(e->at, "E0784",
                   "union expressions should have exactly one field");
    OwnedArray<bool> given;
    given.resize(v.fields.count);
    bool has_unknown = false;
    bounds_decide(t);
    open_values.push_back(t);
    for (const FieldValue &f : e->fields) {
        uint32_t at = 0;
        while (at < v.fields.count && v.fields[at].name != f.name)
            at++;
        if (at == v.fields.count) {
            const char *code = "E0560", *what = "struct";
            if (v.adt->is_enum) {
                code = "E0559";
                what = "variant";
            } else if (v.adt->is_union) {
                what = "union";
            }
            if (v.is_unfinished)
                unit.hushed++;
            else
                unit.error(f.at, code, "%s `%.*s` has no field named `%.*s`",
                           what, unit.length_of(v.name), unit.text_of(v.name),
                           unit.length_of(f.name), unit.text_of(f.name));
            check(f.value, nullptr);
            has_unknown = true;
            continue;
        }
        if (given[at])
            unit.error(f.at, "E0062", "field `%.*s` specified more than once",
                       unit.length_of(f.name), unit.text_of(f.name));
        given[at] = true;
        require_field(f.at, "E0451", v, v.fields[at]);
        demand(f.value, program.field_type(t, v, at));
    }
    open_values.pop_back();
    if (e->left) {
        demand(e->left, t);
        return t;
    }
    if (e->has_rest)
        unit.error(e->at, "E0797", "base expression required after `..`");
    if (has_unknown || e->has_rest)
        return t;
    for (uint32_t i = 0; i < v.fields.count && !v.adt->is_union; i++)
        if (!given[i]) {
            unit.error(e->at, "E0063",
                       "missing field `%.*s` in initializer of `%.*s`",
                       unit.length_of(v.fields[i].name),
                       unit.text_of(v.fields[i].name), unit.length_of(v.name),
                       unit.text_of(v.name));
            break;
        }
    return t;
}

/* e?: an Option's or Result's value, or the function returns */
Type *Checker::check_try(Expression *e)
{
    Type *t = settled(check(e->left, nullptr));
    const Adt *option = program.lang_adt("option_type");
    const Adt *of_result = program.lang_adt("result_type");
    const bool is_known =
        t->is(Type::Kind::Adt) && (t->adt == option || t->adt == of_result);
    if (t->is(Type::Kind::Unknown) && t->unknown == Type::Unknown::Any &&
        unit.failures() == began) {
        TraitRef about;
        if (open_question(*e->left, about))
            refuse_open_question(*e->left);
        else
            needs_annotation(*e->left);
        return types.unknown();
    }
    if (!is_known &&
        (!program.try_trait || t->is(Type::Kind::Unknown) ||
         program.satisfies(program.standard_ref(*program.try_trait, t),
                           false) == Match::None)) {
        unit.error(e->at, "E0277",
                   "the `?` operator can only be applied to values of type "
                   "`Option` or `Result`");
        return types.unknown();
    }
    Type *returned = types.unit_type, *leaves_with = result;
    const OpenLoop *block = loops;
    while (block && !block->loop->is_try_block)
        block = block->outer;
    e->loop = nullptr;
    if (block) {
        e->loop = block->loop;
        block->loop->broken = true;
        leaves_with = block->join->type;
    }
    if (leaves_with)
        returned = settled(leaves_with);
    if (is_known && returned->is_open()) {
        /* (a closure's: what `?` returns says it) */
        std::array<Type *, 2> arguments = {types.unknown(), types.unknown()};
        static_cast<void>(types.unify(
            returned, types.adt(t->adt, {.items = arguments.data(),
                                         .count = t->arguments.count})));
        returned = TypeTable::known(leaves_with);
    }
    if (is_known && returned->is(Type::Kind::Adt) && returned->adt == t->adt) {
        if (t->adt == of_result)
            convert_error(e, t->arguments[1], returned->arguments[1]);
        return t->arguments[0];
    }
    if (!program.try_trait || returned->is(Type::Kind::Unknown) ||
        program.satisfies(program.standard_ref(*program.try_trait, returned),
                          false) == Match::None) {
        unit.error(e->at, "E0277",
                   "the `?` operator can only be used in a function that "
                   "returns the same `Option` or `Result`");
        if (is_known)
            return t->arguments[0];
        return types.unknown();
    }
    if (unit.has_newer_library) {
        /* match e.branch() { Continue(v) => v,
                              Break(r) => return from_residual(r) } */
        e->callee =
            instance(program.method_named(*program.try_trait, "branch", t));
        const Type *flow = settled(program.signature_of(e->callee).result);
        const Trait *residual = program.library_item("FromResidual").trait;
        const std::array<Type *, 2> of = {returned, flow->arguments[0]};
        const TraitRef from{.trait = residual,
                            .arguments = unit.pool.list(of.data(), 2)};
        if (program.satisfies(from, false) == Match::None)
            unit.error(e->at, "E0277",
                       "the `?` operator can only be used in a function that "
                       "returns the same `Option` or `Result`");
        e->add_more(unit.pool).helpers[1] =
            instance(types.definition(residual->functions[0], from.arguments));
        return flow->arguments[1];
    }
    /* match e.into_result() { Ok(v) => v,
                               Err(e) => return from_error(from(e)) } */
    e->callee =
        instance(program.method_named(*program.try_trait, "into_result", t));
    e->add_more(unit.pool).helpers[1] = instance(
        program.method_named(*program.try_trait, "from_error", returned));
    Type *parts = settled(program.signature_of(e->callee).result);
    convert_error(e, parts->arguments[1],
                  program.signature_of(e->more().helpers[1]).parameters[0]);
    return parts->arguments[0];
}

/* the error of e? is returned as a `to` */
void Checker::convert_error(Expression *e, Type *error, Type *to)
{
    /* (`let n: i32 = s.parse()?`: its error is known by what n is, and that of
       `-> Result<(), impl Debug>` by what the function returns; a `try` block's
       is the operand's) */
    const bool is_later = program.from_trait &&
                          settled(error)->is_open() != settled(to)->is_open() &&
                          !(e->loop && settled(to)->is_open());
    size_t mark = types.mark();
    if (!is_later && types.unify(error, to))
        return;
    types.undo(mark);
    if (program.from_trait) {
        std::array<Type *, 2> arguments = {to, error};
        const TraitRef wanted{.trait = program.from_trait,
                              .arguments = unit.pool.list(arguments.data(), 2)};
        if (program.satisfies(wanted, false) != Match::None) {
            e->add_more(unit.pool).helpers[0] = instance(types.definition(
                program.from_trait->functions[0], wanted.arguments));
            return;
        }
    }
    Spelled from(types, error), into(types, to);
    unit.error(e->at, "E0277", "`?` couldn't convert the error `%s` to `%s`",
               from.c_str(), into.c_str());
}

/* ---- all of them ---- */

/* a number's suffix that is no type: 1u7 has the letter of one, of `letters` */
void Checker::refuse_suffix(const Expression &e, const char *kind,
                            const char *of, std::string_view letters)
{
    const std::string_view text = unit.written(e.suffix);
    bool is_width = text.size() > 1 && letters.contains(text[0]);
    for (size_t i = 1; i < text.size(); i++)
        is_width = is_width && text[i] >= '0' && text[i] <= '9';
    if (is_width)
        unit.error(e.at, nullptr, "invalid width `%.*s` for %s literal",
                   static_cast<int>(text.size() - 1), text.data() + 1, kind);
    else if (text[0] == 'B' || text[0] == 'O' || text[0] == 'X')
        unit.error(e.at, nullptr, "invalid base prefix for number literal");
    else
        unit.error(e.at, nullptr, "invalid suffix `%.*s` for %s literal",
                   static_cast<int>(text.size()), text.data(), of);
}

/* 0b1f32 */
void Checker::refuse_base(const Expression &e)
{
    const char *base = "hexadecimal";
    const std::string_view text = unit.text_at({.at = e.at, .length = 2});
    if (text == "0o")
        base = "octal";
    else if (text == "0b")
        base = "binary";
    unit.error(e.at, nullptr, "%s float literal is not supported", base);
}

/* what is wrong with a literal, which one that a macro drops may have */
void Checker::check_literal(const Expression &e)
{
    const char *kind = nullptr;
    switch (e.kind) {
    case Expression::Kind::Integer:
        if (e.is_too_large)
            unit.error(e.at, nullptr, "integer literal is too large");
        return;
    case Expression::Kind::Character:
        kind = "char";
        break;
    case Expression::Kind::String:
        kind = "string";
        break;
    case Expression::Kind::ByteString:
        kind = "byte string";
        break;
    case Expression::Kind::CString:
        kind = "C string";
        break;
    default:
        return;
    }
    if (e.suffix)
        unit.error(e.at, nullptr, "suffixes on %s literals are invalid", kind);
}

Type *Checker::check_integer(Expression *e, Type *expected)
{
    if (e->suffix) {
        Type *t = types.named(e->suffix);
        if (t && t->is_integral())
            return t;
        if (t && t->is_number())
            refuse_base(*e);
        else
            refuse_suffix(*e, "integer", "number", "iu");
        return types.unknown(Type::Unknown::Integer);
    }
    if (expected && TypeTable::known(expected)->is_integral())
        return TypeTable::known(expected);
    return types.unknown(Type::Unknown::Integer);
}

Type *Checker::check(Expression *e, Type *expected)
{
    e->adjustment = Adjustment::None;
    e->adjusted = nullptr;
    e->adjusted_count = 0;
    e->callee = nullptr;
    if (e->its_more)
        e->its_more->helpers = {};
    e->local = nullptr;
    e->constant = nullptr;
    e->variant = nullptr;
    e->is_known = false;
    e->known = nullptr;
    e->is_reborrowed = false;
    e->is_refused = false;
    e->is_lent_again = false;
    if (depth > deepest_nesting || port::stack_guard_low()) {
        unit.unsupported(e->at, "an expression nested this deep");
        e->type = types.unknown();
        return e->type;
    }
    expressions.push_back(e);
    e->called_from = called_from;
    reached = e->at;
    depth++;
    e->type = check_kind(e, expected);
    depth--;
    if (TypeTable::known(e->type)->is(Type::Kind::Never))
        ended = true;
    return e->type;
}

/* what is no literal has the type that it would have as one */
Type *Checker::wrong_literal(const Expression &e)
{
    unit.hushed++; /* (what it makes unknown is no other error) */
    switch (e.kind) {
    case Expression::Kind::Integer:
        return types.unknown(Type::Unknown::Integer);
    case Expression::Kind::Float:
        return types.unknown(Type::Unknown::Float);
    case Expression::Kind::String:
        return types.reference(types.str, false);
    default:
        return types.unknown();
    }
}

Type *Checker::check_kind(Expression *e, Type *expected)
{
    if (e->is_wrong)
        return wrong_literal(*e);
    check_literal(*e);
    switch (e->kind) {
    case Expression::Kind::Integer:
        if (e->more().offset) {
            require_parts(e->more().offset->of->at,
                          program.convert(*e->more().offset->of, environment));
            OwnedArray<Type *> parts;
            e->value =
                program.offset_of(*e->more().offset, environment, &parts);
            /* (a slice, or a struct that ends with one) */
            const bool allows_slices = unit.has_feature(
                *environment.module->root(), "offset_of_slice");
            for (Type *part : parts) {
                const Type *tail = program.unsized_tail(part);
                if (!allows_slices || !tail || !tail->is(Type::Kind::Slice))
                    require_size(e->at, part);
            }
            return types.usize;
        }
        return check_integer(e, expected);
    case Expression::Kind::Float: {
        Type *t = types.unknown(Type::Unknown::Float);
        if (e->suffix)
            t = types.named(e->suffix);
        else if (expected && TypeTable::known(expected)->is(Type::Kind::Float))
            t = TypeTable::known(expected);
        if (e->suffix && t && environment.module)
            program.require_type(*t, *environment.module, e->at);
        if (t && t->is_number() && !t->is_integral())
            return t;
        refuse_suffix(*e, "float", "float", "f");
        return types.f64;
    }
    case Expression::Kind::Bool:
        return types.boolean;
    case Expression::Kind::Character:
        return types.character;
    case Expression::Kind::String:
        return types.reference(types.str, false);
    case Expression::Kind::ByteString:
        return types.reference(types.array(types.u8, e->text.count), false);
    case Expression::Kind::CString:
        if (program.c_string)
            return types.reference(types.adt(program.c_string, {}), false);
        unit.unsupported(e->at,
                         "a C string literal without the library's files");
        return types.unknown();
    case Expression::Kind::Path: {
        const size_t mark = types.mark();
        Type *t = check_path(e, expected);
        if (!e->variant || e->variant->shape != Variant::Shape::Tuple)
            return t;
        types.undo(mark);
        make_constructor(e);
        return check_closure(e, expected);
    }
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
        e->left->is_negated = e->kind == Expression::Kind::Negate;
        {
            check(e->left, expected);
            uint32_t count = 0;
            const Trait *t = program.not_trait;
            if (e->kind == Expression::Kind::Negate)
                t = program.negate_trait;
            const Type *of_what = peel(e->left->type, count);
            /* (what is not known yet may turn out to have an impl) */
            if (!has_operators(*of_what) || is_open_operand(*of_what))
                return operator_result(e, *t);
            read_operand(e->left);
            Type *of = used_type(e->left);
            if (e->kind == Expression::Kind::Negate &&
                of->is(Type::Kind::Integer) && !of->is_signed) {
                refuse_operator(e, of, "E0600", "-");
                e->is_refused = true;
            }
            return used_type(e->left);
        }
    case Expression::Kind::Dereference: {
        Type *t = required(check(e->left, nullptr));
        /* (&raw const *p reads nothing) */
        if (t->is(Type::Kind::Pointer) && e != raw_operand)
            require_unsafe(e->at, "dereference of raw pointer");
        if (t->is(Type::Kind::Pointer) || t->is(Type::Kind::Reference))
            return t->element;
        e->peeled = 0;
        if (Type *target = dereferenced(t, false, e->callee))
            return target;
        Spelled spelled(types, t);
        unit.error(e->at, "E0614", "type `%s` cannot be dereferenced",
                   spelled.c_str());
        return types.unknown();
    }
    case Expression::Kind::Box: {
        Type *element = nullptr;
        if (expected) {
            expected = TypeTable::known(expected);
            if (program.is_box(*expected))
                element = expected->arguments[0];
        }
        if (!program.box) {
            unit.unsupported(e->at, "`box` without alloc");
            return types.unknown();
        }
        check(e->left, element);
        return program.box_of(used_type(e->left));
    }
    case Expression::Kind::Borrow: {
        Type *element = nullptr;
        if (expected) {
            expected = TypeTable::known(expected);
            if (expected->is(Type::Kind::Reference) ||
                expected->is(Type::Kind::Pointer))
                element = expected->element;
        }
        if (e->is_raw)
            raw_operand = e->left;
        /* (a value that is made there is coerced where it is made: &{ x }) */
        if (element && !e->is_raw &&
            (e->left->kind == Expression::Kind::Block ||
             e->left->kind == Expression::Kind::If) &&
            !TypeTable::known(element)->is_open() &&
            !TypeTable::known(element)->is_unsized()) {
            demand(e->left, element);
            element = e->left->type;
        } else {
            element = check(e->left, element);
        }
        if (e->is_mutable && is_place(e->left))
            require_mutable(e->left, e->at, false);
        const bool is_function = e->is_symbol && TypeTable::known(element)->is(
                                                     Type::Kind::Definition);
        if (e->is_symbol && !is_function &&
            !(e->left->constant && e->left->constant->is_static))
            unit.error(e->at, nullptr, "invalid `sym` operand");
        else if (e->is_raw && !is_function && !is_place(e->left))
            unit.error(e->at, "E0745", "cannot take address of a temporary");
        if (e->is_raw)
            return types.pointer(element, e->is_mutable);
        return types.reference(element, e->is_mutable);
    }
    case Expression::Kind::Binary:
        return check_binary(e);
    case Expression::Kind::LogicalAnd:
    case Expression::Kind::LogicalOr: {
        demand(e->left, types.boolean);
        /* (the right one is not always evaluated) */
        bool before = ended;
        demand(e->right, types.boolean);
        ended = before;
        return types.boolean;
    }
    case Expression::Kind::Assign:
        return check_assignment(e);
    case Expression::Kind::CompoundAssign:
        return check_compound(e);
    case Expression::Kind::Cast:
        return check_cast(e, expected);
    case Expression::Kind::Call:
        return check_call(e, expected);
    case Expression::Kind::MethodCall:
        return check_method_call(e, expected);
    case Expression::Kind::Field:
        return check_field(e);
    case Expression::Kind::Index:
        return check_index(e);
    case Expression::Kind::Range:
        return check_range(e, expected);
    case Expression::Kind::Tuple:
        return check_tuple(e, expected);
    case Expression::Kind::Array:
    case Expression::Kind::Repeat:
        return check_array(e, expected);
    case Expression::Kind::Struct:
        return check_struct(e, expected);
    case Expression::Kind::Block: {
        return check_block_expression(*e, expected, false);
    }
    case Expression::Kind::If:
        return check_if(e, expected, false);
    case Expression::Kind::Let:
        unit.error(e->at, nullptr,
                   "expected expression, found `let` statement");
        return types.boolean;
    case Expression::Kind::While:
    case Expression::Kind::Loop:
        return check_loop(e, expected, false);
    case Expression::Kind::For:
        return check_for(e);
    case Expression::Kind::Match:
        return check_match(e, expected, false);
    case Expression::Kind::Return:
    case Expression::Kind::Break:
    case Expression::Kind::Continue:
        return check_jump(e);
    case Expression::Kind::Try:
        return check_try(e);
    case Expression::Kind::Closure:
        return check_closure(e, expected);
    case Expression::Kind::Constant:
        return check_constant_block(e, expected);
    case Expression::Kind::Await:
        return check_await(e);
    case Expression::Kind::Yield:
        return check_yield(e);
    }
    return types.unknown();
}

} // namespace rust

} // extern "C++"
