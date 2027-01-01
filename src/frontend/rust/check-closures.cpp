/*
 * check-closures.cpp: closures: their parameters by what they are used for,
 * and how they use the variables around them (reference.expressions.closure,
 * .types.closure).  What it captures is a place: a variable, or a field or
 * what a pointer in it leads to (reference.types.closure.capture).
 */
module;

#include <algorithm>
#include <stddef.h>
#include <stdint.h>
#include <utility>

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* ---- the closure's type ---- */

/* e's type in the instance being checked: the same one if that is checked
   again (Program::hidden_type) */
Type *Checker::closure_type(Expression *e)
{
    for (Type *t = e->more().closure_types; t; t = t->closure->next)
        if (t->closure->in == checked)
            return t;
    ExpressionMore &more = e->add_more(unit.pool);
    more.closure_types = types.closure({.expression = e,
                                        .in = checked,
                                        .constant = checked_constant,
                                        .outer = closure,
                                        .number = closures.size(),
                                        .coroutine = e->coroutine,
                                        .next = more.closure_types});
    return more.closure_types;
}

/* what a bound of calls among `bounds`, written in `in`, says a closure that
   is `of` takes and returns */
bool Checker::expects_call(const List<Path *> &bounds, Type *of,
                           const Environment &in, SignatureTypes &out)
{
    for (const Path *bound : bounds) {
        const Trait *t = unit.trait_of_path(*bound);
        const bool is_async = t && t->marker == Marker::AsyncCallable;
        if (!is_async && (!t || t->marker != Marker::Callable))
            continue;
        TraitRef wanted = program.convert_trait(*bound, of, in, false);
        out.parameters = TypeTable::known(wanted.arguments[1])->arguments;
        if (is_async)
            return true;
        out.called_by = program.use_of(*t);
        out.states_use = true;
        for (const Path *other : bounds)
            if (const Trait *also = unit.trait_of_path(*other))
                if (also->marker == Marker::Callable)
                    out.called_by =
                        std::min(out.called_by, program.use_of(*also));
        if (bound->last().is_parenthesized) {
            auto *known = unit.pool.make<Environment>();
            *known = in;
            out.bound = bound;
            out.bound_in = known;
        }
        for (const TypeBinding &binding : bound->last().bindings)
            out.result = program.convert(*binding.type, in);
        return true;
    }
    OwnedArray<Bound *> found;
    program.collect_bounds(bounds, of, in, *program.call_trait, found);
    if (found.empty())
        return false;
    /* (what a supertrait says it returns may be a type of the closure's own) */
    out.parameters = TypeTable::known(found[0]->trait.arguments[1])->arguments;
    return true;
}

/* the same of all that is known of the type a closure is to be; false: nothing
   is */
bool Checker::expected_call(Type *expected, SignatureTypes &out)
{
    if (!expected)
        return false;
    expected = TypeTable::known(expected);
    if (Type *opened = program.opened_type(expected))
        expected = TypeTable::known(opened);
    if (expected->is(Type::Kind::Function)) {
        out = {.parameters = expected->arguments, .result = expected->element};
        return true;
    }
    if (expected->is(Type::Kind::Object) && expected->trait &&
        expected->trait->marker == Marker::Callable) {
        out = {.parameters =
                   TypeTable::known(expected->arguments[0])->arguments,
               .result = expected->arguments[1],
               .called_by = program.use_of(*expected->trait),
               .states_use = true};
        return true;
    }
    if (expected->is(Type::Kind::Object) && expected->trait) {
        const TraitRef super =
            program.object_ref(expected, *program.call_trait);
        if (!super)
            return false;
        out.parameters = TypeTable::known(super.arguments[1])->arguments;
        return true;
    }
    if (!expected->is_open())
        return false;
    for (const Hidden &h : hidden)
        if (TypeTable::known(h.type) == expected &&
            expects_call(h.syntax->bounds, expected, *environment_of(h), out))
            return true;
    for (size_t n = open_values.size(); n-- > 0;) {
        Type *of = types.resolve(open_values[n], false);
        if (expects_argument(Program::environment_of_adt(of), expected, out))
            return true;
    }
    for (size_t n = open_instances.size(); n-- > 0;) {
        Type *of = types.resolve(open_instances[n], false);
        if (expects_argument(program.environment_of(of), expected, out))
            return true;
    }
    return false;
}

/* the same of the bounds of in's generics, one of whose arguments the type is */
bool Checker::expects_argument(const Environment &in, Type *expected,
                               SignatureTypes &out)
{
    const uint32_t outer = in.outer.count;
    for (uint32_t i = 0; i < outer + in.inner.count; i++) {
        const Generic *g = nullptr;
        if (i < outer)
            g = &in.outer[i];
        else
            g = &in.inner[i - outer];
        Type *t = TypeTable::known(in.arguments[i]);
        if (Type *opened = program.opened_type(t))
            t = TypeTable::known(opened);
        if (t == expected && expects_call(g->bounds, expected, in, out))
            return true;
    }
    for (const Generics *generics : {&in.outer, &in.inner})
        for (const Predicate &p : generics->predicates) {
            Type *t = TypeTable::known(program.convert(*p.type, in));
            if (t == expected && expects_call(p.bounds, expected, in, out)) {
                out.bound_binder = p.binder;
                return true;
            }
            if (t != expected && types.contains(t, expected) &&
                expects_by_impl(p.bounds, t, in, expected, out))
                return true;
        }
    return false;
}

/* the same of what the only impl for t of one of its bounds asks for:
   impl<F: Fn(A)> B for Wrap<F> */
