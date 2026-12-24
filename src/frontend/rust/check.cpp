/*
 * check.cpp: a function's instance or a constant checked, and what is
 * checked once every type in it is known (checker.h).
 */
#include "checker.h"
#include "intrinsics.h"

namespace rust
{

void Checker::mismatch(Location at, Type *expected, Type *found)
{
    Spelled wanted(types, expected), got(types, found);
    unit.error(at, "E0308", "mismatched types: expected `%s`, found `%s`",
               wanted.c_str(), got.c_str());
}

void Checker::require_unsafe(Location at, const char *what)
{
    if (!in_unsafe)
        unit.error(at, "E0133", "%s is unsafe and requires unsafe block", what);
}

void Checker::enter(const Environment &in)
{
    environment = in;
    environment.allows_unknown = true;
    scope.resize(0);
    expressions.resize(0);
    patterns.resize(0);
    locals.resize(0);
    irrefutable.resize(0);
    loops = nullptr;
    in_alternative = false;
    in_unsafe = false;
    ended = false;
    block_scope = in.module;
    pattern_scope = 0;
}

bool Checker::check_function(Type *definition)
{
    uint32_t before = unit.errors;
    const Function &f = *definition->function;
    Type *viewed = program.with_parameters(definition);
    enter(program.environment_of(viewed));
    SignatureTypes signature = program.signature_of(viewed);
    result = signature.result;
    in_unsafe = f.is_unsafe;
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        check_pattern(f.parameters[i].pattern, signature.parameters[i],
                      Binding::Value);
        irrefutable.append(f.parameters[i].pattern);
        if (TypeTable::known(signature.parameters[i])->is_unsized())
            unit.error(f.parameters[i].type->at, "E0277",
                       "the size of this parameter cannot be known at "
                       "compilation time");
    }
    Type *body = check_block(f.body, result, true);
    /* (a tail expression has been checked against it) */
    if (!f.body->tail && !TypeTable::known(body)->is(Type::Kind::Never) &&
        !types.unify(result, body))
        mismatch(f.body->at, result, body);
    return finish(before);
}

bool Checker::check_constant(Constant &c)
{
    if (c.state == Constant::State::Checked || !c.value)
        return true;
    if (c.state == Constant::State::Checking) {
        unit.error(c.at, "E0391", "cycle detected when evaluating `%.*s`",
                   unit.length_of(c.name), unit.text_of(c.name));
        return false;
    }
    uint32_t before = unit.errors;
    c.state = Constant::State::Checking;
    enter({.module = c.module});
    result = nullptr;
    demand(c.value, program.constant_type(c));
    bool good = finish(before);
    /* (once: what overflows is part of all that uses it) */
    for (size_t i = expressions.size(); good && i-- > 0;) {
        const Expression &e = *expressions[i];
        uint64_t bits = 0;
        if ((e.kind == Expression::Kind::Binary ||
             e.kind == Expression::Kind::Negate) &&
            program.evaluate(e, e.type, environment, bits) ==
                Evaluation::Overflow) {
            unit.error(e.at, "E0080", "evaluation of constant value failed");
            good = false;
        }
    }
    c.state = Constant::State::Checked;
    return good;
}

void Checker::check_impl(Impl &i)
{
    if (!i.trait)
        return;
    for (Function *own : i.functions)
        for (Function *declared : i.trait->functions) {
            if (own->name != declared->name)
                continue;
            if (own->has_self != declared->has_self ||
                own->parameters.count != declared->parameters.count)
                unit.error(own->at, "E0050",
                           "method `%.*s` does not take the parameters its "
                           "trait declares",
                           unit.length_of(own->name), unit.text_of(own->name));
            else if (own->generics.count != declared->generics.count)
                unit.error(own->at, "E0049",
                           "method `%.*s` does not have the generic parameters "
                           "its trait declares",
                           unit.length_of(own->name), unit.text_of(own->name));
            else if (i.generics.empty() && own->generics.empty()) {
                Type *self = program.convert(*i.self_type, {});
                SignatureTypes a =
                    program.signature_of(types.definition(own, {}));
                SignatureTypes b = program.signature_of(
                    types.definition(declared, {.items = &self, .count = 1}));
                bool agrees = types.unify(a.result, b.result);
                for (uint32_t n = 0; n < a.parameters.count; n++)
                    agrees =
                        agrees && types.unify(a.parameters[n], b.parameters[n]);
                if (!agrees)
                    unit.error(own->at, "E0053",
                               "method `%.*s` has an incompatible type for "
                               "trait `%.*s`",
                               unit.length_of(own->name),
                               unit.text_of(own->name),
                               unit.length_of(i.trait->name),
                               unit.text_of(i.trait->name));
            }
        }
    if (!i.generics.empty())
        return;
    Type *self = program.convert(*i.self_type, {});
    for (const Path *super : i.trait->supertraits) {
        const Trait *t = unit.trait_of_path(*super);
        if (t && program.satisfies(self, *t))
            continue;
        Spelled spelled(types, self);
        unit.error(i.at, "E0277", "the trait bound `%s: %.*s` is not satisfied",
                   spelled.c_str(), unit.length_of(super->last().name),
                   unit.text_of(super->last().name));
    }
}

