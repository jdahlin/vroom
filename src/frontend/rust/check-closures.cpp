/*
 * check-closures.cpp: closures: their parameters by what they are used for,
 * and how they use the variables around them (reference.expressions.closure,
 * .types.closure).
 *
 * A closure captures a whole variable, where Rust 2021 captures the fields it
 * uses: without borrow checks and destructors only the closure's size tells.
 */
#include "checker.h"

namespace rust
{

/* ---- the closure's type ---- */

/* e's type in the instance being checked: the same one if that is checked
   again (Program::hidden_type) */
Type *Checker::closure_type(Expression *e)
{
    for (Type *t = e->closure_types; t; t = t->closure->next)
        if (t->closure->in == checked)
            return t;
    e->closure_types = types.closure({.expression = e,
                                      .in = checked,
                                      .constant = checked_constant,
                                      .outer = closure,
                                      .number = closures.size(),
                                      .next = e->closure_types});
    return e->closure_types;
}

/* what a bound of calls among `bounds`, written in `in`, says a closure that
   is `of` takes and returns */
bool Checker::expects_call(const List<Path *> &bounds, Type *of,
                           const Environment &in, SignatureTypes &out)
{
    for (const Path *bound : bounds) {
        const Trait *t = unit.trait_of_path(*bound);
        if (!t || t->marker != Marker::Callable)
            continue;
        TraitRef wanted = program.convert_trait(*bound, of, in, false);
        out.parameters = TypeTable::known(wanted.arguments[1])->arguments;
        for (const TypeBinding &binding : bound->last().bindings)
            out.result = program.convert(*binding.type, in);
        return true;
    }
    return false;
}

/* the same of all that is known of the type a closure is to be; false: nothing
   is */
bool Checker::expected_call(Type *expected, SignatureTypes &out)
{
    if (!expected)
        return false;
    expected = TypeTable::known(expected);
    if (expected->is(Type::Kind::Function)) {
        out = {.parameters = expected->arguments, .result = expected->element};
        return true;
    }
    if (expected->is(Type::Kind::Object) && expected->trait &&
        expected->trait->marker == Marker::Callable) {
        out = {.parameters =
                   TypeTable::known(expected->arguments[0])->arguments,
               .result = expected->arguments[1]};
        return true;
    }
    if (!expected->is_open())
        return false;
    for (const Hidden &h : hidden)
        if (TypeTable::known(h.type) == expected &&
            expects_call(h.syntax->bounds, expected, environment, out))
            return true;
    for (size_t n = open_instances.size(); n-- > 0;) {
        Type *of = types.resolve(open_instances[n], false);
        const Environment in = program.environment_of(of);
        const uint32_t outer = in.outer.count;
        for (uint32_t i = 0; i < outer + in.inner.count; i++) {
            const Generic *g = nullptr;
            if (i < outer)
                g = &in.outer[i];
            else
                g = &in.inner[i - outer];
            if (TypeTable::known(in.arguments[i]) == expected &&
                expects_call(g->bounds, expected, in, out))
                return true;
        }
        for (const Generics *generics : {&in.outer, &in.inner})
            for (const Predicate &p : generics->predicates)
                if (TypeTable::known(program.convert(*p.type, in)) ==
                        expected &&
                    expects_call(p.bounds, expected, in, out))
                    return true;
    }
    return false;
}

Type *Checker::check_closure(Expression *e, Type *expected)
{
    Type *made = closure_type(e);
    ClosureType &c = *made->closure;
    closures.append(made);
    c.has_captures = false;
    c.captures = {};
    SignatureTypes wanted;
    if (!expected_call(expected, wanted) ||
        wanted.parameters.count != e->parameters.count)
        wanted = {};
    Type *outer_result = result, *outer_closure = closure;
    OpenLoop *outer_loops = loops;
    const size_t outer_scope = scope.size();
    const bool was_ended = ended, was_alternative = in_alternative;
    const size_t outer_pattern = pattern_scope;
    loops = nullptr;
    ended = in_alternative = false;
    closure = made;
    pattern_scope = outer_scope;
    OwnedArray<Type *> parameters;
    for (uint32_t i = 0; i < e->parameters.count; i++) {
        const Parameter &p = e->parameters[i];
        Type *t = nullptr;
        if (p.type)
            t = program.convert(*p.type, environment);
        /* (one that disagrees is reported by the bound) */
        if (t && wanted.parameters.count)
            static_cast<void>(types.unify(t, wanted.parameters[i]));
        if (!t && wanted.parameters.count)
            t = wanted.parameters[i];
        if (!t)
            t = types.unknown();
        parameters.append(t);
        check_pattern(p.pattern, t, Binding::Value);
        irrefutable.append(p.pattern);
    }
    c.parameters = unit.pool.list(parameters);
    result = wanted.result;
    if (e->annotation)
        result = program.convert(*e->annotation, environment);
    if (!result)
        result = types.unknown();
    c.result = result;
    demand(e->left, result);
    result = outer_result;
    closure = outer_closure;
    loops = outer_loops;
    ended = was_ended;
    in_alternative = was_alternative;
    pattern_scope = outer_pattern;
    scope.resize(outer_scope);
    return made;
}

/* `|| panic!()`: nothing says what it returns */
void Checker::settle_results()
{
    for (const Type *t : closures) {
        const ClosureType &c = *t->closure;
        if (TypeTable::known(c.result)->is_open() &&
            TypeTable::known(c.expression->left->type)->is(Type::Kind::Never))
            static_cast<void>(types.unify(c.result, types.unit_type));
    }
}

/* ---- what it captures ---- */

/* goes through a closure's body for the variables it uses that are not its
   own, and how */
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
    void capture(Local *local, Use use);
    /* e moves, if it is a place whose value has a destructor */
    void note(const Expression *e)
    {
        if (moves && e->adjustment == Adjustment::None &&
            program.needs_drop(e->type))
            moves->moved.append(e);
    }
    void value(Expression *e);
    void place(Expression *e, Use use);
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
    void condition_pattern(Expression *matched, const Pattern *p);
    Use pattern_use(const Pattern *p);
    static bool is_place(const Expression *e);