bool Checker::expects_by_impl(const List<Path *> &bounds, Type *t,
                              const Environment &in, Type *expected,
                              SignatureTypes &out)
{
    for (const Path *bound : bounds) {
        const TraitRef wanted = program.convert_trait(*bound, t, in, false);
        FoundImpl found;
        if (!wanted || program.find_impl(wanted, false, found) != Match::One ||
            !found.impl)
            continue;
        const Environment of{.outer = found.impl->generics,
                             .arguments = found.arguments,
                             .self = t,
                             .module = found.impl->module};
        if (expects_argument(of, expected, out))
            return true;
    }
    return false;
}

/* what an async block gives that is to be the function's
   `impl Future<Output = A>`; null: it is not said */
Type *Checker::expected_output(Type *expected)
{
    if (!expected)
        return nullptr;
    expected = TypeTable::known(expected);
    if (Type *opened = program.opened_type(expected))
        expected = TypeTable::known(opened);
    if (!expected->is_open())
        return nullptr;
    for (const Hidden &h : hidden) {
        if (TypeTable::known(h.type) != expected)
            continue;
        for (const Path *bound : h.syntax->bounds)
            for (const TypeBinding &binding : bound->last().bindings)
                if (unit.is_named(binding.name, "Output") &&
                    unit.trait_of_path(*bound) == program.future_trait)
                    return program.convert(*binding.type, *environment_of(h));
    }
    return nullptr;
}

Type *Checker::check_closure(Expression *e, Type *expected)
{
    Type *made = closure_type(e);
    ClosureType &c = *made->closure;
    closures.push_back(made);
    c.has_captures = c.is_erased = false;
    c.captures = {};
    c.once = nullptr;
    c.stops = 0;
    if (!program.is_checking_apart())
        c.is_flow_checked = false;
    SignatureTypes wanted;
    if (!expected_call(expected, wanted))
        wanted = {};
    if (wanted.parameters.count != e->more().parameters.count) {
        /* (what its parameters are is not known then) */
        if (wanted.bound && !e->more().parameters.empty()) {
            Location at = called_at;
            if (!at.at)
                at = e->at;
            unit.error(at, "E0593",
                       "closure is expected to take %u arguments, but it "
                       "takes %u",
                       wanted.parameters.count, e->more().parameters.count);
            closures.pop_back();
            return types.unknown();
        }
        wanted = {};
    }
    c.most = wanted.called_by;
    c.is_most = wanted.states_use;
    c.bound = wanted.bound;
    c.bound_in = wanted.bound_in;
    c.bound_binder = wanted.bound_binder;
    c.has_wanted = wanted.result && !wanted.bound;
    /* (what is known may be the closure itself) */
    c.is_unsure =
        !wanted.bound && (!wanted.parameters.empty() ||
                          (expected && !TypeTable::known(expected)->is_open()));
    Type *outer_result = result, *outer_closure = closure;
    OpenLoop *outer_loops = loops, *outer_around = loops_around;
    if (loops)
        loops_around = loops;
    const size_t outer_scope = scope.size();
    const bool was_ended = ended, was_alternative = in_alternative;
    const size_t outer_pattern = pattern_scope;
    loops = nullptr;
    ended = in_alternative = false;
    closure = made;
    Constness from = Constness::Never;
    if (e->is_constant)
        from = Constness::Maybe;
    from = std::exchange(called_from, from);
    if (e->is_constant && !e->is_constructor && from == Constness::Never)
        unit.error(e->at, nullptr,
                   "cannot use `const` closures outside of const contexts");
    pattern_scope = outer_scope;
    OwnedArray<Type *> parameters;
    for (uint32_t i = 0; i < e->more().parameters.count; i++) {
        const Parameter &p = e->more().parameters[i];
        Type *t = nullptr;
        if (p.type)
            t = written_type(*p.type);
        /* (one that disagrees is reported by the bound) */
        if (t && wanted.parameters.count)
            static_cast<void>(types.unify(t, wanted.parameters[i]));
        if (!t && wanted.parameters.count)
            t = wanted.parameters[i];
        if (!t)
            t = types.unknown();
        parameters.push_back(t);
        check_whole_pattern(p.pattern, t);
        destructured.push_back({.pattern = p.pattern});
    }
    c.parameters = unit.pool.list(parameters);
    c.yielded = c.resumed = types.unit_type;
    if (c.coroutine != Coroutine::None && c.coroutine != Coroutine::Async)
        c.yielded = types.unknown();
    if (c.coroutine != Coroutine::None && !c.parameters.empty())
        c.resumed = c.parameters[0];
    if (c.coroutine != Coroutine::None && c.parameters.count > 1)
        unit.error(e->at, "E0628", "too many parameters for a coroutine");
    result = wanted.result;
    if (c.coroutine == Coroutine::Async)
        result = expected_output(expected);
    /* (what an async function gives, which its body may ask for: it is one
       before that is checked) */
    if (c.coroutine == Coroutine::Async && !outer_closure && checked &&
        expected && checked->function->body &&
        checked->function->body->tail == e &&
        TypeTable::known(expected)->is(Type::Kind::Unknown))
        static_cast<void>(types.unify(expected, made));
    if (e->annotation) {
        result = written_type(*e->annotation);
        /* (what the bound says of it may be open: fold's (0, a)) */
        const size_t mark = types.mark();
        if (wanted.result && !types.unify(wanted.result, result))
            types.undo(mark);
    }
    if (!result)
        result = types.unknown();
    c.result = result;
    demand(e->left, result);
    result = outer_result;
    closure = outer_closure;
    loops = outer_loops;
    loops_around = outer_around;
    ended = was_ended;
    in_alternative = was_alternative;
    pattern_scope = outer_pattern;
    called_from = from;
    scope.resize(outer_scope);
    return made;
}

/* what nothing says the type of, but that it would be what never is: that is
   the never type (since 1.100 in every edition) */
