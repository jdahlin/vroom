/*
 * lower-coroutines.cpp: `async` and `gen` blocks and coroutines, whose body
 * can stop in the middle.
 *
 * A coroutine's value is what it captures, a number that says where it goes
 * on, and what its body needs behind the place where it stopped.  Its body is
 * one function,
 *
 *     fn(frame, given, out, how)
 *
 * that runs it to the next stop: `given` is a future's Context, or where the
 * value is that a coroutine is resumed with, and at `out` it writes what the
 * trait's function returns.  To drop the value is to run it with How::Drops:
 * where it had stopped it drops what is there, and ends.  With #![feature
 * (async_drop)] an async body waits for the destructors that are async, and so
 * it may stop in one; How::DropsAwaiting has it do so while it is dropped.  The
 * destructor of a T is then the future that async_drop_in_place::<T>() makes,
 * whose body is made here (drop_in_place).  The body is lowered
 * as any other; vir::coroutine_split() finds what it keeps, so its size is
 * known once it is made (Program::lay_out_coroutine).
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <utility>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

namespace state
{
/* nothing of it has run; it has ended; it runs, or panicked */
static constexpr uint32_t New = 0, Ended = 1, Running = 2, Suspended = 3;
} // namespace state

void FunctionLowering::coroutine_signature(Signature &signature)
{
    /* (the last: where it is resumed, if it asks for that) */
    for (Scalar s :
         {Scalar::Ptr, Scalar::Ptr, Scalar::Ptr, Scalar::I32, Scalar::Ptr})
        signature.parameter(s, false);
}

/* ---- the body as a whole ---- */

void Program::lay_out_coroutine(Type *t, const List<FieldLayout> &captures,
                                Layout &made)
{
    ClosureType &c = *t->closure;
    constexpr uint32_t most_in_byte = 256, most_in_two = 65536;
    c.placed = captures;
    uint32_t size = 1;
    if (c.stops + state::Suspended > most_in_byte)
        size = 2;
    /* (how many destructors it waits for is not known) */
    if (c.stops + state::Suspended > most_in_two || awaits_drops(c))
        size = 4;
    c.state = (made.size + size - 1) & ~uint64_t{size - 1};
    c.state_scalar = Scalar::U8;
    if (size == 2)
        c.state_scalar = Scalar::U16;
    else if (size == 4)
        c.state_scalar = Scalar::U32;
    vir::CoroutineFrame frame{.state = c.state,
                              .state_size = size,
                              .first_suspended = state::Suspended,
                              .running = state::Running,
                              .size = c.state + size,
                              .align = std::max<uint32_t>(made.align, size)};
    VCHECK(lowering);
    lowering->make_coroutine(t, frame);
    made.size = frame.size;
    made.align = frame.align;
}

/* what a coroutine whose body is being made is, as far as is known in that
   body: Box::pin(f()) in f.  Its size is found by making the body, so it is
   made twice then: the first time only for the size, which a value of the
   coroutine's own type does not change unless it is kept in it */
const Layout &Program::assumed_layout(const Type &t)
{
    size_t n = open_coroutines.size() - 1;
    while (open_coroutines[n].type != &t)
        n--;
    OpenCoroutine &c = open_coroutines[n];
    if (!c.assumed) {
        constexpr uint32_t word = 8;
        c.assumed = unit.pool.make<Layout>();
        *c.assumed = {.size = t.closure->state + word, .align = word};
        c.laid = laid.size();
        c.tables = lowering->table_count();
    }
    if (!c.is_found && (!first_assumed || *first_assumed > n))
        first_assumed = n;
    return *c.assumed;
}

