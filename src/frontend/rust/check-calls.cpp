/*
 * check-calls.cpp: what a path stands for, and calls
 * (reference.expressions.path, .call, .method-call; .names.preludes).
 */
module;

#include <array>
#include <bit>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string_view>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* ---- paths ---- */

/* a definition, kept until its arguments are known: what its bounds say of
   them is used then */
/* what a closure in t takes or returns is not known yet.  (That is no part of
   its type: Map<I, {closure}>) */
bool Checker::has_open_closure(Type *t)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Closure)) {
        bool is_open = types.resolve(t->closure->result, false)->has_unknown;
        for (Type *parameter : t->closure->parameters)
            is_open = is_open || types.resolve(parameter, false)->has_unknown;
        return is_open;
    }
    bool found = t->element && has_open_closure(t->element);
    for (Type *argument : t->arguments)
        found = found || has_open_closure(argument);
    return found;
}

bool Checker::is_open(Type *definition)
{
    return types.resolve(definition, false)->has_unknown ||
           (!closures.empty() && has_open_closure(definition));
}

Type *Checker::instance(Type *definition)
{
    if (is_open(definition))
        open_instances.push_back(definition);
    return definition;
}

/* f with its impl's or trait's arguments and the ones its path gives, or
   unknowns */
Type *Checker::instance_of(Function *f, List<Type *> outer,
                           const PathSegment &s)
{
    program.refuse_bindings(s);
    OwnedArray<Type *> arguments;
    for (Type *argument : outer)
        arguments.push_back(argument);
    uint32_t wanted = 0;
    for (const Generic &g : f->generics)
        if (!g.is_implicit)
            wanted++;
    /* (f::<'a>(..) leaves its types out) */
    if (!s.arguments.empty() && s.arguments.count != wanted)
        unit.error(s.at, "E0107",
                   "`%.*s` takes %u generic arguments but %u were supplied",
                   unit.length_of(s.name), unit.text_of(s.name), wanted,
                   s.arguments.count);
    for (uint32_t i = 0; i < f->generics.count; i++) {
        if (i < s.arguments.count)
            arguments.push_back(program.convert_argument(
                *s.arguments[i], f->generics[i], environment,
                program.constant_kind(
                    f->generics[i], f->generics,
                    {.items = arguments.data() + outer.count, .count = i})));
        else
            arguments.push_back(types.unknown());
    }
    return instance(types.definition(f, unit.pool.list(arguments)));
}

/* e is the associated constant that definition is the function of */
Type *Checker::use_constant(Expression *e, Type *definition)
{
    const Function &f = *definition->function;
    require_visible(e->path->last().at, "E0624", "associated constant", f.name,
                    f.visibility);
    e->constant = f.constant;
    e->callee = instance(definition);
    return program.signature_of(definition).result;
}

/* e is v of the struct or enum `of`: its value, or the function of its
   fields that is called */
Type *Checker::use_variant(Expression *e, Variant *v, Type *of)
{
    e->variant = v;
    if (!e->path->is_made)
        unit.require_stable(*environment.module, e->path->at, v->at,
                            *v->adt->module);
    if (v->shape == Variant::Shape::Named && !v->adt->is_enum)
        unit.error(e->path->last().at, "E0423",
                   "expected value, found struct `%.*s`",
                   unit.length_of(v->name), unit.text_of(v->name));
    else if (v->shape == Variant::Shape::Named)
        unit.error(e->at, "E0533",
                   "expected value, found struct variant `%.*s`",
                   unit.length_of(v->name), unit.text_of(v->name));
    else if (is_open_to(*environment.module, *v->adt, v->is_open))
        unit.error(e->path->last().at, "E0603", "`%.*s` is private",
                   unit.length_of(v->name), unit.text_of(v->name));
    if (v->shape == Variant::Shape::Named) {
        e->variant = nullptr;
        return types.unknown();
    }
    return of;
}

/* e names a constructor and is not called: it becomes the closure |a, b| e(a,
   b), which has what a function has but its name */
void Checker::make_constructor(Expression *e)
{
    auto *called = unit.pool.make<Expression>();
    called->kind = Expression::Kind::Path;
    called->at = e->at;
    called->path = e->path;
    auto *call = unit.pool.make<Expression>();
    call->kind = Expression::Kind::Call;
    call->at = e->at;
    call->left = called;
    OwnedArray<Parameter> parameters;
    OwnedArray<Expression *> given;
    for (uint32_t i = 0; i < e->variant->fields.count; i++) {
        std::array<char, 24> name{};
        const int length = snprintf(name.data(), name.size(), "field#%u", i);
        const List<char> kept =
            unit.pool.list(name.data(), static_cast<uint32_t>(length));
        const Name of = unit.intern(kept.items, kept.count);
        auto *p = unit.pool.make<Pattern>();
        p->kind = Pattern::Kind::Binding;
        p->at = p->name_at = e->at;
        p->name = of;
        parameters.push_back({.pattern = p});
        auto *path = unit.pool.make<Path>();
        path->at = e->at;
        path->scope = e->path->scope;
        PathSegment s{.name = of, .at = e->at};
        path->segments = unit.pool.list(&s, 1);
        auto *argument = unit.pool.make<Expression>();
        argument->kind = Expression::Kind::Path;
        argument->at = e->at;
        argument->path = path;
        given.push_back(argument);
    }
    call->items = unit.pool.list(given);
    e->kind = Expression::Kind::Closure;
    e->is_constant = e->is_constructor = true;
    e->variant = nullptr;
    e->add_more(unit.pool).parameters = unit.pool.list(parameters);
    e->left = call;
}

static SelfMode mode_of(const Program &program, const Function &f)
{
    if (program.is_wrapped(f))
        return SelfMode::Wrapped;
    const TypeSyntax &t = *f.parameters[0].type;
    if (t.kind != TypeSyntax::Kind::Reference)
        return SelfMode::Value;
    if (t.is_mutable)
        return SelfMode::MutableReference;
    return SelfMode::Reference;
}

const char *self_text(const Program &program, const Function &f)
{
    switch (mode_of(program, f)) {
    case SelfMode::Reference:
        return "&self";
    case SelfMode::MutableReference:
        return "&mut self";
    default:
        return "self";
    }
}