void Checker::settle_results()
{
    Type *otherwise = types.never;
    for (const Expression *e : expressions)
        if (e->adjustment == Adjustment::Diverges &&
            TypeTable::known(e->adjusted)->is_open())
            static_cast<void>(types.unify(e->adjusted, otherwise));
        else if (e->kind == Expression::Kind::Try &&
                 TypeTable::known(e->type)->is(Type::Kind::Unknown))
            static_cast<void>(types.unify(e->type, otherwise));
    /* (`|| panic!()`) */
    for (const Type *t : closures) {
        const ClosureType &c = *t->closure;
        if (c.coroutine != Coroutine::None &&
            TypeTable::known(c.yielded)->is(Type::Kind::Unknown))
            static_cast<void>(types.unify(c.yielded, types.unit_type));
        if (TypeTable::known(c.result)->is_open() &&
            TypeTable::known(c.expression->left->type)->is(Type::Kind::Never))
            static_cast<void>(types.unify(c.result, otherwise));
    }
}

/* a type t that a method is asked of and that nothing has said: `!`, if it is
   that of what never is */
Type *Checker::said_by_never(Type *t)
{
    for (const Expression *e : expressions) {
        Type *of = e->type;
        if (e->adjustment == Adjustment::Diverges)
            of = e->adjusted;
        else if (e->kind != Expression::Kind::Try)
            continue;
        if (TypeTable::known(of) != t)
            continue;
        static_cast<void>(types.unify(t, types.never));
        return types.never;
    }
    return t;
}

/* ---- what it captures ---- */

/* goes through a closure's body for the variables it uses that are not its
   own, and how */
bool is_apart(const Pattern *p)
{
    if (p->peeled)
        return false;
    if (p->kind == Pattern::Kind::Tuple)
        return true;
    if (p->kind != Pattern::Kind::TupleStruct &&
        p->kind != Pattern::Kind::Struct)
        return false;
    const Type *t = TypeTable::known(p->type);
    /* (a #[non_exhaustive] enum is asked which it is, in its own crate too:
       issue 147722) */
    return t->is(Type::Kind::Adt) && !t->adt->is_union &&
           t->adt->variants.count == 1 && !(t->adt->is_enum && t->adt->is_open);
}

bool takes_nothing(const Pattern *p)
{
    if (p->kind == Pattern::Kind::Wildcard)
        return true;
    const bool is_array = p->kind == Pattern::Kind::Slice && !p->peeled &&
                          TypeTable::known(p->type)->is(Type::Kind::Array);
    bool found_none = is_array || is_apart(p);
    for (const FieldPattern &f : p->fields)
        found_none = found_none && takes_nothing(f.pattern);
    return found_none;
}

/* an or-pattern takes something of a place whose parts are matched apart: which
   of its alternatives it is, is asked of the whole */
static bool has_alternatives(const Pattern *p)
{
    if (takes_nothing(p))
        return false;
    bool found = p->kind == Pattern::Kind::Or;
    if (is_apart(p))
        for (const FieldPattern &f : p->fields)
            found = found || has_alternatives(f.pattern);
    return found;
}

class CaptureWalk
{
  public:
    CaptureWalk(Program &of, Type *closure_type)
        : program(of), closure(closure_type)
    {
    }
    /* not a closure: only for what moves in a body */
    CaptureWalk(Program &of, MovedPlaces &out) : program(of), moves(&out)
    {
    }
    void run();
    void run(Expression *e, const Block *body)
    {
        if (e)
            value(e);
        if (body)
            block(body);
    }

  private:
    /* a variable of the closure's, or of one in it */
    bool is_own(const Local &local) const
    {
        for (const Type *t = local.closure; t; t = t->closure->outer)
            if (t == closure)
                return true;
        return false;
    }
    uint32_t before_destructor(const Local &local, const PlaceStep *steps,
                               uint32_t count) const;
    void capture(Local *local, const PlaceStep *steps, uint32_t count, Use use,
                 Location at);
    /* what the patterns leave of a value of type t, which the closure takes,
       has a destructor */
    bool leaves_part(Type *t, const OwnedArray<const Pattern *> &patterns);
    /* until 2021 a closure has all of a variable, and one that it only names
       too */
    bool takes_variables() const;
    void mention(Local *local, Location at)
    {
        if (takes_variables())
            mentioned.push_back({.local = local, .use = Use::Read, .at = at});
    }
    void require_whole(const Expression *matched, Use use,
                       const OwnedArray<const Pattern *> &patterns);
    void append_capture(const Capture &added, OwnedArray<Capture> &captures);
    /* e moves, if it is a place whose value has a destructor */
    void note(const Expression *e)
    {
        if (moves && e->is_whole() && program.is_dropped(e->type))
            moves->moved.push_back(e);
    }
    void value(Expression *e);
    void part(Expression *e, Use use);
    /* e, a place if it is one, used so where it is */
    void place(Expression *e, Use use)
    {
        through(e, 0, use);
    }
    /* e, what `peeled` references of its type lead to used so */
    void through(Expression *e, uint32_t peeled, Use use);
    void block(const Block *b);
    /* another closure's value may be in one of t: what that one captures is
       found first, for whether it is copied and what calls it */
    void find_first(Type *t);
    bool is_copy(Type *t)
    {
        find_first(t);
        return program.is_copy(t);
    }
    void condition_pattern(Expression *matched, Pattern *p);
    /* what p takes of the place that the steps lead to from local */
    void capture_parts(Local *local, OwnedArray<PlaceStep> &steps,
                       const Pattern *p, Location at);
    /* the patterns of one `match` */
    void capture_matched(Expression *matched,
                         const OwnedArray<const Pattern *> &patterns);
    Use pattern_use(const Pattern *p);
    void capture_base(Expression *e);
    static bool is_place(const Expression *e);

    Program &program;
    Type *closure = nullptr;
    MovedPlaces *moves = nullptr;
    OwnedArray<Capture> found;
    /* the variables that it names, which come after those it uses */
    OwnedArray<Capture> mentioned;
    /* what it would have of them from 2021 on, for a lint */
    OwnedArray<Capture> newer;
    /* the places that parts were taken of by a pattern */
    OwnedArray<Capture> parted;
};