Layout *Program::coroutine_layout(Type *t)
{
    const size_t n = open_coroutines.size();
    if (!n)
        laid.clear();
    open_coroutines.push_back({.type = t});
    Layout *made = laid_out(t);
    const OpenCoroutine c = open_coroutines[n];
    if (c.assumed && !has_infinite_type) {
        /* (what was laid out since then may have it in it) */
        for (size_t i = c.laid; i < laid.size(); i++)
            laid[i]->layout = nullptr;
        laid.resize(c.laid);
        lowering->forget_tables(c.tables);
        if (first_assumed && *first_assumed == n)
            first_assumed.reset();
        made->niche = niche_of(t, *made);
        *c.assumed = *made;
        open_coroutines[n].is_found = true;
        made = laid_out(t);
        if (made->size != c.assumed->size || made->align != c.assumed->align) {
            const Expression &e = *t->closure->expression;
            if (e.is_whole_body && t->closure->in)
                unit.error(t->closure->in->function->at, "E0733",
                           "recursion in an async fn requires boxing");
            else
                unit.error(e.at, "E0733",
                           "recursion in an async block requires boxing");
            has_infinite_type = true;
        }
    }
    open_coroutines.resize(n);
    return made;
}

void CrateLowering::make_coroutine(Type *coroutine, vir::CoroutineFrame &frame)
{
    ClosureType &c = *coroutine->closure;
    /* (there is no object after an error, and what it awaits may be of a type
       that is not known then) */
    if (program.unit.errors)
        return;
    const vir::ContextScope inner;
    const Type *outer = instance;
    if (c.in) {
        Function &f = *c.in->function;
        if (f.checked_for != c.in || f.prepared_for != c.in) {
            if (f.is_being_made) {
                program.unit.unsupported(c.expression->at,
                                         "a coroutine of another instance of "
                                         "the function around it");
                return;
            }
            Checker other(program);
            if (!other.check_function(c.in))
                return;
            called_symbol(c.in);
        }
        note_asker(c.in);
        instance = c.in;
    }
    /* (the function around it may be in the middle of being made: its
       variables are where they are) */
    OwnedArray<Local> saved;
    for (const Capture &capture : c.captures)
        saved.push_back(*capture.held);
    c.is_made = true;
    lower_body(coroutine, closure_symbol(coroutine), Role::Coroutine, {},
               c.expression->at, &frame);
    for (uint32_t i = 0; i < c.captures.count; i++)
        *c.captures[i].held = saved[i];
    instance = outer;
}

void FunctionLowering::set_state(uint32_t state)
{
    const ClosureType &c = *instance->closure;
    store_scalar(c.state_scalar,
                 b.offset(resumption.frame, static_cast<int64_t>(c.state)),
                 b.integer(vir::Type::I32, state));
}

/* what the trait's function that runs it returns */
Type *FunctionLowering::resumed_type(Type *coroutine)
{
    const Trait *t = program.future_trait;
    if (coroutine->closure->coroutine == Coroutine::Gen)
        t = program.iterator_trait;
    else if (coroutine->closure->coroutine == Coroutine::AsyncGen)
        t = program.async_iterator_trait;
    OwnedArray<Type *> arguments;
    arguments.push_back(coroutine);
    if (coroutine->closure->coroutine == Coroutine::Yielding) {
        t = program.coroutine_trait;
        arguments.push_back(coroutine->closure->resumed);
    }
    Type *definition =
        types.definition(t->functions[0], unit.pool.list(arguments));
    return program.lowered_signature(definition).result;
}