void Checker::require_visible(Location at, const char *code, const char *what,
                              Name name, Visibility visibility)
{
    if (sees(environment.module, visibility))
        return;
    const char *text = unit.text_of(name);
    if (name)
        unit.error(at, code, "%s `%.*s` is private", what, unit.length_of(name),
                   text);
    else
        unit.error(at, code, "this %s is private", what);
}

/* `at` names v's field */
void Checker::require_field(Location at, const char *code, const Variant &v,
                            const FieldSyntax &field)
{
    require_visible(at, code, "field", field.name, field.visibility);
    if (sees(environment.module, field.visibility))
        unit.require_stable(*environment.module, at, field.at, *v.adt->module);
}

/* f, which a method call or a path A::f may mean, is not stable: only where
   nothing that is has the name is it meant */
bool Checker::is_passed_over(const Function &f)
{
    if (takes_unstable ||
        !unit.is_withheld(*environment.module, f.at, *f.module))
        return false;
    passed_over = true;
    return true;
}

/* the function s names of a T by its bounds, which come before the traits that
   all types have (reference.expressions.method.candidate-search) */
Type *Checker::find_bounded(Type *parameter, const PathSegment &s,
                            SelfMode mode)
{
    Function *chosen = nullptr;
    TraitRef from;
    OwnedArray<const Trait *> found;
    const List<ImplEntry> all = program.methods_named(s.name).of_traits.all();
    for (uint32_t n = all.count; n-- > 0;) {
        Function *const f = all[n].function;
        if (mode != SelfMode::Any &&
            (!f->has_self || mode_of(program, *f) != mode))
            continue;
        if (is_passed_over(*f))
            continue;
        TraitRef bound = program.open_ref(*f->trait, parameter);
        const Bound *by = nullptr;
        if (program.match_bounds(bound, true, by) == Match::None)
            continue;
        /* (an `impl A` has A's items where A is in scope) */
        if (parameter->is(Type::Kind::Opaque) &&
            !program.is_in_scope(*f->trait, environment)) {
            out_of_scope = f->trait;
            continue;
        }
        found.push_back(f->trait);
        if (chosen && program.nearest_of(found, environment) != f->trait)
            continue;
        chosen = f;
        from = bound;
    }
    if (chosen && program.nearest_of(found, environment) != chosen->trait)
        unit.error(s.at, "E0034", "multiple applicable items in scope");
    if (chosen && parameter->is(Type::Kind::Opaque))
        use_trait(*chosen->trait);
    if (chosen)
        return instance_of(chosen, from.arguments, s);
    return nullptr;
}

/* ... of type `of`: by a T's bounds, else of its own impls; as a method, one
   that takes self by `mode` */
Type *Checker::find_own(Type *of, const PathSegment &s, SelfMode mode)
{
    of = TypeTable::known(of);
    if (passes_own && of->is(Type::Kind::Unknown))
        return nullptr;
    Type *of_bound = nullptr;
    if (of->is_bounded())
        of_bound = find_bounded(of, s, mode);
    /* (what a `dyn A` has of A is its own, and so is what an impl gives it) */
    if (of_bound && !of->is(Type::Kind::Object))
        return of_bound;
    Function *chosen = nullptr;
    List<Type *> chosen_arguments;
    const uint64_t head = Program::head_of(*of);
    const List<ImplEntry> all = program.methods_named(s.name).of_impls.all();
    for (uint32_t n = all.count; n-- > 0;) {
        if (!Program::may_be_for_head(all.items[n], head))
            continue;
        Function *const f = all.items[n].function;
        if (mode != SelfMode::Any &&
            (!f->has_self || mode_of(program, *f) != mode))
            continue;
        List<Type *> arguments;
        if (program.match_self(*f->impl, of, arguments)) {
            if (!sees(environment.module, f->visibility)) {
                private_method = f;
                continue;
            }
            if (is_passed_over(*f))
                continue;
            chosen = f;
            chosen_arguments = arguments;
            if (!may_have_twin(*f->impl))
                break;
        }
    }
    if (chosen && of_bound)
        unit.error(s.at, "E0034", "multiple applicable items in scope");
    if (of_bound || !chosen)
        return of_bound;
    return instance_of(chosen, chosen_arguments, s);
}

/* x.into_iter() goes over an array's elements by reference until edition 2021,
   and over a Box<[A]>'s until 2024 (edition-guide.rust-2021.IntoIterator,
   edition-guide.rust-2024.boxed-slice-into-iter) */
bool Checker::was_borrowed(const Type *of) const
{
    const uint32_t edition = environment.module->root()->edition;
    if (of->is(Type::Kind::Array))
        return edition < 2021;
    return edition < 2024 && program.is_box(*of) &&
           TypeTable::known(of->arguments[0])->is(Type::Kind::Slice);
}

/* ... of a trait it implements */
Type *Checker::find_of_trait(Type *of, const PathSegment &s, SelfMode mode)
{
    of = TypeTable::known(of);
    /* of several traits' (Display::fmt, Debug::fmt) the one in scope */
    Function *chosen = nullptr;
    TraitRef from;
    OwnedArray<const Trait *> found;
    /* (`T: Display` is a bound of T, and says nothing of another type: its
       items come after those of a trait that is there by its name) */
    bool is_by_bound = false;
    const List<ImplEntry> all = program.methods_named(s.name).of_traits.all();
    for (uint32_t n = all.count; n-- > 0;) {
        Function *const f = all[n].function;
        if (mode != SelfMode::Any &&
            (!f->has_self || mode_of(program, *f) != mode))
            continue;
        /* (f.call(args) is not stable Rust) */
        if (f->trait->marker == Marker::Callable &&
            !environment.module->root()->has_fn_traits)
            continue;
        if (mode == SelfMode::Value &&
            f->trait == program.into_iterator_trait && was_borrowed(of))
            continue;
        TraitRef wanted = program.open_ref(*f->trait, of);
        const size_t mark = types.mark();
        if (program.satisfies(wanted, true) == Match::None)
            continue;
        /* (a trait that is not meant says nothing of an integer in `of`) */
        if (is_passed_over(*f)) {
            types.undo(mark);
            continue;
        }
        if (!program.is_in_scope(*f->trait, environment)) {
            types.undo(mark);
            out_of_scope = f->trait;
            continue;
        }
        const bool is_named = program.is_named_in_scope(*f->trait, environment);
        if (chosen && !is_named && !is_by_bound)
            continue;
        if (chosen && is_named && is_by_bound) {
            found.clear();
            chosen = nullptr;
        }
        is_by_bound = !is_named;
        found.push_back(f->trait);
        if (chosen && program.nearest_of(found, environment) != f->trait)
            continue;
        chosen = f;
        from = wanted;
    }
    if (chosen && program.nearest_of(found, environment) != chosen->trait)
        unit.error(s.at, "E0034", "multiple applicable items in scope");
    if (!chosen)
        return nullptr;
    use_trait(*chosen->trait);
    return instance_of(chosen, from.arguments, s);
}

