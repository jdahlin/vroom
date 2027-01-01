/*
 * check-coroutines.cpp: `.await` and `yield`
 * (reference.expressions.await).
 */
module;

module rust;

import :internal;
import :check;

extern "C++" {

namespace rust
{

/* match IntoFuture::into_future(e) { mut f => loop { match poll(f) {
   Ready(v) => break v, Pending => yield } } } */
Type *Checker::check_await(Expression *e)
{
    Type *t = settled(check(e->left, nullptr));
    Coroutine in = Coroutine::None;
    if (closure)
        in = closure->closure->coroutine;
    if (closure)
        closure->closure->stops++;
    if (in != Coroutine::Async && in != Coroutine::AsyncGen)
        unit.error(e->at, "E0728",
                   "`await` is only allowed inside `async` functions and "
                   "blocks");
    if (e->more().helpers[0])
        e->add_more(unit.pool).helpers[0] = nullptr;
    if (t->is(Type::Kind::Unknown)) {
        needs_annotation(*e->left);
        return types.unknown();
    }
    const Trait *future = program.future_trait;
    if (program.into_future_trait && !program.satisfies(t, *future) &&
        program.satisfies(t, *program.into_future_trait)) {
        e->add_more(unit.pool).helpers[0] =
            instance(program.method_of(*program.into_future_trait, 0, t));
        t = settled(program.signature_of(e->more().helpers[0]).result);
    }
    if (!future || !program.satisfies(t, *future)) {
        Spelled spelled(types, t);
        unit.error(e->left->at, "E0277", "`%s` is not a future",
                   spelled.c_str());
        return types.unknown();
    }
    e->callee = instance(program.method_of(*future, 0, t));
    /* (poll's result is a Poll of the value) */
    Type *poll = settled(program.signature_of(e->callee).result);
    return poll->arguments[0];
}

Type *Checker::check_yield(Expression *e)
{
    Coroutine in = Coroutine::None;
    if (closure)
        in = closure->closure->coroutine;
    if (in == Coroutine::None || in == Coroutine::Async) {
        unit.error(e->at, "E0627",
                   "`yield` expression outside of coroutine literal");
        if (e->left)
            check(e->left, nullptr);
        return types.unknown();
    }
    ClosureType &c = *closure->closure;
    c.stops++;
    if (e->left)
        demand(e->left, c.yielded);
    else if (!types.unify(types.unit_type, c.yielded))
        mismatch(e->at, c.yielded, types.unit_type);
    return c.resumed;
}

} // namespace rust

} // extern "C++"
