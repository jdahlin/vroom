/*
 * lower-control.cpp: blocks, branches, loops and returns.
 */
module;

#include <array>
#include <stddef.h>
#include <stdint.h>

module rust;

import :internal;
import :check;
import :lower;

extern "C++" {

namespace rust
{

/* let p = value; is_extended: the block it is in is of an extending `let` */
void FunctionLowering::lower_let(const Statement &s, bool is_extended)
{
    const size_t first = scheduled.size();
    /* (a `super let`'s value keeps the temporaries for the scope around the
       block, and extends the lives of those that the block's value would) */
    const bool ends = !s.is_super;
    Type *t = used_type(s.value);
    size_t since = SIZE_MAX; /* the slots that are the value's alone */
    OwnedArray<PlaceStep> steps;
    /* (a closure need not have what this does not use) */
    if (s.pattern->kind == Pattern::Kind::Wildcard && s.value->is_whole() &&
        place_of(program, *s.value, 0, steps))
        return;
    bool is_apart = false;
    if (ends || is_extended)
        is_apart = !extend_temporaries(s.value) && ends;
    if (s.pattern->kind == Pattern::Kind::Binding && !s.pattern->element &&
        !s.pattern->binds_reference) {
        Value slot = local_slot(s.pattern->local);
        since = slots.size();
        store(t, slot, evaluate(s.value, slot));
    } else {
        /* a place's value is looked at where it is: `let ref x = y`; what
           the pattern takes it copies */
        if (binds_by_reference(s.pattern))
            s.value->is_extended = true;
        const Reached at = matched_at(s.value);
        plan_value(*s.value, at.owned, s.pattern);
        require_aligned(*s.value, *s.pattern);
        if (s.otherwise) {
            Label no = b.label(), yes = b.label();
            match_at(s.pattern, t, at, no);
            take_at(s.pattern, t, at);
            b.branch(yes);
            b.place(no);
            drop_scheduled(first, scheduled.size());
            OwnedArray<Scheduled> temporaries;
            for (size_t i = first; i < scheduled.size(); i++)
                temporaries.push_back(scheduled[i]);
            scheduled.resize(first);
            evaluate_block(s.otherwise, {});
            if (!b.is_terminated())
                b.trap();
            /* (its tail's temporaries are not there where p matches) */
            scheduled.resize(first);
            for (const Scheduled &one : temporaries)
                scheduled.push_back(one);
            b.place(yes);
        } else {
            if (at.parted) {
                Label never = b.label(), end = b.label();
                match_at(s.pattern, t, at, never);
                b.branch(end);
                b.place(never);
                b.trap();
                b.place(end);
            } else {
                match_all(s.pattern, t, at.address);
            }
            take_at(s.pattern, t, at);
        }
    }
    /* (before the temporaries go, whose destructors may panic) */
    const size_t bound = scheduled.size();
    own_bindings(s.pattern);
    for (size_t i = bound; i < scheduled.size(); i++)
        scheduled[i].is_extended = true;
    if (!ends)
        return;
    end_scope(first);
    /* (those that live longer are the block's now) */
    for (size_t i = first; i < scheduled.size(); i++)
        scheduled[i].is_extended = false;
    if (is_apart && since != SIZE_MAX && !resumption.frame.id)
        release_slots(since);
}

Value FunctionLowering::evaluate_block(const Block *block, Value into)
{
    size_t outer = scheduled.size();
    const size_t outer_slots = slots.size();
    /* (a `let` around it has what its value refers to, and so has the scope
       around it what a `super let` binds) */
    bool keeps_slots = block->is_extended;
    const uint32_t outer_scope = open_scope();
    for (const Statement &s : block->statements) {
        if (s.defines)
            continue;
        if (s.pattern && !s.value) {
            own_bindings(s.pattern, false);
            continue;
        }
        if (b.is_terminated())
            break;
        if (s.pattern) {
            keeps_slots = keeps_slots || s.is_super;
            const size_t from = scheduled.size();
            lower_let(s, block->is_extended);
            for (size_t i = from; i < scheduled.size() && s.is_super; i++) {
                scheduled[i].outlives = 1;
                /* (its own block and the loop it is) */
                if (block->is_labeled)
                    scheduled[i].outlives = 2;
                scheduled[i].is_extended =
                    scheduled[i].is_extended && block->is_extended;
            }
            continue;
        }
        const size_t first = scheduled.size(), first_slot = slots.size();
        Type *t = used_type(s.value);
        const Value unused = evaluate(s.value);
        if (program.needs_drop(t) && !b.is_terminated()) {
            refuse_drop(t, s.value->at);
            drop_at(t, spill(t, unused));
        }
        end_scope(first);
        release_slots(first_slot);
    }
    Value made;
    size_t last = scheduled.size();
    /* (until 2024 the tail's temporaries are the statement's around the
       block) */
    const bool ends_first = block->ends_tail;
    if (!ends_first)
        scope = outer_scope;
    if (block->tail)
        made = evaluate(block->tail, into);
    scope = outer_scope;
    if (ends_first) {
        leave_block(outer, last);
        end_scope(outer);
    } else {
        leave_block(outer, last);
        drop_scheduled(outer, last);
        for (size_t i = last; i < scheduled.size(); i++)
            scheduled[outer + i - last] = scheduled[i];
        scheduled.resize(outer + scheduled.size() - last);
    }
    /* (its value may be where a variable of it was, and until 2024 the tail's
       temporaries are still there) */
    const bool is_apart = !block->tail || made.id == into.id ||
                          form_of(used_type(block->tail)) != Form::Memory;
    if (is_apart && !keeps_slots && (ends_first || !block->tail))
        release_slots(outer_slots);
    return made;
}

/* e, a condition, and its patterns' variables bound where it holds */
void FunctionLowering::condition(Expression *e, Label yes, Label no)
{
    const size_t first = scheduled.size();
    if (e->adjustment == Adjustment::None) {
        bool is_and = e->kind == Expression::Kind::LogicalAnd;
        if (is_and || e->kind == Expression::Kind::LogicalOr) {
            Label next = b.label();
            if (is_and)
                condition(e->left, next, no);
            else
                condition(e->left, yes, next);
            b.place(next);
            /* (what the left side's patterns matched goes, if the right side
               does not hold) */
            const size_t end = scheduled.size();
            Label fails = no;
            if (has_scheduled(first))
                fails = b.label();
            condition(e->right, yes, fails);
            if (has_scheduled(first)) {
                b.place(fails);
                drop_failed(first, end);
                b.branch(no);
            }
            return;
        }
        if (e->kind == Expression::Kind::Let) {
            Type *t = used_type(e->left);
            const Reached at = matched_at(e->left);
            plan_value(*e->left, at.owned, e->pattern);
            require_aligned(*e->left, *e->pattern);
            const size_t end = scheduled.size();
            Label fails = no;
            if (has_scheduled(first))
                fails = b.label();
            match_at(e->pattern, t, at, fails);
            take_at(e->pattern, t, at);
            own_bindings(e->pattern);
            b.branch(yes);
            if (has_scheduled(first) && end > first) {
                b.place(fails);
                drop_failed(first, end);
                b.branch(no);
            }
            return;
        }
        if (e->kind == Expression::Kind::Not && !e->callee) {
            condition(e->left, no, yes);
            return;
        }
    }
    const size_t since = slots.size();
    const Value holds = evaluate(e);
    end_scope(first);
    if (!resumption.frame.id)
        release_slots(since);
    b.branch_if(holds, yes, no);
}

/* the value several branches make is kept in memory until they meet: into,
   or a slot.  Each branch stores its own there */
/* e's branches are apart: what was made in one since then is not in the next */
void FunctionLowering::release_branch(const Expression &e, size_t since)
{
    if (!e.may_keep && !resumption.frame.id)
        release_slots(since);
}

Value FunctionLowering::evaluate_if(Expression *e, Value into)
{
    /* (in a constant, one that is not taken is not looked at: what it names may
       have no value; `N != 0` is known) */
    Bits taken = 0;
    if (notes_places && e->right && !e->has_constant_block &&
        program.evaluate(*e->left, types.boolean, {}, taken) ==
            Evaluation::Done) {
        Expression *body = e->right;
        if (taken)
            body = e->third;
        return evaluate(body, into);
    }
    Label yes = b.label(), no = b.label(), end = b.label();
    Type *t = e->type;
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    const Branches branches = begin_branches(*e);
    const size_t first = scheduled.size();
    const uint32_t outer = open_scope();
    condition(e->left, yes, no);
    b.place(yes);
    const size_t since = slots.size();
    store(t, into, evaluate(e->third, into));
    end_branch(first);
    release_branch(*e, since);
    b.branch(end);
    b.place(no);
    if (e->right)
        store(t, into, evaluate(e->right, into));
    end_branch(first);
    release_branch(*e, since);
    scope = outer;
    b.place(end);
    end_branches(branches);
    if (t->is(Type::Kind::Never)) {
        b.trap();
        return {};
    }
    return load(t, into);
}

static bool binds(const Pattern &p)
{
    bool found = p.kind == Pattern::Kind::Binding;
    if (p.element)
        found = found || binds(*p.element);
    for (const FieldPattern &f : p.fields)
        found = found || binds(*f.pattern);
    for (const Pattern *alternative : p.alternatives)
        found = found || binds(*alternative);
    return found;
}

/* a value may match both: they are not two numbers or two variants */
static bool may_overlap(const Pattern &a, const Pattern &b)
{
    if (a.variant && b.variant)
        return a.variant == b.variant;
    bool are_scalars =
        a.type && b.type && !a.peeled && !b.peeled &&
        (a.type->is_integral() || a.type->is(Type::Kind::Character)) &&
        (a.constant || a.kind == Pattern::Kind::Literal ||
         a.kind == Pattern::Kind::Range) &&
        (b.constant || b.kind == Pattern::Kind::Literal ||
         b.kind == Pattern::Kind::Range);
    if (!are_scalars)
        return true;
    if (a.type->is_signed) {
        auto a_low = static_cast<SignedBits>(a.low);
        auto b_low = static_cast<SignedBits>(b.low);
        return a_low <= static_cast<SignedBits>(b.high) &&
               b_low <= static_cast<SignedBits>(a.high);
    }
    return a.low <= b.high && b.low <= a.high;
}

/* which of p's alternatives matches matters to a guard: it names something,
   or more than one may match */
static bool is_choice(const Pattern &p)
{
    bool found = false;
    if (p.element)
        found = is_choice(*p.element);
    for (const FieldPattern &f : p.fields)
        found = found || is_choice(*f.pattern);
    if (p.kind != Pattern::Kind::Or)
        return found;
    found = binds(p);
    for (uint32_t i = 0; i < p.alternatives.count && !found; i++) {
        found = is_choice(*p.alternatives[i]);
        for (uint32_t k = 0; k < i; k++)
            found =
                found || may_overlap(*p.alternatives[k], *p.alternatives[i]);
    }
    return found;
}

/* the or-patterns in p that are choices, outside the alternatives not tried
   now; each starts with its first one */
static void find_choices(Pattern *p, OwnedArray<Pattern *> &out)
{
    if (p->element)
        find_choices(p->element, out);
    for (const FieldPattern &f : p->fields)
        find_choices(f.pattern, out);
    if (p->kind != Pattern::Kind::Or || !is_choice(*p))
        return;
    if (p->tried == Pattern::every)
        p->tried = 0;
    out.push_back(p);
    find_choices(p->alternatives[p->tried], out);
}

/* the next combination of alternatives, the last or-pattern's changing first;
   false: there is none, and every pattern is as it was */
static bool next_choice(const OwnedArray<Pattern *> &choices)
{
    for (size_t i = choices.size(); i-- > 0;) {
        Pattern *p = choices[i];
        p->tried++;
        if (p->tried < p->alternatives.count)
            return true;
        p->tried = Pattern::every;
    }
    return false;
}

/* reference.expressions.match.guard: a guard is evaluated for each
   alternative that matches, until it holds.  An arm that takes something of
   the value, or keeps something of the guard, is made for each of them */
void FunctionLowering::match_guarded(const Arm &arm, Type *matched,
                                     const Reached &value, Label no,
                                     const MatchEnd &at)
{
    constexpr uint32_t most = 1024, most_in_function = 4096;
    Label holds = b.label();
    OwnedArray<Pattern *> choices;
    find_choices(arm.pattern, choices);
    uint32_t made = 0;
    bool is_left = true, is_shared = false;
    while (is_left) {
        Label next = b.label(), passes = b.label();
        match_at(arm.pattern, matched, value, next);
        condition(arm.guard, passes, next);
        b.place(passes);
        take_at(arm.pattern, matched, value);
        if (choices.empty() || has_scheduled(at.first)) {
            lower_arm(arm, at);
        } else {
            is_shared = true;
            b.branch(holds);
        }
        b.place(next);
        if (++made == most || ++guards > most_in_function) {
            unit.unsupported(arm.pattern->at,
                             "a guard on this many alternatives");
            for (Pattern *p : choices)
                p->tried = Pattern::every;
            break;
        }
        is_left = next_choice(choices);
        choices.clear();
        if (is_left)
            find_choices(arm.pattern, choices);
    }
    b.branch(no);
    if (!is_shared)
        return;
    b.place(holds);
    lower_arm(arm, at);
}

void FunctionLowering::lower_arm(const Arm &arm, const MatchEnd &at)
{
    /* (what the guard has made is inside the scope of the arm's variables) */
    OwnedArray<Scheduled> of_guard;
    for (size_t i = at.first; i < scheduled.size(); i++)
        of_guard.push_back(scheduled[i]);
    scheduled.resize(at.first);
    own_bindings(arm.pattern);
    for (Scheduled &one : of_guard) {
        one.lands = one.cleans = {};
        scheduled.push_back(one);
    }
    store(at.type, at.into, evaluate(arm.body, at.into));
    end_branch(at.first);
    b.branch(at.end);
}

Value FunctionLowering::evaluate_match(Expression *e, Value into)
{
    Type *t = e->type, *matched = used_type(e->left);
    bool is_used = false;
    for (const Arm &arm : e->arms)
        is_used = is_used || arm.pattern->kind != Pattern::Kind::Wildcard;
    OwnedArray<PlaceStep> steps;
    Reached at;
    /* (as in `let _ = x`) */
    if (is_used || !e->left->is_whole() ||
        !place_of(program, *e->left, 0, steps))
        at = matched_at(e->left);
    for (const Arm &arm : e->arms) {
        plan_value(*e->left, at.owned, arm.pattern);
        require_aligned(*e->left, *arm.pattern);
    }
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    Label end = b.label();
    const Branches branches = begin_branches(*e);
    const MatchEnd to{
        .type = t, .into = into, .end = end, .first = scheduled.size()};
    const uint32_t outer = open_scope();
    for (const Arm &arm : e->arms) {
        Label next = b.label();
        const size_t since = slots.size();
        if (arm.guard) {
            /* (the arm may be made for each of its alternatives) */
            keeps_rooms++;
            match_guarded(arm, matched, at, next, to);
            keeps_rooms--;
        } else {
            match_at(arm.pattern, matched, at, next);
            take_at(arm.pattern, matched, at);
            lower_arm(arm, to);
        }
        release_branch(*e, since);
        b.place(next);
    }
    scope = outer;
    /* (some arm matches: checked) */
    b.trap();
    b.place(end);
    end_branches(branches);
    if (t->is(Type::Kind::Never)) {
        b.trap();
        return {};
    }
    return load(t, into);
}

/* ---- loops ---- */

void FunctionLowering::open_loop(LoopTarget &target, const Expression *e)
{
    target.loop = e;
    target.next = b.label();
    target.end = b.label();
    target.outer = loops;
    target.scheduled = scheduled.size();
    target.slots = slots.size();
    target.scope = open_scope();
}

/* the body, then where `continue` goes */
void FunctionLowering::lower_body(LoopTarget &target, const Expression *e)
{
    loops = &target;
    const size_t since = slots.size();
    evaluate_block(e->block, {});
    loops = target.outer;
    size_t first = target.scheduled, last = scheduled.size();
    leave_block(first, last);
    end_scope(first);
    /* (what a `super let` in 'a: { } binds is still there after it) */
    if (!resumption.frame.id && !e->is_labeled_block)
        release_slots(since);
    scope = target.scope;
    b.place(target.next);
}

Value FunctionLowering::evaluate_loop(Expression *e, Value into)
{
    Type *t = e->type;
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    LoopTarget target;
    open_loop(target, e);
    Label again = b.label();
    target.type = t;
    target.result = into;
    b.place(again);
    if (e->kind == Expression::Kind::While) {
        Label holds = b.label();
        /* (it may leave the loop) */
        loops = &target;
        condition(e->left, holds, target.end);
        loops = target.outer;
        b.place(holds);
    }
    lower_body(target, e);
    b.branch(again);
    b.place(target.end);
    if (t->is(Type::Kind::Never)) {
        b.trap();
        return {};
    }
    return load(t, into);
}

/* for p in a..b, a..=b, a.. */
void FunctionLowering::lower_for_range(Expression *e)
{
    const Expression &range = *e->left;
    Type *t = used_type(range.left);
    Value counter = slot_of(t), limit, element = slot_of(t);
    store(t, counter, evaluate(range.left));
    if (range.right) {
        limit = slot_of(t);
        store(t, limit, evaluate(range.right));
    }
    /* (the ends' temporaries are not the loop's: they are dropped once) */
    LoopTarget target;
    open_loop(target, e);
    Label again = b.label(), enters = b.label();
    /* (the last value of an inclusive one may be the type's: it is compared
       before the step) */
    if (range.is_inclusive) {
        b.branch_if(
            compare_numbers(Compare::Le, t, load(t, counter), load(t, limit)),
            again, target.end);
        b.place(again);
    } else {
        b.place(again);
        if (range.right) {
            b.branch_if(compare_numbers(Compare::Lt, t, load(t, counter),
                                        load(t, limit)),
                        enters, target.end);
            b.place(enters);
        }
    }
    store(t, element, load(t, counter));
    match_all(e->pattern, t, element);
    lower_body(target, e);
    Value at = load(t, counter), one = number(t, 1);
    if (range.is_inclusive) {
        Label steps = b.label();
        b.branch_if(compare_numbers(Compare::Eq, t, at, load(t, limit)),
                    target.end, steps);
        b.place(steps);
    }
    const bool is_character = t->is(Type::Kind::Character);
    if (is_character && !range.right)
        panic_if(compare_numbers(Compare::Eq, t, at, number(t, 0x10FFFF)),
                 "overflow in `Step::forward`");
    if (range.right || is_character)
        store(t, counter, integer_arithmetic(Binary::Add, t, at, one, nullptr));
    else
        store(t, counter, arithmetic(Operator::Add, t, at, one, t));
    if (is_character) {
        /* (char has no value between these) */
        Label skips = b.label();
        b.branch_if(compare_numbers(Compare::Eq, t, at, number(t, 0xD7FF)),
                    skips, again);
        b.place(skips);
        store(t, counter, number(t, 0xE000));
    }
    b.branch(again);
    b.place(target.end);
}

/* an array's elements, or references to an array's or slice's */
void FunctionLowering::lower_for_elements(Expression *e)
{
    Type *t = used_type(e->left), *matched = nullptr;
    Reached all;
    if (e->source == LoopSource::Elements) {
        /* (the array is moved: the body does not see a change to it) */
        all.address = spill(t, evaluate(e->left));
        all.owned = own(t, all.address);
        all.length = size_constant(t->length);
        matched = t->element;
    } else {
        all = reach_through(e->left, 1, t);
        matched = types.reference(t->element, used_type(e->left)->is_mutable);
    }
    if (!all.address.id)
        all.address = slot_of(t);
    Value counter = make_slot(8, 8);
    store_scalar(Scalar::U64, counter, size_constant(0));
    if (all.owned) {
        all.owned->gone = make_slot(8, 8);
        store_scalar(Scalar::U64, all.owned->gone, size_constant(0));
    }
    LoopTarget target;
    open_loop(target, e);
    Label again = b.label(), enters = b.label();
    b.place(again);
    Value at = load_scalar(Scalar::U64, counter);
    b.branch_if(b.compare(Compare::Lt, at, all.length, false), enters,
                target.end);
    b.place(enters);
    Value bytes = b.binary(Binary::Mul, at,
                           size_constant(program.layout_of(t->element).size),
                           false, false);
    Value address = b.offset(all.address, bytes);
    if (e->source == LoopSource::References)
        address = spill(matched, address);
    if (all.owned)
        store_scalar(Scalar::U64, all.owned->gone,
                     combine(Binary::Add, at, size_constant(1)));
    bind_owned(e->pattern, matched, address);
    lower_body(target, e);
    at = b.binary(Binary::Add, load_scalar(Scalar::U64, counter),
                  size_constant(1), false, false);
    store_scalar(Scalar::U64, counter, at);
    b.branch(again);
    b.place(target.end);
    end_scope(target.scheduled - static_cast<size_t>(all.owned != nullptr));
}

/* while let Some(p) = iterator.next() */
void FunctionLowering::lower_for_iterator(Expression *e)
{
    Type *t = used_type(e->left);
    Value first = evaluate(e->left);
    if (e->more().helpers[0]) {
        t = program.lowered_signature(e->more().helpers[0]).result;
        first = call_function(e->more().helpers[0], &first, {});
    }
    Value iterator = slot_of(t);
    store(t, iterator, first);
    const size_t outer = scheduled.size();
    own(t, iterator);
    LoopTarget target;
    open_loop(target, e);
    Label again = b.label(), enters = b.label();
    b.place(again);
    Type *option = program.lowered_signature(e->callee).result;
    Value next = spill(option, call_function(e->callee, &iterator, {}));
    /* enum Option { None, Some(T) } */
    const FieldLayout &field = program.layout_of(option).variants[1][0];
    b.branch_if(load_tag(option, next), enters, target.end);
    b.place(enters);
    bind_owned(e->pattern, field.type,
               b.offset(next, static_cast<int64_t>(field.offset)));
    lower_body(target, e);
    b.branch(again);
    b.place(target.end);
    end_scope(outer);
}

void FunctionLowering::lower_for(Expression *e)
{
    /* (the head's temporaries end with the loop) */
    const size_t first = scheduled.size();
    const uint32_t outer = open_scope();
    switch (e->source) {
    case LoopSource::Range:
        lower_for_range(e);
        break;
    case LoopSource::Elements:
    case LoopSource::References:
        lower_for_elements(e);
        break;
    case LoopSource::Iterator:
        lower_for_iterator(e);
        break;
    }
    end_scope(first);
    scope = outer;
}

/* ---- jumps ---- */

void FunctionLowering::return_value(Value v)
{
    if (b.is_terminated())
        return;
    if (resumption.frame.id) {
        finish_coroutine(v);
        return;
    }
    switch (form_of(result)) {
    case Form::Nothing:
        if (result->is(Type::Kind::Never))
            b.trap();
        else
            b.return_void();
        return;
    case Form::Scalar:
        b.return_value(b.to_piece(v, scalar_of(*result)));
        return;
    case Form::Memory:
        break;
    }
    Passing passing = crate.passing_of(result, true);
    if (passing.kind == Passing::Kind::Result) {
        store(result, result_address, v);
        b.return_pieces(passing, nullptr);
        return;
    }
    std::array<Value, 4> pieces;
    b.load_pieces(passing, v, program.layout_of(result).align, pieces.data());
    b.return_pieces(passing, pieces.data());
}

Value FunctionLowering::evaluate_jump(Expression *e)
{
    if (e->kind == Expression::Kind::Return && !e->loop) {
        Value v;
        if (e->is_tail) {
            becomes = e->left;
            Value into;
            if (form_of(result) == Form::Memory &&
                crate.passing_of(result, true).kind == Passing::Kind::Result)
                into = result_address;
            return_value(evaluate(e->left, into));
            return {};
        }
        if (e->left)
            v = evaluate(e->left);
        drop_leaving(0, Leaves::Return);
        return_value(v);
        return {};
    }
    const LoopTarget *target = loops;
    while (target->loop != e->loop)
        target = target->outer;
    if (e->kind == Expression::Kind::Continue) {
        drop_leaving(target->scheduled, Leaves::Jump, target->next);
        end_slots(target->slots);
        b.branch(target->next);
        return {};
    }
    if (e->left) {
        /* (not made in place: it may read what an outer value is made of) */
        Value v = evaluate(e->left);
        if (b.is_terminated())
            return {};
        store(target->type, target->result, v);
    }
    /* (a labeled block's `super let`s are of what is around it) */
    OwnedArray<Owned *> kept;
    uint32_t least = 2;
    if (e->is_labeled_block)
        least = 1;
    for (size_t i = target->scheduled; i < scheduled.size(); i++) {
        kept.push_back(scheduled[i].value);
        if (target->loop->is_labeled_block && scheduled[i].outlives >= least)
            scheduled[i].value = nullptr;
    }
    drop_leaving(target->scheduled, Leaves::Jump, target->end);
    for (size_t i = 0; i < kept.size(); i++)
        scheduled[target->scheduled + i].value = kept[i];
    /* (a labeled block's value may be in one of its own, and refer to what a
       `super let` in it binds: `break 'p Pin { pointer: &mut pinned }`) */
    if (!target->loop->is_labeled_block)
        end_slots(target->slots);
    b.branch(target->end);
    return {};
}

/* e?: Some's or Ok's field, or the function returns None or the Err */
Value FunctionLowering::evaluate_try(Expression *e, Value into)
{
    Type *t = used_type(e->left);
    Value from;
    if (e->callee) {
        Value v = evaluate(e->left);
        t = program.lowered_signature(e->callee).result;
        from = spill(t, call_function(e->callee, &v, {}));
    } else {
        /* (its one part goes on in either case) */
        from = spill(t, evaluate(e->left));
    }
    bool is_option = t->arguments.count == 1;
    /* enum Option { None, Some(T) }, enum Result { Ok(T), Err(E) } */
    uint32_t good_at = 0, bad_at = 1;
    if (is_option) {
        good_at = 1;
        bad_at = 0;
    }
    const LoopTarget *block = loops;
    while (e->loop && block->loop != e->loop)
        block = block->outer;
    Type *leaves_with = result;
    if (e->loop)
        leaves_with = block->type;
    Label good = b.label(), bad = b.label();
    Value tag = load_tag(t, from);
    if (is_option)
        b.branch_if(tag, good, bad);
    else
        b.branch_if(tag, bad, good);
    b.place(bad);
    Value error;
    if (!is_option) {
        const FieldLayout &field = program.layout_of(t).variants[bad_at][0];
        error = load(field.type,
                     b.offset(from, static_cast<int64_t>(field.offset)));
        if (e->more().helpers[0])
            error = call_function(e->more().helpers[0], &error, {});
    }
    Value returned;
    if (e->more().helpers[1]) {
        returned = call_function(e->more().helpers[1], &error, {});
    } else {
        returned = slot_of(leaves_with);
        set_tag(leaves_with, leaves_with->adt->variants[bad_at], returned);
        if (!is_option) {
            const FieldLayout &to =
                program.layout_of(leaves_with).variants[bad_at][0];
            store(to.type, b.offset(returned, static_cast<int64_t>(to.offset)),
                  error);
        }
        returned = load(leaves_with, returned);
    }
    if (e->loop) {
        store(leaves_with, block->result, returned);
        drop_leaving(block->scheduled, Leaves::Jump, block->end);
        b.branch(block->end);
    } else {
        drop_leaving(0, Leaves::Return);
        return_value(returned);
    }
    b.place(good);
    const FieldLayout &field = program.layout_of(t).variants[good_at][0];
    Value v =
        load(field.type, b.offset(from, static_cast<int64_t>(field.offset)));
    if (form_of(field.type) != Form::Memory)
        return v;
    if (!into.id)
        into = slot_of(field.type);
    store(field.type, into, v);
    return into;
}

} // namespace rust

} // extern "C++"