/* t, some item of which is found by its name alone */
void Checker::use_trait(const Trait &t)
{
    const Module *names = environment.block;
    if (!names)
        names = environment.module;
    if (names && !names->in_core)
        unit.use_trait(names, t);
}

Type *Checker::find_associated(Type *of, const PathSegment &s, SelfMode mode)
{
    if (Type *found = find_own(of, s, mode))
        return found;
    return find_of_trait(of, s, mode);
}

/* e, the last segment of its path, of a trait: Trait::f, <T as Trait>::N */
Type *Checker::check_trait_item(Expression *e, const TraitRef &from)
{
    const PathSegment &last = e->path->last();
    for (Function *f : from.trait->functions)
        if (f->name == last.name) {
            if (!e->path->is_made)
                unit.require_stable(*environment.module, e->path->at, f->at,
                                    *from.trait->module);
            return instance_of(f, from.arguments, last);
        }
    for (const Constant *c : from.trait->constants)
        if (c->name == last.name) {
            if (!e->path->is_made)
                unit.require_stable(*environment.module, e->path->at, c->at,
                                    *from.trait->module);
            return use_constant(
                e, program.constant_definition(c->function, from.arguments,
                                               last, environment));
        }
    unit.error(last.at, "E0576", "cannot find `%.*s` in trait `%.*s`",
               unit.length_of(last.name), unit.text_of(last.name),
               unit.length_of(from.trait->name),
               unit.text_of(from.trait->name));
    return types.unknown();
}

/* A::b: a variant, a number such as u8::MAX, or a function */
Type *Checker::check_associated(Expression *e, Type *expected)
{
    const Path &path = *e->path;
    const PathSegment &last = path.last();
    if (path.as_trait && path.segments.count == 1) {
        Type *self = written_type(*path.of);
        TraitRef from =
            program.convert_trait(*path.as_trait, self, environment, false);
        if (!from)
            return types.unknown();
        return check_trait_item(e, from);
    }
    const uint32_t failures = unit.failures();
    Type *of = program.type_of_path(path, path.segments.count - 1, environment);
    if (of && unit.failures() != failures &&
        TypeTable::known(of)->is(Type::Kind::Unknown))
        return types.unknown();
    if (!of) {
        uint32_t prefix = path.segments.count - 1;
        const Trait *trait = nullptr;
        Resolved r;
        if (!path.of && prefix)
            r = unit.resolve(path, prefix, Namespace::Type, false);
        if (r.found && r.next == prefix)
            trait = r.found->trait;
        if (r.next >= prefix)
            r.next = prefix - 1;
        const PathSegment &first = path.segments[r.next];
        if (!trait && unit.refuse_outer_generic(path))
            return types.unknown();
        if (!trait) {
            unit.error(first.at, "E0433",
                       "failed to resolve: use of undeclared type or module "
                       "`%.*s`",
                       unit.length_of(first.name), unit.text_of(first.name));
            return types.unknown();
        }
        /* (Trait<A>::f) */
        Type *self = types.unknown();
        TraitRef from = program.open_ref(*trait, self);
        const PathSegment &named = path.segments[prefix - 1];
        if (named.has_arguments) {
            Path of_trait = path;
            of_trait.segments.count = prefix;
            from = program.convert_trait(of_trait, self, environment, true);
        }
        /* (Any::is::<T>(self) of core, which is of an edition where a trait's
           name is also the type dyn Any) */
        bool is_own = environment.module->in_core && trait->generics.empty();
        for (const Function *f : trait->functions)
            is_own = is_own && f->name != last.name;
        for (const Constant *c : trait->constants)
            is_own = is_own && c->name != last.name;
        if (is_own)
            if (Type *found =
                    find_own(types.object(trait, {}), last, SelfMode::Any))
                return found;
        return check_trait_item(e, from);
    }
    Type *written = of;
    of = TypeTable::known(of);
    if (of->is(Type::Kind::Adt) && of->adt->is_enum)
        for (Variant &v : of->adt->variants)
            if (v.name == last.name) {
                given_arguments(of, last);
                size_t mark = types.mark();
                if (expected && !types.unify(of, expected))
                    types.undo(mark);
                return use_variant(e, &v, of);
            }
    AssociatedConstant constant;
    if (program.associated_constant(written, last, environment, constant)) {
        if (constant.definition)
            return use_constant(e, constant.definition);
        e->is_known = true;
        e->value = constant.bits;
        e->floating = constant.floating;
        e->single = static_cast<float>(constant.floating);
        return constant.type;
    }
    private_method = nullptr;
    if (of->is(Type::Kind::Unknown)) {
        /* (<_>::default(): a trait's, by its name) */
        if (Type *found = find_of_trait(of, last, SelfMode::Any))
            return found;
    } else {
        passed_over = false;
        Type *found = find_associated(written, last, SelfMode::Any);
        if (!found && passed_over) {
            takes_unstable = true;
            found = find_associated(written, last, SelfMode::Any);
            takes_unstable = false;
        }
        if (found) {
            const Function &f = *found->function;
            if (!path.is_made)
                unit.require_stable(*environment.module, path.at, f.at,
                                    *f.module);
            return found;
        }
    }
    if (private_method) {
        require_visible(last.at, "E0624", "function", last.name,
                        private_method->visibility);
        return types.unknown();
    }
    Spelled spelled(types, of);
    unit.error(last.at, "E0599",
               "no variant, function or constant named `%.*s` found for type "
               "`%s`",
               unit.length_of(last.name), unit.text_of(last.name),
               spelled.c_str());
    return types.unknown();
}

