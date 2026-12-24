/*
 * check-calls.cpp: what a path stands for, and calls
 * (reference.expressions.path, .call, .method-call; .names.preludes).
 */
#include "checker.h"

namespace rust
{

/* ---- paths ---- */

/* a definition, kept until its arguments are known: what its bounds say of
   them is used then */
Type *Checker::instance(Type *definition)
{
    if (types.resolve(definition, false)->has_unknown)
        open_instances.append(definition);
    return definition;
}

/* f with its impl's or trait's arguments and the ones its path gives, or
   unknowns */
Type *Checker::instance_of(Function *f, List<Type *> outer,
                           const PathSegment &s)
{
    OwnedArray<Type *> arguments;
    for (Type *argument : outer)
        arguments.append(argument);
    if (s.has_arguments && s.arguments.count != f->generics.count)
        unit.error(s.at, "E0107",
                   "`%.*s` takes %u generic arguments but %u were supplied",
                   unit.length_of(s.name), unit.text_of(s.name),
                   f->generics.count, s.arguments.count);
    for (uint32_t i = 0; i < f->generics.count; i++) {
        if (i < s.arguments.count)
            arguments.append(program.convert(*s.arguments[i], environment));
        else
            arguments.append(types.unknown());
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
Type *Checker::use_variant(Expression *e, Variant *v, Type *of, bool is_called)
{
    e->variant = v;
    if (v->shape == Variant::Shape::Named)
        unit.error(e->at, "E0533",
                   "expected value, found struct variant `%.*s`",
                   unit.length_of(v->name), unit.text_of(v->name));
    else if (v->shape == Variant::Shape::Tuple && !is_called)
        unit.unsupported(e->at, "a constructor as a function value");
    return of;
}

static SelfMode mode_of(const Function &f)
{
    const TypeSyntax &t = *f.parameters[0].type;
    if (t.kind != TypeSyntax::Kind::Reference)
        return SelfMode::Value;
    if (t.is_mutable)
        return SelfMode::MutableReference;
    return SelfMode::Reference;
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

/* reference.expressions.method.trait-in-scope: t is named where the call is,
   or a bound of the function's says that a type has it */
bool Checker::is_in_scope(const Trait &t)
{
    bool found =
        environment.trait && program.extends(*environment.trait.trait, t);
    OwnedArray<const Path *> bounds;
    for (const Generics *of : {&environment.inner, &environment.outer}) {
        for (const Generic &g : *of)
            for (const Path *bound : g.bounds)
                bounds.append(bound);
        for (const Predicate &p : of->predicates)
            for (const Path *bound : p.bounds)
                bounds.append(bound);
    }
    for (const Path *bound : bounds) {
        const Trait *of = unit.trait_of_path(*bound);
        found = found || (of && program.extends(*of, t));
    }
    return found || unit.is_trait_in_scope(block_scope, t);
}

/* the function s names of a T by its bounds, which come before anything the
   type T stands for has (reference.expressions.method.candidate-search) */
Type *Checker::find_bounded(Type *parameter, const PathSegment &s,
                            SelfMode mode)
{
    Function *chosen = nullptr;
    TraitRef from;
    for (Function *f = unit.entry(s.name).first_method; f; f = f->same_name) {
        if (mode != SelfMode::Any && (!f->has_self || mode_of(*f) != mode))
            continue;
        if (!f->trait)
            continue;
        TraitRef bound = program.bounded(parameter, *f->trait, environment);
        if (!bound)
            continue;
        if (chosen)
            unit.error(s.at, "E0034", "multiple applicable items in scope");
        chosen = f;
        from = bound;
    }
    if (chosen)
        return instance_of(chosen, from.arguments, s);
    return nullptr;
}

/* the function s names of type `of`: of its own impls, else of a trait it
   implements; as a method, one that takes self by `mode` */
Type *Checker::find_associated(Type *of, const PathSegment &s, SelfMode mode)
{
    Type *parameter = TypeTable::parameter_of(of);
    if (parameter)
        if (Type *found = find_bounded(parameter, s, mode))
            return found;
    Function *first = unit.entry(s.name).first_method;
    /* (a T has none, but the stand-in core calls a number's on its T) */
    bool has_own = !parameter || environment.module->in_core;
    for (Function *f = first; f && has_own; f = f->same_name) {
        if (mode != SelfMode::Any && (!f->has_self || mode_of(*f) != mode))
            continue;
        List<Type *> arguments;
        if (f->impl && program.match_self(*f->impl, of, arguments)) {
            require_visible(s.at, "E0624", "function", f->name, f->visibility);
            return instance_of(f, arguments, s);
        }
    }
    /* of several traits' (Display::fmt, Debug::fmt) the one in scope */
    Function *chosen = nullptr;
    TraitRef from;
    bool is_ambiguous = false;
    for (Function *f = first; f; f = f->same_name) {
        if (mode != SelfMode::Any && (!f->has_self || mode_of(*f) != mode))
            continue;
        FoundImpl found;
        if (!f->trait)
            continue;
        TraitRef wanted = program.open_ref(*f->trait, of);
        if (program.find_impl(wanted, true, found) == Match::None)
            continue;
        if (!is_in_scope(*f->trait)) {
            out_of_scope = f->trait;
            continue;
        }
        is_ambiguous = chosen;
        chosen = f;
        from = wanted;
    }
    if (is_ambiguous)
        unit.error(s.at, "E0034", "multiple applicable items in scope");
    if (chosen)
        return instance_of(chosen, from.arguments, s);
    return nullptr;
}

/* e, the last segment of its path, of a trait: Trait::f, <T as Trait>::N */
Type *Checker::check_trait_item(Expression *e, const TraitRef &from)
{
    const PathSegment &last = e->path->last();
    for (Function *f : from.trait->functions)
        if (f->name == last.name)
            return instance_of(f, from.arguments, last);
    for (const Constant *c : from.trait->constants)
        if (c->name == last.name)
            return use_constant(e,
                                types.definition(c->function, from.arguments));
    unit.error(last.at, "E0576", "cannot find `%.*s` in trait `%.*s`",
               unit.length_of(last.name), unit.text_of(last.name),
               unit.length_of(from.trait->name),
               unit.text_of(from.trait->name));
    return types.unknown();
}

/* A::b: a variant, a number such as u8::MAX, or a function */
Type *Checker::check_associated(Expression *e, bool is_called, Type *expected)
{
    const Path &path = *e->path;
    const PathSegment &last = path.last();
    if (path.as_trait && path.segments.count == 1) {
        Type *self = program.convert(*path.of, environment);
        TraitRef from =
            program.convert_trait(*path.as_trait, self, environment, true);
        if (!from)
            return types.unknown();
        return check_trait_item(e, from);
    }
    Type *of = program.type_of_path(path, path.segments.count - 1, environment);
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
        return check_trait_item(e, from);
    }
    Type *written = of;
    of = TypeTable::known(of);
    if (of->is(Type::Kind::Adt) && of->adt->is_enum)
        for (Variant &v : of->adt->variants)
            if (v.name == last.name) {
                size_t mark = types.mark();
                if (expected && !types.unify(of, expected))
                    types.undo(mark);
                return use_variant(e, &v, of, is_called);
            }
    AssociatedConstant constant;
    if (program.associated_constant(written, last.name, environment,
                                    constant)) {
        if (constant.definition)
            return use_constant(e, constant.definition);
        e->is_known = true;
        e->value = constant.bits;
        e->floating = constant.floating;
        return constant.type;
    }
    if (!of->is(Type::Kind::Unknown))
        if (Type *found = find_associated(written, last, SelfMode::Any))
            return found;
    Spelled spelled(types, of);
    unit.error(last.at, "E0599",
               "no variant, function or constant named `%.*s` found for type "
               "`%s`",
               unit.length_of(last.name), unit.text_of(last.name),
               spelled.c_str());
    return types.unknown();
}

Type *Checker::check_path(Expression *e, bool is_called, Type *expected)
{
    const Path &path = *e->path;
    uint32_t segments = path.segments.count;
    const PathSegment &s = path.last();
    Local *local = nullptr;
    if (segments == 1 && !path.of && !path.is_global)
        local = find_local(s.name, s.at.expansion);
    if (local) {
        e->local = local;
        return local->type;
    }
    Resolved r;
    if (!path.of)
        r = unit.resolve(path, segments, Namespace::Value, true);
    bool is_item = r.found && r.next == segments;
    if (!is_item && (segments > 1 || path.of) &&
        !(r.in && r.next + 1 == segments))
        return check_associated(e, is_called, expected);
    if (is_item && r.found->function)
        return instance_of(r.found->function, {}, s);
    if (is_item && r.found->constant) {
        Constant *c = r.found->constant;
        e->constant = c;
        if (c->is_static && (c->is_mutable || c->is_external))
            require_unsafe(e->at, "use of mutable or extern static");
        return program.constant_type(*c);
    }
    Type *of = nullptr;
    Variant *v = variant_of_path(path, of);
    if (v) {
        size_t mark = types.mark();
        if (expected && !types.unify(of, expected))
            types.undo(mark);
        return use_variant(e, v, of, is_called);
    }
    const char *code = "E0425";
    if (unit.is_named(s.name, "self"))
        code = "E0424";
    unit.error(s.at, code, "cannot find value `%.*s` in this scope",
               unit.length_of(s.name), unit.text_of(s.name));
    return types.unknown();
}

/* ---- calls ---- */

/* e's arguments for a function's parameters from the first-th on */
void Checker::check_arguments(Expression *e, List<Type *> parameters,
                              uint32_t first, bool is_variadic)
{
    uint32_t wanted = parameters.count - first;
    if (e->items.count < wanted || (e->items.count > wanted && !is_variadic))
        unit.error(e->at, "E0061",
                   "this function takes %u arguments but %u were supplied",
                   wanted, e->items.count);
    for (uint32_t i = 0; i < e->items.count; i++) {
        if (i < wanted)
            demand(e->items[i], parameters[first + i]);
        else
            check(e->items[i], nullptr);
    }
}

/* Some(x): a tuple variant or struct from its fields */
Type *Checker::check_variant_call(Expression *e, Type *expected)
{
    const Variant &v = *e->left->variant;
    Type *of = e->left->type;
    if (expected) {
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
        fields.append(program.field_type(of, v, i));
    check_arguments(e, unit.pool.list(fields), 0, false);
    return of;
}

Type *Checker::check_call(Expression *e, Type *expected)
{
    Expression *callee = e->left;
    if (callee->kind == Expression::Kind::Path) {
        expressions.append(callee);
        callee->adjustment = Adjustment::None;
        callee->adjusted = nullptr;
        callee->callee = nullptr;
        callee->local = nullptr;
        callee->constant = nullptr;
        callee->variant = nullptr;
        callee->is_known = false;
        callee->type = check_path(callee, true, nullptr);
        if (callee->variant)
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
        if (t->function->is_unsafe)
            require_unsafe(e->at, "call to unsafe function");
        SignatureTypes signature = program.signature_of(t);
        check_arguments(e, signature.parameters, 0, t->function->is_variadic);
        return signature.result;
    }
    if (t->is(Type::Kind::Function)) {
        check_arguments(e, t->arguments, 0, false);
        return t->element;
    }
    for (Expression *item : e->items)
        check(item, nullptr);
    if (!t->is(Type::Kind::Unknown)) {
        Spelled spelled(types, t);
        unit.error(e->at, "E0618", "expected function, found `%s`",
                   spelled.c_str());
    }
    return types.unknown();
}

/* the method e calls on a receiver, looked for at each type the receiver
   dereferences to: as it is, borrowed, borrowed as mutable
   (reference.expressions.method.candidate-receivers) */
Type *Checker::find_method(Expression *e, Type *receiver)
{
    const PathSegment &s = *e->method;
    Type *t = receiver;
    for (;;) {
        /* (what a T refers to is not known, only what it stands for here) */
        Type *parameter = TypeTable::parameter_of(t);
        t = TypeTable::known(t);
        Type *written = t;
        if (parameter)
            written = parameter;
        e->borrows = e->borrows_mutable = false;
        if (Type *found = find_associated(written, s, SelfMode::Value))
            return found;
        bool is_reference = !parameter && t->is(Type::Kind::Reference);
        /* (a `self: &T` takes a &T as it is) */
        if (is_reference) {
            Type *of = t->element;
            e->borrows = true;
            e->peeled++;
            if (Type *found = find_associated(of, s, SelfMode::Reference))
                return found;
            e->borrows_mutable = true;
            if (t->is_mutable)
                if (Type *found =
                        find_associated(of, s, SelfMode::MutableReference))
                    return found;
            e->peeled--;
        }
        e->borrows = true;
        e->borrows_mutable = false;
        if (Type *found = find_associated(written, s, SelfMode::Reference))
            return found;
        e->borrows_mutable = true;
        if (Type *found =
                find_associated(written, s, SelfMode::MutableReference))
            return found;
        if (is_reference) {
            t = t->element;
            e->peeled++;
        } else if (!parameter && t->is(Type::Kind::Array)) {
            t = types.slice(t->element);
            e->unsizes = true;
        } else {
            return nullptr;
        }
    }
}

void Checker::no_method(const Expression *e, const char *type)
{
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

Type *Checker::check_method_call(Expression *e)
{
    Type *written = check(e->left, nullptr);
    Type *receiver = settled(written);
    e->peeled = 0;
    e->borrows = e->borrows_mutable = e->unsizes = false;
    uint32_t count = 0;
    Type *of = peel(receiver, count);
    Type *found = nullptr;
    bool is_open = of->is(Type::Kind::Unknown);
    out_of_scope = nullptr;
    if (!is_open || of->unknown != Type::Unknown::Any)
        found = find_method(e, written);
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
            unit.error(e->at, "E0282", "type annotations needed");
        else
            no_method(e, spelled.c_str());
        return types.unknown();
    }
    e->callee = found;
    if (found->function->is_unsafe)
        require_unsafe(e->at, "call to unsafe method");
    if (e->borrows_mutable) {
        Type *through = receiver;
        bool is_mutable = true;
        for (uint32_t i = 0; i < e->peeled; i++) {
            is_mutable = is_mutable && through->is_mutable;
            through = TypeTable::known(through->element);
        }
        if (!e->peeled && is_place(e->left))
            require_mutable(e->left, e->left->at);
        else if (!is_mutable)
            unit.error(e->left->at, "E0596",
                       "cannot borrow this as mutable, as it is behind a `&` "
                       "reference");
    }
    SignatureTypes signature = program.signature_of(found);
    check_arguments(e, signature.parameters, 1, false);
    return signature.result;
}

} // namespace rust