void FunctionLowering::run_coroutine()
{
    const ClosureType &c = *instance->closure;
    result = c.result;
    resumption.frame = b.parameter(0, Scalar::Ptr);
    resumption.given = b.parameter(1, Scalar::Ptr);
    resumption.out = b.parameter(2, Scalar::Ptr);
    resumption.how = b.parameter(3, Scalar::I32);
    if (program.is_tracked_closure(*instance))
        caller = b.parameter(4, Scalar::Ptr);
    resumption.type = resumed_type(instance);
    captured = &c.captures;
    const Value now =
        load_scalar(c.state_scalar,
                    b.offset(resumption.frame, static_cast<int64_t>(c.state)));
    Label begins = b.label(), over = b.label();
    b.branch_if(b.compare(Compare::Eq, now,
                          b.integer(vir::Type::I32, state::New), false),
                begins, over);

    b.place(over);
    awaits_drops = program.awaits_drops(c);
    Label ends = b.label(), again = b.label();
    b.branch_if(is_dropping(), ends, again);
    b.place(again);
    const char *ended = "coroutine resumed after completion";
    const char *panicked = "coroutine resumed after panicking";
    if (c.coroutine == Coroutine::Async) {
        ended = "`async fn` resumed after completion";
        panicked = "`async fn` resumed after panicking";
    } else if (c.coroutine == Coroutine::AsyncGen) {
        panicked = "`async gen fn` resumed after panicking";
    } else if (c.coroutine == Coroutine::Gen) {
        panicked = "`gen fn` should just keep returning `None` after panicking";
    }
    const Value is_over = b.compare(
        Compare::Ne, now, b.integer(vir::Type::I32, state::Ended), false);
    panic_if(is_over, panicked);
    const bool drops_in_place = program.is_drop_in_place(c);
    if (c.coroutine == Coroutine::Gen || c.coroutine == Coroutine::AsyncGen ||
        drops_in_place)
        write_end({});
    else
        panic_if(b.integer(vir::Type::I32, 1), ended);
    if (!b.is_terminated())
        b.branch(ends);
    b.place(ends);
    b.return_void();

    b.place(begins);
    plan_moves(c.expression->left, nullptr);
    hold_captures(resumption.frame);
    Label drops = b.label(), runs = b.label();
    b.branch_if(is_dropping(), drops, runs);
    b.place(drops);
    /* (none of it has run: rustc waits for nothing then) */
    const bool awaited = std::exchange(awaits_drops, false);
    drop_scheduled(0, scheduled.size());
    awaits_drops = awaited;
    set_state(state::Ended);
    b.return_void();
    b.place(runs);
    set_state(state::Running);
    if (!c.parameters.empty()) {
        Type *t = c.parameters[0];
        const Value given = slot_of(t);
        store(t, given, load(t, resumption.given));
        bind_owned(c.expression->more().parameters[0].pattern, t, given);
    }
    if (drops_in_place) {
        drop_in_place();
        return_value({});
        return;
    }
    Value into;
    if (form_of(result) == Form::Memory)
        into = slot_of(result);
    const Value v = evaluate(c.expression->left, into);
    end_scope(0);
    return_value(v);
}

/* as run_closure, for a coroutine that has what the closure had */
void FunctionLowering::run_once(const SignatureTypes &signature)
{
    Expression *made = instance->closure->expression->left;
    Type *borrowing = made->type;
    makes_once = true;
    made->type = instance->closure->once;
    run_closure(signature);
    made->type = borrowing;
}

/* the trait's function */
void FunctionLowering::run_resuming(Type *definition,
                                    const SignatureTypes &signature)
{
    OwnedArray<Value> received;
    receive(signature, received);
    Type *coroutine = definition->arguments[0];
    program.layout_of(coroutine);
    current = definition->function->starts;
    Value from = b.integer(vir::Type::Ptr, 0);
    if (definition->function->parameters.count < received.size()) {
        caller = load_scalar(Scalar::Ptr, received[received.size() - 1]);
        received.pop_back();
    }
    if (program.is_tracked_closure(*coroutine))
        from = location();
    /* (a &mut to it, or a Pin of one) */
    std::array<Value, 5> given{load_scalar(Scalar::Ptr, received[0]),
                               {},
                               {},
                               b.integer(vir::Type::I32, 0),
                               from};
    given[1] = b.integer(vir::Type::Ptr, 0);
    if (coroutine->closure->coroutine == Coroutine::Yielding)
        given[1] = received[1];
    else if (received.size() > 1)
        given[1] = load_scalar(Scalar::Ptr, received[1]);
    given[2] = result_address;
    if (!given[2].id)
        given[2] = slot_of(result);
    given[3] = b.to_piece(given[3], Scalar::I32);
    Signature of_body;
    coroutine_signature(of_body);
    b.call(b.symbol_address(crate.closure_symbol(coroutine)), of_body,
           given.data(), given.size(), Scalar::I32, false);
    return_value(load(result, given[2]));
}