Type *Checker::check_path(Expression *e, Type *expected)
{
    const Path &path = *e->path;
    uint32_t segments = path.segments.count;
    const PathSegment &s = path.last();
    Local *local = nullptr;
    if (segments == 1 && !path.of && !path.is_global)
        local = find_local(s.name, s.at.expansion);
    for (size_t i = 0; local && i < outside_constant; i++)
        if (scope[i] == local)
            unit.error(e->at, "E0435",
                       "attempt to use a non-constant value in a constant");
    if (local) {
        e->local = local;
        program.refuse_arguments(s);
        return local->type;
    }
    if (Type *known = program.constant_parameter(path, environment)) {
        known = types.erase(known);
        if (!known->is(Type::Kind::Constant)) {
            /* (a type's constant where it is generic: refused there) */
            program.uses_parameter = true;
            return program.constant_type(path.segments[0].name, environment);
        }
        if (known->arguments.empty() && known->element->is(Type::Kind::Adt) &&
            known->element->adt->is_enum) {
            e->variant = &known->element->adt
                              ->variants[static_cast<uint32_t>(known->length)];
            return known->element;
        }
        e->is_known = is_number(*known->element);
        if (e->is_known)
            e->value =
                integer_wrapped(TypeTable::bits_of(*known), *known->element);
        else
            e->known = known;
        return known->element;
    }
    Resolved r;
    if (!path.of)
        r = unit.resolve(path, segments, Namespace::Value, true);
    bool is_item = r.found && r.next == segments;
    if (!is_item && (segments > 1 || path.of) &&
        !(r.in && r.next + 1 == segments))
        return check_associated(e, expected);
    /* (`use A::f`, of a trait) */
    const Trait *of_trait = nullptr;
    if (is_item && r.found->function)
        of_trait = r.found->function->trait;
    if (is_item && r.found->constant && r.found->constant->function)
        of_trait = r.found->constant->function->trait;
    if (of_trait) {
        const TraitRef from = program.open_ref(*of_trait, types.unknown());
        if (r.found->function)
            return instance_of(r.found->function, from.arguments, s);
        return use_constant(
            e, program.constant_definition(r.found->constant->function,
                                           from.arguments, s, environment));
    }
    if (is_item && r.found->function)
        return instance_of(r.found->function, {}, s);
    if (is_item && r.found->constant) {
        Constant *c = r.found->constant;
        if (c->function)
            return use_constant(e, program.constant_definition(c->function, {},
                                                               s, environment));
        e->constant = c;
        const bool is_foreign =
            c->is_external && !c->implementable && !c->is_safe;
        if (c->is_static && (c->is_mutable || is_foreign || c->is_unsafe) &&
            e != raw_operand)
            require_unsafe(e->at, "use of mutable or extern static");
        return program.constant_type(*c);
    }
    Type *of = nullptr;
    Variant *v = variant_of_path(path, Namespace::Value, of);
    if (v) {
        size_t mark = types.mark();
        if (expected && !types.unify(of, expected))
            types.undo(mark);
        return use_variant(e, v, of);
    }
    if (segments == 1 && !path.of && unit.is_named(s.name, "_")) {
        unit.error(s.at, nullptr,
                   "in expressions, `_` can only be used on the left-hand side "
                   "of an assignment");
        return types.unknown();
    }
    if (!path.of)
        return refuse_value(e);
    unit.error(s.at, "E0425", "cannot find value `%.*s` in this scope",
               unit.length_of(s.name), unit.text_of(s.name));
    return types.unknown();
}

/* a path that names no value: what it does name, or nothing */
Type *Checker::refuse_value(Expression *e)
{
    const Path &path = *e->path;
    const PathSegment &s = path.last();
    const Function *from = nullptr;
    if (checked)
        from = checked->function;
    const bool is_alone = path.segments.count == 1 && !path.is_global;
    if (is_alone && unit.names_outer_local(path, from)) {
        if (from)
            unit.error(s.at, "E0434",
                       "can't capture dynamic environment in a fn item");
        else
            unit.error(s.at, "E0435",
                       "attempt to use a non-constant value in a constant");
        return types.unknown();
    }
    if (is_alone && unit.is_named(s.name, "Self") &&
        unit.outer_generic(path) == OuterName::Self) {
        /* (it is accepted, and a lint, where the type has no generics) */
        Impl *around = unit.impl_around(path);
        if (around && around->generics.empty()) {
            Type *of = program.self_of(*around, {});
            if (of->is(Type::Kind::Adt) && !of->adt->is_enum)
                return use_variant(e, &of->adt->variants[0], of);
        }
        unit.error(s.at, "E0401",
                   "can't reference `Self` constructor from outer item");
        return types.unknown();
    }
    if (is_alone && unit.refuse_outer_generic(path))
        return types.unknown();
    const char *what = unit.type_kind(path);
    for (const Module *library : {unit.core, unit.standard})
        if (!what && is_alone && library &&
            exported_macro(unit, library, s.name))
            what = "macro";
    if (what) {
        unit.error(s.at, "E0423", "expected value, found %s `%.*s`", what,
                   unit.length_of(s.name), unit.text_of(s.name));
        return types.unknown();
    }
    const char *code = "E0425";
    if (unit.is_named(s.name, "self"))
        code = "E0424";
    unit.error(s.at, code, "cannot find value `%.*s` in this scope",
               unit.length_of(s.name), unit.text_of(s.name));
    return types.unknown();
}

/* ---- calls ---- */

/* what the parameters are if the call's result is to be an `expected`, which it
   need not be: Box::new(x) for a Box<dyn A> */
List<Type *> Checker::expected_parameters(const SignatureTypes &signature,
                                          Type *expected)
{
    /* (nothing returns a `str`: what `&f(..)` is made of another way) */
    if (!expected || TypeTable::known(expected)->is_open() ||
        TypeTable::known(expected)->is_unsized())
        return {};
    OwnedArray<Type *> found;
    const size_t mark = types.mark();
    if (types.unify(signature.result, expected))
        for (Type *t : signature.parameters)
            found.push_back(types.resolve(t, false));
    types.undo(mark);
    return unit.pool.list(found);
}