void CaptureWalk::find_first(Type *t)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Closure)) {
        ClosureType &c = *t->closure;
        /* (one that calls the function it is made in is in its own type) */
        if (!c.has_captures && !c.is_walked && t != closure) {
            c.is_walked = true;
            CaptureWalk(program, t).run();
            c.is_walked = false;
        }
        return;
    }
    if (t->element)
        find_first(t->element);
    for (Type *argument : t->arguments)
        find_first(argument);
}

bool CaptureWalk::takes_variables() const
{
    if (moves)
        return false;
    const ClosureType &c = *closure->closure;
    const Module *written = nullptr;
    if (c.in && c.in->is(Type::Kind::Definition))
        written = c.in->function->module;
    else if (c.constant)
        written = c.constant->module;
    return written &&
           program.unit.edition_at(c.expression->at, *written) < 2021;
}

/* how many of the steps lead to what may be moved: nothing is moved out of
   what has a destructor (reference.types.closure.capture.precision) */
uint32_t CaptureWalk::before_destructor(const Local &local,
                                        const PlaceStep *steps,
                                        uint32_t count) const
{
    if (!count || program.is_copy(steps[count - 1].type))
        return count;
    Type *t = TypeTable::known(local.type);
    for (uint32_t i = 0; i < count; i++) {
        if (t->is(Type::Kind::Adt) && !steps[i].is_dereference &&
            program.has_destructor(t))
            return i;
        t = TypeTable::known(steps[i].type);
    }
    return count;
}

/* a place, as much of it as the closure is to have
   (reference.types.closure.capture.precision) */
void CaptureWalk::capture(Local *local, const PlaceStep *steps, uint32_t count,
                          Use use, Location at)
{
    if (moves)
        return;
    if (is_own(*local))
        return;
    ClosureType &c = *closure->closure;
    /* (a parameter of the call that made it is its own) */
    if (c.expression->has_parameters_of && local->closure == c.outer)
        count = 0;
    uint32_t length = 0, first_pointer = count, last_shared = 0;
    bool has_mutable = false; /* it leads through a `&mut` */
    const Use asked = use;
    const bool is_moved = c.expression->is_move || local->is_moved_in;
    const Type *t = TypeTable::known(local->type);
    for (; length < count; length++) {
        const bool is_dereference = steps[length].is_dereference;
        if (is_dereference && t->is(Type::Kind::Pointer)) {
            /* (the pointer itself is only read) */
            use = Use::Read;
            break;
        }
        if (!is_dereference && t->is(Type::Kind::Adt) && t->adt->is_union)
            break;
        /* (a reference to a packed type's field may not be) */
        if (!is_dereference && t->is(Type::Kind::Adt) &&
            t->adt->representation.packed && !is_moved && use != Use::Move)
            break;
        if (is_dereference)
            first_pointer = std::min(first_pointer, length);
        if (is_dereference && t->is(Type::Kind::Reference)) {
            use = std::min(use, Use::Write);
            has_mutable = has_mutable || t->is_mutable;
            if (!t->is_mutable) {
                use = Use::Read;
                last_shared = length + 1;
            }
        }
        t = TypeTable::known(steps[length].type);
    }
    c.use = std::max(c.use, use);
    const bool takes_whole = takes_variables();
    /* (... and one that is a `&mut` alone) */
    Use of_whole = use;
    if (asked == Use::Move && first_pointer < count)
        of_whole = asked;
    if (takes_whole)
        found.push_back(
            {.local = local,
             .use = of_whole,
             .at = at,
             .is_unique = use == Use::Write && !is_moved && has_mutable});
    /* what it takes is not behind a pointer; of what is behind a shared
       reference it has that reference */
    if (is_moved || use == Use::Move)
        length = std::min(length, first_pointer);
    else if (use == Use::Read && last_shared)
        length = last_shared;
    if (is_moved || use == Use::Move)
        length = before_destructor(*local, steps, length);
    OwnedArray<PlaceStep> kept;
    for (uint32_t i = 0; i < length; i++)
        kept.push_back(steps[i]);
    const Capture made = {.local = local,
                          .steps = program.unit.pool.list(kept),
                          .use = use,
                          .at = at};
    if (takes_whole)
        newer.push_back(made);
    else
        found.push_back(made);
}

/* how many steps two places have in common */
static uint32_t common_steps(const Capture &a, const Capture &b)
{
    uint32_t n = 0;
    while (n < a.steps.count && n < b.steps.count &&
           a.steps[n].leads_as(b.steps[n]))
        n++;
    return n;
}

/* a place and a part of it are one capture; a variable's are in the order of
   its fields */
void CaptureWalk::append_capture(const Capture &added,
                                 OwnedArray<Capture> &captures)
{
    Capture whole = added;
    size_t kept = 0, at = captures.size();
    bool is_placed = false;
    for (size_t i = 0; i < captures.size(); i++) {
        const Capture known = captures[i];
        if (known.local == whole.local) {
            const uint32_t n = common_steps(known, whole);
            if (n == known.steps.count || n == whole.steps.count) {
                /* (the use that asks for the most) */
                if (known.steps.count < whole.steps.count ||
                    (known.steps.count == whole.steps.count &&
                     known.use >= whole.use))
                    whole.at = known.at;
                if (n == known.steps.count)
                    whole.steps = known.steps;
                /* (`x` itself is changed as well) */
                if (whole.use == known.use)
                    whole.is_unique = whole.is_unique && known.is_unique;
                else if (known.use > whole.use)
                    whole.is_unique = known.is_unique;
                whole.use = std::max(whole.use, known.use);
                if (!is_placed)
                    at = kept;
                is_placed = true;
                continue;
            }
            if (!is_placed) {
                at = kept + 1;
                if (whole.steps[n].field < known.steps[n].field) {
                    at = kept;
                    is_placed = true;
                }
            }
        }
        captures[kept++] = known;
    }
    captures.resize(kept);
    at = std::min(at, kept);
    captures.push_back(whole);
    for (size_t i = kept; i > at; i--)
        captures[i] = captures[i - 1];
    captures[at] = whole;
}