void FunctionLowering::run_dropped(Type *t, Value address, How how, Value out)
{
    program.layout_of(t);
    const Value none = b.integer(vir::Type::Ptr, 0);
    Value from = none, given_to_it = none;
    if (program.is_tracked_closure(*t))
        from = location();
    if (how == How::DropsAwaiting)
        given_to_it = resumption.given;
    const std::array<Value, 5> given{
        address, given_to_it, out,
        b.to_piece(b.integer(vir::Type::I32, static_cast<int64_t>(how)),
                   Scalar::I32),
        from};
    Signature of_body;
    coroutine_signature(of_body);
    b.unwind_to(unwinds_to());
    b.call(b.symbol_address(crate.closure_symbol(t)), of_body, given.data(),
           given.size(), Scalar::I32, false);
    b.unwind_to({});
}

void FunctionLowering::drop_coroutine(Type *t, Value address)
{
    run_dropped(t, address, How::Drops, b.integer(vir::Type::Ptr, 0));
}

/* ---- destructors that are waited for ---- */

/* the t at address, which Program::awaits_drop() */
void FunctionLowering::drop_awaiting(Type *t, Value address)
{
    const size_t outer = scheduled.size(), polls = slots.size();
    if (t->is_coroutine()) {
        /* (what ends this one meanwhile drops the rest of that one) */
        own(t, address);
        scheduled[outer].scope = UINT32_MAX;
        const Value waits = make_slot(1, 1);
        Label again = b.label(), stops = b.label(), done = b.label();
        b.branch(again);
        b.place(again);
        store_scalar(Scalar::Bool, waits, b.integer(vir::Type::I32, 0));
        run_dropped(t, address, How::DropsAwaiting, waits);
        b.branch_if(load_scalar(Scalar::Bool, waits), stops, done);
        b.place(stops);
        write_pending();
        suspend();
        b.branch(again);
        b.place(done);
        scheduled.resize(outer);
        release_slots(polls);
        return;
    }
    Type *made = types.definition(program.async_drop, unit.pool.list(&t, 1));
    Type *future = program.lowered_signature(made).result;
    const Value at = slot_of(future);
    const Value v = call_function(made, &address, at);
    if (v.id != at.id)
        store(future, at, v);
    wait_for_drop(future, at);
    release_slots(polls);
}

/* the future at `at`, a destructor's, runs to its end and is gone */
void FunctionLowering::wait_for_drop(Type *future, Value at)
{
    const size_t outer = scheduled.size();
    /* (it goes before all that is around what it drops) */
    if (own(future, at))
        scheduled[outer].scope = UINT32_MAX;
    wait_for(program.method_named(*program.future_trait, "poll", future), at);
    if (!future->is_coroutine()) {
        const bool awaited = std::exchange(awaits_drops, false);
        end_scope(outer);
        awaits_drops = awaited;
    }
    scheduled.resize(outer);
}

/* the body of async_drop_in_place::<T>(to_drop: &mut T): T's own destructor,
   and then those of its parts */
void FunctionLowering::drop_in_place()
{
    const ClosureType &c = *instance->closure;
    Type *t = c.in->arguments[0];
    /* (that of a type without a size is where the reference is) */
    Value address =
        b.offset(resumption.frame, static_cast<int64_t>(c.placed[0].offset));
    if (!program.unsized_tail(t))
        address = load_scalar(Scalar::Ptr, address);
    if (!program.awaits_drop(t) || t->is_coroutine()) {
        drop_at(t, address);
        return;
    }
    if (t->is(Type::Kind::Array)) {
        drop_elements(t->element, address, size_constant(0),
                      size_constant(t->length));
        return;
    }
    const size_t rest = leave({.type = t, .address = address});
    if (t->is(Type::Kind::Adt) &&
        program.satisfies(t, *program.async_drop_trait)) {
        Type *made = program.method_named(*program.async_drop_trait, "drop", t);
        const SignatureTypes signature = program.lowered_signature(made);
        /* (a Pin of a &mut) */
        const Value pinned = slot_of(signature.parameters[0]);
        store_scalar(Scalar::Ptr, pinned, address);
        const Value pin = load(signature.parameters[0], pinned);
        const Value at = slot_of(signature.result);
        const Value v = call_function(made, &pin, at);
        if (v.id != at.id)
            store(signature.result, at, v);
        wait_for_drop(signature.result, at);
    } else if (program.has_destructor(t)) {
        call_function(program.method_named(*program.drop_trait, "drop", t),
                      &address, {});
    }
    scheduled.resize(rest);
    drop_parts(t, address, nullptr);
}