void Checker::check_argument(Expression *e, Type *parameter, Type *hint)
{
    if (!hint || TypeTable::known(hint)->is_open()) {
        demand(e, parameter);
    } else if (program.unsized_tail(TypeTable::known(hint))) {
        check(e, hint);
        if (!coerce(e, parameter))
            mismatch(e->at, parameter, e->type);
    } else {
        /* (the arguments before it may have said more than the hint has) */
        const size_t mark = types.mark();
        const bool is_one = types.unify(parameter, hint);
        if (!is_one)
            types.undo(mark);
        demand(e, hint);
        if (!is_one && !types.unify(parameter, hint))
            mismatch(e->at, parameter, hint);
    }
}

/* |x| .. or { |x| .. } */
static bool gives_closure(const Expression *e)
{
    while (e->kind == Expression::Kind::Block && e->block->tail)
        e = e->block->tail;
    return e->kind == Expression::Kind::Closure;
}

/* e's arguments for a function's parameters from the first-th on */
void Checker::check_arguments(Expression *e, List<Type *> parameters,
                              uint32_t first, bool is_variadic,
                              List<Type *> hints)
{
    uint32_t wanted = parameters.count - first;
    const char *code = "E0061";
    if (e->kind == Expression::Kind::Call && !e->variant && !e->callee)
        code = "E0057";
    if (e->items.count < wanted && is_variadic)
        unit.error(e->at, "E0060",
                   "this function takes at least %u arguments but %u were "
                   "supplied",
                   wanted, e->items.count);
    else if (e->items.count < wanted ||
             (e->items.count > wanted && !is_variadic))
        unit.error(e->at, code,
                   "this function takes %u arguments but %u were supplied",
                   wanted, e->items.count);
    Location at = e->at;
    if (e->kind == Expression::Kind::Call)
        at = e->left->at;
    const Location outer_called = std::exchange(called_at, at);
    /* (what a closure takes may be known by the other arguments) */
    OwnedArray<uint32_t> later;
    for (uint32_t i = 0; i < e->items.count; i++) {
        if (gives_closure(e->items[i]))
            later.push_back(i);
        else if (i < wanted && !hints.empty())
            check_argument(e->items[i], parameters[first + i],
                           hints[first + i]);
        else if (i < wanted)
            demand(e->items[i], parameters[first + i]);
        else
            check(e->items[i], nullptr);
    }
    if (!later.empty())
        settle();
    for (uint32_t i : later) {
        if (i < wanted && !hints.empty())
            check_argument(e->items[i], parameters[first + i],
                           hints[first + i]);
        else if (i < wanted)
            demand(e->items[i], parameters[first + i]);
        else
            check(e->items[i], nullptr);
    }
    called_at = outer_called;
}

/* Some(x): a tuple variant or struct from its fields */
Type *Checker::check_variant_call(Expression *e, Type *expected)
{
    const Variant &v = *e->left->variant;
    Type *of = e->left->type;
    /* (a struct that ends in a type without a size is made as another one) */
    if (expected && !program.unsized_tail(TypeTable::known(expected))) {
        size_t mark = types.mark();
        if (!types.unify(of, expected))
            types.undo(mark);
    }
    e->variant = e->left->variant;
    if (v.shape == Variant::Shape::Unit) {
        unit.error(e->at, "E0618", "expected function, found unit variant");
        return of;
    }
    OwnedArray<Type *> fields;
    for (uint32_t i = 0; i < v.fields.count; i++)
        fields.push_back(program.field_type(of, v, i));
    bounds_decide(of);
    open_values.push_back(of);
    check_arguments(e, unit.pool.list(fields), 0, false);
    open_values.pop_back();
    return of;
}

/* f(a), where f, a t behind `count` references, is bounded by an AsyncFn */
Type *Checker::call_async(Expression *e, uint32_t count, Type *t)
{
    if (!t->is_bounded())
        return nullptr;
    for (size_t use = 0; use < program.async_calls.size(); use++) {
        const Trait *trait = program.async_calls[use];
        if (!trait)
            return nullptr;
        TraitRef callable = program.open_ref(*trait, t);
        const Bound *by = nullptr;
        if (program.match_bounds(callable, true, by) != Match::One)
            continue;
        e->add_more(unit.pool).async_call = trait;
        e->calls_by = static_cast<Use>(use);
        e->peeled = count;
        check_arguments(e, TypeTable::known(callable.arguments[1])->arguments,
                        0, false);
        const char *made = "CallRefFuture";
        if (e->calls_by == Use::Move)
            made = "CallOnceFuture";
        return program.associated_type(callable, {.name = unit.intern(made)});
    }
    return nullptr;
}

/* f(a), where f, a t behind `count` references, is of a type with an impl of
   the Fn traits, or dereferences to one: Box<dyn Fn()>, Rc<dyn Fn()> */
Type *Checker::call_through(Expression *e, uint32_t count, Type *t)
{
    uint32_t peeled = count;
    const Type *before = t;
    while (t->is(Type::Kind::Adt)) {
        TraitRef callable = program.open_ref(*program.call_trait, t);
        OwnedArray<Type *> taken;
        for (uint32_t i = 0; i < e->items.count; i++)
            taken.push_back(types.unknown());
        /* (of several impls, one that takes as many) */
        const size_t mark = types.mark();
        Type *tuple = types.tuple(unit.pool.list(taken));
        Match match = Match::None;
        if (types.unify(callable.arguments[1], tuple))
            match = program.satisfies(callable, true);
        if (match == Match::None) {
            types.undo(mark);
            match = program.satisfies(callable, true);
        }
        if (match != Match::None) {
            settle();
            check_arguments(e,
                            TypeTable::known(callable.arguments[1])->arguments,
                            0, false);
            if (peeled) {
                adjust(e->left, Adjustment::Read, t);
                e->left->adjusted_count = peeled;
            }
            return program.associated_type(callable,
                                           {.name = unit.intern("Output")});
        }
        if (!dereference(e->left, peeled, t))
            return nullptr;
        t = peel(t, peeled);
    }
    if (t != before && t->is(Type::Kind::Function)) {
        if (t->convention.is_unsafe)
            require_unsafe(e->at, "call to unsafe function");
        if (peeled) {
            adjust(e->left, Adjustment::Read, t);
            e->left->adjusted_count = peeled;
        }
        check_arguments(e, t->arguments, 0, t->convention.is_variadic);
        return t->element;
    }
    if (t != before && t->is(Type::Kind::Closure) && !t->is_coroutine()) {
        const ClosureType c = *t->closure;
        check_arguments(e, c.parameters, 0, false);
        return c.result;
    }
    TraitRef callable = program.open_ref(*program.call_trait, t);
    const Bound *by = nullptr;
    if (!t->is_bounded() ||
        program.match_bounds(callable, true, by) != Match::One)
        return nullptr;
    check_arguments(e, TypeTable::known(callable.arguments[1])->arguments, 0,
                    false);
    return program.associated_type(callable, {.name = unit.intern("Output")});
}

