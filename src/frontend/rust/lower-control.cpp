/*
 * lower-control.cpp: blocks, branches, loops and returns.
 */
#include "lower.h"

namespace rust
{

/* the variables declared after the first `first` go out of scope: the last one
   first (reference.destructors.scope) */
void FunctionLowering::drop_locals(size_t first)
{
    for (size_t i = dropped.size(); i-- > first && !b.is_terminated();) {
        Local *local = dropped[i];
        drop_at(local->type, local_slot(local), {});
    }
}

/* the destructor of the t at address runs; `at` is where to refuse one with
   parts that have their own, which only a program's own unsafe code makes */
void FunctionLowering::drop_at(Type *t, Value address, Location at)
{
    if (!program.needs_drop(t))
        return;
    if (t->is(Type::Kind::Object))
        unit.unsupported(at, "dropping a trait object");
    else if (program.parts_need_drop(t))
        unit.unsupported(at, "dropping a value whose parts have destructors");
    else
        call_function(program.method_named(*program.drop_trait, "drop", t),
                      &address, {});
}

/* a value with a destructor is made only as a variable's first one or as what
   a function returns: moves out of variables and into parts are R7's */
Value FunctionLowering::evaluate_owned(Expression *e, Value into)
{
    owned = e;
    return evaluate(e, into);
}

Value FunctionLowering::evaluate_block(const Block *block, Value into)
{
    const size_t outer = dropped.size();
    for (const Statement &s : block->statements) {
        if (s.defines || (s.pattern && !s.value))
            continue;
        if (!s.pattern) {
            evaluate(s.value);
            continue;
        }
        if (b.is_terminated())
            break;
        Type *t = used_type(s.value);
        if (s.pattern->kind == Pattern::Kind::Binding && !s.pattern->element &&
            !s.pattern->binds_reference) {
            Value slot = local_slot(s.pattern->local);
            store(t, slot, evaluate_owned(s.value, slot));
            /* (one whose parts alone have one was refused above) */
            if (program.has_destructor(t))
                dropped.append(s.pattern->local);
            continue;
        }
        /* a place's value is looked at where it is: `let ref x = y`; what
           the pattern takes it copies */
        Value address = matched_at(s.value);
        if (!s.otherwise) {
            match_all(s.pattern, t, address);
            continue;
        }
        Label no = b.label(), yes = b.label();
        match_pattern(s.pattern, t, address, no);
        b.branch(yes);
        b.place(no);
        evaluate_block(s.otherwise, {});
        if (!b.is_terminated())
            b.trap();
        b.place(yes);
    }
    Value made;
    if (block->tail && block == body)
        made = evaluate_owned(block->tail, into);
    else if (block->tail)
        made = evaluate(block->tail, into);
    drop_locals(outer);
    dropped.resize(outer);
    return made;
}

/* e, a condition, and its patterns' variables bound where it holds */
void FunctionLowering::condition(Expression *e, Label yes, Label no)
{
    if (e->adjustment == Adjustment::None) {
        bool is_and = e->kind == Expression::Kind::LogicalAnd;
        if (is_and || e->kind == Expression::Kind::LogicalOr) {
            Label next = b.label();
            if (is_and)
                condition(e->left, next, no);
            else
                condition(e->left, yes, next);
            b.place(next);
            condition(e->right, yes, no);
            return;
        }
        if (e->kind == Expression::Kind::Let) {
            Type *t = used_type(e->left);
            match_pattern(e->pattern, t, matched_at(e->left), no);
            b.branch(yes);
            return;
        }
        if (e->kind == Expression::Kind::Not && !e->callee) {
            condition(e->left, no, yes);
            return;
        }
    }
    b.branch_if(evaluate(e), yes, no);
}

/* the value several branches make is kept in memory until they meet: into,
   or a slot.  Each branch stores its own there */
Value FunctionLowering::evaluate_if(Expression *e, Value into)
{
    Label yes = b.label(), no = b.label(), end = b.label();
    Type *t = e->type;
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    condition(e->left, yes, no);
    b.place(yes);
    store(t, into, evaluate(e->third, into));
    b.branch(end);
    b.place(no);
    if (e->right)
        store(t, into, evaluate(e->right, into));
    b.place(end);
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
    out.append(p);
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
   alternative that matches, until it holds */
void FunctionLowering::match_guarded(const Arm &arm, Type *matched,
                                     Value address, Label no)
{
    constexpr uint32_t most = 256, most_in_function = 4096;
    Label holds = b.label();
    OwnedArray<Pattern *> choices;
    find_choices(arm.pattern, choices);
    uint32_t made = 0;
    bool is_left = true;
    while (is_left) {
        Label next = b.label();
        match_pattern(arm.pattern, matched, address, next);
        condition(arm.guard, holds, next);
        b.place(next);
        if (++made == most || ++guards > most_in_function) {
            unit.unsupported(arm.pattern->at,
                             "a guard on this many alternatives");
            for (Pattern *p : choices)
                p->tried = Pattern::every;
            break;
        }
        is_left = next_choice(choices);
        choices.resize(0);
        if (is_left)
            find_choices(arm.pattern, choices);
    }
    b.branch(no);
    b.place(holds);
}

Value FunctionLowering::evaluate_match(Expression *e, Value into)
{
    Type *t = e->type, *matched = used_type(e->left);
    Value address = matched_at(e->left);
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    Label end = b.label();
    for (const Arm &arm : e->arms) {
        Label next = b.label();
        if (arm.guard)
            match_guarded(arm, matched, address, next);
        else
            match_pattern(arm.pattern, matched, address, next);
        store(t, into, evaluate(arm.body, into));
        b.branch(end);
        b.place(next);
    }
    /* (some arm matches: checked) */
    b.trap();
    b.place(end);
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
    target.dropped = dropped.size();
}

/* the body, then where `continue` goes */
void FunctionLowering::lower_body(LoopTarget &target, const Expression *e)
{
    loops = &target;
    evaluate_block(e->block, {});
    loops = target.outer;
    b.place(target.next);
}

Value FunctionLowering::evaluate_loop(Expression *e, Value into)
{
    LoopTarget target;
    open_loop(target, e);
    Label again = b.label();
    Type *t = e->type;
    if (!into.id && form_of(t) != Form::Nothing)
        into = slot_of(t);
    target.type = t;
    target.result = into;
    b.place(again);
    if (e->kind == Expression::Kind::While) {
        Label holds = b.label();
        condition(e->left, holds, target.end);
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
    LoopTarget target;
    open_loop(target, e);
    Value counter = slot_of(t), limit, element = slot_of(t);
    store(t, counter, evaluate(range.left));
    if (range.right) {
        limit = slot_of(t);
        store(t, limit, evaluate(range.right));
    }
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
    if (range.right)
        store(t, counter, integer_arithmetic(Binary::Add, t, at, one, nullptr));
    else
        store(t, counter, arithmetic(Operator::Add, t, at, one, t, range.at));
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
        all.length = size_constant(t->length);
        matched = t->element;
    } else {
        all = reach_through(e->left, 1, t);
        matched = types.reference(t->element, used_type(e->left)->is_mutable);
    }
    if (!all.address.id)
        all.address = slot_of(t);
    LoopTarget target;
    open_loop(target, e);
    Value counter = b.slot(8, 8);
    store_scalar(Scalar::U64, counter, size_constant(0));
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
    match_all(e->pattern, matched, address);
    lower_body(target, e);
    at = b.binary(Binary::Add, load_scalar(Scalar::U64, counter),
                  size_constant(1), false, false);
    store_scalar(Scalar::U64, counter, at);
    b.branch(again);
    b.place(target.end);
}

/* while let Some(p) = iterator.next() */
void FunctionLowering::lower_for_iterator(Expression *e)
{
    Type *t = used_type(e->left);
    Value first = evaluate(e->left);
    if (e->helpers[0]) {
        t = program.lowered_signature(e->helpers[0]).result;
        first = call_function(e->helpers[0], &first, {});
    }
    Value iterator = slot_of(t);
    store(t, iterator, first);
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
    match_all(e->pattern, field.type,
              b.offset(next, static_cast<int64_t>(field.offset)));
    lower_body(target, e);
    b.branch(again);
    b.place(target.end);
}

void FunctionLowering::lower_for(Expression *e)
{
    switch (e->source) {
    case LoopSource::Range:
        lower_for_range(e);
        return;
    case LoopSource::Elements:
    case LoopSource::References:
        lower_for_elements(e);
        return;
    case LoopSource::Iterator:
        lower_for_iterator(e);
        return;
    }
}

/* ---- jumps ---- */

void FunctionLowering::return_value(Value v)
{
    if (b.is_terminated())
        return;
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
    if (e->kind == Expression::Kind::Return) {
        Value v;
        if (e->left)
            v = evaluate_owned(e->left, {});
        drop_locals(0);
        return_value(v);
        return {};
    }
    const LoopTarget *target = loops;
    while (target->loop != e->loop)
        target = target->outer;
    if (e->kind == Expression::Kind::Continue) {
        drop_locals(target->dropped);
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
    drop_locals(target->dropped);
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
        from = reach(e->left).address;
    }
    bool is_option = t->arguments.count == 1;
    /* enum Option { None, Some(T) }, enum Result { Ok(T), Err(E) } */
    uint32_t good_at = 0, bad_at = 1;
    if (is_option) {
        good_at = 1;
        bad_at = 0;
    }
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
        if (e->helpers[0])
            error = call_function(e->helpers[0], &error, {});
    }
    if (e->helpers[1]) {
        Value returned = call_function(e->helpers[1], &error, {});
        drop_locals(0);
        return_value(returned);
    } else {
        Value returned = slot_of(result);
        set_tag(result, result->adt->variants[bad_at], returned);
        if (!is_option) {
            const FieldLayout &to =
                program.layout_of(result).variants[bad_at][0];
            store(to.type, b.offset(returned, static_cast<int64_t>(to.offset)),
                  error);
        }
        drop_locals(0);
        return_value(load(result, returned));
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
