/*
 * check.cpp: a function's instance or a constant checked, and what is
 * checked once every type in it is known (checker.h).
 */
module;

#include <algorithm>
#include <array>
#include <bit>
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

/* f::<u8>() in the body of `fn f<T>() -> impl A`, which says nothing of what
   that is: the argument that is not a parameter, or null */
Type *Checker::undefined_by(Type *t)
{
    t = TypeTable::known(t);
    if (!checked || !t->is(Type::Kind::Opaque) || t->function->is_alias ||
        t->function != checked->function)
        return nullptr;
    /* (what is unknown stays so) */
    for (Type *argument : types.resolve(t, false)->arguments)
        if (!argument->is(Type::Kind::Parameter) &&
            !argument->is(Type::Kind::Constant) && !argument->has_unknown)
            return argument;
    return nullptr;
}

void Checker::mismatch(Location at, Type *expected, Type *found)
{
    Type *other = undefined_by(found);
    if (!other)
        other = undefined_by(expected);
    if (other) {
        unit.error(at, "E0792", "expected generic type parameter, found `%s`",
                   Spelled(types, other).c_str());
        return;
    }
    Spelled wanted(types, expected), got(types, found);
    const Type *left = TypeTable::known(expected);
    const Type *right = TypeTable::known(found);
    const bool is_in_other =
        (left->is(Type::Kind::Unknown) && types.contains(found, left)) ||
        (right->is(Type::Kind::Unknown) && types.contains(expected, right));
    if (left != right && is_in_other) {
        unit.error(at, "E0275", "overflow assigning `%s` to `%s`", got.c_str(),
                   wanted.c_str());
        return;
    }
    if (checked_constant && (checked_constant->is_of_type ||
                             Program::is_direct(*checked_constant->value)))
        unit.error(at, nullptr, "the constant is not of type `%s`",
                   wanted.c_str());
    else
        unit.error(at, "E0308", "mismatched types: expected `%s`, found `%s`",
                   wanted.c_str(), got.c_str());
}

void Checker::require_unsafe(Location at, const char *what)
{
    /* (core has been compiled by rustc) */
    if (environment.module->in_core)
        return;
    if (unsafe_block)
        unsafe_block->is_used = true;
    else if (in_unsafe && checked && checked->function->delegation)
        return;
    else if (in_unsafe)
        unit.lint(Lint::UnsafeInUnsafe, at,
                  "%s is unsafe and requires unsafe block", what);
    else
        unit.error(at, "E0133", "%s is unsafe and requires unsafe block", what);
}

/* { } or unsafe { }.  Of two, one in the other, the inner is of no use if the
   outer has a use of its own, else the outer */
Type *Checker::check_block_expression(const Expression &e, Type *expected,
                                      bool demanded)
{
    if (!e.is_unsafe)
        return check_block(e.block, expected, demanded);
    const bool was_unsafe = in_unsafe;
    UnsafeBlock *outer = unsafe_block;
    UnsafeBlock own;
    const uint32_t from = useful_unsafe.size();
    in_unsafe = true;
    unsafe_block = &own;
    Type *t = check_block(e.block, expected, demanded);
    unsafe_block = outer;
    in_unsafe = was_unsafe;
    if (own.is_used) {
        for (uint32_t i = from; i < useful_unsafe.size(); i++)
            unit.lint(Lint::UnusedUnsafe, useful_unsafe[i],
                      "unnecessary `unsafe` block");
        useful_unsafe.resize(from);
        useful_unsafe.push_back(e.at);
    } else {
        unit.lint(Lint::UnusedUnsafe, e.at, "unnecessary `unsafe` block");
    }
    if (!outer)
        useful_unsafe.clear();
    return t;
}

void Checker::enter(const Environment &in)
{
    environment = in;
    environment.allows_unknown = true;
    scope.clear();
    expressions.clear();
    choices.clear();
    patterns.clear();
    locals.clear();
    open_instances.clear();
    open_repeats.clear();
    open_adts.clear();
    program.projections.clear();
    program.open_constants.clear();
    contradictions.clear();
    implicit_patterns.clear();
    destructured.clear();
    closures.clear();
    hidden.clear();
    open_values.clear();
    open_casts.clear();
    open_comparisons.clear();
    open_operators.clear();
    written_types.clear();
    written_aliases.clear();
    closure = nullptr;
    loops = nullptr;
    in_alternative = false;
    in_unsafe = false;
    unsafe_block = nullptr;
    useful_unsafe.clear();
    discarded.clear();
    lets.clear();
    loops_over.clear();
    ended = false;
    environment.block = in.module;
    pattern_scope = 0;
}

/* dyn A of an A that is not dyn compatible */
bool Checker::is_undispatched(const Type &t)
{
    if (!t.is(Type::Kind::Object) || !t.trait)
        return false;
    const uint32_t errors = unit.failures();
    unit.quiet++;
    program.require_dispatched(*t.trait, {});
    unit.quiet--;
    return unit.failures() != errors;
}

/* a t that a body has a value of */
void Checker::require_value_size(Location at, Type *t)
{
    /* (1.49's core has unsized parameters) */
    if (!environment.module->in_core)
        require_size(at, t);
}

/* a t in a type that is written, where its size matters */
bool Checker::require_size(Location at, Type *t)
{
    if (!program.unsized_tail(t) || program.is_said_sized(t))
        return require_parts(at, t);
    /* (such a type is an error itself) */
    if (is_undispatched(*TypeTable::known(t)))
        return false;
    Spelled spelled(types, t);
    unit.error(at, "E0277",
               "the size for values of type `%s` cannot be known at "
               "compilation time",
               spelled.c_str());
    return false;
}

/* ... and of the types in t.  Core's own are taken as they are */
bool Checker::require_parts(Location at, Type *t)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer))
        return require_parts(at, t->element);
    if (t->is(Type::Kind::Array) || t->is(Type::Kind::Slice))
        return require_size(at, t->element);
    if (!t->is(Type::Kind::Tuple) && !t->is(Type::Kind::Adt))
        return true;
    for (uint32_t i = 0; i < t->arguments.count; i++) {
        bool may_be_unsized = false;
        if (t->is(Type::Kind::Adt))
            may_be_unsized = t->adt->generics[i].may_be_unsized;
        /* (a tuple's last may be) */
        if (t->is(Type::Kind::Tuple))
            may_be_unsized = i + 1 == t->arguments.count;
        bool holds = true;
        if (may_be_unsized)
            holds = require_parts(at, t->arguments[i]);
        else
            holds = require_size(at, t->arguments[i]);
        if (!holds)
            return false;
    }
    return true;
}

/* the coroutines of other functions and instances that are values in `of`: how
   large one is, is known when its body is made, which checks that and may leave
   another instance of this function in the tree.  So it is done before */
void Checker::lay_out_coroutines(const Type &of)
{
    /* (without parameters there is no other instance) */
    if (of.arguments.empty())
        return;
    const bool was_being_made =
        std::exchange(of.function->is_being_made, false);
    for (const Expression *e : expressions)
        lay_out_coroutines(of, TypeTable::known(e->type));
    of.function->is_being_made = was_being_made;
}

void Checker::lay_out_coroutines(const Type &of, Type *t)
{
    if (!t->has_closure || unit.errors)
        return;
    if (t->is_coroutine() && t->closure->in != &of)
        program.layout_of(t);
    if (t->is(Type::Kind::Closure))
        return;
    if (t->element)
        lay_out_coroutines(of, TypeTable::known(t->element));
    for (Type *argument : t->arguments)
        lay_out_coroutines(of, TypeTable::known(argument));
}

bool Checker::check_function(Type *of)
{
    /* (its types may need what another instance of it returns, whose check
       leaves other types in the tree: that one is known the second time) */
    constexpr uint32_t most = 8;
    Function &f = *of->function;
    read_body(unit, f);
    for (uint32_t i = 0; i < most; i++) {
        f.checked_for = of;
        f.prepared_for = nullptr;
        if (!check_body(of))
            return false;
        if (f.checked_for == of)
            return true;
    }
    unit.unsupported(f.at, "a function that returns this many types of itself");
    return false;
}

/* while it is there, `by` is what an alias's opaque types are asked of */
class Checking
{
  public:
    Checking(Program &of, Checker *by)
        : program(of), outer(of.checker), was_erased(of.is_erased)
    {
        program.checker = by;
        program.is_erased = false;
    }
    ~Checking()
    {
        program.checker = outer;
        program.is_erased = was_erased;
    }
    Checking(const Checking &) = delete;
    Checking &operator=(const Checking &) = delete;

  private:
    Program &program;
    Checker *outer;
    bool was_erased;
};

bool Checker::check_body(Type *of)
{
    const Checking now(program, this);
    const uint32_t before = began = unit.failures();
    const Function &f = *of->function;
    /* (an impl does not give it: E0046) */
    if (!f.body) {
        unit.hushed++;
        return false;
    }
    if (f.body->refused) {
        unit.unsupported(f.at, f.body->refused);
        return false;
    }
    Type *viewed = program.with_parameters(of);
    enter(program.environment_of(viewed));
    checked = of;
    own_definition = viewed;
    checked_constant = f.constant;
    called_from = Constness::Never;
    if (f.is_unchecked)
        called_from = Constness::Never;
    else if (f.constant || f.is_compile_time)
        called_from = Constness::Always;
    else if (f.is_constant)
        called_from = Constness::Maybe;
    features = f.features;
    if (features && !f.is_unsafe && (f.trait || (f.impl && f.impl->trait)))
        unit.error(f.at, nullptr,
                   "the `target_feature` attribute cannot be applied to a safe "
                   "method of a trait");
    SignatureTypes signature = program.signature_of(viewed);
    result = program.opened_result(f, environment);
    for (uint32_t i = 0; i < f.opaques.count; i++)
        hidden.push_back(
            {.syntax = f.opaques[i], .type = environment.opened[i]});
    if (f.result)
        require_value_size(f.result->at, result);
    in_unsafe = f.is_unsafe;
    for (uint32_t i = 0; i < f.parameters.count; i++) {
        check_whole_pattern(f.parameters[i].pattern, signature.parameters[i]);
        destructured.push_back({.pattern = f.parameters[i].pattern});
        require_value_size(f.parameters[i].type->at, signature.parameters[i]);
    }
    Type *body = check_block(f.body, result, true);
    /* (a tail expression has been checked against it) */
    if (!f.body->tail && !TypeTable::known(body)->is(Type::Kind::Never) &&
        !types.unify(result, body))
        mismatch(f.body->at, result, body);
    return finish(before);
}

void Checker::mark_unreached()
{
    for (Expression *e : expressions)
        e->is_unreached = false;
    for (const Choice &c : choices) {
        Bits taken = 0;
        if (program.evaluate(*c.condition, types.boolean, {}, taken) !=
            Evaluation::Done)
            continue;
        size_t from = c.then, to = c.otherwise;
        if (taken) {
            from = c.otherwise;
            to = c.end;
        }
        for (size_t i = from; i < to; i++)
            expressions[i]->is_unreached = true;
    }
}

void Checker::used_constants(OwnedArray<Type *> &out) const
{
    for (const Expression *e : expressions)
        if (e->kind == Expression::Kind::Path && e->constant && e->callee &&
            !e->is_unreached)
            out.push_back(e->callee);
}

OwnedArray<Constant *> Checker::named_constants() const
{
    OwnedArray<Constant *> found;
    for (const Expression *e : expressions)
        if (e->kind == Expression::Kind::Path && e->constant && !e->callee)
            found.push_back(e->constant);
    return found;
}

bool Checker::check_constant(Constant &c)
{
    return check_value(c, program.environment_of(c));
}

bool Checker::check_value(Constant &c, const Environment &in)
{
    if (c.state == Constant::State::Checked || !read_value(unit, c))
        return true;
    if (c.state == Constant::State::Checking) {
        unit.error(c.at, "E0391", "cycle detected when evaluating `%.*s`",
                   unit.length_of(c.name), unit.text_of(c.name));
        return false;
    }
    const Checking now(program, this);
    /* (that another crate may have an impl one day is no part of a value) */
    const Module *const was_in = std::exchange(program.coherent_in, nullptr);
    const uint32_t before = began = unit.failures();
    c.state = Constant::State::Checking;
    enter(in);
    program.open_scope(environment);
    checked = nullptr;
    checked_constant = &c;
    called_from = Constness::Always;
    result = nullptr;
    demand(c.value, program.constant_type(c));
    bool good = finish(before);
    program.coherent_in = was_in;
    if (good)
        check_constant_borrows(*c.value, c.is_mutable);
    /* (once: what overflows is part of all that uses it) */
    if (good)
        if (const Expression *e = program.overflowing(c.value, environment)) {
            unit.error(e->at, "E0080", "evaluation of constant value failed");
            good = false;
        }
    c.state = Constant::State::Checked;
    c.is_refused = !good;
    /* (what its value is of) */
    if (good && c.type && !in.outer.count && !in.inner.count)
        c.type = types.erase(c.type);
    return good;
}