/* reference.attributes.codegen.target_feature.safety-restrictions: a call from
   a function that has not all of the callee's (what the whole program is
   compiled for does not count) */
void Checker::require_features(Location at, const Function &callee)
{
    if (!callee.is_unsafe && (callee.features & ~features))
        require_unsafe(at, "call to function with `#[target_feature]`");
}

/* _mm_srli_epi16(a, 4) is _mm_srli_epi16::<4>(a) */
void Checker::take_constant(Expression &call)
{
    Path &path = *call.left->path;
    if (path.of || path.last().has_arguments ||
        !unit.entry(path.last().name).may_take_constant)
        return;
    const uint32_t segments = path.segments.count;
    const Resolved r = unit.resolve(path, segments, Namespace::Value, false);
    if (!r.found || r.next != segments || !r.found->function)
        return;
    const Function &f = *r.found->function;
    const auto constants =
        static_cast<uint32_t>(std::popcount(f.constant_arguments));
    if (!constants || call.items.count != f.parameters.count + constants)
        return;
    OwnedArray<TypeSyntax *> given;
    OwnedArray<Expression *> rest;
    for (uint32_t i = 0; i < call.items.count; i++) {
        if (i >= 32 || !(f.constant_arguments >> i & 1)) {
            rest.push_back(call.items[i]);
            continue;
        }
        auto *constant = unit.pool.make<TypeSyntax>();
        constant->kind = TypeSyntax::Kind::Constant;
        constant->at = call.items[i]->at;
        constant->length = call.items[i];
        given.push_back(constant);
    }
    call.items = unit.pool.list(rest);
    path.segments[segments - 1].arguments = unit.pool.list(given);
    path.segments[segments - 1].has_arguments = true;
}

/* a struct without fields that has an impl of FnOnce: S(a) */
bool Checker::is_called_unit(const Expression &callee)
{
    Type *t = TypeTable::known(callee.type);
    if (callee.variant->shape != Variant::Shape::Unit ||
        !t->is(Type::Kind::Adt) || !program.call_trait)
        return false;
    /* (or one that dereferences to a function) */
    Type *through = nullptr;
    if (dereferenced(t, false, through))
        return true;
    return program.satisfies(program.open_ref(*program.call_trait, t), false) !=
           Match::None;
}

/* an argument is the name of a function that never returns */
static bool is_given_endless(const Expression &call)
{
    for (const Expression *item : call.items) {
        const Type *t = TypeTable::known(item->type);
        const TypeSyntax *result = nullptr;
        if (t->is(Type::Kind::Definition))
            result = t->function->result;
        if (result && result->kind == TypeSyntax::Kind::Never)
            return true;
    }
    return false;
}

Type *Checker::check_call(Expression *e, Type *expected)
{
    without_implicit(e->left);
    Expression *callee = e->left;
    if (e->more().async_call)
        e->add_more(unit.pool).async_call = nullptr;
    if (callee->kind == Expression::Kind::Path) {
        take_constant(*e);
        expressions.push_back(callee);
        callee->adjustment = Adjustment::None;
        callee->adjusted = nullptr;
        callee->callee = nullptr;
        callee->local = nullptr;
        callee->constant = nullptr;
        callee->variant = nullptr;
        callee->is_known = false;
        callee->type = check_path(callee, nullptr);
        if (callee->variant && !is_called_unit(*callee))
            return check_variant_call(e, expected);
    } else {
        check(callee, nullptr);
    }
    /* (a reference to a function is one: impl Fn for &F) */
    uint32_t count = 0;
    Type *t = peel(callee->type, count);
    if (count &&
        (t->is(Type::Kind::Definition) || t->is(Type::Kind::Function))) {
        adjust(callee, Adjustment::Read, t);
        callee->adjusted_count = count;
    }
    if (t->is(Type::Kind::Definition)) {
        e->callee = t;
        if (t->function->is_unsafe &&
            (!t->function->was_safe ||
             environment.module->root()->edition >= 2024) &&
            !e->more().assembly)
            require_unsafe(e->at, "call to unsafe function");
        if (e->more().assembly &&
            e->more().assembly->kind == Assembly::Kind::Inline)
            require_unsafe(e->at, "use of inline assembly");
        require_features(e->at, *t->function);
        SignatureTypes signature = program.signature_of(t);
        check_arguments(e, signature.parameters, 0, t->function->is_variadic,
                        expected_parameters(signature, expected));
        if (e->more().assembly)
            check_assembly_constants(*e);
        /* (f(exit): that it gives nothing is known before what is wanted) */
        if (TypeTable::known(signature.result)->is(Type::Kind::Unknown) &&
            is_given_endless(*e))
            settle();
        return signature.result;
    }
    if (t->is(Type::Kind::Function)) {
        if (t->convention.is_unsafe)
            require_unsafe(e->at, "call to unsafe function");
        check_arguments(e, t->arguments, 0, t->convention.is_variadic);
        return t->element;
    }
    if (t->is(Type::Kind::Closure) && !t->is_coroutine()) {
        const ClosureType c = *t->closure;
        check_arguments(e, c.parameters, 0, false);
        return c.result;
    }
    /* F: Fn(A) -> B */
    TraitRef callable = program.open_ref(*program.call_trait, t);
    const Bound *by = nullptr;
    if (t->is_bounded() &&
        program.match_bounds(callable, true, by) == Match::One) {
        if (count) {
            adjust(callee, Adjustment::Read, t);
            callee->adjusted_count = count;
        }
        check_arguments(e, TypeTable::known(callable.arguments[1])->arguments,
                        0, false);
        return program.associated_type(callable,
                                       {.name = unit.intern("Output")});
    }
    if (Type *made = call_async(e, count, t))
        return made;
    if (Type *made = call_through(e, count, t))
        return made;
    for (Expression *item : e->items)
        check(item, nullptr);
    if (!t->is_open()) {
        Spelled spelled(types, t);
        unit.error(e->at, "E0618", "expected function, found `%s`",
                   spelled.c_str());
    }
    return types.unknown();
}