/* ---- once the types are known ---- */

void Checker::check_bounds(Location at, Type *definition)
{
    const Function &f = *definition->function;
    List<Type *> arguments = definition->arguments;
    Type *by = nullptr;
    const Trait *missing = nullptr;
    if (f.trait) {
        if (!program.satisfies(arguments[0], *f.trait)) {
            by = arguments[0];
            missing = f.trait;
        }
        arguments = {.items = arguments.items + 1,
                     .count = arguments.count - 1};
    } else if (f.impl) {
        missing = program.unsatisfied(f.impl->generics, arguments, by);
        arguments = {.items = arguments.items + f.impl->generics.count,
                     .count = arguments.count - f.impl->generics.count};
    }
    if (!missing)
        missing = program.unsatisfied(f.generics, arguments, by);
    if (!missing)
        return;
    Spelled spelled(types, by);
    unit.error(at, "E0277", "the trait bound `%s: %.*s` is not satisfied",
               spelled.c_str(), unit.length_of(missing->name),
               unit.text_of(missing->name));
}

/* a derived function goes through of's fields: each has the trait */
void Checker::check_parts(Expression *e, Type *of, const Trait &trait)
{
    if (!of->is(Type::Kind::Adt))
        return;
    for (const Variant &v : of->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++) {
            Type *field = program.field_type(of, v, i);
            if (program.satisfies(field, trait))
                continue;
            Spelled spelled(types, field);
            unit.error(v.fields[i].at, "E0277",
                       "the trait bound `%s: %.*s`, which a derive needs, is "
                       "not satisfied",
                       spelled.c_str(), unit.length_of(trait.name),
                       unit.text_of(trait.name));
        }
}

void Checker::finish_call(Expression *e)
{
    const Function &f = *e->callee->function;
    /* (a call's path is checked as one) */
    if (e->kind == Expression::Kind::MethodCall)
        check_bounds(e->at, e->callee);
    switch (f.intrinsic) {
    case Intrinsic::EqualParts:
        check_parts(e, e->callee->arguments[0], *program.equal_trait);
        break;
    case Intrinsic::CloneParts:
        check_parts(e, e->callee->arguments[0], *program.clone_trait);
        break;
    case Intrinsic::FormatParts:
        check_parts(e, e->callee->arguments[0], *program.debug_trait);
        break;
    default:
        break;
    }
    if (e->kind == Expression::Kind::MethodCall && e->peeled && !e->borrows) {
        Type *of = used_type(e->left);
        for (uint32_t i = 0; i < e->peeled; i++)
            of = of->element;
        if (!program.is_copy(of))
            unit.error(e->at, "E0507",
                       "cannot move out of a reference to call this method");
    }
    if (!f.is_variadic)
        return;
    for (uint32_t i = f.parameters.count; i < e->items.count; i++) {
        const Type &t = *used_type(e->items[i]);
        bool passes = t.is(Type::Kind::Pointer) || t.is(Type::Kind::Function) ||
                      (t.is(Type::Kind::Reference) && !t.element->is_unsized());
        if (t.is_number())
            passes = t.bits >= 32 && !(t.is(Type::Kind::Float) && t.bits == 32);
        if (!passes)
            unit.error(e->items[i]->at, "E0617",
                       "can't pass this type to a variadic function");
    }
}

static bool is_thin_pointer(const Type &t)
{
    return (t.is(Type::Kind::Pointer) || t.is(Type::Kind::Reference)) &&
           !t.element->is_unsized();
}