bool is_adjusted_to_shared(const Expression &e)
{
    if (!e.adjusted)
        return false;
    const Type &to = *TypeTable::known(e.adjusted);
    return (to.is(Type::Kind::Reference) || to.is(Type::Kind::Pointer)) &&
           !to.is_mutable;
}

Local *place_of(Program &program, const Expression &e, uint32_t peeled,
                OwnedArray<PlaceStep> &steps)
{
    Local *local = nullptr;
    const bool is_part = e.kind == Expression::Kind::Field ||
                         (e.kind == Expression::Kind::Dereference && !e.callee);
    if (e.kind == Expression::Kind::Path)
        local = e.local;
    else if (is_part && e.left->adjustment == Adjustment::None)
        local = place_of(program, *e.left, e.peeled, steps);
    if (!local)
        return nullptr;
    if (is_part)
        steps.push_back({.is_dereference = e.kind != Expression::Kind::Field,
                         .field = e.field,
                         .type = e.type});
    Type *t = TypeTable::known(e.type);
    for (uint32_t i = 0; i < peeled; i++) {
        if (program.is_box(*t))
            t = TypeTable::known(t->arguments[0]);
        else
            t = TypeTable::known(t->element);
        steps.push_back({.is_dereference = true, .type = t});
    }
    return local;
}

bool CaptureWalk::leaves_part(Type *t,
                              const OwnedArray<const Pattern *> &patterns)
{
    t = TypeTable::known(t);
    OwnedArray<const Pattern *> parts;
    bool is_enum = false;
    for (const Pattern *p : patterns) {
        if (p->kind == Pattern::Kind::Or) {
            for (const Pattern *alternative : p->alternatives)
                parts.push_back(alternative);
            continue;
        }
        if (p->kind == Pattern::Kind::Binding && p->binds_reference &&
            !closure->closure->expression->is_move)
            continue;
        if (p->peeled ||
            (p->kind != Pattern::Kind::Wildcard && p->fields.empty()))
            return false;
        is_enum = is_enum || (p->variant && t->adt->is_enum);
        if (p->kind != Pattern::Kind::Wildcard)
            parts.push_back(p);
    }
    if (parts.empty())
        return program.is_dropped(t);
    /* (which variant it is, is asked of the whole) */
    if (is_enum || t->is(Type::Kind::Array))
        return false;
    uint32_t count = t->arguments.count;
    if (t->is(Type::Kind::Adt))
        count = t->adt->variants[0].fields.count;
    for (uint32_t i = 0; i < count; i++) {
        OwnedArray<const Pattern *> fields;
        for (const Pattern *p : parts) {
            if (p->kind == Pattern::Kind::Or)
                return false;
            for (const FieldPattern &f : p->fields)
                if (f.position == i)
                    fields.push_back(f.pattern);
        }
        Type *field = nullptr;
        if (t->is(Type::Kind::Adt))
            field = program.field_type(t, t->adt->variants[0], i);
        else
            field = t->arguments[i];
        if (leaves_part(field, fields))
            return true;
    }
    return false;
}

/* a pattern takes parts of a place, and the closure has the whole */
void CaptureWalk::require_whole(const Expression *matched, Use use,
                                const OwnedArray<const Pattern *> &patterns)
{
    if (moves || takes_variables() ||
        (use != Use::Move && !closure->closure->expression->is_move) ||
        !is_place(matched) || !leaves_part(matched->type, patterns))
        return;
    OwnedArray<PlaceStep> steps;
    const Local *local = place_of(program, *matched, 0, steps);
    if (local && !is_own(*local))
        program.unit.unsupported(matched->at,
                                 "a closure's pattern that leaves a part with "
                                 "a destructor");
}

/* S { a: 1, ..base } uses base's other fields alone */
void CaptureWalk::capture_base(Expression *e)
{
    OwnedArray<PlaceStep> steps;
    Local *local = nullptr;
    if (!moves && e->left->is_whole())
        local = place_of(program, *e->left, 0, steps);
    if (!local || is_own(*local)) {
        place(e->left, Use::Move);
        return;
    }
    mention(local, e->left->at);
    Type *t = TypeTable::known(e->type);
    bool is_used = false;
    for (uint32_t i = 0; i < e->variant->fields.count; i++) {
        bool is_given = false;
        for (const FieldValue &f : e->fields)
            is_given = is_given || f.name == e->variant->fields[i].name;
        if (is_given)
            continue;
        is_used = true;
        Type *of = program.field_type(t, *e->variant, i);
        Use use = Use::Move;
        if (is_copy(of))
            use = Use::Read;
        steps.push_back({.field = i, .type = of});
        capture(local, steps.data(), steps.size(), use, e->left->at);
        steps.pop_back();
    }
    if (!is_used)
        place(e->left, Use::Read);
}

bool CaptureWalk::is_place(const Expression *e)
{
    switch (e->kind) {
    case Expression::Kind::Path:
        return e->local != nullptr;
    case Expression::Kind::Field:
        return e->peeled || is_place(e->left);
    case Expression::Kind::Index:
    case Expression::Kind::Dereference:
        return true;
    default:
        return false;
    }
}