/* a pointer as a `const` operand is not stable */
void Checker::check_assembly_constants(const Expression &e)
{
    for (const AssemblyOperand &o : e.more().assembly->operands) {
        if (o.kind != AssemblyOperand::Kind::Constant)
            continue;
        const Expression &value = *e.items[0]->items[o.input];
        if (value.type && program.is_thin_pointer(*settled(value.type)))
            unit.require_feature(
                *environment.module, value.at, "asm_const_ptr",
                "using pointers in asm `const` operand is experimental");
    }
}

/* the method e calls on a receiver, looked for at each type the receiver
   dereferences to: as it is, borrowed, borrowed as mutable
   (reference.expressions.method.candidate-receivers) */
/* ... that takes a t as `self: Box<Self>` or the like: Self is a t, or what one
   dereferences to */
Type *Checker::find_wrapped(Type *t, const PathSegment &s, bool of_trait)
{
    if (!program.methods_named(s.name).has_wrapped)
        return nullptr;
    const Module &root = *environment.module->root();
    const bool by_traits = unit.has_feature(root, "arbitrary_self_types");
    const bool by_pointers =
        unit.has_feature(root, "arbitrary_self_types_pointers");
    Type *self = t;
    for (uint32_t i = 0; self && i < most_dereferences; i++) {
        const size_t mark = types.mark();
        Type *found = nullptr;
        if (of_trait)
            found = find_of_trait(self, s, SelfMode::Wrapped);
        else
            found = find_own(self, s, SelfMode::Wrapped);
        if (found && types.unify(program.signature_of(found).parameters[0], t))
            return found;
        types.undo(mark);
        Type *callee = nullptr;
        if (self->is(Type::Kind::Reference) ||
            (self->is(Type::Kind::Pointer) && by_pointers)) {
            self = TypeTable::known(self->element);
            continue;
        }
        Type *const before = self;
        self = dereferenced(before, false, callee);
        if (!self && by_traits)
            self = receives(before, Receivers::Traits, environment);
    }
    return nullptr;
}

Type *Checker::find_method(Expression *e, Type *receiver)
{
    const PathSegment &s = *e->method;
    Type *t = receiver;
    for (;;) {
        t = TypeTable::known(t);
        const bool is_reference = t->is(Type::Kind::Reference);
        SelfMode referred = SelfMode::Reference;
        if (t->is_mutable)
            referred = SelfMode::MutableReference;
        /* (a &T is as it is what a `self: &T` takes; a type's own functions
           come before a trait's) */
        for (bool of_trait : {false, true}) {
            e->borrows = e->borrows_mutable = false;
            Type *found = nullptr;
            if (of_trait)
                found = find_of_trait(t, s, SelfMode::Value);
            else
                found = find_own(t, s, SelfMode::Value);
            if (!found)
                found = find_wrapped(t, s, of_trait);
            /* (a `&mut` is lent, not moved, for a self that is one) */
            if (found && is_reference && t->is_mutable) {
                e->borrows = e->borrows_mutable = true;
                e->peeled++;
            }
            if (found)
                return found;
            if (!is_reference)
                continue;
            if (of_trait)
                found = find_of_trait(t->element, s, referred);
            else
                found = find_own(t->element, s, referred);
            if (found) {
                e->borrows = true;
                e->borrows_mutable = t->is_mutable;
                e->peeled++;
                return found;
            }
        }
        e->borrows = true;
        e->borrows_mutable = false;
        if (Type *found = find_associated(t, s, SelfMode::Reference))
            return found;
        for (bool of_trait : {false, true})
            if (Type *found =
                    find_wrapped(types.reference(t, false), s, of_trait))
                return found;
        if (Type *found =
                find_of_trait(types.reference(t, false), s, SelfMode::Value))
            return found;
        e->borrows_mutable = true;
        if (Type *found = find_associated(t, s, SelfMode::MutableReference))
            return found;
        for (bool of_trait : {false, true})
            if (Type *found =
                    find_wrapped(types.reference(t, true), s, of_trait))
                return found;
        if (Type *found =
                find_of_trait(types.reference(t, true), s, SelfMode::Value))
            return found;
        /* (a *mut T as the *const T that a trait's function takes) */
        if (t->is(Type::Kind::Pointer) && t->is_mutable) {
            e->borrows = e->borrows_mutable = false;
            if (Type *found = find_associated(types.pointer(t->element, false),
                                              s, SelfMode::Value))
                return found;
        }
        if (is_reference) {
            t = t->element;
            e->peeled++;
        } else if (t->is(Type::Kind::Array)) {
            t = types.slice(t->element);
            e->unsizes = true;
        } else if (!dereference(e->left, e->peeled, t)) {
            return nullptr;
        }
    }
}

/* whether callee, a trait's function, takes a `receiver` first */
bool Checker::fits_delegated(Type *callee, Type *receiver)
{
    const size_t mark = types.mark();
    if (types.unify(program.signature_of(callee).parameters[0], receiver)) {
        const Trait &t = *callee->function->trait;
        TraitRef of = program.open_ref(t, callee->arguments[0]);
        bool is_same = true;
        for (uint32_t i = 0; i < of.arguments.count; i++)
            is_same =
                is_same && types.unify(of.arguments[i], callee->arguments[i]);
        if (is_same && program.satisfies(of, true) != Match::None)
            return true;
    }
    types.undo(mark);
    return false;
}

/* reuse Trait::f { a }: Trait::f(a, ..), where a is borrowed and dereferenced
   as a method's receiver is */