    Program &program;
    Type *closure = nullptr;
    MovedPlaces *moves = nullptr;
    struct Used {
        Capture capture;
        bool is_written = false;
        bool is_moved_whole = false;
    };
    OwnedArray<Used> found;
    bool in_field = false;
};

void CaptureWalk::find_first(Type *t)
{
    t = TypeTable::known(t);
    if (t->is(Type::Kind::Closure)) {
        if (!t->closure->has_captures && t != closure)
            CaptureWalk(program, t).run();
        return;
    }
    if (t->element)
        find_first(t->element);
    for (Type *argument : t->arguments)
        find_first(argument);
}

void CaptureWalk::capture(Local *local, Use use)
{
    if (moves)
        return;
    for (const Type *t = local->closure; t; t = t->closure->outer)
        if (t == closure)
            return;
    ClosureType &c = *closure->closure;
    c.use = std::max(c.use, use);
    Used *known = nullptr;
    for (Used &u : found)
        if (u.capture.local == local)
            known = &u;
    if (!known)
        known = &found.append({.capture = {.local = local, .use = use}});
    known->capture.use = std::max(known->capture.use, use);
    known->is_written = known->is_written || use == Use::Write;
    known->is_moved_whole =
        known->is_moved_whole || (use == Use::Move && !in_field);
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
    if (!peeled) {
        place(e, use);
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
    place(e, std::min(use, Use::Write));
}

/* e, a place if it is one, used so where it is */
void CaptureWalk::place(Expression *e, Use use)
{
    if (e->adjustment != Adjustment::None || !is_place(e)) {
        value(e);
        return;
    }
    switch (e->kind) {
    case Expression::Kind::Path:
        capture(e->local, use);
        return;
    case Expression::Kind::Field: {
        const bool outer = in_field;
        in_field = true;
        through(e->left, e->peeled, use);
        in_field = outer;
        return;
    }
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
    if (p->peeled || p->kind == Pattern::Kind::Reference)
        use = std::min(use, Use::Write);
    return use;
}

void CaptureWalk::condition_pattern(Expression *matched, const Pattern *p)
{
    if (moves)
        moves->matched.append({.value = matched, .pattern = p});
    place(matched, pattern_use(p));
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
    in_field = false;
    if (is_place(e)) {
        note(e);
        const Adjustment how = e->adjustment;
        e->adjustment = Adjustment::None;
        if (how != Adjustment::Read && e->is_reborrowed)
            through(e, 1, Use::Write);
        else if (how == Adjustment::Read || is_copy(e->type))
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
            if (e->is_move && !is_copy(c.local->type))
                use = Use::Move;
            else if (e->is_move)
                use = Use::Read;
            capture(c.local, use);
            if (moves && !c.is_reference && program.needs_drop(c.type))
                moves->captured.append({.local = c.local, .at = e->at});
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
    case Expression::Kind::Let:
        condition_pattern(e->left, e->pattern);
        return;
    case Expression::Kind::Match: {
        Use use = Use::Read;
        for (const Arm &arm : e->arms) {
            if (moves)
                moves->matched.append(
                    {.value = e->left, .pattern = arm.pattern});
            use = std::max(use, pattern_use(arm.pattern));
            if (arm.guard)
                value(arm.guard);
            value(arm.body);
        }
        place(e->left, use);
        return;
    }
    case Expression::Kind::Struct:
        /* (the fields that are not given are what is used of the base) */
        if (!moves || !e->left || !is_place(e->left))
            break;
        moves->bases.append(e);
        place(e->left, Use::Move);
        for (const FieldValue &f : e->fields)
            value(f.value);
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

void CaptureWalk::run()
{
    ClosureType &c = *closure->closure;
    for (Type *&t : c.parameters)
        t = program.types.resolve(t, true);
    c.result = program.types.resolve(c.result, true);
    c.use = Use::Read;
    value(c.expression->left);
    OwnedArray<Capture> captures;
    for (const Used &used : found) {
        Capture capture = used.capture;
        /* (the fields not moved would be the closure's own) */
        if (capture.use == Use::Move && used.is_written &&
            !used.is_moved_whole && !c.expression->is_move)
            program.unit.unsupported(c.expression->at,
                                     "a closure that moves a part of a "
                                     "variable and writes to another");
        Type *t = capture.local->type;
        capture.is_reference =
            !c.expression->is_move && capture.use != Use::Move;
        capture.type = t;
        if (capture.is_reference)
            capture.type =
                program.types.reference(t, capture.use == Use::Write);
        captures.append(capture);
    }
    c.captures = program.unit.pool.list(captures);
    c.has_captures = true;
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
    if (e->kind != Expression::Kind::Call || e->variant || e->callee)
        return;
    uint32_t count = 0;
    Type *f = peel(e->left->type, count);
    e->calls_by = program.use_of_call(f);
    /* (one known to be FnOnce alone: each call is of a copy of its own) */
    e->copies_callee = !count && !f->is_open() && e->calls_by == Use::Move &&
                       program.is_copy(f);
    if (!count && is_place(e->left) && program.use_of_call(f) == Use::Write)
        require_mutable(e->left, e->left->at);
}

} // namespace rust