void CaptureWalk::through(Expression *e, uint32_t peeled, Use use)
{
    if (!moves && e->adjustment == Adjustment::None) {
        OwnedArray<PlaceStep> steps;
        if (Local *local = place_of(program, *e, peeled, steps)) {
            capture(local, steps.data(), steps.size(), use, e->at);
            return;
        }
    }
    if (!peeled) {
        part(e, use);
        return;
    }
    /* (what a shared reference leads to is only read; what is moved from
       there is copied) */
    const Type *t = TypeTable::known(e->type);
    for (uint32_t i = 0; i < peeled; i++) {
        if (!t->is_mutable)
            use = Use::Read;
        t = TypeTable::known(t->element);
    }
    part(e, std::min(use, Use::Write));
}

/* ... of a place that is not a variable's */
void CaptureWalk::part(Expression *e, Use use)
{
    if (e->adjustment != Adjustment::None || !is_place(e)) {
        value(e);
        return;
    }
    switch (e->kind) {
    case Expression::Kind::Path:
        return;
    case Expression::Kind::Field:
        through(e->left, e->peeled, use);
        return;
    case Expression::Kind::Index:
        if (e->callee) {
            through(e->left, e->peeled, std::min(use, Use::Write));
            value(e->right);
            return;
        }
        through(e->left, e->peeled, use);
        for (Expression *part : {e->right, e->right->left, e->right->right})
            if (part && part->kind != Expression::Kind::Range &&
                (part == e->right || e->right->kind == Expression::Kind::Range))
                value(part);
        return;
    default: {
        if (e->callee) {
            /* (deref_mut is called where it is written to) */
            through(e->left, e->peeled, std::min(use, Use::Write));
            return;
        }
        const Type *t = TypeTable::known(e->left->type);
        for (uint32_t i = 0; i < e->peeled; i++)
            t = TypeTable::known(t->element);
        if (program.is_box(*t))
            through(e->left, e->peeled, use);
        else
            through(e->left, 1, use);
        return;
    }
    }
}

/* how a pattern uses what it matches */
Use CaptureWalk::pattern_use(const Pattern *p)
{
    Use use = Use::Read;
    if (p->kind == Pattern::Kind::Binding) {
        const Type *t = TypeTable::known(p->local->type);
        if (p->binds_reference && t->is_mutable)
            use = Use::Write;
        else if (!p->binds_reference && !is_copy(p->local->type))
            use = Use::Move;
    }
    if (p->element)
        use = std::max(use, pattern_use(p->element));
    for (const FieldPattern &f : p->fields)
        use = std::max(use, pattern_use(f.pattern));
    for (const Pattern *alternative : p->alternatives)
        use = std::max(use, pattern_use(alternative));
    /* (what is behind a reference stays there) */
    if (p->peeled || p->kind == Pattern::Kind::Reference || p->callee)
        use = std::min(use, Use::Write);
    return use;
}

void CaptureWalk::condition_pattern(Expression *matched, Pattern *p)
{
    if (moves)
        moves->matched.push_back({.value = matched, .pattern = p});
    OwnedArray<const Pattern *> patterns;
    patterns.push_back(p);
    capture_matched(matched, patterns);
}

void CaptureWalk::capture_parts(Local *local, OwnedArray<PlaceStep> &steps,
                                const Pattern *p, Location at)
{
    if (takes_nothing(p))
        return;
    if (p->kind == Pattern::Kind::Or && !p->peeled) {
        for (const Pattern *alternative : p->alternatives)
            capture_parts(local, steps, alternative, at);
        return;
    }
    if (!is_apart(p)) {
        capture(local, steps.data(), steps.size(), pattern_use(p), at);
        return;
    }
    Type *t = TypeTable::known(p->type);
    for (const FieldPattern &f : p->fields) {
        Type *of = nullptr;
        if (t->is(Type::Kind::Adt))
            of = program.field_type(t, t->adt->variants[0], f.position);
        else
            of = t->arguments[f.position];
        steps.push_back({.field = f.position, .type = of});
        capture_parts(local, steps, f.pattern, at);
        steps.pop_back();
    }
}

void CaptureWalk::capture_matched(Expression *matched,
                                  const OwnedArray<const Pattern *> &patterns)
{
    Use use = Use::Read;
    bool is_used = false, has_choice = false;
    for (const Pattern *p : patterns) {
        use = std::max(use, pattern_use(p));
        is_used = is_used || !takes_nothing(p);
        has_choice = has_choice || has_alternatives(p);
    }
    OwnedArray<PlaceStep> steps;
    Local *local = nullptr;
    if (!moves && matched->is_whole())
        local = place_of(program, *matched, 0, steps);
    if (local && !is_own(*local))
        mention(local, matched->at);
    if (local && !is_used && !patterns.empty())
        return;
    const bool is_moved =
        use == Use::Move || (local && closure->closure->expression->is_move);
    if (local && (!is_moved || !has_choice)) {
        if (!is_own(*local) && has_choice)
            parted.push_back({.local = local,
                              .steps = program.unit.pool.list(steps),
                              .use = use,
                              .at = matched->at});
        for (const Pattern *p : patterns)
            capture_parts(local, steps, p, matched->at);
        return;
    }
    require_whole(matched, use, patterns);
    place(matched, use);
}

void CaptureWalk::block(const Block *b)
{
    for (const Statement &s : b->statements) {
        if (s.value && s.pattern)
            condition_pattern(s.value, s.pattern);
        else if (s.value)
            value(s.value);
        if (s.otherwise)
            block(s.otherwise);
    }
    if (b->tail)
        value(b->tail);
}