Type *Checker::find_delegated(Expression *e, Type *receiver)
{
    Expression named;
    named.kind = Expression::Kind::Path;
    named.at = e->at;
    named.path = e->path;
    Type *callee = TypeTable::known(check_path(&named, nullptr));
    if (!callee->is(Type::Kind::Definition))
        return nullptr;
    const SelfMode mode = mode_of(program, *callee->function);
    Type *t = receiver;
    for (;;) {
        t = TypeTable::known(t);
        e->borrows = e->borrows_mutable = false;
        const bool is_reference = t->is(Type::Kind::Reference);
        const bool is_borrowed =
            mode == SelfMode::Reference || mode == SelfMode::MutableReference;
        if (fits_delegated(callee, t)) {
            if (is_reference && is_borrowed) {
                e->borrows = true;
                e->borrows_mutable = t->is_mutable;
                e->peeled++;
            }
            return callee;
        }
        e->borrows = true;
        if (fits_delegated(callee, types.reference(t, false)))
            return callee;
        e->borrows_mutable = true;
        if (fits_delegated(callee, types.reference(t, true)))
            return callee;
        if (is_reference) {
            t = t->element;
            e->peeled++;
        } else if (t->is(Type::Kind::Array)) {
            t = types.slice(t->element);
            e->unsizes = true;
        } else if (!dereference(e->left, e->peeled, t)) {
            break;
        }
    }
    /* (its bounds or its type are not what they have to be: said as such) */
    without_implicit(e->left);
    e->peeled = 0;
    e->borrows = e->borrows_mutable = e->unsizes = false;
    Type *wanted = program.signature_of(callee).parameters[0];
    if (!coerce(e->left, wanted))
        mismatch(e->left->at, wanted, e->left->type);
    return callee;
}

void Checker::no_method(const Expression *e, const char *type)
{
    if (private_method) {
        require_visible(e->at, "E0624", "method", e->name,
                        private_method->visibility);
        return;
    }
    if (out_of_scope)
        unit.error(e->at, "E0599",
                   "no method named `%.*s` found for type `%s`: trait `%.*s`, "
                   "which has it, is not in scope",
                   unit.length_of(e->name), unit.text_of(e->name), type,
                   unit.length_of(out_of_scope->name),
                   unit.text_of(out_of_scope->name));
    else
        unit.error(e->at, "E0599", "no method named `%.*s` found for type `%s`",
                   unit.length_of(e->name), unit.text_of(e->name), type);
}

Type *Checker::check_method_call(Expression *e, Type *expected)
{
    without_implicit(e->left);
    Type *written = check(e->left, nullptr);
    e->peeled = 0;
    e->borrows = e->borrows_mutable = e->unsizes = false;
    uint32_t count = 0;
    Type *of = peel(written, count);
    /* (a literal's type too, by what else has it) */
    if (of->is(Type::Kind::Unknown)) {
        settle();
        of = peel(written, count = 0);
        if (of->is(Type::Kind::Unknown) && of->unknown == Type::Unknown::Any)
            of = said_by_never(of);
    }
    /* (`tyvar_behind_raw_pointer`, in the edition 2015) */
    if (of->is(Type::Kind::Pointer) &&
        settled(of->element)->is(Type::Kind::Unknown) &&
        settled(of->element)->unknown == Type::Unknown::Any &&
        unit.edition_at(e->at, *environment.module) >= 2018 &&
        !environment.module->in_core) {
        for (Expression *item : e->items)
            check(item, nullptr);
        needs_annotation(e->left->at, of->element);
        return types.unknown();
    }
    Type *found = nullptr;
    bool is_open = of->is(Type::Kind::Unknown);
    out_of_scope = nullptr;
    private_method = nullptr;
    /* (a type that this body is to say has the methods of its bounds) */
    if (!is_open || of->unknown != Type::Unknown::Any) {
        is_probing = true;
        passed_over = false;
        /* (a number whose type is open has what a trait gives them all, and
           none of a type's own) */
        passes_own = is_open;
        if (e->path)
            found = find_delegated(e, written);
        else
            found = find_method(e, written);
        passes_own = false;
        if (!found && is_open && !e->path) {
            e->peeled = 0;
            e->borrows = e->borrows_mutable = e->unsizes = false;
            found = find_method(e, written);
        }
        if (!found && passed_over) {
            without_implicit(e->left);
            e->peeled = 0;
            e->borrows = e->borrows_mutable = e->unsizes = false;
            takes_unstable = true;
            found = find_method(e, written);
            takes_unstable = false;
        }
        is_probing = false;
    }
    if (!found || (is_open && found->function->impl)) {
        for (Expression *item : e->items)
            check(item, nullptr);
        Spelled spelled(types, of);
        if (found)
            unit.error(e->at, "E0689",
                       "can't call method `%.*s` on ambiguous numeric type "
                       "`%s`",
                       unit.length_of(e->name), unit.text_of(e->name),
                       spelled.c_str());
        else if (is_open && of->unknown == Type::Unknown::Any)
            needs_annotation(*e->left);
        else
            no_method(e, spelled.c_str());
        return types.unknown();
    }
    e->callee = found;
    unit.require_stable(*environment.module, e->at, found->function->at,
                        *found->function->module);
    if (found->function->trait && found->function->trait == program.drop_trait)
        unit.error(e->at, "E0040", "explicit use of destructor method");
    if (found->function->is_unsafe &&
        (!found->function->was_safe ||
         environment.module->root()->edition >= 2024))
        require_unsafe(e->at, "call to unsafe method");
    require_features(e->at, *found->function);
    SignatureTypes signature = program.signature_of(found);
    /* (an impl for *const T has T for its first argument: it is no Self) */
    if (!e->borrows && signature.parameters.count &&
        TypeTable::known(signature.parameters[0])->is(Type::Kind::Object) &&
        mode_of(program, *found->function) == SelfMode::Value) {
        Spelled spelled(types, signature.parameters[0]);
        unit.error(e->at, "E0161",
                   "cannot move a value of type `%s`, whose size is not known",
                   spelled.c_str());
    }
    if (e->borrows_mutable && !e->peeled && is_place(e->left))
        require_mutable(e->left, e->left->at, false);
    check_arguments(e, signature.parameters, 1, found->function->is_variadic,
                    expected_parameters(signature, expected));
    return signature.result;
}

} // namespace rust

} // extern "C++"