/* own of impl i against what its trait declares */
void Checker::check_impl_function(const Impl &i, Function *own,
                                  Function *declared)
{
    if (own->is_unfinished || declared->is_unfinished)
        return;
    const char *what = "method";
    if (own->constant)
        what = "const";
    if (own->has_self != declared->has_self && !own->constant) {
        const Function *with = own;
        const char *code = "E0185", *in = "impl", *lacks = "trait";
        if (declared->has_self) {
            with = declared;
            code = "E0186";
            std::swap(in, lacks);
        }
        unit.error(own->at, code,
                   "method `%.*s` has a `%s` declaration in the %s, but not in "
                   "the %s",
                   unit.length_of(own->name), unit.text_of(own->name),
                   self_text(program, *with), in, lacks);
        return;
    }
    if (own->has_self != declared->has_self ||
        own->parameters.count != declared->parameters.count) {
        unit.error(own->at, "E0050",
                   "method `%.*s` does not take the parameters its trait "
                   "declares",
                   unit.length_of(own->name), unit.text_of(own->name));
        return;
    }
    if (own->generics.count != declared->generics.count) {
        unit.error(own->at, "E0049",
                   "method `%.*s` does not have the generic parameters its "
                   "trait declares",
                   unit.length_of(own->name), unit.text_of(own->name));
        return;
    }
    if (early_lifetimes(*own) != early_lifetimes(*declared)) {
        unit.error(
            own->at, "E0195",
            "lifetime parameters or bounds on %s `%.*s` do not match the "
            "trait declaration",
            what, unit.length_of(own->name), unit.text_of(own->name));
        return;
    }
    /* (for any arguments: what the parameters stand for is not looked at) */
    OwnedArray<Type *> given;
    for (const Generic &g : i.generics)
        given.push_back(program.some_argument(g));
    for (const Generic &g : own->generics)
        given.push_back(program.some_argument(g));
    Type *of_impl =
        program.with_parameters(types.definition(own, unit.pool.list(given)));
    const uint32_t errors = unit.failures();
    TraitRef trait = program.environment_of(of_impl).trait;
    if (!trait)
        return;
    OwnedArray<Type *> arguments;
    for (Type *argument : trait.arguments)
        arguments.push_back(argument);
    for (uint32_t n = i.generics.count; n < of_impl->arguments.count; n++)
        arguments.push_back(of_impl->arguments[n]);
    /* (a constant of the impl's parameters has no value here) */
    if (program.scope)
        program.scope->is_for_any = true;
    SignatureTypes a = program.signature_of(of_impl);
    SignatureTypes b = program.signature_of(
        types.definition(declared, unit.pool.list(arguments)));
    if (unit.failures() != errors)
        return;
    /* (`-> impl A` of the trait: any type that has A) */
    Environment in = program.environment_of(
        types.definition(declared, unit.pool.list(arguments)));
    b.result = program.opened_result(*declared, in);
    bool agrees = types.unify(a.result, b.result);
    for (uint32_t n = 0; n < a.parameters.count; n++)
        agrees = agrees && types.unify(a.parameters[n], b.parameters[n]);
    Location at = own->at;
    if (own->result)
        at = own->result->at;
    for (uint32_t n = 0; agrees && n < in.opened.count; n++)
        for (const Path *bound : declared->opaques[n]->bounds) {
            Unmet missing;
            if (!program.bound_holds(*bound, in.opened[n], in, missing)) {
                unsatisfied(at, missing);
                return;
            }
        }
    if (agrees)
        return;
    const char *code = "E0053";
    if (own->constant)
        code = "E0326";
    unit.error(own->at, code,
               "%s `%.*s` has an incompatible type for trait `%.*s`", what,
               unit.length_of(own->name), unit.text_of(own->name),
               unit.length_of(i.trait->name), unit.text_of(i.trait->name));
}

/* whether an impl of one of core's traits that say something about the type
   itself may be for self: Drop, Copy, Send, Sync and other auto traits
   (reference.special-types-traits) */
bool Checker::check_implementer(const Impl &i, Type *self)
{
    const bool is_own =
        self->is(Type::Kind::Adt) && !self->adt->module->in_core;
    if ((i.trait == program.drop_trait ||
         i.trait == program.async_drop_trait) &&
        !is_own) {
        unit.error(i.self_type->at, "E0120",
                   "the `%.*s` trait may only be implemented for local "
                   "structs, enums, and unions",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
        return false;
    }
    if (i.trait == program.reborrow_trait && self->is(Type::Kind::Adt) &&
        self->adt->generics.lifetimes.count != 1) {
        unit.error(i.at, nullptr,
                   "implementing `Reborrow` requires that a single lifetime "
                   "parameter is passed between source and target");
        return false;
    }
    if (i.trait != program.copy_trait || is_primitive(*self) ||
        (self->is(Type::Kind::Reference) && !self->is_mutable))
        return true;
    if (!self->is(Type::Kind::Adt)) {
        unit.error(i.self_type->at, "E0206",
                   "the trait `Copy` cannot be implemented for this type");
        return false;
    }
    if (!program.is_box(*self) && !i.generics.empty())
        return true;
    return may_be_copy(i.self_type->at, self);
}

/* whether t, which is to be Copy, has no destructor and only fields that are
   Copy */
bool Checker::may_be_copy(Location at, Type *t)
{
    if (program.is_box(*t) || program.has_destructor(t)) {
        unit.error(at, "E0184",
                   "the trait `Copy` cannot be implemented for a type with a "
                   "destructor");
        return false;
    }
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++) {
            if (program.is_copy(program.field_type(t, v, i)))
                continue;
            unit.error(at, "E0204",
                       "the trait `Copy` cannot be implemented for this type: "
                       "a field of `%.*s` is not `Copy`",
                       unit.length_of(t->adt->name),
                       unit.text_of(t->adt->name));
            return false;
        }
    return true;
}

/* the trait or a type of the impl is the crate's own, before any type that
   may be anything (reference.items.impl.trait.orphan-rule), and no impl
   before it is for the same type */
void Checker::check_coherence(Impl &i)
{
    const uint32_t errors = unit.errors;
    require_coherent(i);
    /* (what is wrong with the header of any of them is not said then) */
    i.trait->is_incoherent = i.trait->is_incoherent || unit.errors != errors;
}

/* the traits whose derived impl is not written: Adt::derives has them */
struct DerivedTrait {
    uint32_t flag;
    Trait *Program::*trait;
};
static constexpr auto derived_traits = std::to_array<DerivedTrait>({
    {.flag = derive::Debug, .trait = &Program::debug_trait},
    {.flag = derive::Clone, .trait = &Program::clone_trait},
    {.flag = derive::Copy, .trait = &Program::copy_trait},
    {.flag = derive::PartialEq, .trait = &Program::equal_trait},
    {.flag = derive::Eq, .trait = &Program::total_trait},
    {.flag = derive::PartialOrd, .trait = &Program::compare_trait},
    {.flag = derive::Ord, .trait = &Program::order_trait},
});

bool Program::is_derived_as(uint32_t flag, const Trait &trait) const
{
    bool is_so = false;
    for (const DerivedTrait &row : derived_traits)
        is_so = is_so || (row.flag == flag && this->*row.trait == &trait);
    return is_so;
}

/* what the impl is of, for any generics */
Environment Checker::open_impl(Impl &i)
{
    OwnedArray<Type *> unknown;
    for (uint32_t n = 0; n < i.generics.count; n++)
        unknown.push_back(types.unknown());
    Environment in{.outer = i.generics,
                   .arguments = unit.pool.list(unknown),
                   .module = i.module};
    in.self = program.self_of(i, in);
    in.is_inherent = !i.trait_path;
    in.trait = program.convert_trait(*i.trait_path, in.self, in, false);
    return in;
}