/* e evaluated for its value */
void CaptureWalk::value(Expression *e)
{
    if (is_place(e)) {
        note(e);
        const Adjustment how = e->adjustment;
        Use lent = Use::Write;
        if (is_adjusted_to_shared(*e))
            lent = Use::Read;
        e->adjustment = Adjustment::None;
        if (e->is_reborrowed && TypeTable::known(e->type)->is(Type::Kind::Adt))
            place(e, Use::Write);
        else if (how != Adjustment::Read && e->is_reborrowed)
            through(e, 1, lent);
        else if (how != Adjustment::Read && e->is_lent_again)
            through(e, 1, Use::Read);
        else if (how == Adjustment::Read)
            through(e, e->adjusted_count, Use::Read);
        else if (is_copy(e->type))
            place(e, Use::Read);
        else
            place(e, Use::Move);
        e->adjustment = how;
        return;
    }
    switch (e->kind) {
    case Expression::Kind::Closure:
        find_first(e->type);
        for (const Capture &c : TypeTable::known(e->type)->closure->captures) {
            Use use = c.use;
            if (!c.is_reference && !is_copy(c.type))
                use = Use::Move;
            else if (!c.is_reference)
                use = Use::Read;
            capture(c.local, c.steps.items, c.steps.count, use, c.at);
            if (moves && !c.is_reference && program.is_dropped(c.type))
                moves->captured.push_back({.capture = &c, .at = e->at});
        }
        return;
    case Expression::Kind::Borrow:
        if (e->is_mutable)
            place(e->left, Use::Write);
        else
            place(e->left, Use::Read);
        return;
    case Expression::Kind::Binary:
        if (operator_compares(e->op)) {
            place(e->left, Use::Read);
            place(e->right, Use::Read);
            return;
        }
        break;
    case Expression::Kind::Assign:
        value(e->right);
        if (!e->field)
            place(e->left, Use::Write);
        return;
    case Expression::Kind::CompoundAssign:
        value(e->right);
        place(e->left, Use::Write);
        return;
    case Expression::Kind::Call: {
        for (Expression *item : e->items)
            value(item);
        if (e->variant)
            return;
        uint32_t peeled = 0;
        Type *t = TypeTable::known(e->left->type);
        while (t->is(Type::Kind::Reference)) {
            t = TypeTable::known(t->element);
            peeled++;
        }
        if (e->calls_by == Use::Move && !peeled)
            note(e->left);
        const Adjustment how = e->left->adjustment;
        e->left->adjustment = Adjustment::None;
        find_first(t);
        Use use = program.use_of_call(t);
        if (use == Use::Move && is_copy(t))
            use = Use::Read;
        through(e->left, peeled, use);
        e->left->adjustment = how;
        return;
    }
    case Expression::Kind::MethodCall: {
        Use use = Use::Move;
        if (e->borrows_mutable)
            use = Use::Write;
        else if (e->borrows || e->peeled)
            use = Use::Read;
        if (use == Use::Move)
            value(e->left);
        else
            through(e->left, e->peeled, use);
        for (Expression *item : e->items)
            value(item);
        return;
    }
    case Expression::Kind::Let: {
        if (moves)
            moves->matched.push_back({.value = e->left, .pattern = e->pattern});
        OwnedArray<PlaceStep> steps;
        Local *local = nullptr;
        if (!moves && e->left->is_whole())
            local = place_of(program, *e->left, 0, steps);
        if (local && !is_own(*local))
            mention(local, e->left->at);
        /* (unlike the others it looks at the whole, whatever its pattern) */
        place(e->left, pattern_use(e->pattern));
        return;
    }
    case Expression::Kind::Match: {
        OwnedArray<const Pattern *> patterns;
        for (const Arm &arm : e->arms) {
            patterns.push_back(arm.pattern);
            if (moves)
                moves->matched.push_back(
                    {.value = e->left, .pattern = arm.pattern});
            if (arm.guard)
                value(arm.guard);
            value(arm.body);
        }
        capture_matched(e->left, patterns);
        return;
    }
    case Expression::Kind::Struct:
        /* (the fields that are not given are what is used of the base) */
        if (!e->left || !is_place(e->left))
            break;
        if (moves)
            moves->bases.push_back(e);
        capture_base(e);
        for (const FieldValue &f : e->fields)
            value(f.value);
        return;
    case Expression::Kind::Constant: /* (it has variables of its own) */
        return;
    case Expression::Kind::Repeat: /* (the count is a constant) */
        value(e->left);
        return;
    default:
        break;
    }
    for (Expression *part : {e->left, e->right, e->third})
        if (part)
            value(part);
    for (Expression *item : e->items)
        value(item);
    for (const FieldValue &f : e->fields)
        value(f.value);
    if (e->block)
        block(e->block);
}

/* whether t is made of part, or a closure in it has taken one */
static bool is_made_of(Type *t, const Type *part)
{
    t = TypeTable::known(t);
    if (t == part)
        return true;
    if (!t->has_closure)
        return false;
    bool found = t->element && is_made_of(t->element, part);
    for (Type *argument : t->arguments)
        found = found || is_made_of(argument, part);
    if (t->is(Type::Kind::Closure))
        for (const Capture &capture : t->closure->captures)
            found = found || is_made_of(capture.type, part);
    return found;
}

