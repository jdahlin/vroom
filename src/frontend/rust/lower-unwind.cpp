/*
 * lower-unwind.cpp: what a function does when something it calls panics
 * (reference.panic.unwind): the destructors of what is scheduled run, and the
 * panic goes on to its caller.
 *
 * A call is one that unwinds to a landing pad.  What a pad does is a chain:
 * each scheduled value's code drops that value and goes to the code of the one
 * scheduled before it, the last to what goes on.  Pads whose calls have the
 * same values share the chain, or the rest of it.  All of it is made when the
 * function's own code is, at its end.
 *
 * It is the unwinder's work to find the pads, and std's to raise a panic and
 * to read a function's table (its rust_eh_personality).
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>
#include "common/fail.h"

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* a value as it is scheduled now: what is known of its parts later is of other
   calls */
static Owned *copy_of(Unit &unit, const Owned &from, const Owned *parent)
{
    auto *made = unit.pool.make<Owned>();
    *made = from;
    made->parent = parent;
    made->first = nullptr;
    Owned **end = &made->first;
    for (const Owned *part = from.first; part; part = part->next) {
        *end = copy_of(unit, *part, made);
        end = &(*end)->next;
    }
    *end = nullptr;
    return made;
}

/* another number once more is known of it */
static uint32_t shape_of(const Owned &value)
{
    uint32_t shape = 1 + value.flag.id + value.gone.id;
    for (const Owned *part = value.first; part; part = part->next)
        shape = shape * 31 + shape_of(*part);
    return shape;
}

Label FunctionLowering::ends_unwinding()
{
    if (!terminates.id)
        terminates = b.label();
    return terminates;
}

/* where a call made now goes if it panics; none: it leaves the function */
Label FunctionLowering::unwinds_to()
{
    if (!unwinds)
        return {};
    if (catches.id || is_cleaning) {
        b.personality(crate.personality());
        if (catches.id)
            return catches;
        return ends_unwinding();
    }
    /* (the innermost scope's go first, as drop_scheduled() has it) */
    OwnedArray<size_t> order;
    for (size_t i = 0; i < scheduled.size(); i++) {
        const Scheduled &one = scheduled[i];
        if ((!one.value && !one.rest) || one.is_gone)
            continue;
        order.push_back(i);
        size_t to = order.size() - 1;
        for (; to > 0 && scheduled[order[to - 1]].scope > one.scope; to--)
            order[to] = order[to - 1];
        order[to] = i;
    }
    Scheduled *last = nullptr;
    uint32_t next = 0;
    for (const size_t i : order) {
        Scheduled &one = scheduled[i];
        uint32_t shape = 0;
        if (one.value)
            shape = shape_of(*one.value);
        if (!one.cleans.id || one.next != next || one.shape != shape) {
            one.cleans = b.label();
            one.lands = {};
            one.next = next;
            one.shape = shape;
            Pad pad{.cleans = one.cleans, .rest = one.rest, .next = next};
            if (one.value)
                pad.value = copy_of(unit, *one.value, nullptr);
            one.pad = pads.size();
            pads.push_back(pad);
        }
        next = one.cleans.id;
        last = &one;
    }
    if (!last && !aborts)
        return {};
    if (!last) {
        b.personality(crate.personality());
        return ends_unwinding();
    }
    if (!last->lands.id) {
        b.personality(crate.personality());
        last->lands = b.label();
        pads[last->pad].lands = last->lands;
    }
    return last->lands;
}

void FunctionLowering::finish_rest(const Rest &rest)
{
    switch (rest.kind) {
    case Rest::Kind::Parts:
        drop_parts(rest.type, rest.address, nullptr);
        return;
    case Rest::Kind::Part:
        drop_part(rest.type, rest.part, rest.address, rest.place, rest.variant,
                  rest.index);
        return;
    case Rest::Kind::Elements:
        drop_elements(rest.type, rest.address,
                      load_scalar(Scalar::U64, rest.counter), rest.end);
        return;
    case Rest::Kind::Box:
        free_box(rest.type, rest.address);
        return;
    case Rest::Kind::Assigned:
        store(rest.type, rest.address, load(rest.type, rest.from));
        if (rest.place)
            set_flags(*rest.place, true);
        return;
    }
}