/* ---- where it stops ---- */

/* t's variant with v, a `payload`, or with nothing, at `at` */
void FunctionLowering::write_variant(Type *t, uint32_t variant, Type *payload,
                                     Value v, Value at)
{
    if (payload) {
        const FieldLayout &field = program.layout_of(t).variants[variant][0];
        store(payload, b.offset(at, static_cast<int64_t>(field.offset)), v);
    }
    set_tag(t, t->adt->variants[variant], at);
}

/* enum Option { None, Some(T) }; Poll { Ready(T), Pending };
   CoroutineState { Yielded(Y), Complete(R) } */
void FunctionLowering::write_yielded(Type *payload, Value v)
{
    Type *t = resumption.type;
    switch (instance->closure->coroutine) {
    case Coroutine::Gen:
        write_variant(t, 1, payload, v, resumption.out);
        return;
    case Coroutine::AsyncGen: {
        const FieldLayout &field = program.layout_of(t).variants[0][0];
        write_variant(
            field.type, 1, payload, v,
            b.offset(resumption.out, static_cast<int64_t>(field.offset)));
        set_tag(t, t->adt->variants[0], resumption.out);
        return;
    }
    default:
        write_variant(t, 0, payload, v, resumption.out);
        return;
    }
}

void FunctionLowering::write_pending()
{
    if (is_ending) {
        store_scalar(Scalar::Bool, resumption.out,
                     b.integer(vir::Type::I32, 1));
        return;
    }
    write_variant(resumption.type, 1, nullptr, {}, resumption.out);
}

/* what it gives where it ends with v */
void FunctionLowering::write_end(Value v)
{
    Type *t = resumption.type;
    switch (instance->closure->coroutine) {
    case Coroutine::Gen:
        write_variant(t, 0, nullptr, {}, resumption.out);
        return;
    case Coroutine::AsyncGen: {
        const FieldLayout &field = program.layout_of(t).variants[0][0];
        write_variant(
            field.type, 0, nullptr, {},
            b.offset(resumption.out, static_cast<int64_t>(field.offset)));
        set_tag(t, t->adt->variants[0], resumption.out);
        return;
    }
    case Coroutine::Yielding:
        write_variant(t, 1, result, v, resumption.out);
        return;
    default:
        write_variant(t, 0, result, v, resumption.out);
        return;
    }
}

void FunctionLowering::finish_coroutine(Value v)
{
    if (result->is(Type::Kind::Never)) {
        b.trap();
        return;
    }
    write_end(v);
    set_state(state::Ended);
    b.return_void();
}

/* (of the call that runs it now: it is not to be kept from the one before) */
Value FunctionLowering::is_dropping()
{
    return b.from_piece(resumption.how, Scalar::I32);
}

Value FunctionLowering::is_run_for(How how)
{
    return b.compare(Compare::Eq, is_dropping(),
                     b.integer(vir::Type::I32, static_cast<int64_t>(how)),
                     false);
}

/* all there is where it has stopped, and it is over */
void FunctionLowering::drop_all()
{
    /* (in the middle of a destructor: that is finished before) */
    size_t outer = 0;
    while (outer < scheduled.size() && !scheduled[outer].rest)
        outer++;
    const size_t last = scheduled.size();
    OwnedArray<bool> was_gone;
    for (size_t i = outer; i < last; i++)
        was_gone.push_back(scheduled[i].is_gone);
    for (size_t i = last; i-- > outer;) {
        if (std::exchange(scheduled[i].is_gone, true))
            continue;
        if (scheduled[i].rest)
            finish_rest(*scheduled[i].rest);
        else if (scheduled[i].value)
            drop_owned(*scheduled[i].value);
    }
    drop_leaving(0, Leaves::Coroutine);
    set_state(state::Ended);
    b.return_void();
    for (size_t i = outer; i < last; i++)
        scheduled[i].is_gone = was_gone[i - outer];
}