void CaptureWalk::run()
{
    ClosureType &c = *closure->closure;
    for (Type *&t : c.parameters)
        t = program.types.resolve(t, true);
    c.result = program.types.resolve(c.result, true);
    c.yielded = program.types.resolve(c.yielded, true);
    c.resumed = program.types.resolve(c.resumed, true);
    c.use = Use::Read;
    value(c.expression->left);
    c.use = std::min(c.use, c.most);
    if (c.is_most && !c.expression->left->has_parameters_of)
        c.use = c.most;
    OwnedArray<Capture> captures;
    for (const Capture &used : found)
        append_capture(used, captures);
    for (const Capture &named : mentioned)
        append_capture(named, captures);
    /* (the parts are found from where one of them is: one that is moved into
       the closure is not beside the others) */
    for (const Capture &whole : parted) {
        uint32_t parts = 0;
        bool is_moved = false;
        for (const Capture &one : captures) {
            if (one.local != whole.local ||
                one.steps.count <= whole.steps.count ||
                common_steps(one, whole) != whole.steps.count)
                continue;
            parts++;
            is_moved = is_moved || one.use == Use::Move;
        }
        if (parts > 1 && is_moved)
            append_capture(whole, captures);
    }
    bool holds_itself = false;
    for (Capture &capture : captures) {
        capture.held = capture.local;
        Type *t = capture.local->type;
        if (!capture.steps.empty()) {
            t = program.types.resolve(
                capture.steps[capture.steps.count - 1].type, true);
            capture.held = program.unit.pool.make<Local>();
            *capture.held = {.name = capture.local->name,
                             .at = capture.local->at,
                             .type = t,
                             .closure = capture.local->closure};
        }
        capture.is_reference = !c.expression->is_move &&
                               !capture.local->is_moved_in &&
                               capture.use != Use::Move;
        /* (the call that made it is over when it runs) */
        if (c.expression->has_parameters_of &&
            capture.local->closure == c.outer)
            capture.is_reference = false;
        capture.type = t;
        if (capture.is_reference)
            capture.type =
                program.types.reference(t, capture.use == Use::Write);
        holds_itself = holds_itself || is_made_of(capture.type, closure);
    }
    const Type *body = program.checker->own_body();
    if (holds_itself && body && !body->function->opaques.empty()) {
        program.unit.error(body->function->result->at, "E0720",
                           "cannot resolve opaque type");
        captures.clear();
    } else if (holds_itself) {
        program.unit.error(c.expression->at, "E0308",
                           "mismatched types: a closure type of infinite size");
        captures.clear();
    }
    c.captures = program.unit.pool.list(captures);
    c.has_captures = true;
    if (takes_variables() && program.unit.may_deny(Lint::NewerCaptures)) {
        OwnedArray<Capture> least;
        for (const Capture &used : newer)
            append_capture(used, least);
        check_newer_captures(program, *c.expression, c.captures, least);
    }
    /* (one that is called once is gone when what it made runs) */
    const Expression &made = *c.expression->left;
    if (made.has_parameters_of && c.use == Use::Move) {
        find_first(made.type);
        ClosureType &inner = *TypeTable::known(made.type)->closure;
        inner.captures = program.captures_of_once(closure, inner);
    }
}

/* what of the closure's the coroutine that a call of it makes has, if the
   call takes the closure: all, and the parameters */
List<Capture> Program::captures_of_once(const Type *closure,
                                        const ClosureType &made)
{
    OwnedArray<Capture> all;
    for (const Capture &capture : closure->closure->captures)
        all.push_back(capture);
    for (const Capture &capture : made.captures)
        if (capture.local->closure == closure)
            all.push_back(capture);
    return unit.pool.list(all);
}

Type *Program::once_made(Type *closure)
{
    ClosureType &c = *closure->closure;
    Type *made = TypeTable::known(c.result);
    if (!c.expression->left->has_parameters_of || !c.is_erased ||
        c.use == Use::Move)
        return made;
    if (c.once)
        return c.once;
    bool borrows = false;
    for (const Capture &capture : made->closure->captures) {
        borrows = borrows || (capture.is_reference && capture.use != Use::Read);
        for (const Capture &from : c.captures)
            borrows = borrows || (capture.is_reference && !from.is_reference &&
                                  from.local == capture.local &&
                                  !from.type->is(Type::Kind::Reference));
    }
    c.once = made;
    if (borrows) {
        ClosureType once = *made->closure;
        once.captures = captures_of_once(closure, once);
        once.is_made = false;
        once.is_once = true;
        c.once = types.closure(once);
    }
    return c.once;
}

void find_moves(Program &program, Expression *e, const Block *block,
                MovedPlaces &out)
{
    CaptureWalk(program, out).run(e, block);
}

void Checker::find_captures()
{
    for (Type *closure_made : closures)
        if (!closure_made->closure->has_captures)
            CaptureWalk(program, closure_made).run();
}

/* a closure that captures is no fn pointer; one that changes what it captures
   is called where it may be */
void Checker::finish_closure_use(Expression *e)
{
    if (e->adjustment == Adjustment::FunctionValue &&
        e->type->is(Type::Kind::Closure) &&
        !e->type->closure->captures.empty()) {
        mismatch(e->at, e->adjusted, e->type);
        return;
    }
    if (e->adjustment == Adjustment::Unsize) {
        Type *object = e->adjusted, *f = e->type;
        /* (what the one pointer in a Pin<Box<dyn A>> is to) */
        while (object->is(Type::Kind::Adt) && f->is(Type::Kind::Adt) &&
               object->adt == f->adt) {
            object = TypeTable::known(object->arguments[0]);
            f = TypeTable::known(f->arguments[0]);
        }
        if (object->is(Type::Kind::Reference) ||
            object->is(Type::Kind::Pointer)) {
            object = TypeTable::known(object->element);
            f = TypeTable::known(f->element);
        }
        if (object->is(Type::Kind::Object) && object->trait &&
            f->is(Type::Kind::Closure)) {
            const TraitRef wanted = program.principal_of(*object, f);
            if (program.satisfies(wanted, false) == Match::None)
                unsatisfied(e->at, {.trait = wanted});
        }
    }
    if (e->kind != Expression::Kind::Call || e->variant || e->callee ||
        e->more().async_call)
        return;
    uint32_t count = 0;
    Type *f = peel(e->left->type, count);
    const auto given = static_cast<int>(e->items.count);
    e->calls_by = program.use_of_call(f, given);
    /* (one known to be FnOnce alone: each call is of a copy of its own) */
    e->copies_callee = !count && !f->is_open() && e->calls_by == Use::Move &&
                       program.is_copy(f);
    if (!count && is_place(e->left) && e->calls_by == Use::Write)
        require_mutable(e->left, e->left->at, false);
}

} // namespace rust

} // extern "C++"