void Checker::require_coherent(Impl &i)
{
    const Environment in = open_impl(i);
    if (!in.trait)
        return;
    Type *self = TypeTable::known(in.self);
    /* (rustc does not look behind a projection) */
    const Path *written = i.self_type->path;
    if (self->is(Type::Kind::Object) && self->trait &&
        (!written || !written->of) && program.extends(*self->trait, *i.trait))
        unit.error(i.at, "E0371",
                   "the object type automatically implements the trait `%.*s`",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
    if (i.trait->is_built_in)
        unit.error(i.at, "E0322",
                   "explicit impls for the `%.*s` trait are not permitted",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
    const bool is_allowed =
        check_orphan(i, in.trait) && check_automatic(i, *self);
    if (!i.is_negative &&
        (!check_implementer(i, self) || !check_coercion(i, self, in.trait)))
        return;
    check_overlaps(i, *self, is_allowed);
    if (!is_allowed)
        return;
    const auto before = unit.failures();
    if ((i.is_negative && i.trait->marker == Marker::Always) ||
        (!i.is_negative && (i.trait == program.drop_trait ||
                            i.trait == program.async_drop_trait)))
        check_unspecialized(i);
    if (!i.is_negative && i.trait == program.async_drop_trait &&
        unit.failures() == before && !program.has_destructor(self))
        unit.error(i.at, nullptr, "`AsyncDrop` impl without `Drop` impl");
    if (!i.is_negative && i.trait == program.copy_trait &&
        self->is(Type::Kind::Adt) && (self->adt->derives & derive::Copy))
        unit.error(self->adt->derived_at(derive::Copy), "E0119",
                   "conflicting implementations of trait `Copy`");
}

/* reference.items.impl.trait.orphan-rule */
bool Checker::check_orphan(const Impl &i, const TraitRef &from)
{
    const Module *root = i.module->root();
    if (i.trait->module->root() == root ||
        (i.trait->module->in_core && unit.has_own_core))
        return true;
    for (uint32_t n = 0; n < from.arguments.count; n++) {
        if (n && i.trait->generics[n - 1].constant)
            continue;
        const Type *t = program.inside_fundamental(from.arguments[n], root);
        if (is_own_type(*t, *root))
            return true;
        if (!t->is(Type::Kind::Unknown))
            continue;
        /* (what <T as A>::B stands for is not taken for T) */
        if (!n && i.self_type->path &&
            (i.self_type->path->of || i.self_type->path->as_trait))
            continue;
        unit.error(i.at, "E0210",
                   "a type parameter must be used as an argument of a type of "
                   "this crate");
        return false;
    }
    unit.error(
        i.at, "E0117",
        "only traits defined in the current crate can be implemented for "
        "types defined outside of it");
    return false;
}

/* an auto trait says something of a type's parts: which types may say it of
   themselves */
bool Checker::check_automatic(const Impl &i, const Type &self)
{
    if (i.trait->marker != Marker::Always)
        return true;
    const Module *root = i.module->root();
    const bool is_adt = self.is(Type::Kind::Adt);
    const char *why = nullptr;
    if (i.trait->module->root() != root) {
        if (!is_adt || self.adt->module->root() != root)
            why = "can only be implemented for a struct, enum or union of this "
                  "crate";
    } else if (self.is(Type::Kind::Object)) {
        why = "cannot be implemented for a trait object";
    } else if (self.is(Type::Kind::Opaque)) {
        why = "cannot be implemented for an opaque type";
    } else if (self.is(Type::Kind::Unknown)) {
        for (const Generic &g : i.generics)
            if (g.may_be_unsized && i.self_type->path &&
                i.self_type->path->last().name == g.name)
                why = "cannot be implemented for a type parameter that may be "
                      "a trait object";
    }
    if (why)
        unit.error(i.at, "E0321", "the auto trait `%.*s` %s",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name),
                   why);
    return !why;
}

/* (an impl is in the list before those that come before it; one that this crate
   may not write is only held against the crate's own) */
void Checker::check_overlaps(Impl &i, const Type &self, bool is_allowed)
{
    for (Impl *other = i.next_of_trait; other && !i.trait->may_overlap;
         other = other->next_of_trait) {
        if ((!is_allowed && other->module->root() != i.module->root()) ||
            other->is_wrong || !program.overlaps(i, *other) ||
            ((i.is_default || other->is_default ||
              (i.is_negative && i.module->root()->may_specialize)) &&
             (program.is_part_of(i, *other) || program.is_part_of(*other, i))))
            continue;
        if (program.differ_in_binders(i, *other)) {
            i.has_binder_twin = other->has_binder_twin = true;
            unit.lint(Lint::CoherenceLeakCheck, i.at,
                      "conflicting implementations of trait `%.*s`: the types "
                      "differ in their lifetimes only",
                      unit.length_of(i.trait->name),
                      unit.text_of(i.trait->name));
            continue;
        }
        /* (a derived one comes after what is written) */
        Location at = i.at;
        if (other->is_derived)
            at = other->at;
        for (const DerivedTrait &row : derived_traits)
            if (self.is(Type::Kind::Adt) && (self.adt->derives & row.flag) &&
                i.trait == program.*row.trait)
                at = self.adt->derived_at(row.flag);
        unit.error(at, "E0119", "conflicting implementations of trait `%.*s`",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
        return;
    }
    Impl *opposite = i.trait->first_refusal;
    if (i.is_negative)
        opposite = i.trait->first_impl;
    for (; opposite; opposite = opposite->next_of_trait) {
        if (opposite->is_reserved)
            continue;
        /* (where both are here, it is said of the one that is written last) */
        if (opposite->module->root() == i.module->root() &&
            i.at.at < opposite->at.at)
            continue;
        if ((!is_allowed && opposite->module->root() != i.module->root()) ||
            !program.overlaps(i, *opposite))
            continue;
        unit.error(i.at, "E0751",
                   "found both positive and negative implementation of trait "
                   "`%.*s`",
                   unit.length_of(i.trait->name), unit.text_of(i.trait->name));
        return;
    }
}

/* the traits a derive needs of its type */
struct DerivedNeed {
    uint32_t derived, needed;
    const char *name, *needed_name;
};
static constexpr auto derived_needs = std::to_array<DerivedNeed>({
    {.derived = derive::Copy,
     .needed = derive::Clone,
     .name = "Copy",
     .needed_name = "Clone"},
    {.derived = derive::Eq,
     .needed = derive::PartialEq,
     .name = "Eq",
     .needed_name = "PartialEq"},
    {.derived = derive::PartialOrd,
     .needed = derive::PartialEq,
     .name = "PartialOrd",
     .needed_name = "PartialEq"},
    {.derived = derive::Ord,
     .needed = derive::Eq,
     .name = "Ord",
     .needed_name = "Eq"},
    {.derived = derive::Ord,
     .needed = derive::PartialOrd,
     .name = "Ord",
     .needed_name = "PartialOrd"},
});

/* t is made of an associated type of a parameter */
static bool has_projection(const Type &t)
{
    if (t.is(Type::Kind::Parameter))
        return t.parameter->from.trait != nullptr;
    bool found = t.element && has_projection(*t.element);
    for (const Type *argument : t.arguments)
        found = found || has_projection(*argument);
    return found;
}

static bool has_projected_field(Program &program, Type *t)
{
    bool found = false;
    for (const Variant &v : t->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++)
            found = found || has_projection(*program.field_type(t, v, i));
    return found;
}

/* the types A::B in t, where A is one of `all`: a derive asks its trait of them
   too */
static void projected_in(TypeSyntax &t, const Generics &all,
                         OwnedArray<TypeSyntax *> &out)
{
    if (t.element)
        projected_in(*t.element, all, out);
    for (TypeSyntax *element : t.elements)
        projected_in(*element, all, out);
    if (t.kind != TypeSyntax::Kind::Path || !t.path)
        return;
    for (const PathSegment &segment : t.path->segments)
        for (TypeSyntax *argument : segment.arguments)
            projected_in(*argument, all, out);
    if (t.path->of || t.path->segments.count < 2)
        return;
    for (const Generic &g : all)
        if (g.name == t.path->segments[0].name && !g.constant) {
            out.push_back(&t);
            return;
        }
}

/* struct A<T>, for any T that has the trait */
void Checker::check_derived(Adt &a, uint32_t flag, const Trait &trait)
{
    auto *segment = unit.pool.make<PathSegment>();
    *segment = {.name = trait.name, .at = a.at};
    auto *bound = unit.pool.make<Path>();
    *bound = {.at = a.at,
              .scope = trait.module,
              .is_made = true,
              .segments = {.items = segment, .count = 1}};
    OwnedArray<Generic> generics;
    for (const Generic &g : a.generics) {
        Generic made = g;
        OwnedArray<Path *> bounds;
        for (Path *own : g.bounds)
            bounds.push_back(own);
        if (!g.constant)
            bounds.push_back(bound);
        made.bounds = unit.pool.list(bounds);
        generics.push_back(made);
    }
    Generics all = a.generics;
    static_cast<List<Generic> &>(all) = unit.pool.list(generics);
    OwnedArray<TypeSyntax *> projected;
    for (const Variant &v : a.variants)
        for (const FieldSyntax &f : v.fields)
            projected_in(*f.type, a.generics, projected);
    OwnedArray<Predicate> predicates;
    for (const Predicate &p : a.generics.predicates)
        predicates.push_back(p);
    for (TypeSyntax *one : projected)
        predicates.push_back(
            {.type = one, .bounds = {.items = &bound, .count = 1}});
    all.predicates = unit.pool.list(predicates);
    Environment in{.module = a.module};
    program.open_generics(all, in);
    Type *t = types.adt(&a, in.arguments);
    if (flag == derive::Copy && !has_projected_field(program, t) &&
        !may_be_copy(a.at, t)) {
        program.scope = nullptr;
        return;
    }
    for (const DerivedNeed &need : derived_needs) {
        const Trait &wanted =
            *(program.*
              derived_traits[static_cast<size_t>(std::countr_zero(need.needed))]
                  .trait);
        if (need.derived == flag && !program.satisfies(t, wanted))
            unit.error(a.at, "E0277",
                       "the trait bound `%.*s: %s`, which deriving `%s` "
                       "needs, is not satisfied",
                       unit.length_of(a.name), unit.text_of(a.name),
                       need.needed_name, need.name);
    }
    if (flag != derive::Copy)
        check_parts(t, trait);
    program.scope = nullptr;
}

/* #[derive(...)]: what the traits need of the type, and of its fields.
   (with generics: where the derived function is made) */
void Checker::check_derives(Adt &a)
{
    for (uint32_t n = 0; n < a.derived.count; n++)
        for (uint32_t before = 0; before < n; before++)
            if (a.derived[before].flag == a.derived[n].flag) {
                unit.error(a.derived[n].at, "E0119",
                           "this trait is derived twice");
                break;
            }
    if (!a.derives)
        return;
    if (!a.generics.empty()) {
        for (const DerivedTrait &row : derived_traits)
            if ((a.derives & row.flag) && !a.is_union)
                check_derived(a, row.flag, *(program.*row.trait));
        return;
    }
    Type *t = types.adt(&a, {});
    uint32_t asking = a.derives;
    if ((asking & derive::Copy) && !may_be_copy(a.at, t))
        asking &= ~derive::Copy;
    for (const DerivedNeed &need : derived_needs) {
        const Trait &wanted =
            *(program.*
              derived_traits[static_cast<size_t>(std::countr_zero(need.needed))]
                  .trait);
        if ((asking & need.derived) && !program.satisfies(t, wanted))
            unit.error(a.at, "E0277",
                       "the trait bound `%.*s: %s`, which deriving `%s` "
                       "needs, is not satisfied",
                       unit.length_of(a.name), unit.text_of(a.name),
                       need.needed_name, need.name);
    }
    /* (type-layout.repr.alignment.packed: a derived function copies a field to
       refer to it; Eq's reads none) */
    if (a.representation.packed &&
        (a.derives & ~(derive::Default | derive::Eq)))
        for (const Variant &v : a.variants)
            for (uint32_t i = 0; i < v.fields.count; i++)
                if (Type *of = program.field_type(t, v, i);
                    !program.is_copy(of) && !program.unsized_tail(of))
                    unit.error(v.fields[i].at, "E0507",
                               "a trait cannot be derived for the packed "
                               "`%.*s`, whose field is not `Copy`",
                               unit.length_of(a.name), unit.text_of(a.name));
    for (const DerivedTrait &row : derived_traits)
        if ((a.derives & row.flag & ~derive::Copy) && !a.is_union)
            check_parts(t, *(program.*row.trait));
    if (a.is_union && (a.derives & derive::Eq))
        check_parts(t, *program.total_trait);
}

/* a field that nothing drops (reference.items.union.fields) */
bool Checker::may_be_in_union(Type *t) const
{
    if (t->is(Type::Kind::Array))
        return may_be_in_union(t->element);
    if (t->is(Type::Kind::Tuple)) {
        bool all = true;
        for (Type *element : t->arguments)
            all = all && may_be_in_union(element);
        return all;
    }
    if (t->is(Type::Kind::Reference))
        return true;
    return program.is_lang(*t, "manually_drop") || program.is_copy(t);
}

/* whether a const parameter may be of it: a number, or with the features
   adt_const_params and unsized_const_params what has numbers in it */
static bool may_be_constant(const Type &t)
{
    switch (t.kind) {
    case Type::Kind::Tuple: {
        bool may_be = true;
        for (const Type *part : t.arguments)
            may_be = may_be && may_be_constant(*part);
        return may_be;
    }
    case Type::Kind::Array:
    case Type::Kind::Slice:
        return may_be_constant(*t.element);
    case Type::Kind::Reference:
        return !t.is_mutable && may_be_constant(*t.element);
    case Type::Kind::Adt:
        return !t.adt->is_union;
    case Type::Kind::Str:
    case Type::Kind::Unknown:
    case Type::Kind::Parameter:
    case Type::Kind::Opaque:
        return true;
    default:
        return is_number(t);
    }
}

/* what may be the type of a const parameter (reference.items.generics.const) */
void Checker::check_generics(const Generics &of, const Module &in)
{
    if (!in.in_core)
        check_constness(of);
    const Trait *constant_trait = program.lang_trait("const_param_ty");
    for (const Generic &g : of) {
        if (!g.constant)
            continue;
        const Type *t = program.constant_kind(g);
        if (!may_be_constant(*t) ||
            (!is_number(*t) && !t->is(Type::Kind::Unknown) &&
             !in.root()->has_structural_constants))
            unit.error(g.constant->at, nullptr,
                       "this type is forbidden as the type of a const generic "
                       "parameter");
        else if (!is_number(*t) && !t->has_parameter && constant_trait &&
                 !program.satisfies(program.constant_kind(g), *constant_trait))
            unit.error(
                g.constant->at, "E0741",
                "`%s` must implement `ConstParamTy` to be used as the "
                "type of a const generic parameter",
                Spelled(program.types, program.constant_kind(g)).c_str());
    }
}

/* a repr(simd) struct is an array of numbers or pointers */
void Checker::check_simd(const Adt &a, const Environment &in)
{
    const List<FieldSyntax> &fields = a.variants[0].fields;
    if (fields.empty()) {
        unit.error(a.at, "E0075", "SIMD vector cannot be empty");
        return;
    }
    const Type *array = TypeTable::known(program.convert(*fields[0].type, in));
    if (!array->is(Type::Kind::Array)) {
        unit.error(a.at, "E0076", "SIMD vector's only field must be an array");
        return;
    }
    if (fields.count > 1) {
        unit.error(a.at, "E0075", "SIMD vector cannot have multiple fields");
        return;
    }
    const Type *length = TypeTable::known(array->arguments[0]);
    if (length->is(Type::Kind::Constant) && !length->length)
        unit.error(a.at, "E0075", "SIMD vector cannot be empty");
    else if (length->is(Type::Kind::Constant) &&
             length->length > Representation::most_lanes)
        unit.error(a.at, "E0075",
                   "SIMD vector cannot have more than %u elements",
                   Representation::most_lanes);
    else if (const Type &element = *TypeTable::known(array->element);
             !element.is(Type::Kind::Parameter) && !element.is_number() &&
             !element.is(Type::Kind::Pointer))
        unit.error(a.at, "E0077",
                   "SIMD vector element type should be a primitive scalar "
                   "(integer/float/pointer) type");
}

/* the types of a struct's fields, whatever it is made of */
void Checker::check_fields(Adt &a)
{
    check_generics(a.generics, *a.module);
    Environment in{.adt = &a, .module = a.module};
    program.open_generics(a.generics, in);
    in.self = types.adt(&a, in.arguments);
    if (a.representation.is_simd)
        check_simd(a, in);
    for (const Variant &v : a.variants)
        for (uint32_t i = 0; i < v.fields.count; i++) {
            const FieldSyntax &field = v.fields[i];
            Type *t = program.convert(*field.type, in);
            /* (a struct's last field may have no size, if it need not be moved
               to where it can be dropped) */
            const bool is_moved =
                a.representation.packed && program.may_need_drop(t);
            if (a.is_enum || a.is_union || i + 1 < v.fields.count || is_moved)
                require_size(field.type->at, t);
            else
                require_parts(field.type->at, t);
            check_written(field.type->at, t);
            check_foreign_pointers(field.type, in);
        }
    check_written(a.generics, 0, in);
    check_defaults(a.generics, in);
    check_conflicts(a.generics, 0, {}, in);
    check_formed(program, a, in);
    program.scope = nullptr;
}

/* whether t names the parameter */
bool Checker::has_part(Type *t, Type *parameter)
{
    return types.replaced(t, parameter, types.never) != t;
}

/* `of: A<B = C>` where all that `of` and A have is found: C's is, too */
bool Checker::finds_by(Type *of, const Path &bound, const Environment &in,
                       OwnedArray<bool> &is_found)
{
    const PathSegment &last = bound.last();
    if (last.bindings.empty() || !unit.trait_of_path(bound))
        return false;
    const TraitRef given = program.convert_trait(bound, of, in, false);
    for (uint32_t n = 0; n < is_found.size(); n++) {
        Type *parameter = in.arguments[n];
        bool is_there = has_part(of, parameter);
        for (Type *argument : given.arguments)
            is_there = is_there || has_part(argument, parameter);
        if (is_there && !is_found[n])
            return false;
    }
    bool finds = false;
    for (const TypeBinding &b : last.bindings) {
        /* (what 'a is in B<'a> is not known) */
        if (!b.type || !b.lifetimes.empty())
            continue;
        Type *is = program.convert(*b.type, in);
        for (uint32_t n = 0; n < is_found.size(); n++)
            if (!is_found[n] && has_part(is, in.arguments[n]))
                is_found[n] = finds = true;
    }
    return finds;
}

/* each of i's parameters is in its type or trait, or found by a bound that
   names a type (reference.items.impl.generics.usage) */
void Checker::check_parameters_used(Impl &i)
{
    check_lifetimes_used(i);
    if (i.generics.empty() || i.generics.is_wrong)
        return;
    Environment in{.module = i.module};
    program.open_generics(i.generics, in);
    OwnedArray<Type *> used;
    const uint32_t hushed = unit.hushed;
    unit.quiet++;
    in.self = program.self_of(i, in);
    in.is_inherent = !i.trait_path;
    used.push_back(in.self);
    if (i.trait)
        for (Type *t :
             program.convert_trait(*i.trait_path, in.self, in, false).arguments)
            used.push_back(t);
    OwnedArray<bool> is_found;
    for (uint32_t n = 0; n < i.generics.count; n++) {
        bool is_used = i.generics[n].is_implicit;
        for (Type *t : used)
            is_used = is_used || has_part(t, in.arguments[n]);
        is_found.push_back(is_used);
    }
    /* (what is wrong names none of them) */
    const bool is_wrong = unit.hushed != hushed;
    for (bool finds = !is_wrong; finds;) {
        finds = false;
        for (uint32_t n = 0; n < i.generics.count; n++)
            for (const Path *bound : i.generics[n].bounds)
                finds =
                    finds_by(in.arguments[n], *bound, in, is_found) || finds;
        for (const Predicate &p : i.generics.predicates)
            for (const Path *bound : p.bounds)
                finds = finds_by(program.convert(*p.type, in), *bound, in,
                                 is_found) ||
                        finds;
    }
    unit.quiet--;
    program.scope = nullptr;
    unit.hushed = hushed;
    for (uint32_t n = 0; n < i.generics.count && !is_wrong; n++) {
        const Generic &g = i.generics[n];
        if (!is_found[n])
            unit.error(g.at, "E0207",
                       "the parameter `%.*s` is not constrained by the impl",
                       unit.length_of(g.name), unit.text_of(g.name));
    }
}

/* ... and a lifetime that a type it gives the trait has */
void Checker::check_lifetimes_used(Impl &i)
{
    if (!i.trait)
        return;
    for (const LifetimeParameter &l : i.generics.lifetimes) {
        if (names_lifetime(*i.self_type, l.name, true) ||
            names_lifetime(*i.trait_path, l.name, true))
            continue;
        /* (T: A<B = &'a u8> says which it is) */
        bool is_found = false;
        for (const Generic &g : i.generics)
            for (const Path *bound : g.bounds)
                is_found = is_found || names_lifetime(*bound, l.name, true);
        for (const Predicate &p : i.generics.predicates)
            for (const Path *bound : p.bounds)
                is_found = is_found || (!bound->last().bindings.empty() &&
                                        names_lifetime(*bound, l.name, true));
        bool is_given = false;
        for (const Alias *a : i.types)
            is_given =
                is_given || a->opaque || names_lifetime(*a->type, l.name);
        for (const Function *f : i.functions)
            for (const Function *of : i.trait->functions)
                is_given = is_given ||
                           (of->name == f->name && !of->opaques.empty() &&
                            f->result && names_lifetime(*f->result, l.name));
        if (!is_given || is_found)
            continue;
        i.has_loose_lifetimes = true;
        unit.error(l.at, "E0207",
                   "the lifetime parameter `'%.*s` is not constrained by the "
                   "impl",
                   unit.length_of(l.name), unit.text_of(l.name));
    }
}

void Checker::check_union(Adt &a)
{
    if (a.variants[0].fields.empty())
        unit.error(a.at, nullptr, "unions cannot have zero fields");
    constexpr uint32_t good = derive::Clone | derive::Copy | derive::Eq;
    if (a.derives & ~good)
        unit.error(a.at, nullptr, "this trait cannot be derived for unions");
    if ((a.derives & derive::Clone) && !(a.derives & derive::Copy))
        unit.error(a.at, "E0277",
                   "the trait bound `%.*s: Copy`, which deriving `Clone` for "
                   "a union needs, is not satisfied",
                   unit.length_of(a.name), unit.text_of(a.name));
    if (!a.generics.empty())
        return;
    Type *t = types.adt(&a, {});
    for (uint32_t i = 0; i < a.variants[0].fields.count; i++)
        if (!may_be_in_union(program.field_type(t, a.variants[0], i)))
            unit.error(a.variants[0].fields[i].at, "E0740",
                       "field must implement `Copy` or be wrapped in "
                       "`ManuallyDrop<...>` to be used in a union");
}

/* what the trait asks for where Self has a size, for a self that has one */
void Checker::check_sized_items(const Impl &i, Type *self)
{
    if (i.module->in_core || i.trait->is_specialized ||
        program.unsized_tail(self))
        return;
    const Name of = unit.intern("Self");
    Name missing;
    for (const Alias *wanted : i.trait->types) {
        bool given = wanted->type || !unit.asks_size(wanted->generics, of);
        for (const Alias *a : i.types)
            given = given || wanted->name == a->name;
        if (!given)
            missing = wanted->name;
    }
    for (const Function *wanted : i.trait->functions) {
        bool given = wanted->body || !unit.asks_size(wanted->generics, of);
        for (const Function *f : i.functions)
            given = given || wanted->name == f->name;
        if (!given)
            missing = wanted->name;
    }
    if (missing)
        unit.error(i.at, "E0046",
                   "not all trait items implemented, missing: `%.*s`",
                   unit.length_of(missing), unit.text_of(missing));
}

/* reference.items.impl.trait: a type's parameters are those of the trait's */
void Checker::check_impl_type(const Alias &own, const Alias &declared)
{
    if (own.generics.count != declared.generics.count)
        unit.error(own.at, "E0049",
                   "associated type `%.*s` has %u generic parameters but its "
                   "trait declaration has %u",
                   unit.length_of(own.name), unit.text_of(own.name),
                   own.generics.count, declared.generics.count);
    else if (own.generics.lifetimes.count != declared.generics.lifetimes.count)
        unit.error(own.at, "E0195",
                   "lifetime parameters or bounds on associated type `%.*s` do "
                   "not match the trait declaration",
                   unit.length_of(own.name), unit.text_of(own.name));
}

void Checker::check_impl(Impl &i)
{
    check_generics(i.generics, *i.module);
    check_parameters_used(i);
    if (!i.trait)
        return;
    uint32_t before = unit.errors;
    Environment in{.outer = i.generics, .module = i.module};
    if (i.generics.empty()) {
        in.self = program.self_of(i, in);
        in.is_inherent = !i.trait_path;
        in.trait = program.convert_trait(*i.trait_path, in.self, in, false);
        if (unit.errors != before)
            return;
        check_sized_items(i, in.self);
    }
    for (Function *own : i.functions)
        for (Function *declared : i.trait->functions) {
            if (own->name != declared->name)
                continue;
            const uint32_t errors = unit.errors;
            check_impl_function(i, own, declared);
            if (unit.errors == errors)
                check_not_stricter(i, own->generics, declared->generics, own);
        }
    for (const Constant *own : i.constants)
        for (const Constant *declared : i.trait->constants) {
            if (own->name != declared->name)
                continue;
            const uint32_t errors = unit.errors;
            check_impl_function(i, own->function, declared->function);
            if (unit.errors == errors)
                check_not_stricter(i, own->function->generics,
                                   declared->function->generics, nullptr);
        }
    for (const Alias *own : i.types)
        for (const Alias *declared : i.trait->types) {
            if (own->name != declared->name)
                continue;
            const uint32_t errors = unit.errors;
            check_impl_type(*own, *declared);
            if (unit.errors == errors)
                check_not_stricter(i, own->generics, declared->generics,
                                   nullptr);
        }
    if (unit.errors == before) {
        Environment opened{.module = i.module};
        program.open_generics(i.generics, opened);
        opened.self = program.self_of(i, opened);
        program.scope->in.self = opened.self;
        opened.trait =
            program.convert_trait(*i.trait_path, opened.self, opened, false);
        check_formed(program, i, opened);
    }
    program.scope = nullptr;
}

/* ---- once the types are known ---- */

/* what is refused is so for what a coroutine of this crate keeps */
bool Checker::keeps_wrong(Location at)
{
    const Program::Refused why = program.refused;
    if (!why.is_whole)
        return false;
    const ClosureType &c = *why.coroutine->closure;
    if (c.in && c.in->function->module->root() != unit.root)
        return false;
    const char *what = "future", *how = "sent";
    if (c.coroutine != Coroutine::Async)
        what = "coroutine";
    if (why.trait == program.core_trait("Sync"))
        how = "shared";
    else if (why.trait != program.core_trait("Send"))
        return false;
    const Spelled part(types, why.part);
    if (unit.quiet || unit.is_first(at, "coroutine"))
        unit.error(at, nullptr,
                   "%s cannot be %s between threads safely: it keeps a value "
                   "of type `%s`",
                   what, how, part.c_str());
    return true;
}

/* a function that is called with a tuple of `given`: it takes others */
bool Checker::refuse_arguments(Location at, Type *callee, Type *given)
{
    if (!given->is(Type::Kind::Tuple))
        return false;
    List<Type *> takes;
    if (callee->is(Type::Kind::Function)) {
        if (callee->convention.is_unsafe || callee->convention.is_c)
            return false;
        takes = callee->arguments;
    } else if (callee->is(Type::Kind::Definition)) {
        const Function &f = *callee->function;
        if (f.is_unsafe || f.is_c || f.is_variadic || f.features)
            return false;
        takes = program.signature_of(callee).parameters;
    } else {
        return false;
    }
    if (takes.count != given->arguments.count) {
        unit.error(at, "E0593",
                   "function is expected to take %u arguments, but it takes %u",
                   given->arguments.count, takes.count);
        return true;
    }
    if (types.unify(types.tuple(takes), given))
        return false;
    unit.error(at, "E0631", "type mismatch in function arguments");
    return true;
}

void Checker::unsatisfied(Location at, const Unmet &missing)
{
    if (program.has_overflowed)
        return;
    const Trait &t = *missing.trait.trait;
    if (missing.wanted) {
        Spelled self(types, missing.trait.self());
        Spelled wanted(types, missing.wanted);
        unit.error(at, "E0271",
                   "type mismatch resolving `<%s as %.*s>::%.*s == %s`",
                   self.c_str(), unit.length_of(t.name), unit.text_of(t.name),
                   unit.length_of(missing.binding),
                   unit.text_of(missing.binding), wanted.c_str());
        return;
    }
    const Type *self = TypeTable::known(missing.trait.self());
    if (!missing.trait.self()->has_unknown) {
        program.refused = {};
        static_cast<void>(program.satisfies(missing.trait, false));
        if (keeps_wrong(at))
            return;
    }
    if (program.is_endless(missing.trait)) {
        const Spelled of(types, missing.trait);
        program.refuse_endless(
            at, unit.joined("the requirement `", of.c_str(), "`"));
        return;
    }
    if (missing.constness == Constness::Never && t.marker == Marker::Callable &&
        self->is(Type::Kind::Closure)) {
        const ClosureType &c = *self->closure;
        Type *wanted = TypeTable::known(missing.trait.arguments[1]);
        Spelled takes(types, types.tuple(c.parameters)), asked(types, wanted);
        if (types.tuple(c.parameters) == wanted) {
            const char *use = "moves a variable out of it";
            if (c.use == Use::Write)
                use = "changes a variable";
            unit.error(c.expression->at, "E0525",
                       "expected a closure that is `%.*s`, but this one %s",
                       unit.length_of(t.name), unit.text_of(t.name), use);
            return;
        }
        const char *code = "E0631";
        if (wanted->arguments.count != c.parameters.count)
            code = "E0593";
        unit.error(at, code,
                   "expected a closure that is `%.*s` of `%s`, found one of "
                   "`%s`",
                   unit.length_of(t.name), unit.text_of(t.name), asked.c_str(),
                   takes.c_str());
        return;
    }
    if (missing.constness == Constness::Never && t.marker == Marker::Callable &&
        refuse_arguments(at, TypeTable::known(missing.trait.self()),
                         TypeTable::known(missing.trait.arguments[1])))
        return;
    if (&t == program.sized_trait) {
        require_size(at, missing.trait.self());
        return;
    }
    if (&t == program.display_trait || &t == program.debug_trait) {
        Spelled spelled(types, missing.trait.self());
        unit.error(at, "E0277", "`%s` doesn't implement `%.*s`",
                   spelled.c_str(), unit.length_of(t.name),
                   unit.text_of(t.name));
        return;
    }
    Spelled spelled(types, missing.trait);
    if (missing.constness != Constness::Never) {
        /* T: [const] A */
        const char *is = "const ";
        if (missing.constness == Constness::Maybe)
            is = "[const] ";
        std::string_view text = spelled.c_str();
        const Spelled of(types, missing.trait.self());
        text.remove_prefix(strlen(of.c_str()) + 2);
        unit.error(at, "E0277", "the trait bound `%s: %s%.*s` is not satisfied",
                   of.c_str(), is, static_cast<int>(text.size()), text.data());
        return;
    }
    unit.error(at, "E0277", "the trait bound `%s` is not satisfied",
               spelled.c_str());
}

/* a `where` that does not hold is only said of what names a parameter, a
   lifetime being one: types that may have those are let through */
bool Checker::may_be_said(const Type *t, const Path &bound,
                          const Module &in) const
{
    if (in.root()->has_trivial_bounds || bound.last().has_arguments)
        return true;
    switch (t->kind) {
    case Type::Kind::Bool:
    case Type::Kind::Character:
    case Type::Kind::Str:
    case Type::Kind::Integer:
    case Type::Kind::Float:
        return false;
    case Type::Kind::Array:
    case Type::Kind::Slice:
        return may_be_said(t->element, bound, in);
    case Type::Kind::Adt:
        return !t->arguments.empty() || !t->adt->generics.lifetimes.empty();
    default:
        return true;
    }
}

/* a `where` says what is not so.  as_written: it names no parameter, and it is an
   error if that can be seen */
bool Checker::is_impossible(const Environment &in, bool as_written)
{
    if (in.outer.predicates.empty() && in.inner.predicates.empty())
        return false;
    auto *const outer = std::exchange(program.scope, nullptr);
    bool found = false;
    for (const Generics *generics : {&in.outer, &in.inner})
        for (const Predicate &p : generics->predicates)
            for (const Path *bound : p.bounds) {
                if (found || (p.has_binder && !as_written))
                    continue;
                Unmet missing;
                Type *t = program.convert(*p.type, in);
                if (program.bound_holds(*bound, t, in, missing))
                    continue;
                if (as_written && !p.has_binder &&
                    !may_be_said(t, *bound, *in.module))
                    unsatisfied(p.type->at, missing);
                found = true;
            }
    if (!as_written)
        program.scope = outer;
    return found;
}

/* what one of the others that fail says too: T: Copy, of T: Clone */
bool Checker::is_said_by_others(const OwnedArray<Unmet> &missing,
                                size_t i) const
{
    const Unmet &one = missing[i];
    if (one.wanted)
        return false;
    for (size_t k = 0; k < missing.size(); k++) {
        const Unmet &other = missing[k];
        if (k == i || other.wanted || other.constness != one.constness ||
            TypeTable::known(other.trait.self()) !=
                TypeTable::known(one.trait.self()))
            continue;
        const bool is_same = other.trait.trait == one.trait.trait;
        if ((is_same && k < i &&
             program.is_same_instance(other.trait, one.trait)) ||
            (!is_same &&
             program.is_below(*other.trait.trait, *one.trait.trait)))
            return true;
    }
    return false;
}

void Checker::check_bounds(const Expression &e, Type *definition)
{
    const Function &f = *definition->function;
    Environment in = program.environment_of(definition);
    OwnedArray<Unmet> missing;
    drop_kept();
    if (f.trait && program.satisfies(in.trait, false) == Match::None)
        missing.push_back({.trait = in.trait});
    else if (f.trait)
        program.failing(f.trait->generics, 0, in, missing);
    else if (f.impl)
        program.failing(f.impl->generics, 0, in, missing);
    if (missing.empty())
        program.failing(f.generics, in.outer.count, in, missing);
    for (size_t i = 0; i < missing.size(); i++)
        if (!is_said_by_others(missing, i))
            unsatisfied(blamed(e, f, missing[i]), missing[i]);
    place_kept(e.at);
}

/* (what was only tried) */
void Checker::drop_kept()
{
    OwnedArray<Program::KeptQuestion> &all = program.kept_questions;
    while (!all.empty() && !all.back().is_placed)
        all.resize(all.size() - 1);
}

void Checker::place_kept(Location at)
{
    for (Program::KeptQuestion &one : program.kept_questions)
        if (!one.is_placed) {
            one.at = at;
            one.is_placed = true;
        }
}

/* what is so of t depends on what is known of a function's parameters */
static bool is_of_parameters(const Type &t)
{
    return t.has_parameter ||
           (t.is(Type::Kind::Closure) && !t.closure->is_erased &&
            t.closure->in && !t.closure->in->arguments.empty());
}

/* those of this function's parameters: they are asked once for all types */
void Checker::forget_kept()
{
    OwnedArray<Program::KeptQuestion> later;
    for (const Program::KeptQuestion &one : program.kept_questions)
        if (!is_of_parameters(*one.trait.self()))
            later.push_back(one);
    program.kept_questions = std::move(later);
}

/* once the bodies have been gone through.  all: at the crate's end.  else those
   of this function's parameters, which are known now */
void Checker::check_kept(bool all)
{
    OwnedArray<Program::KeptQuestion> asked, later;
    for (const Program::KeptQuestion &one : program.kept_questions) {
        if (!one.is_placed)
            continue;
        if (is_of_parameters(*one.trait.self()) != all)
            asked.push_back(one);
        else
            later.push_back(one);
    }
    program.kept_questions.resize(0);
    for (const Program::KeptQuestion &one : asked)
        if (program.satisfies(one.trait, false) == Match::None)
            unsatisfied(one.at, {.trait = one.trait});
    program.kept_questions = std::move(later);
}

/* a derived function goes through of's fields: each has the trait */
void Checker::check_parts(Type *of, const Trait &trait)
{
    if (!of->is(Type::Kind::Adt))
        return;
    for (const Variant &v : of->adt->variants)
        for (uint32_t i = 0; i < v.fields.count; i++) {
            Type *field = program.field_type(of, v, i);
            if (program.satisfies(field, trait) || has_projection(*field))
                continue;
            Spelled spelled(types, field);
            const char *code = "E0277";
            if (&trait == program.equal_trait)
                code = "E0369";
            unit.error(v.fields[i].at, code,
                       "the trait bound `%s: %.*s`, which a derive needs, is "
                       "not satisfied",
                       spelled.c_str(), unit.length_of(trait.name),
                       unit.text_of(trait.name));
        }
}

static bool is_thin_pointer(Program &program, const Type &t)
{
    return (t.is(Type::Kind::Pointer) || t.is(Type::Kind::Reference)) &&
           !program.unsized_tail(t.element);
}

/* (a function by its name has no size, unlike a pointer to it) */
void Checker::check_transmute(Location at, const Type &callee)
{
    Type *from = settled(callee.arguments[0]);
    Type *to = settled(callee.arguments[1]);
    if (environment.module->in_core || from->has_unknown || to->has_unknown ||
        program.may_transmute(from, to, *environment.module))
        return;
    if (from->is(Type::Kind::Definition) &&
        (to->is(Type::Kind::Function) || to->is(Type::Kind::Pointer) ||
         to->is(Type::Kind::Reference) || to->is_size))
        unit.error(at, "E0591", "can't transmute zero-sized type");
    else
        unit.error(at, "E0512",
                   "cannot transmute between types of different sizes, or "
                   "dependently-sized types");
}

void Checker::finish_call(Expression *e)
{
    const Function &f = *e->callee->function;
    /* (a call's path is checked as one) */
    if (e->kind == Expression::Kind::MethodCall)
        check_bounds(*e, e->callee);
    switch (f.intrinsic) {
    case Intrinsic::EqualParts:
        check_parts(e->callee->arguments[0], *program.equal_trait);
        break;
    case Intrinsic::CompareParts:
        check_parts(e->callee->arguments[0], *program.compare_trait);
        break;
    case Intrinsic::OrderParts:
        check_parts(e->callee->arguments[0], *program.order_trait);
        break;
    case Intrinsic::CloneParts:
        check_parts(e->callee->arguments[0], *program.clone_trait);
        break;
    case Intrinsic::FormatParts:
        check_parts(e->callee->arguments[0], *program.debug_trait);
        break;
    case Intrinsic::Transmute:
        check_transmute(e->at, *e->callee);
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
    uint32_t named = f.parameters.count;
    if (e->kind == Expression::Kind::MethodCall)
        named--;
    for (uint32_t i = named; i < e->items.count; i++) {
        const Type &t = *used_type(e->items[i]);
        bool passes = !t.is(Type::Kind::Definition) && !t.is(Type::Kind::Bool);
        if (t.is_number())
            passes = t.bits >= 32 && !(t.is(Type::Kind::Float) && t.bits == 32);
        if (!passes)
            unit.error(e->items[i]->at, "E0617",
                       "can't pass this type to a variadic function");
        else if (!t.is(Type::Kind::Parameter) && !t.is_number() &&
                 !t.is(Type::Kind::Pointer) && !t.is(Type::Kind::Function) &&
                 !is_thin_pointer(program, t) && !t.is_open())
            unit.error(e->items[i]->at, nullptr,
                       "an argument of this type for `...` is not supported "
                       "yet");
    }
}

/* whether two pointers have the same beside their addresses: a length, or the
   table of an object */
static bool has_same_metadata(Program &program, const Type &a, const Type &b)
{
    const Type *x = program.unsized_tail(a.element);
    const Type *y = program.unsized_tail(b.element);
    if (!x || !y)
        return false;
    if (x == y || x->has_unknown || y->has_unknown)
        return true;
    if (!x->is(Type::Kind::Object) || !y->is(Type::Kind::Object))
        return (x->is(Type::Kind::Str) || x->is(Type::Kind::Slice)) &&
               (y->is(Type::Kind::Str) || y->is(Type::Kind::Slice));
    if (x->trait != y->trait || x->arguments.count != y->arguments.count)
        return false;
    for (uint32_t i = 0; i < x->arguments.count; i++)
        if (x->arguments[i] != y->arguments[i])
            return false;
    return true;
}

/* reference.expressions.operator-expr.type-cast */
void Checker::finish_cast(Expression *e)
{
    const Type &from = *used_type(e->left), &to = *e->type;
    if (&from == &to)
        return;
    if (from.is(Type::Kind::Pointer) && to.is(Type::Kind::Pointer)) {
        const Type *has = program.unsized_tail(from.element);
        const Type *wants = program.unsized_tail(to.element);
        /* (one of auto traits alone may become any other) */
        if (has && wants && has->is(Type::Kind::Object) && has->trait &&
            wants->trait == has->trait)
            for (const Trait *one : wants->autos)
                if (!program.object_has(*has, *one)) {
                    unit.error(e->at, "E0804",
                               "cannot add auto trait `%.*s` to dyn bound via "
                               "pointer cast",
                               unit.length_of(one->name),
                               unit.text_of(one->name));
                    return;
                }
    }
    bool from_integer = from.is(Type::Kind::Integer);
    bool to_integer = to.is(Type::Kind::Integer);
    bool good = from.is_number() && to.is_number(), is_open = false;
    if (to_integer)
        good = good || from.is(Type::Kind::Bool) ||
               from.is(Type::Kind::Character) || Program::is_plain_enum(from) ||
               (from.is(Type::Kind::Adt) && from.adt->is_enum &&
                from.adt->variants.empty()) ||
               from.is(Type::Kind::Function) ||
               from.is(Type::Kind::Definition) ||
               (from.is(Type::Kind::Pointer) && is_thin_pointer(program, from));
    else if (to.is(Type::Kind::Character))
        good = from_integer && from.bits == 8 && !from.is_signed;
    else if (to.is(Type::Kind::Pointer) && (is_thin_pointer(program, to) ||
                                            program.is_said_sized(to.element)))
        good = from_integer || is_thin_pointer(program, from) ||
               from.is(Type::Kind::Pointer) || from.is(Type::Kind::Function) ||
               from.is(Type::Kind::Definition);
    else if (to.is(Type::Kind::Pointer) && from.is(Type::Kind::Pointer))
        good = has_same_metadata(program, from, to);
    /* (a reference's coercion to the pointer has been tried; one to an array is
       also cast to its elements' pointer) */
    if (from.is(Type::Kind::Adt))
        for (const Variant &v : from.adt->variants)
            is_open = is_open ||
                      is_open_to(*environment.module, *from.adt, v.is_open);
    good = good && !is_open;
    if (from.is(Type::Kind::Reference))
        good = to.is(Type::Kind::Pointer) &&
               from.element->is(Type::Kind::Array) &&
               from.element->element == to.element &&
               (from.is_mutable || !to.is_mutable);
    /* (what never is is of any type) */
    good = good || from.is(Type::Kind::Never);
    if (good || is_undispatched(to))
        return;
    Spelled source(types, used_type(e->left)), target(types, e->type);
    const bool is_from_scalar =
        from.is_number() || from.is(Type::Kind::Bool) ||
        from.is(Type::Kind::Character) || from.is(Type::Kind::Pointer) ||
        from.is(Type::Kind::Function) || from.is(Type::Kind::Definition) ||
        Program::is_plain_enum(from) || from.is(Type::Kind::Reference);
    const bool is_to_scalar = to.is_number() || to.is(Type::Kind::Character) ||
                              to.is(Type::Kind::Pointer);
    if (from.is(Type::Kind::Pointer) && to.is(Type::Kind::Pointer) &&
        is_thin_pointer(program, from) && !is_thin_pointer(program, to))
        unit.error(e->at, "E0607",
                   "cannot cast thin pointer `%s` to wide pointer `%s`",
                   source.c_str(), target.c_str());
    else if (to.is(Type::Kind::Character) && from_integer)
        unit.error(e->at, "E0604", "only `u8` can be cast as `char`, not `%s`",
                   source.c_str());
    else if (is_open || (is_from_scalar && is_to_scalar))
        unit.error(e->at, "E0606", "casting `%s` as `%s` is invalid",
                   source.c_str(), target.c_str());
    else
        unit.error(e->at, "E0605", "non-primitive cast: `%s` as `%s`",
                   source.c_str(), target.c_str());
}

void Checker::finish_operator(Expression *e)
{
    if (e->callee || e->is_refused)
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
    if (e->right && operator_shifts(e->op) && left->is(Type::Kind::Integer)) {
        refuse_operands(e, left, used_type(e->right));
        return;
    }
    /* (-1 is a number that is found to be unsigned) */
    if (e->kind == Expression::Kind::Negate && left->is_number() &&
        e->left->kind == Expression::Kind::Integer && !e->left->suffix) {
        unit.error(e->at, "E0277", "the trait bound `%s: Neg` is not satisfied",
                   spelled.c_str());
        return;
    }
    if (e->kind == Expression::Kind::Negate || e->kind == Expression::Kind::Not)
        code = "E0600";
    else if (e->kind == Expression::Kind::CompoundAssign)
        code = "E0368";
    refuse_operator(e, left, code, spelling);
}

void Checker::refuse_operator(const Expression *e, Type *of, const char *code,
                              const char *spelling)
{
    unit.error(e->at, code, "operator `%s` cannot be applied to type `%s`",
               spelling, Spelled(types, of).c_str());
}

void Checker::finish_expression(Expression *e)
{
    finish_closure_use(e);
    check_constant_use(*e);
    if (unit.has_levels || e->kind == Expression::Kind::Call)
        check_useless(program, *e);
    if (e->kind == Expression::Kind::Constant)
        check_constant_borrows(*e->left, false);
    switch (e->kind) {
    case Expression::Kind::Integer: {
        if (!e->type->is(Type::Kind::Integer))
            return;
        Bits greatest = integer_greatest(*e->type);
        /* -128i8 */
        if (e->is_negated && e->type->is_signed)
            greatest++;
        if (e->value > greatest && !e->may_overflow) {
            Spelled spelled(types, e->type);
            unit.lint(Lint::OverflowingLiterals, e->at,
                      "literal out of range for `%s`", spelled.c_str());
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
    case Expression::Kind::Return:
        if (e->is_tail)
            finish_become(*e);
        return;
    case Expression::Kind::Path:
        if (e->type->is(Type::Kind::Definition))
            check_bounds(*e, e->type);
        if (e->constant && e->callee)
            check_bounds(*e, e->callee);
        return;
    case Expression::Kind::Call:
    case Expression::Kind::MethodCall:
        if (e->callee)
            finish_call(e);
        return;
    case Expression::Kind::Repeat:
        if ((e->type->length > 1 ||
             !e->type->arguments[0]->is(Type::Kind::Constant)) &&
            !program.is_copy(e->type->element) && !e->left->constant &&
            e->left->kind != Expression::Kind::Constant) {
            Spelled spelled(types, e->type->element);
            unit.error(e->left->at, "E0277",
                       "the trait bound `%s: Copy` is not satisfied",
                       spelled.c_str());
        }
        return;
    case Expression::Kind::For: {
        if (!environment.module->in_core)
            loops_over.push_back(e);
        if (e->source != LoopSource::Range)
            return;
        const Type *t = used_type(e->left->left);
        if (!t->is(Type::Kind::Integer) && !t->is(Type::Kind::Character))
            unit.unsupported(e->left->at, "a range of this type");
        return;
    }
    case Expression::Kind::Let:
        check_reached(program, *environment.module, e->pattern,
                      {.type = used_type(e->left),
                       .value = e->left,
                       .is_condition = true});
        return;
    case Expression::Kind::Match: {
        OwnedArray<Pattern *> arms;
        for (const Arm &arm : e->arms)
            if (!arm.guard)
                arms.push_back(arm.pattern);
        const Variant *missing = nullptr;
        const Module &in = *environment.module;
        const Matched matched{
            .type = used_type(e->left), .value = e->left, .is_condition = true};
        if (e->is_if)
            check_reached(program, in, e->arms[0].pattern, matched);
        else
            check_reached(program, in, e->arms, matched);
        switch (patterns_cover(program, in, arms, matched, missing)) {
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

/* what the impl's own function returns where its trait's says `impl A` */
Type *Program::implemented_result(const Type &opaque, Type *of, Type *own)
{
    Environment in = environment_of(of);
    Type *declared = opened_result(*of->function, in);
    /* (what does not agree is found where the impl is checked) */
    bool agrees = types.unify(signature_of(own).result, declared);
    /* (impl Iterator<Item = impl A>: the bounds say what the second is) */
    Unmet missing;
    for (uint32_t i = 0; agrees && i < in.opened.count; i++)
        for (const Path *bound : of->function->opaques[i]->bounds)
            agrees = agrees && bound_holds(*bound, in.opened[i], in, missing);
    Type *result = in.opened[static_cast<uint32_t>(opaque.length)];
    if (!agrees || TypeTable::known(result)->is(Type::Kind::Unknown))
        return undecided(*of->function);
    return types.erase(result);
}

/* what stands for a result's `impl A` that is not found: an error, or caller
   and callee could disagree about its layout; not where `()` is Self */
Type *Program::undecided(const Function &f)
{
    if (!unit.errors && !is_for_any)
        unit.unsupported(f.result->at, "the type of this `impl Trait`");
    return types.unit_type;
}

void Program::refuse_unsaid(const Function &alias)
{
    bool is_defined = false;
    for (Definer &by : unit.definers) {
        bool is_named = false;
        for (const Path *path : by.aliases)
            is_named = is_named || names(*path, alias, 0);
        if (!is_named)
            continue;
        is_defined = true;
        if (by.is_refused)
            continue;
        by.is_refused = true;
        Location at;
        if (by.function)
            at = by.function->at;
        else
            at = by.constant->at;
        unit.error(at, nullptr, "item does not constrain `%.*s`",
                   unit.length_of(alias.name), unit.text_of(alias.name));
    }
    if (!is_defined)
        unit.error(alias.at, nullptr, "unconstrained opaque type");
}

Type *Program::hidden_type(Type *opaque)
{
    Type *of = types.definition(opaque->function, opaque->arguments);
    if (of->function->is_alias) {
        if (checker)
            of->function->asked_by = checker->checked_function();
        if (Type *found = opened_type(opaque)) {
            found = types.resolve(found, false);
            if (!found->has_unknown)
                return types.erase(found);
        }
        const bool is_open = of->hidden.empty() && !of->is_revealing;
        if (is_open) {
            of->is_revealing = true;
            /* (who defines it says so by its name) */
            const bool was_erased = std::exchange(is_erased, false);
            define_alias(*of);
            is_erased = was_erased;
            of->is_revealing = false;
        }
        if (of->hidden.empty() && !unit.errors && !is_for_any)
            refuse_unsaid(*of->function);
        if (of->hidden.empty())
            return types.unit_type;
        return of->hidden[static_cast<uint32_t>(opaque->length)];
    }
    if (of->function->trait) {
        /* (what asks is in the middle of a check of its own) */
        GenericScope *asker = scope;
        OwnedArray<Projection> open = std::move(projections);
        scope = nullptr;
        Type *own = implementation_of(of), *found = nullptr;
        if (!own)
            found = undecided(*of->function);
        else if (own != of)
            found = implemented_result(*opaque, of, own);
        projections = std::move(open);
        scope = asker;
        if (found)
            return found;
    }
    if (of->hidden.empty() && !of->unerased.empty()) {
        /* (in the middle of what its body says: it may be its own closure,
           which returns it) */
        const List<Type *> found = of->unerased;
        of->unerased = {};
        Type *t = types.erase(found[static_cast<uint32_t>(opaque->length)]);
        of->unerased = found;
        return t;
    }
    if (of->hidden.empty() && of->is_revealing)
        unit.error(of->function->result->at, "E0720",
                   "cannot resolve opaque type");
    if (of->hidden.empty() && !of->is_revealing)
        check_apart(of, nullptr);
    if (of->hidden.empty())
        return undecided(*of->function);
    return of->hidden[static_cast<uint32_t>(opaque->length)];
}

/* of, or a constant, while something else is being checked */
bool Program::check_apart(Type *of, Constant *constant)
{
    const Function *f = nullptr;
    if (of)
        f = of->function;
    Location at;
    if (constant)
        at = constant->at;
    else
        at = f->at;
    if (port::stack_guard_low()) {
        unit.unsupported(at, "`impl Trait` results nested this deep");
        return false;
    }
    /* (its own result needs another instance's, without an end) */
    constexpr uint32_t deepest = 64;
    if (revealing >= deepest) {
        if (!has_overflowed)
            unit.error(at, nullptr,
                       "reached the recursion limit while instantiating "
                       "`%.*s`",
                       unit.length_of(f->name), unit.text_of(f->name));
        has_overflowed = true;
        return false;
    }
    /* (what asks is in the middle of a check of its own) */
    const Suspended asker(*this);
    revealing++;
    const uint32_t quiet = std::exchange(unit.quiet, 0);
    bool is_good = false;
    if (constant) {
        is_good = Checker(*this).check_constant(*constant);
    } else {
        of->is_revealing = true;
        is_good = Checker(*this).check_function(of);
        of->is_revealing = false;
    }
    revealing--;
    unit.quiet = quiet;
    return is_good;
}

/* ---- type A = impl B ---- */

bool Program::mentions(const List<Path *> &bounds, const Function &alias,
                       uint32_t level) const
{
    bool found = false;
    for (const Path *bound : bounds) {
        const PathSegment &s = bound->last();
        for (const TypeSyntax *argument : s.arguments)
            found = found || mentions(*argument, alias, level);
        for (const TypeBinding &b : s.bindings)
            found = found || (b.type && mentions(*b.type, alias, level));
    }
    return found;
}

/* t is, or has, an opaque type of the alias */
bool Program::mentions(const TypeSyntax &t, const Function &alias,
                       uint32_t level) const
{
    /* (a struct may have fields of its own type) */
    constexpr uint32_t deepest = 8;
    if (level > deepest)
        return false;
    level++;
    if (t.kind == TypeSyntax::Kind::Opaque)
        return t.function == &alias || mentions(t.bounds, alias, level);
    bool found = t.element && mentions(*t.element, alias, level);
    for (const TypeSyntax *element : t.elements)
        found = found || mentions(*element, alias, level);
    if (found || !t.path || t.path->of)
        return found;
    for (const PathSegment &s : t.path->segments)
        for (const TypeSyntax *argument : s.arguments)
            found = found || mentions(*argument, alias, level);
    return found || names(*t.path, alias, level);
}

/* the path is that of a type that has an opaque type of the alias */
bool Program::names(const Path &path, const Function &alias,
                    uint32_t level) const
{
    const Resolved r =
        unit.resolve(path, path.segments.count, Namespace::Type, false);
    if (!r.found)
        return false;
    if (const Alias *a = r.found->alias)
        return a->opaque == &alias ||
               (a->type && mentions(*a->type, alias, level));
    bool found = false;
    if (const Adt *a = r.found->adt)
        for (const Variant &v : a->variants)
            for (const FieldSyntax &field : v.fields)
                found = found || mentions(*field.type, alias, level);
    return found;
}

/* the function in whose body the alias is written; null: in none */
Function *Program::function_around(const Function &alias)
{
    const Module *m = alias.module;
    while (m->is_block && !m->function)
        m = m->parent;
    return m->function;
}

bool Program::defines(const Function *function, const Constant *constant,
                      const Function &alias) const
{
    if (alias.impl)
        return function && function->impl == alias.impl;
    if (function && function_around(alias) == function)
        return true;
    for (const Definer &by : unit.definers) {
        if (by.function != function || by.constant != constant)
            continue;
        for (const Path *path : by.aliases)
            if (names(*path, alias, 0))
                return true;
    }
    return false;
}

/* finds the arguments of `alias`, a definition, in t; false: it is not there */
static bool find_alias(TypeTable &types, Type *t, const Type &alias)
{
    t = types.resolve(t, false);
    if (t->is(Type::Kind::Opaque) && t->function == alias.function) {
        for (uint32_t i = 0; i < alias.arguments.count; i++)
            if (!types.unify(t->arguments[i], alias.arguments[i]))
                return false;
        return true;
    }
    bool found = t->element && find_alias(types, t->element, alias);
    for (Type *argument : t->arguments)
        found = find_alias(types, argument, alias) || found;
    return found;
}

/* the instance of f that says which types those of `alias` are; null: its
   signature does not say which one, or has none of them */
Type *Program::definer_instance(Function &f, const Type &alias)
{
    OwnedArray<Type *> open;
    for (uint32_t i = 0; i < generic_count(f); i++)
        open.push_back(types.unknown());
    Type *made = types.definition(&f, unit.pool.list(open));
    const SignatureTypes signature = signature_of(made);
    bool found = find_alias(types, signature.result, alias);
    for (Type *parameter : signature.parameters)
        found = find_alias(types, parameter, alias) || found;
    made = types.resolve(made, false);
    if (!made->has_unknown && (found || !alias.function->impl))
        return made;
    return nullptr;
}

Type *Program::any_instance(Function &f)
{
    OwnedArray<Type *> arguments;
    if (f.trait) {
        arguments.push_back(types.unit_type);
        for (const Generic &g : f.trait->generics)
            arguments.push_back(some_argument(g));
    } else if (f.impl) {
        for (const Generic &g : f.impl->generics)
            arguments.push_back(some_argument(g));
    }
    for (const Generic &g : f.generics)
        arguments.push_back(some_argument(g));
    return types.definition(&f, unit.pool.list(arguments));
}

void Program::define_alias(const Type &alias)
{
    const Function &of = *alias.function;
    OwnedArray<Definer> by;
    if (of.impl) {
        for (Function *f : of.impl->functions)
            by.push_back({.function = f});
        for (const Constant *c : of.impl->constants)
            by.push_back({.function = c->function});
    } else if (Function *around = function_around(of)) {
        /* (what the function's generics are does not matter to it) */
        const bool outer = is_for_any;
        Type *any = any_instance(*around);
        is_for_any = is_for_any || !any->arguments.empty();
        if (!any->is_revealing)
            check_apart(any, nullptr);
        is_for_any = outer;
    }
    if (!of.impl) {
        for (const Definer &one : unit.definers)
            if (defines(one.function, one.constant, of))
                by.push_back(one);
    }
    for (const Definer &one : by) {
        if (!alias.hidden.empty())
            return;
        Type *instance = nullptr;
        if (one.function)
            instance = definer_instance(*one.function, alias);
        if (one.constant || (instance && !instance->is_revealing))
            check_apart(instance, one.constant);
    }
}

bool Program::has_revealed_types() const
{
    return !unit.definers.empty() || unit.has_opaque_items ||
           (checker && checker->opens_types());
}

Type *Program::bound_type(const TypeSyntax &syntax, const Environment &in)
{
    return checker->bound_type(syntax, in);
}

Type *Program::opened_type(Type *opaque)
{
    if (!checker || !opaque->is(Type::Kind::Opaque))
        return nullptr;
    return checker->opened_type(opaque);
}

/* what the impl's own function gives, whose type may be opaque again */
Type *Program::refined_result(const Type &opaque)
{
    Type *of = types.definition(opaque.function, opaque.arguments);
    if (of->has_unknown)
        return nullptr;
    Type *own = implementation_of(of);
    if (!own || own == of)
        return nullptr;
    Environment in = environment_of(of);
    Type *declared = opened_result(*of->function, in);
    if (!types.unify(signature_of(own).result, declared))
        return nullptr;
    Type *found =
        TypeTable::known(in.opened[static_cast<uint32_t>(opaque.length)]);
    if (found->is_open())
        return nullptr;
    return found;
}

Type *Program::revealed_type(Type *opaque)
{
    if (!opaque->is(Type::Kind::Opaque))
        return nullptr;
    if (Type *found = opened_type(opaque))
        return found;
    if (opaque->function->trait)
        return refined_result(*opaque);
    Type *of = types.definition(opaque->function, opaque->arguments);
    const bool is_asked = of->is_revealing && of->hidden.empty();
    if (!opaque->function->is_alias || is_asked || of->has_unknown ||
        of->has_parameter)
        return nullptr;
    return hidden_type(opaque);
}

/* the unknown type that stands for it where its own is found; null: this body
   does not say which it is */
Type *Checker::opened_type(Type *opaque)
{
    Type *found = own_opened_type(opaque);
    if (found && is_probing && TypeTable::known(found)->is_open())
        return nullptr;
    return found;
}

/* let x: impl A = e: what e is, which has to have A */
Type *Checker::bound_type(const TypeSyntax &syntax, const Environment &in)
{
    for (const Hidden &h : hidden)
        if (h.is_binding && h.syntax == &syntax)
            return h.type;
    Type *t = types.unknown();
    hidden.push_back({.syntax = &syntax,
                      .type = t,
                      .in = program.kept(in),
                      .is_binding = true});
    return t;
}

Type *Checker::own_opened_type(const Type *opaque)
{
    const Function &alias = *opaque->function;
    const auto number = static_cast<uint32_t>(opaque->length);
    if (!alias.is_alias && (!checked || checked->function != &alias))
        return nullptr;
    Type *of = types.resolve(
        types.definition(opaque->function, opaque->arguments), false);
    if (!alias.is_alias) {
        if (of != own_definition || hidden.empty())
            return nullptr;
        return hidden[number].type;
    }
    for (const Hidden &h : hidden)
        if (h.alias && h.syntax == alias.opaques[number] &&
            types.resolve(h.alias, false) == of)
            return h.type;
    const Function *function = nullptr;
    if (checked)
        function = checked->function;
    const Constant *constant = nullptr;
    if (!checked)
        constant = checked_constant;
    if (!program.defines(function, constant, alias))
        return nullptr;
    const size_t first = hidden.size();
    const Environment *in = program.kept(program.environment_of(of));
    for (const TypeSyntax *syntax : alias.opaques)
        hidden.push_back(
            {.syntax = syntax, .type = types.unknown(), .alias = of, .in = in});
    return hidden[first + number].type;
}

static bool names_opaque(const Type &t, const Function &alias)
{
    if (t.is(Type::Kind::Opaque) && t.function == &alias)
        return true;
    bool found = t.element && names_opaque(*t.element, alias);
    for (const Type *argument : t.arguments)
        found = found || names_opaque(*argument, alias);
    return found;
}

/* type A = impl B, which the body says is Option<A> */
bool Checker::refuse_endless(Type *is, const Function &alias)
{
    const Type &t = *types.resolve(is, true);
    const bool is_itself = t.is(Type::Kind::Opaque) && t.function == &alias;
    if (is_itself || !names_opaque(t, alias) || !checked)
        return false;
    unit.error(checked->function->result->at, "E0720",
               "cannot resolve opaque type");
    return true;
}

/* whether what a bound says of t can be asked for with other parameters: not
   of a closure, a projection or another alias's type */
static bool is_plain(const Type &t)
{
    if (t.is(Type::Kind::Closure) || t.is(Type::Kind::Opaque) ||
        t.is(Type::Kind::Unknown) ||
        (t.is(Type::Kind::Parameter) && t.parameter->from))
        return false;
    bool plain = !t.element || is_plain(*t.element);
    for (const Type *argument : t.arguments)
        plain = plain && is_plain(*argument);
    return plain;
}

/* a function's or a closure's own bounds, as in the types t is made of */
bool Checker::parts_hold(const Type &t, const Type &from, const Type &to,
                         Unmet &missing)
{
    const Type *of = nullptr;
    if (t.is(Type::Kind::Definition))
        of = &t;
    else if (t.is(Type::Kind::Closure))
        of = t.closure->in;
    /* (whose arguments are found there, not its parameters) */
    if (of && of == checked)
        of = own_definition;
    if (of) {
        OwnedArray<Type *> arguments;
        for (Type *argument : of->arguments) {
            Type *mapped = types.resolve(argument, true);
            for (uint32_t i = 0; i < from.arguments.count; i++)
                mapped =
                    types.replaced(mapped, from.arguments[i], to.arguments[i]);
            if (!is_plain(*mapped))
                return true;
            arguments.push_back(mapped);
        }
        const Environment in = program.environment_of(
            types.definition(of->function, unit.pool.list(arguments)));
        return !program.fails(of->function->generics, in.outer.count, in,
                              missing);
    }
    bool holds = !t.element || parts_hold(*t.element, from, to, missing);
    for (const Type *argument : t.arguments)
        holds = holds && parts_hold(*argument, from, to, missing);
    return holds;
}

/* reference.types.impl-trait: `type A<T> = impl B` is B for what is said of T
   there, whatever the function that defines it says of its own T */
void Checker::check_hidden_bounds()
{
    if (!checked || !program.scope || !checked->function->body)
        return;
    Location at = checked->function->at;
    if (checked->function->body->tail)
        at = checked->function->body->tail->at;
    GenericScope *outer = program.scope;
    for (size_t i = 0; i < hidden.size(); i++) {
        if (!hidden[i].alias)
            continue;
        const Type &from = *types.resolve(hidden[i].alias, true);
        Function &alias = *from.function;
        const uint32_t count = alias.opaques.count;
        const size_t first = i;
        i += count - 1;
        bool is_own = !from.arguments.empty();
        for (const Type *argument : from.arguments)
            is_own = is_own && argument->is(Type::Kind::Parameter) &&
                     !argument->parameter->from;
        if (!is_own)
            continue;
        const Type &to = *program.with_parameters(program.any_instance(alias));
        OwnedArray<Type *> found;
        for (uint32_t n = 0; n < count; n++) {
            Type *t = types.resolve(hidden[first + n].type, true);
            for (uint32_t k = 0; k < from.arguments.count; k++)
                t = types.replaced(t, from.arguments[k], to.arguments[k]);
            found.push_back(t);
        }
        Environment in = program.scope->in;
        in.opened = unit.pool.list(found);
        Unmet missing;
        bool holds = true;
        for (uint32_t n = 0; holds && n < count; n++) {
            const Type &whole = *types.resolve(hidden[first + n].type, true);
            holds = parts_hold(whole, from, to, missing);
            if (!is_plain(*found[n]))
                continue;
            for (const Path *bound : alias.opaques[n]->bounds)
                holds =
                    holds && program.bound_holds(*bound, found[n], in, missing);
        }
        for (Type *argument : missing.trait.arguments)
            holds = holds || !is_plain(*TypeTable::known(argument));
        if (!holds)
            unsatisfied(at, missing);
        program.scope = outer;
    }
}

/* another function has said what an alias's types are, and otherwise */
bool Checker::differs_from_known()
{
    if (!checked || !checked->function->result)
        return false;
    for (const Hidden &h : hidden) {
        if (!h.alias)
            continue;
        const Type &alias = *types.resolve(h.alias, true);
        const Type &whole = *types.erase(types.resolve(h.alias, true));
        if (whole.hidden.empty())
            continue;
        uint32_t n = 0;
        while (n < alias.function->opaques.count &&
               alias.function->opaques[n] != h.syntax)
            n++;
        if (refuse_endless(h.type, *alias.function))
            return true;
        Type *t = types.resolve(h.type, true);
        if (n == whole.hidden.count || t->has_unknown ||
            types.erase(t) == whole.hidden[n])
            continue;
        unit.error(checked->function->result->at, nullptr,
                   "concrete type differs from previous defining opaque type "
                   "use");
        return true;
    }
    return false;
}

/* #[define_opaque(A)] on a body that does not say what A is */
void Checker::check_defined()
{
    const Function *function = nullptr;
    const Constant *constant = nullptr;
    Location at;
    if (checked) {
        function = checked->function;
        at = function->at;
    } else if (checked_constant) {
        constant = checked_constant;
        at = constant->at;
    }
    Definer *by = nullptr;
    for (Definer &one : unit.definers)
        if (one.function == function && one.constant == constant)
            by = &one;
    if (!by || by->is_refused || (checked && !program.scope))
        return;
    for (const Alias *a : unit.aliases) {
        /* (what it asked for is as the others say, or is said by it) */
        if (!a->opaque || a->opaque->impl ||
            (function && a->opaque->asked_by == function))
            continue;
        bool is_named = false;
        for (const Path *path : by->aliases)
            is_named = is_named || program.names(*path, *a->opaque, 0);
        for (uint32_t n = 0; is_named && n < a->opaque->opaques.count; n++) {
            bool is_said = false;
            for (const Hidden &h : hidden) {
                const Type *of = types.resolve(h.type, true);
                if (h.alias && h.syntax == a->opaque->opaques[n])
                    is_said = is_said || !of->is_open();
            }
            if (is_said || by->is_refused)
                continue;
            by->is_refused = true;
            unit.error(at, nullptr, "item does not constrain `%.*s`",
                       unit.length_of(a->name), unit.text_of(a->name));
        }
    }
}

/* the types that this body says the aliases' are */
void Checker::reveal_aliases()
{
    for (size_t i = 0; i < hidden.size(); i++) {
        if (!hidden[i].alias)
            continue;
        Type *of = types.erase(types.resolve(hidden[i].alias, true));
        const uint32_t count = of->function->opaques.count;
        const bool outer = of->is_revealing, is_first = of->hidden.empty();
        of->is_revealing = true;
        OwnedArray<Type *> found;
        for (uint32_t n = 0; n < count; n++)
            if (refuse_endless(hidden[i + n].type, *of->function))
                hidden[i + n].type = types.unit_type;
        bool is_known = true, is_same = true;
        for (uint32_t n = 0; n < count; n++) {
            Type *t = types.resolve(hidden[i + n].type, true);
            is_known = is_known && !t->has_unknown;
            if (is_known)
                found.push_back(types.erase(t));
            is_same =
                is_same && (!is_known || is_first || found[n] == of->hidden[n]);
        }
        if (!is_same && checked && checked->function->result)
            unit.error(checked->function->result->at, nullptr,
                       "concrete type differs from previous defining opaque "
                       "type use");
        if (is_known && is_first)
            of->hidden = unit.pool.list(found);
        of->is_revealing = outer;
        i += count - 1;
    }
}

void Checker::bounds_decide(Type *of)
{
    of = types.resolve(of, false);
    if (!of->is(Type::Kind::Adt) || !of->has_unknown)
        return;
    bool has_bounds = !of->adt->generics.predicates.empty();
    for (const Generic &g : of->adt->generics)
        has_bounds = has_bounds || !g.bounds.empty();
    if (has_bounds)
        open_adts.push_back(of);
}

/* false: nothing new was found */
bool Checker::settle_once()
{
    size_t before = types.mark();
    uint32_t serial = types.serial();
    size_t kept = 0;
    for (Type *instance : open_instances) {
        Type *definition = types.resolve(instance, false);
        const Function &f = *definition->function;
        Environment in = program.environment_of(definition);
        Unmet missing;
        if (f.trait) {
            program.satisfies(in.trait, true);
            program.fails(f.trait->generics, 0, in, missing);
        } else if (f.impl) {
            program.fails(f.impl->generics, 0, in, missing);
        }
        program.fails(f.generics, in.outer.count, in, missing);
        if (is_open(definition))
            open_instances[kept++] = instance;
    }
    open_instances.resize(kept);
    kept = 0;
    for (Type *of : open_adts) {
        Type *t = types.resolve(of, false);
        Unmet missing;
        program.fails(t->adt->generics, 0, Program::environment_of_adt(t),
                      missing);
        if (types.resolve(of, false)->has_unknown)
            open_adts[kept++] = of;
    }
    open_adts.resize(kept);
    Unmet unmet;
    Location where;
    settle_hidden(unmet, where);
    kept = 0;
    for (size_t i = 0; i < program.projections.size(); i++) {
        Projection p = program.projections[i];
        Type *found = nullptr;
        if (p.depth > unit.root->recursion_limit) {
            Location at = reached;
            if (checked)
                at = checked->function->at;
            program.refuse_itself(at, p.from, p.named.name);
            continue;
        }
        program.take_arguments(p);
        const uint32_t asked = types.serial();
        const size_t others = program.projections.size();
        const uint32_t around =
            std::exchange(program.settling_depth, p.depth + 1);
        Match match = program.project(p.from, p.named, found);
        program.settling_depth = around;
        const bool is_half =
            found && match == Match::One &&
            program.is_half_known(*found, {.of = p.from,
                                           .serial = asked,
                                           .first = others,
                                           .last = program.projections.size()});
        /* (it asks for its parts again) */
        if (is_half)
            program.projections.resize(others);
        if (match != Match::Several && found && !types.unify(p.result, found))
            contradictions.push_back(
                {.expected = p.result, .found = found, .at = reached});
        else if (match == Match::Several || is_half)
            program.projections[kept++] = p;
    }
    program.projections.resize(kept);
    settle_constants();
    const bool is_any = settle_operators(false);
    return types.found_older(before, serial) || is_any;
}

/* the types' constants whose parameters are known by now */
void Checker::settle_constants()
{
    OwnedArray<OpenConstant> open = std::move(program.open_constants);
    program.open_constants = {};
    for (const OpenConstant &c : open) {
        if (program.is_generic(*c.e, c.in, true)) {
            program.open_constants.push_back(c);
            continue;
        }
        Type *found = program.constant_of(*c.e, c.of, c.in);
        if (!types.unify(c.result, found))
            contradictions.push_back(
                {.expected = c.result, .found = found, .at = reached});
    }
}

/* what h's bounds are written in */
const Environment *Checker::environment_of(const Hidden &h) const
{
    if (h.in)
        return h.in;
    return &environment;
}

bool Checker::settle_hidden(Unmet &missing, Location &at)
{
    /* (a bound may need another alias's, which is one more) */
    size_t next = 0;
    while (next < hidden.size()) {
        const Hidden h = hidden[next++];
        const Environment *in = environment_of(h);
        at = h.syntax->at;
        if (!h.in)
            at = checked->function->result->at;
        drop_kept();
        for (const Path *bound : h.syntax->bounds)
            if (!program.bound_holds(*bound, h.type, *in, missing))
                return false;
        place_kept(at);
    }
    return true;
}

void Checker::settle()
{
    /* (impls that make a type of the one they are asked for would go on) */
    constexpr uint32_t most_rounds = 100;
    bool goes_on = !open_instances.empty() || !open_adts.empty() ||
                   !open_repeats.empty() || !program.projections.empty() ||
                   !program.open_constants.empty() || !hidden.empty() ||
                   !open_operators.empty();
    for (uint32_t i = 0; goes_on && i < most_rounds; i++)
        goes_on = settle_once();
}

Type *Checker::settled(Type *t)
{
    t = TypeTable::known(t);
    if (t->is_open()) {
        settle();
        t = TypeTable::known(t);
    }
    /* (where it is known what is behind it, it is that) */
    while (t->is(Type::Kind::Opaque)) {
        Type *found = nullptr;
        if (t->function->trait || !hidden.empty())
            found = program.opened_type(t);
        if (!found && t->function->trait)
            found = program.refined_result(*t);
        if (!found || TypeTable::known(found)->is_open())
            return t;
        t = TypeTable::known(found);
    }
    return t;
}

/* the same, but that a type which this body is to say is unknown so far */
Type *Checker::opened(Type *t)
{
    t = settled(t);
    if (Type *found = program.opened_type(t))
        return TypeTable::known(found);
    return t;
}

/* (`(p as *const _).add(1)`: it must be known here) */
Type *Checker::required(Type *t)
{
    t = settled(t);
    if (t->is_open() && settle_later())
        t = TypeTable::known(t);
    return t;
}

/* the casts and the comparisons whose types nothing else has said: false:
   there were none */
bool Checker::settle_later()
{
    if (open_casts.empty() && open_comparisons.empty())
        return false;
    /* (the first first: b"a" as *const _ as *const i8.  A coercion asks for
       settled types again) */
    while (!open_casts.empty()) {
        const OpenCast cast = open_casts[0];
        for (size_t i = 1; i < open_casts.size(); i++)
            open_casts[i - 1] = open_casts[i];
        open_casts.pop_back();
        coerce_cast(cast.value, cast.to);
    }
    OwnedArray<Expression *> compared;
    for (Expression *e : open_comparisons)
        compared.push_back(e);
    open_comparisons.clear();
    for (Expression *e : compared)
        compare(e);
    settle();
    return true;
}

/* (before what uses it in the function's own body) */
void Checker::reveal()
{
    reveal_aliases();
    if (hidden.empty() || !checked || !checked->hidden.empty())
        return;
    const bool outer = checked->is_revealing;
    checked->is_revealing = true;
    OwnedArray<Type *> found;
    for (Type *t : checked->unerased)
        found.push_back(types.erase(t));
    checked->hidden = unit.pool.list(found);
    checked->unerased = {};
    checked->is_revealing = outer;
}

/* what the body says its own opaque types are, before what a closure in it
   takes and gives is known in full */
void Checker::note_hidden()
{
    if (!checked || !checked->hidden.empty())
        return;
    OwnedArray<Type *> found;
    for (const Hidden &h : hidden) {
        if (h.alias || h.is_binding)
            continue;
        Type *t = types.resolve(h.type, true);
        /* (only itself: fn f() -> impl A { f() }) */
        if (t->is_open())
            t = types.unit_type;
        found.push_back(t);
    }
    checked->unerased = unit.pool.list(found);
}

void Checker::check_flow(const FlowBody &body, const Type *of_closure)
{
    Flow flow;
    RegionTable regions(program);
    /* (what a type of the library's is asked again says nothing of the body) */
    const uint32_t hushed = unit.hushed;
    unit.quiet++;
    build_flow(program, body, regions, flow);
    unit.quiet--;
    if (program.is_for_any && !environment.module->in_core) {
        flow.called_from = called_from;
        flow.has_precise_drops = unit.has_feature(*environment.module->root(),
                                                  "const_precise_live_drops");
    }
    check_moves(program, flow, of_closure);
    if (body.function && !of_closure)
        check_recursion(unit, flow, *body.function);
    report_pointers(program, flow);
    find_held(program, flow, of_closure, environment.function);
    check_unused(program, flow, of_closure);
    check_placeholders(unit, regions);
    check_loans(program, flow, regions, of_closure);
    check_outlives(program, regions, body);
    unit.hushed = hushed;
}

/* what depends on the order in which it runs.  (the library is taken as it
   is) */
bool Checker::check_flow()
{
    if (environment.module->in_core || program.is_checking_apart()) {
        forget_kept();
        return true;
    }
    const uint32_t before = unit.errors;
    FlowBody body;
    if (checked) {
        if (checked->function->is_flow_checked) {
            forget_kept();
            return true;
        }
        checked->function->is_flow_checked = true;
        body.function = checked->function;
        body.definition = checked;
        /* (the one whose arguments are parameters) */
        if (environment.function)
            body.definition = types.definition(checked->function,
                                               environment.function->arguments);
    } else {
        body.value = checked_constant->value;
        body.constant = checked_constant;
    }
    body.in = &environment;
    check_reachable(unit, body);
    check_known_panics(program, body);
    check_flow(body, nullptr);
    body.function = nullptr;
    body.value = nullptr;
    for (const Type *t : closures) {
        body.closure = t->closure;
        if (!t->closure->is_flow_checked)
            check_flow(body, t);
    }
    check_kept(false);
    /* (a naked function's parameters are where its text looks for them) */
    for (const Local *local : locals)
        if (!checked || !checked->function->is_naked)
            report_unused(unit, *local);
    for (const Local *local : locals)
        report_name(unit, *local);
    for (const Expression *e : discarded)
        report_discarded(program, e);
    if (unit.errors == before) {
        for (const Expression *e : discarded)
            report_statement(program, *e);
        for (const Statement *s : lets)
            report_let(program, *s);
        for (const Expression *e : loops_over)
            report_loop(program, *e);
    }
    return unit.errors == before;
}

void Checker::erase_closures()
{
    for (const Type *t : closures) {
        ClosureType &c = *t->closure;
        for (Type *&parameter : c.parameters)
            parameter = types.erase(parameter);
        c.result = types.erase(c.result);
        c.yielded = types.erase(c.yielded);
        c.resumed = types.erase(c.resumed);
        for (Capture &capture : c.captures) {
            capture.type = types.erase(capture.type);
            capture.held->type = types.erase(capture.held->type);
        }
        c.is_erased = true;
    }
}

/* the types the parameters stand for, in all that the lowering reads */
void Checker::erase()
{
    for (Expression *e : expressions) {
        /* (the references that are written: a parameter may stand for more) */
        e->peeled_as_written = 0;
        if (e->kind == Expression::Kind::Call && !e->callee && e->left)
            static_cast<void>(peel(e->left->type, e->peeled_as_written));
    }
    for (Expression *e : expressions) {
        e->type = types.erase(e->type);
        if (e->adjusted)
            e->adjusted = types.erase(e->adjusted);
        if (e->callee)
            e->callee = types.erase(e->callee);
        if (e->its_more)
            for (Type *&helper : e->its_more->helpers)
                if (helper)
                    helper = types.erase(helper);
        for (DereferenceStep &step : e->steps)
            if (step.callee)
                step.callee = types.erase(step.callee);
    }
    for (Pattern *p : patterns) {
        p->type = types.erase(p->type);
        p->whole = types.erase(p->whole);
        if (p->callee)
            p->callee = types.erase(p->callee);
    }
    for (Local *local : locals)
        local->type = types.erase(local->type);
    for (Expression *e : expressions) {
        /* f() of an F: Fn() that stands for a function or references to one */
        if (e->kind != Expression::Kind::Call || e->callee || e->variant ||
            e->more().async_call)
            continue;
        Expression *f = e->left;
        uint32_t count = 0;
        Type *t = peel(f->type, count);
        e->peeled = count;
        /* (one that is written is taken off by the call itself) */
        e->calls_reference =
            count > e->peeled_as_written || e->peeled_as_written > 1;
        /* (a type with impls of the Fn traits: core's own do) */
        if (t->is(Type::Kind::Object))
            e->calls_by =
                program.use_of_call(t, static_cast<int>(e->items.count));
        if (t->is(Type::Kind::Closure) || t->is(Type::Kind::Adt) ||
            t->is(Type::Kind::Object)) {
            /* (called where it is) */
            adjust(f, Adjustment::None, nullptr);
        } else if (count) {
            adjust(f, Adjustment::Read, t);
            f->adjusted_count = count;
        }
        if (t->is(Type::Kind::Definition))
            e->callee = t;
    }
    /* (nor do the bounds say anything of those types) */
    program.scope = nullptr;
}

/* t once all is found, without the opaque types that this body says */
Type *Checker::revealed(Type *t)
{
    t = types.resolve(t, true);
    if (hidden.empty() || !t->has_parameter ||
        (t->arguments.empty() && !t->element && !t->is(Type::Kind::Opaque)))
        return t;
    /* (an opaque type in itself is an error, found by its layout) */
    constexpr uint32_t deepest = 50;
    if (reveal_depth > deepest)
        return t;
    reveal_depth++;
    Type *found = nullptr;
    if (t->is(Type::Kind::Opaque))
        found = program.opened_type(t);
    if (found)
        found = TypeTable::known(found);
    if (found && !found->is_open()) {
        found = revealed(found);
    } else {
        Type made = *t;
        if (t->element)
            made.element = revealed(t->element);
        OwnedArray<Type *> arguments;
        for (Type *argument : t->arguments)
            arguments.push_back(revealed(argument));
        made.arguments = {.items = arguments.data(), .count = arguments.size()};
        found = types.make(made);
    }
    reveal_depth--;
    return found;
}

/* the lifetimes that the body names */
void Checker::check_lifetimes()
{
    if (environment.module->in_core || program.is_checking_apart())
        return;
    FlowBody body;
    if (checked) {
        if (checked->function->has_checked_lifetimes)
            return;
        checked->function->has_checked_lifetimes = true;
        body.function = checked->function;
    } else {
        body.value = checked_constant->value;
        body.constant = checked_constant;
    }
    rust::check_lifetimes(program, body, expressions);
}

/* whether what the expression is, and what it is made of, has been found */
bool Checker::is_known(const Expression &e)
{
    OwnedArray<Type *> all;
    all.push_back(e.type);
    if (e.callee)
        all.push_back(e.callee);
    for (const Expression *part : {e.left, e.right}) {
        if (part)
            all.push_back(part->type);
        if (part && part->adjusted)
            all.push_back(part->adjusted);
    }
    for (const Expression *item : e.items)
        all.push_back(item->type);
    bool known = true;
    for (Type *t : all)
        known = known && t && !t->has_unknown;
    return known;
}

/* a body with an error: what does not hang on it is checked still */
void Checker::finish_known()
{
    settle();
    settle_later();
    for (Expression *e : expressions) {
        if (e->type)
            e->type = revealed(e->type);
        if (e->adjusted)
            e->adjusted = revealed(e->adjusted);
        if (e->callee)
            e->callee = revealed(e->callee);
    }
    for (Expression *e : expressions) {
        const bool is_operator = e->kind == Expression::Kind::Negate ||
                                 e->kind == Expression::Kind::Not ||
                                 e->kind == Expression::Kind::Binary ||
                                 e->kind == Expression::Kind::CompoundAssign;
        const bool is_method =
            e->kind == Expression::Kind::MethodCall && e->callee;
        /* (a bound may fail whatever the rest is) */
        const Type *named = TypeTable::known(e->type);
        const bool is_function = e->kind == Expression::Kind::Path &&
                                 named->is(Type::Kind::Definition);
        if ((!is_operator && !is_method && e->kind != Expression::Kind::Path &&
             e->kind != Expression::Kind::Cast) ||
            (!is_known(*e) && !is_method && !is_function))
            continue;
        if (is_method)
            check_bounds(*e, e->callee);
        else if (is_function && !is_known(*e))
            check_bounds(*e, e->type);
        else
            finish_expression(e);
    }
    for (const Local *local : locals)
        if (!local->is_doubtful &&
            !types.resolve(local->type, true)->has_unknown)
            require_value_size(local->at, revealed(local->type));
}

/* the function that e is or calls, where whether its bounds hold is not known
   (E0283); null: they are.  about: what is asked */
const Type *Checker::open_question(const Expression &e, TraitRef &about) const
{
    Type *of = e.callee;
    if (!of && e.type->is(Type::Kind::Definition))
        of = e.type;
    if (!of || !of->has_unknown || !of->is(Type::Kind::Definition))
        return nullptr;
    const Function &f = *of->function;
    const Environment in = program.environment_of(of);
    const Generics *outer = nullptr;
    if (f.impl)
        outer = &f.impl->generics;
    OpenQuestion found;
    if (f.trait)
        found = program.undecided(in.trait, 0);
    if (!found.asked && outer)
        found = program.undecided(*outer, 0, in);
    if (!found.asked)
        found = program.undecided(f.generics, in.outer.count, in);
    about = found.asked;
    if (!about)
        return nullptr;
    /* (f(Vec::new()): the argument is what the type is not known of) */
    Type *self = TypeTable::known(about.self());
    if (found.is_inner && self->is(Type::Kind::Unknown))
        for (Type *parameter : program.signature_of(of).parameters)
            if (types.contains(parameter, self))
                return nullptr;
    return of;
}

/* what is not said of a type, once all else is known */
void Checker::refuse_first_unknown(Location at, Type *of)
{
    bool is_constant = false;
    Type *unknown = first_unknown(of, is_constant);
    const char *code = "E0282";
    if (is_constant)
        code = "E0284";
    /* ([a; _]: whether a may be copied is asked before how many there are) */
    for (const Expression *e : expressions)
        if (e->kind == Expression::Kind::Repeat && unknown &&
            e->left->kind != Expression::Kind::Constant &&
            types.contains(e->type, unknown))
            code = "E0282";
    refuse_unknown(at, code, unknown);
}

void Checker::refuse_open_question(const Expression &e)
{
    TraitRef about;
    const Type *of = open_question(e, about);
    const Function &f = *of->function;
    const Expression *named = &e;
    if (e.kind == Expression::Kind::Call)
        named = e.left;
    /* Trait::f, whose Self or arguments nothing says */
    const bool names_trait =
        f.trait && named->kind == Expression::Kind::Path && !named->path->of &&
        named->path->segments.count > 1 && of->arguments[0]->has_unknown;
    const char *how = "call", *what = "function";
    if (f.constant) {
        how = "refer to the";
        what = "constant";
    }
    if (names_trait)
        unit.error(e.at, "E0790",
                   "cannot %s associated %s on trait without specifying the "
                   "corresponding `impl` type",
                   how, what);
    if (names_trait)
        return;
    Type *unknown = nullptr;
    for (Type *argument : about.arguments)
        if (!unknown && types.resolve(argument, false)->has_unknown)
            unknown = argument;
    const char *code = "E0283";
    if (!program.projections.empty())
        code = "E0284";
    refuse_unknown(e.at, code, unknown);
}

/* something is asked of a type that nothing before `at` says.  (What was wrong
   before may be why) */
void Checker::needs_annotation(Location at, Type *unknown)
{
    if (unit.failures() == began)
        refuse_unknown(at, "E0282", unknown);
    else
        unit.hushed++;
}

void Checker::needs_annotation(const Expression &e)
{
    needs_annotation(e.at, e.type);
}

/* that a value which is repeated is copied is asked last of all, before the
   numbers' types are taken as i32: it may say what the value is */
void Checker::settle_repeats()
{
    for (Type *array : open_repeats) {
        const Type *t = types.resolve(array, false);
        const Type *length = TypeTable::known(t->arguments[0]);
        if (length->is(Type::Kind::Constant) && length->length > 1)
            static_cast<void>(program.satisfies(
                program.standard_ref(*program.copy_trait, t->element), true));
    }
    if (!open_repeats.empty())
        settle();
    open_repeats.clear();
}

bool Checker::finish(uint32_t errors_before)
{
    check_lifetimes();
    if (unit.failures() != errors_before) {
        finish_known();
        return false;
    }
    settle();
    settle_later();
    settle_results();
    settle_repeats();
    if (!open_instances.empty() || !program.projections.empty() ||
        !program.open_constants.empty()) {
        program.prefers_single = true;
        settle();
        program.prefers_single = false;
        /* (a number that nothing decides may decide others) */
        for (Expression *e : expressions)
            types.resolve(e->type, true);
        settle();
    }
    if (settle_operators(true))
        settle();
    for (Type *definition : open_instances)
        for (const Expression *e : expressions)
            if (unit.failures() == errors_before &&
                (e->type == definition || e->callee == definition))
                check_bounds(*e, types.resolve(definition, false));
    if (unit.failures() != errors_before) {
        finish_known();
        return false;
    }
    const Expression *open = nullptr, *asked = nullptr;
    /* (each that is of a known type is said) */
    OwnedArray<const Expression *> also_asked;
    for (Expression *e : expressions) {
        e->type = revealed(e->type);
        if (e->adjusted)
            e->adjusted = revealed(e->adjusted);
        if (e->callee)
            e->callee = revealed(e->callee);
        if (e->its_more)
            for (Type *&helper : e->its_more->helpers)
                if (helper)
                    helper = revealed(helper);
        for (DereferenceStep &step : e->steps)
            if (step.callee)
                step.callee = revealed(step.callee);
        bool is_open = e->type->has_unknown ||
                       (e->adjusted && e->adjusted->has_unknown) ||
                       (e->callee && e->callee->has_unknown);
        if (is_open && !open)
            open = e;
        TraitRef about;
        if (!is_open || !open_question(*e, about))
            continue;
        if (!asked)
            asked = e;
        else if (e->callee && !types.resolve(about.self(), false)->has_unknown)
            also_asked.push_back(e);
    }
    for (Pattern *p : patterns) {
        p->type = revealed(p->type);
        p->whole = revealed(p->whole);
        if (p->callee)
            p->callee = revealed(p->callee);
    }
    /* (a constant of generic parameters is not known where they are not) */
    const bool may_be_open =
        program.is_for_any && environment.module->root()->has_generic_constants;
    /* (what else is wrong may be why a type is not known, or has no size) */
    const bool is_wrong = unit.errors && unit.failures() != errors_before;
    /* (a cast is of a type that is known where it is written) */
    for (const Expression *e : expressions)
        if (e->kind == Expression::Kind::Cast && e->left == asked)
            asked = nullptr;
    if (asked && !may_be_open && !is_wrong) {
        refuse_open_question(*asked);
        for (const Expression *e : also_asked)
            refuse_open_question(*e);
        return false;
    }
    for (Local *local : locals) {
        local->type = revealed(local->type);
        if (local->type->has_unknown && !may_be_open && !is_wrong) {
            refuse_first_unknown(local->at, local->type);
            return false;
        }
    }
    if (open && !may_be_open && is_wrong)
        return false;
    if (open && !may_be_open) {
        Type *of = open->type;
        if (open->callee && open->callee->has_unknown)
            of = open->callee;
        else if (!of->has_unknown)
            of = open->adjusted;
        refuse_first_unknown(open->at, of);
        return false;
    }
    find_captures();
    for (Pattern *p : patterns)
        finish_pattern(p);
    for (const Local *local : locals)
        if (!local->is_doubtful)
            require_value_size(local->at, local->type);
    if (unit.failures() != errors_before)
        return false;
    for (Expression *e : expressions)
        finish_expression(e);
    check_written();
    Unmet unmet;
    Location where;
    if (!settle_hidden(unmet, where))
        unsatisfied(where, unmet);
    else if (differs_from_known())
        return false;
    else
        check_hidden_bounds();
    for (const Destructured &b : destructured) {
        OwnedArray<Pattern *> one;
        one.push_back(b.pattern);
        const Variant *missing = nullptr;
        Matched matched{.type = b.pattern->type, .value = b.value};
        if (b.pattern->whole)
            matched.type = b.pattern->whole;
        const Module &in = *environment.module;
        if (!b.may_fail &&
            patterns_cover(program, in, one, matched, missing) != Coverage::All)
            unit.error(b.pattern->at, "E0005",
                       "refutable pattern in local binding");
        check_reached(program, in, b.pattern, matched);
    }
    /* (most of them are a bound's too, which says more) */
    for (const Contradiction &c : contradictions)
        if (unit.failures() == errors_before)
            mismatch(c.at, c.expected, c.found);
    if (unit.failures() != errors_before)
        return false;
    check_defined();
    if (unit.failures() != errors_before)
        return false;
    for (const ImplicitPattern &p : implicit_patterns)
        unit.error(p.at, nullptr,
                   "cannot %s within an implicitly-borrowing pattern", p.what);
    if (unit.failures() != errors_before || !check_flow())
        return false;
    note_hidden();
    /* (of the types that are written: what a parameter stands for in a function
       that is checked for any need not have its traits) */
    for (const Local *local : locals)
        if (program.drops_endlessly(local->type)) {
            const Spelled name(types, local->type);
            unit.error(local->at, "E0320",
                       "overflow while adding drop-check rules for `%s`",
                       name.c_str());
        }
    erase_closures();
    reveal();
    erase();
    program.is_erased = !program.is_for_any;
    /* (a function called here, whose result's type its body does not say) */
    if (unit.failures() != errors_before)
        return false;
    if (checked && !program.is_for_any && !program.is_checking_apart()) {
        lay_out_coroutines(*checked);
        /* (it is checked again: check_function) */
        if (checked->function->checked_for != checked)
            return true;
        checked->function->prepared_for = checked;
    }
    /* (what is laid out may have asked for this check, or a body that is in
       the middle of its own: one of its coroutines cannot be made yet) */
    if (program.is_for_any || program.is_laying_out() ||
        program.is_checking_apart())
        return unit.failures() == errors_before;
    program.has_refused_size = false;
    program.works_on_constant = !checked || !!checked->function->constant;
    /* (rustc makes no bodies after a constant that is wrong) */
    const bool wants_shapes = unit.errors && !program.works_on_constant;
    program.wants_shapes = wants_shapes;
    for (const Local *local : locals)
        program.require_layout(local->type, local->at);
    for (const Expression *e : expressions) {
        Type *t = e->type;
        program.wants_shapes = wants_shapes || t->is(Type::Kind::Reference) ||
                               t->is(Type::Kind::Pointer);
        while (t->is(Type::Kind::Reference) || t->is(Type::Kind::Pointer))
            t = t->element;
        program.require_layout(t, e->at);
        program.wants_shapes = false;
    }
    return unit.failures() == errors_before;
}

} // namespace rust

} // extern "C++"