/* it stops here, with what it gives at `out`, until it runs again */
void FunctionLowering::suspend()
{
    Label next = b.label();
    b.suspend(next);
    b.place(next);
    Label drops = b.label(), runs = b.label();
    if (is_ending) {
        b.branch_if(is_run_for(How::Drops), drops, runs);
    } else if (awaits_drops) {
        Label asked = b.label(), ends = b.label();
        b.branch_if(is_dropping(), asked, runs);
        b.place(asked);
        b.branch_if(is_run_for(How::DropsAwaiting), ends, drops);
        b.place(ends);
        is_ending = true;
        drop_all();
        is_ending = false;
    } else {
        b.branch_if(is_dropping(), drops, runs);
    }
    b.place(drops);
    const bool awaited = std::exchange(awaits_drops, false);
    drop_all();
    awaits_drops = awaited;
    b.place(runs);
    if (is_ending)
        panic_if(is_run_for(How::Runs), "`async fn` resumed after async drop");
}

Value FunctionLowering::evaluate_yield(Expression *e, Value into)
{
    Value v;
    if (e->left)
        v = evaluate(e->left);
    if (b.is_terminated())
        return anything(e->type, into);
    write_yielded(instance->closure->yielded, v);
    suspend();
    Type *t = e->type;
    if (instance->closure->coroutine != Coroutine::Yielding)
        return {};
    if (form_of(t) != Form::Memory)
        return load(t, resumption.given);
    if (!into.id)
        into = slot_of(t);
    store(t, into, resumption.given);
    return into;
}

/* `polls`, of the future at `future`, is called until it is ready; the Poll that
   says so */
Value FunctionLowering::wait_for(Type *polls, Value future)
{
    Label again = b.label(), ready = b.label(), waits = b.label();
    b.branch(again);
    b.place(again);
    const SignatureTypes signature = program.lowered_signature(polls);
    /* struct Pin { pointer } */
    Type *pin = signature.parameters[0];
    const size_t first = slots.size();
    const Value pinned = slot_of(pin);
    store_scalar(Scalar::Ptr, pinned, future);
    const std::array<Value, 2> given{load(pin, pinned), resumption.given};
    Type *poll = signature.result;
    const Value made = spill(poll, call_function(polls, given.data(), {}));
    const Value tag = load_tag(poll, made);
    b.branch_if(b.compare(Compare::Eq, tag,
                          b.integer(tag.type, poll->adt->variants[0].value),
                          false),
                ready, waits);
    b.place(waits);
    write_pending();
    /* (each poll writes its own) */
    for (size_t i = first; i < slots.size(); i++)
        b.end_slot(slots[i]);
    suspend();
    b.branch(again);
    b.place(ready);
    return made;
}

Value FunctionLowering::evaluate_await(Expression *e, Value into)
{
    Type *t = used_type(e->left);
    if (form_of(e->type) == Form::Memory && !into.id)
        into = slot_of(e->type);
    Value v, future;
    if (e->more().helpers[0]) {
        t = program.lowered_signature(e->more().helpers[0]).result;
        future = slot_of(t);
        v = evaluate(e->left);
        v = call_function(e->more().helpers[0], &v, future);
    } else {
        future = slot_of(t);
        v = evaluate(e->left, future);
    }
    if (b.is_terminated())
        return anything(e->type, into);
    if (v.id != future.id)
        store(t, future, v);
    const size_t outer = scheduled.size();
    own(t, future);
    const size_t polls = slots.size();
    Type *poll = program.lowered_signature(e->callee).result;
    const Value made = wait_for(e->callee, future);
    const FieldLayout &field = program.layout_of(poll).variants[0][0];
    Value value =
        load(field.type, b.offset(made, static_cast<int64_t>(field.offset)));
    if (form_of(field.type) == Form::Memory) {
        store(field.type, into, value);
        value = into;
    }
    /* (an async body that has ended has nothing to wait for) */
    const bool awaited = awaits_drops;
    awaits_drops = awaited && !t->is_coroutine();
    end_scope(outer);
    awaits_drops = awaited;
    /* (the temporaries of what is awaited are the statement's) */
    release_slots(polls);
    b.end_slot(future);
    if (field.type->is(Type::Kind::Never) && !b.is_terminated())
        b.trap();
    return value;
}

} // namespace rust

} // extern "C++"