/* reference.expressions.operator-expr.type-cast */
void Checker::finish_cast(Expression *e)
{
    const Type &from = *used_type(e->left), &to = *e->type;
    if (&from == &to)
        return;
    bool from_integer = from.is(Type::Kind::Integer);
    bool to_integer = to.is(Type::Kind::Integer);
    bool good = from.is_number() && to.is_number();
    if (to_integer)
        good = good || from.is(Type::Kind::Bool) ||
               from.is(Type::Kind::Character) || Program::is_plain_enum(from) ||
               from.is(Type::Kind::Function) ||
               from.is(Type::Kind::Definition) ||
               (from.is(Type::Kind::Pointer) && is_thin_pointer(from));
    else if (to.is(Type::Kind::Character))
        good = from_integer && from.bits == 8 && !from.is_signed;
    else if (to.is(Type::Kind::Pointer) && is_thin_pointer(to))
        good = from_integer || is_thin_pointer(from) ||
               from.is(Type::Kind::Pointer) || from.is(Type::Kind::Function);
    /* (a reference's coercion to the pointer has been tried) */
    if (from.is(Type::Kind::Reference))
        good = false;
    if (good)
        return;
    Spelled source(types, used_type(e->left)), target(types, e->type);
    if (to.is(Type::Kind::Character) && from_integer)
        unit.error(e->at, "E0604", "only `u8` can be cast as `char`, not `%s`",
                   source.c_str());
    else
        unit.error(e->at, "E0605", "non-primitive cast: `%s` as `%s`",
                   source.c_str(), target.c_str());
}

void Checker::finish_operator(Expression *e)
{
    if (e->callee)
        return;
    Type *left = used_type(e->left);
    const char *spelling = "-";
    bool good = left->is_number();
    if (left->is(Type::Kind::Never))
        return;
    if (e->kind == Expression::Kind::Negate) {
        if (good && left->is(Type::Kind::Integer) && !left->is_signed)
            good = false;
    } else if (e->kind == Expression::Kind::Not) {
        spelling = "!";
        good = left->is(Type::Kind::Integer) || left->is(Type::Kind::Bool);
    } else {
        spelling = operator_spelling(e->op);
        bool is_bits = e->op == Operator::And || e->op == Operator::Or ||
                       e->op == Operator::Xor;
        if (e->op == Operator::Equal || e->op == Operator::NotEqual)
            good = program.satisfies(left, *program.equal_trait);
        else if (operator_compares(e->op))
            good = program.satisfies(left, *program.compare_trait);
        else if (operator_shifts(e->op))
            good = left->is(Type::Kind::Integer) &&
                   used_type(e->right)->is(Type::Kind::Integer);
        else if (is_bits)
            good = left->is(Type::Kind::Integer) || left->is(Type::Kind::Bool);
    }
    if (good)
        return;
    Spelled spelled(types, left);
    const char *code = "E0369";
    if (e->kind == Expression::Kind::Negate || e->kind == Expression::Kind::Not)
        code = "E0600";
    else if (e->kind == Expression::Kind::CompoundAssign)
        code = "E0368";
    unit.error(e->at, code, "operator `%s` cannot be applied to type `%s`",
               spelling, spelled.c_str());
}

void Checker::finish_macro(Expression *e)
{
    if (e->macro == Macro::AssertEqual || e->macro == Macro::AssertNotEqual) {
        Type *t = used_type(e->left);
        for (const Trait *trait : {program.equal_trait, program.debug_trait}) {
            if (program.satisfies(t, *trait))
                continue;
            Spelled spelled(types, t);
            unit.error(e->left->at, "E0277", "`%s` doesn't implement `%.*s`",
                       spelled.c_str(), unit.length_of(trait->name),
                       unit.text_of(trait->name));
        }
    }
    for (const FormatPiece &piece : e->format) {
        if (!piece.is_argument)
            continue;
        Type *t = used_type(e->items[piece.argument]);
        const Trait *trait = program.display_trait;
        if (piece.debug)
            trait = program.debug_trait;
        uint32_t count = 0;
        Type *number = peel(t, count);
        if (piece.base != 'd' && !number->is(Type::Kind::Integer)) {
            unit.error(piece.at, "E0277",
                       "only an integer can be written in this base");
        } else if (!program.satisfies(t, *trait)) {
            Spelled spelled(types, t);
            unit.error(e->items[piece.argument]->at, "E0277",
                       "`%s` doesn't implement `%.*s`", spelled.c_str(),
                       unit.length_of(trait->name), unit.text_of(trait->name));
        }
    }
}