/* a panic that comes while rest is not done does it, or the end of a coroutine
   that waits for a part of it; before all that is
   scheduled: a scope that ends has values of others that are inside `scope` */
size_t FunctionLowering::leave(const Rest &rest)
{
    const size_t first = scheduled.size();
    if ((!unwinds && !awaits_drops) || is_cleaning)
        return first;
    auto *kept = unit.pool.make<Rest>();
    *kept = rest;
    kept->by = leaves_by;
    kept->to = leaves_to;
    scheduled.push_back({.rest = kept, .scope = UINT32_MAX});
    return first;
}

void FunctionLowering::finish_unwinding()
{
    if (pads.empty() && !terminates.id)
        return;
    VCHECK(b.is_terminated());
    is_cleaning = true;
    awaits_drops = false;
    /* (what is in a coroutine's memory so far is dropped here: that is free for
       nothing else) */
    slots.clear();
    Value exception;
    if (!pads.empty())
        exception = b.slot(8, 8);
    const Label goes_on = b.label();
    for (const Pad &pad : pads) {
        if (pad.lands.id) {
            store_scalar(Scalar::Ptr, exception,
                         b.landing_pad(pad.lands, false));
            b.branch(pad.cleans);
        }
        b.place(pad.cleans);
        leaves_by = Leaves::Unwind;
        leaves_to = {};
        if (pad.rest) {
            leaves_by = pad.rest->by;
            leaves_to = pad.rest->to;
        }
        if (pad.value) {
            drop_owned(*pad.value);
            if (resumption.frame.id)
                b.end_slot(pad.value->address);
        } else
            finish_rest(*pad.rest);
        Label next = goes_on;
        if (pad.next)
            next.id = pad.next;
        if (!b.is_terminated())
            b.branch(next);
        release_slots(0);
    }
    if (!pads.empty())
        b.place(goes_on);
    if (!pads.empty() && aborts)
        b.branch(ends_unwinding());
    else if (!pads.empty())
        b.resume(load_scalar(Scalar::Ptr, exception));
    if (!terminates.id)
        return;
    b.landing_pad(terminates, true);
    unwinds = false;
    const char *what = "panic_in_cleanup";
    if (aborts)
        what = "panic_cannot_unwind";
    call_function(types.definition(program.lang_function(what), {}), nullptr,
                  {});
    if (!b.is_terminated())
        b.trap();
}

/* core's: whether call(data) panicked, and then caught(data, what it threw) */
Value FunctionLowering::catch_unwind(Type *definition, const Value *arguments)
{
    const SignatureTypes signature = program.lowered_signature(definition);
    Type *called = signature.parameters[0], *caught = signature.parameters[2];
    const Value has_panicked = b.slot(4, 4);
    store_scalar(Scalar::I32, has_panicked, b.integer(vir::Type::I32, 0));
    const Label pad = b.label(), end = b.label();
    if (unwinds)
        catches = pad;
    call(arguments[0], called->arguments, called->element, &arguments[1], {},
         nullptr);
    catches = {};
    b.branch(end);
    if (unwinds) {
        const std::array<Value, 2> given = {arguments[1],
                                            b.landing_pad(pad, true)};
        call(arguments[2], caught->arguments, caught->element, given.data(), {},
             nullptr);
        store_scalar(Scalar::I32, has_panicked, b.integer(vir::Type::I32, 1));
        b.branch(end);
    }
    b.place(end);
    return load_scalar(Scalar::I32, has_panicked);
}

/* std's, which reads a function's table */
Symbol CrateLowering::personality()
{
    if (!personality_symbol) {
        personality_symbol = function_symbol(program.types.definition(
            program.lang_function("eh_personality"), {}));
        object.personality(personality_symbol);
    }
    return personality_symbol;
}

} // namespace rust

} // extern "C++"