void Checker::finish_expression(Expression *e)
{
    switch (e->kind) {
    case Expression::Kind::Integer: {
        if (!e->type->is(Type::Kind::Integer))
            return;
        uint64_t greatest = integer_greatest(*e->type);
        /* -128i8 */
        if (e->is_negated && e->type->is_signed)
            greatest++;
        if (e->value > greatest) {
            Spelled spelled(types, e->type);
            unit.error(e->at, nullptr, "literal out of range for `%s`",
                       spelled.c_str());
        }
        return;
    }
    case Expression::Kind::Negate:
    case Expression::Kind::Not:
    case Expression::Kind::Binary:
    case Expression::Kind::CompoundAssign:
        finish_operator(e);
        return;
    case Expression::Kind::Cast:
        finish_cast(e);
        return;
    case Expression::Kind::Path:
        if (e->type->is(Type::Kind::Definition))
            check_bounds(e->at, e->type);
        return;
    case Expression::Kind::Call:
    case Expression::Kind::MethodCall:
        if (e->callee)
            finish_call(e);
        return;
    case Expression::Kind::Macro:
        finish_macro(e);
        return;
    case Expression::Kind::Repeat:
        if (e->type->length > 1 && !program.is_copy(e->type->element) &&
            !e->left->constant) {
            Spelled spelled(types, e->type->element);
            unit.error(e->left->at, "E0277",
                       "the trait bound `%s: Copy` is not satisfied",
                       spelled.c_str());
        }
        return;
    case Expression::Kind::For:
        if (e->source == LoopSource::Range &&
            !used_type(e->left->left)->is(Type::Kind::Integer))
            unit.unsupported(e->left->at, "a range of this type");
        return;
    case Expression::Kind::Match: {
        OwnedArray<Pattern *> arms;
        for (const Arm &arm : e->arms)
            if (!arm.guard)
                arms.append(arm.pattern);
        const Variant *missing = nullptr;
        switch (patterns_cover(program, arms, used_type(e->left), missing)) {
        case Coverage::All:
            return;
        case Coverage::TooLarge:
            unit.unsupported(e->at, "a match this complicated");
            return;
        case Coverage::Missing:
            break;
        }
        if (missing)
            unit.error(e->left->at, "E0004",
                       "non-exhaustive patterns: `%.*s` not covered",
                       unit.length_of(missing->name),
                       unit.text_of(missing->name));
        else
            unit.error(e->left->at, "E0004",
                       "non-exhaustive patterns: some values are not covered");
        return;
    }
    default:
        return;
    }
}

bool Checker::finish(uint32_t errors_before)
{
    if (unit.errors != errors_before)
        return false;
    const Expression *open = nullptr;
    for (Expression *e : expressions) {
        e->type = types.resolve(e->type, true);
        if (e->adjusted)
            e->adjusted = types.resolve(e->adjusted, true);
        if (e->callee)
            e->callee = types.resolve(e->callee, true);
        bool is_open = e->type->has_unknown ||
                       (e->adjusted && e->adjusted->has_unknown) ||
                       (e->callee && e->callee->has_unknown);
        if (is_open && !open)
            open = e;
    }
    for (Pattern *p : patterns)
        p->type = types.resolve(p->type, true);
    for (Local *local : locals) {
        local->type = types.resolve(local->type, true);
        if (local->type->has_unknown) {
            unit.error(local->at, "E0282", "type annotations needed for `%.*s`",
                       unit.length_of(local->name), unit.text_of(local->name));
            return false;
        }
    }
    if (open) {
        unit.error(open->at, "E0282", "type annotations needed");
        return false;
    }
    for (Pattern *p : patterns)
        finish_pattern(p);
    if (unit.errors != errors_before)
        return false;
    for (Expression *e : expressions) {
        finish_expression(e);
        Type *t = e->type;
        while (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer))
            t = t->element;
        program.layout_of(t);
    }
    for (Pattern *p : irrefutable) {
        OwnedArray<Pattern *> one;
        one.append(p);
        const Variant *missing = nullptr;
        Type *t = p->type;
        if (patterns_cover(program, one, t, missing) != Coverage::All)
            unit.error(p->at, "E0005", "refutable pattern in local binding");
    }
    return unit.errors == errors_before;
}

} // namespace rust
