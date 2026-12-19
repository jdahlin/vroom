/* coroutines.cpp: coroutines ([dcl.fct.def.coroutine], [expr.await]),
   doc/PLAN-cxx-coroutines.md CO1-CO4.

   A coroutine is three functions.  The ramp is the function itself: it
   allocates the frame, makes the promise and the return object, runs the
   initial suspend point and returns.  Its resume function (`void(frame *)`)
   holds the body, every variable of which lives in the frame, and starts
   with a switch on the frame's state to the point of each suspension.  Its
   destroy function destroys the promise and frees the frame.

   The frame ([abi:coroutines], as clang's, which __builtin_coro_promise and
   the handle's functions read): the resume and destroy functions, then the
   promise at its alignment, the state, the parameters, and the rest of
   the variables and temporaries in the order the lowering asks for them.
   The ramp and the resume function ask for the first ones in the same
   order. */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

namespace
{
/* the resume and destroy function pointers */
constexpr uint64_t FrameHeader = 16;
/* the frame addresses the resume function's entry block makes room for
   (frame_reserve) */
constexpr uint32_t FrameSlots = 2048;
} // namespace

bool Emitter::coroutine_find(SemanticAnalysis::CoroutineRecord &rec)
{
    for (const SemanticAnalysis::CoroutineRecord &c : a.coroutine_records)
        if (c.function == r.function) {
            rec = c;
            return true;
        }
    return false;
}

Value Emitter::coroutine_symbol_address(const char *name)
{
    SymbolIndex s = r.unit.cpu_symbol(name, 0);
    return b->symbol_address(s.index);
}

/* the frame's first slots, in the order the ramp and the resume function
   share: the promise, then the state */
bool Emitter::coroutine_layout(const SemanticAnalysis::CoroutineRecord &rec)
{
    uint64_t size = a.size_of_type(rec.promise);
    if (!size)
        size = 1;
    promise_address = b->slot(size, align_of(rec.promise));
    state_address = b->slot(8, 8);
    return true;
}

/* [dcl.fct.def.coroutine]/13: the copy of a class-type parameter in the
   frame, made by its move (or copy) constructor from the parameter */
bool Emitter::coroutine_copy_parameter(EntityIndex e)
{
    SemanticIndex made;
    for (const SemanticAnalysis::CoroutineParameter &c : a.coroutine_parameters)
        if (c.function == r.function && c.parameter == e)
            made = c.construct;
    if (!made)
        return refuse("a coroutine parameter without a copy");
    QualifiedType t = a.entity_table[e].type;
    uint64_t size = 0;
    uint32_t align = 1;
    bool object = false;
    Scalar s = Scalar::I64;
    if (!local_footprint(a.declared_or_none(e), t, size, align, object, s))
        return false;
    Address copy = {.at = b->slot(size, align), .align = align};
    b->frame_pause(true);
    {
        FullExpression whole(*this);
        if (!initialize(copy, t, made) || !whole.end())
            return false;
    }
    b->frame_pause(false);
    for (size_t i = locals.size(); i-- > 0;)
        if (locals[i].entity == a.declared_or_none(e)) {
            locals[i].object = true;
            locals[i].reference = false;
            locals[i].referee = t;
            locals[i].place = {
                .address = copy.at, .scalar = Scalar::I8, .align = align};
            return true;
        }
    return refuse("a coroutine parameter without a variable");
}

bool Emitter::coroutine_ramp_open()
{
    if (r.target == vir::Target::A64Darwin)
        return refuse("a coroutine on Apple's targets");
    SemanticAnalysis::CoroutineRecord rec;
    if (!coroutine_find(rec))
        return refuse("a coroutine whose promise is not known");
    uint32_t resume = 0, destroy = 0, frame_align = 16;
    uint64_t bytes = 0, shared_end = 0;
    if (!r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes,
                                &frame_align, &shared_end) ||
        !bytes)
        return refuse("a coroutine without a resume function");
    /* [dcl.fct.def.coroutine]/9: the global operator new of the frame's size
       (a promise's own operator new is not looked for yet) */
    Signature allocate;
    allocate.result(Scalar::Ptr);
    allocate.parameter(Scalar::I64);
    std::array<Value, 2> allocation = {
        b->integer(vir::Type::I64, static_cast<int64_t>(bytes)),
        b->integer(vir::Type::I64, frame_align)};
    const char *allocator = "_Znwm";
    uint32_t arguments = 1;
    /* (an over-aligned frame: operator new(size_t, align_val_t)) */
    if (frame_align > 16) {
        allocator = "_ZnwmSt11align_val_t";
        allocate.parameter(Scalar::I64);
        arguments = 2;
    }
    Value frame;
    if (rec.allocation_function) {
        /* [dcl.fct.def.coroutine]/9: the promise's operator new, called with
           the size and the parameters its call node holds */
        const SemanticNode &call_node = node(rec.allocation);
        auto call = call_node.as<SemanticNode::Kind::Call>();
        SymbolIndex symbol =
            r.unit.symbol_of(a.declared_of(rec.allocation_function));
        if (!symbol)
            return refuse("a promise's operator new without a symbol");
        NodeList items = a.semantics.nodes(call.arguments_first());
        first_argument_override =
            b->integer(vir::Type::I64, static_cast<int64_t>(bytes));
        frame = call_symbol(b->symbol_address(symbol.index),
                            a.entity_table[rec.allocation_function].type, false,
                            Value(), items, {}, Value());
        first_argument_override = Value();
        if (!frame)
            return false;
    } else {
        frame = b->call(coroutine_symbol_address(allocator), allocate,
                        allocation.data(), arguments, Scalar::Ptr, true);
    }
    b->store({.address = frame, .scalar = Scalar::Ptr, .align = 8},
             b->symbol_address(resume));
    b->store(
        {.address = b->offset(frame, 8), .scalar = Scalar::Ptr, .align = 8},
        b->symbol_address(destroy));
    coroutine_frame = frame;
    b->frame_direct(frame, FrameHeader);
    in_coroutine = true;
    return coroutine_layout(rec);
}

bool Emitter::coroutine_ramp_body()
{
    SemanticAnalysis::CoroutineRecord rec;
    if (!coroutine_find(rec))
        return refuse("a coroutine whose promise is not known");
    uint32_t resume = 0, destroy = 0, frame_align = 16;
    uint64_t bytes = 0, shared_end = 0;
    r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes, &frame_align,
                           &shared_end);
    /* (the first resumption is the initial suspend point's) */
    b->store({.address = state_address, .scalar = Scalar::I32, .align = 4},
             b->integer(vir::Type::I32, 0));
    /* what the ramp alone needs is on the stack, not in the frame */
    b->frame_pause(true);
    auto declared = node(rec.promise_declaration)
                        .as<SemanticNode::Kind::DeclarationStatement>();
    if (declared.initializer()) {
        FullExpression whole(*this);
        Address at = {.at = promise_address, .align = align_of(rec.promise)};
        if (!initialize(at, rec.promise, declared.initializer()) ||
            !whole.end())
            return false;
    }
    /* [dcl.fct.def.coroutine]/7: the return object, made before the initial
       suspend point and returned after it */
    QualifiedType returned = record(a.entity_table[r.function].type).operand;
    const SemanticNode &made = node(rec.get_return_object);
    if (made.type.unqualified() != returned.unqualified())
        return refuse("a get_return_object that is converted to the result");
    Address result_at;
    Value result_value;
    {
        FullExpression whole(*this);
        if (!has_result) {
            if (!discard(rec.get_return_object))
                return false;
        } else if (result_argument.aggregate) {
            if (result_argument.passing.kind == Passing::Kind::Result)
                result_at = {.at = result_object,
                             .align = align_of(result_argument.type)};
            else
                result_at = temporary_object(result_argument.type);
            if (!initialize(result_at, result_argument.type,
                            rec.get_return_object))
                return false;
        } else {
            result_value = value(rec.get_return_object);
            if (!result_value)
                return false;
        }
        if (!whole.end())
            return false;
    }
    /* [dcl.fct.def.coroutine]/5: the initial suspend point; its awaiter is
       a variable of the frame */
    b->frame_pause(false);
    auto mark = cleanups.size();
    auto initial = node(rec.initial_suspend).as<SemanticNode::Kind::Await>();
    if (!statement(initial.declaration()))
        return false;
    cleanups.resize(mark);
    /* the frame objects so far are the resume function's too, at the same
       offsets or the coroutine would read the wrong bytes */
    uint64_t ramp_end = (b->frame_bytes() + 7) / 8 * 8;
    if (ramp_end != shared_end)
        return refuse("a coroutine whose ramp and resume function lay out the "
                      "frame differently");

    b->frame_pause(true);
    Label now = b->label(), later = b->label(), suspended = b->label(),
          out = b->label();
    if (!branch_on(initial.ready(), now, later))
        return false;
    b->place(later);
    if (!await_suspend_call(initial.suspend(), suspended, now, false))
        return false;
    b->place(suspended);
    b->branch(out);
    b->place(now);
    Signature call;
    call.parameter(Scalar::Ptr);
    b->call(b->symbol_address(resume), call, &coroutine_frame, 1, Scalar::I64,
            false);
    b->branch(out);
    b->place(out);
    /* (the parameters the function destroys, which the copies were made from) */
    if (!leave(0, false))
        return false;
    if (!has_result) {
        leave_void();
    } else if (result_argument.aggregate) {
        std::array<Value, 4> pieces;
        const Passing &p = result_argument.passing;
        if (p.kind == Passing::Kind::Registers)
            b->load_pieces(p, result_at.at, result_at.align, pieces.data());
        b->return_pieces(p, pieces.data());
    } else {
        b->return_value(b->to_piece(result_value, result_scalar));
    }
    return true;
}

/* [expr.await]/5.1: after await_suspend(h) the coroutine is suspended
   (suspended: the caller's way out) unless it returned false (resume_now) */
bool Emitter::await_suspend_call(SemanticIndex suspend, Label suspended,
                                 Label resume_now, bool resume_function)
{
    const Type &t = record(node(suspend).type);
    if (t.kind == Type::Kind::Fundamental &&
        t.fundamental == FundamentalType::Void) {
        if (!discard(suspend))
            return false;
        b->branch(suspended);
        return true;
    }
    if (t.kind == Type::Kind::Fundamental &&
        t.fundamental == FundamentalType::Bool)
        return branch_on(suspend, suspended, resume_now);
    if (t.kind != Type::Kind::ClassType)
        return refuse("an await_suspend that returns neither void, bool nor a "
                      "coroutine handle");
    /* [expr.await]/5.1.3: symmetric transfer, the handle's coroutine is
       resumed (by a jump from the resume function: the stack does not grow
       over a chain of them) and this one stays suspended */
    Address handle = temporary_object(node(suspend).type);
    FullExpression whole(*this);
    if (!initialize(handle, node(suspend).type, suspend) || !whole.end())
        return false;
    Value frame =
        b->load({.address = handle.at, .scalar = Scalar::Ptr, .align = 8});
    Value code = b->load({.address = frame, .scalar = Scalar::Ptr, .align = 8});
    Signature call;
    call.parameter(Scalar::Ptr);
    b->unwind_to({});
    if (resume_function)
        b->musttail_next();
    b->call(code, call, &frame, 1, Scalar::I64, false);
    if (resume_function)
        b->return_void();
    else
        b->branch(suspended);
    return true;
}

/* whether the expression awaits: a node of the tree below it is an await
   expression (a lambda's or a local class's body is a function of its own) */
bool Emitter::contains_await(SemanticIndex index) const
{
    if (!in_coroutine || !index)
        return false;
    const SemanticNode &n = node(index);
    if (n.kind == SemanticNode::Kind::Await)
        return true;
    for (SemanticIndex child : n.children())
        if (contains_await(child))
            return true;
    uint32_t count = n.list_count();
    if (count) {
        NodeList items = a.semantics.nodes(n.list_first());
        for (uint32_t i = 0; i < count; i++)
            if (contains_await(items[i]))
                return true;
    }
    return false;
}

/* [expr.await]/5: what a value computed earlier in the expression is
   after the suspension: the register it was in is not the resumed
   function's, so it goes through the frame */
Address Emitter::await_spill(Value v, Scalar s)
{
    uint32_t size = ::codegen::gen::scalar_size(s);
    Address at = {.at = b->slot(size, size, -1), .align = size};
    b->store({.address = at.at, .scalar = s, .align = size}, v);
    return at;
}

Value Emitter::await_reload(const Address &at, Scalar s)
{
    return b->load({.address = at.at, .scalar = s, .align = at.align});
}

/* [expr.await]/5: the awaiter, await_ready and, if not ready, the state, the
   suspension and the return; the point the coroutine goes on from is a
   state of the resume function's switch */
bool Emitter::await_begin(const SemanticNode &n)
{
    if (!in_coroutine || resume_labels.empty())
        return refuse("an await expression outside a coroutine's body");
    auto awaited = n.as<SemanticNode::Kind::Await>();
    keep_temporaries = true;
    bool declared = statement(awaited.declaration());
    keep_temporaries = false;
    if (!declared)
        return false;
    Label resume = b->label(), later = b->label(), suspended = b->label();
    auto state = static_cast<int64_t>(resume_labels.size());
    resume_labels.append(resume);
    if (!branch_on(awaited.ready(), resume, later))
        return false;
    b->place(later);
    b->store({.address = state_address, .scalar = Scalar::I32, .align = 4},
             b->integer(vir::Type::I32, state));
    if (!await_suspend_call(awaited.suspend(), suspended, resume, true))
        return false;
    b->place(suspended);
    b->return_void();
    b->place(resume);
    return true;
}

/* [stmt.return.coroutine]/2: the promise's return call, the variables of the
   scopes left destroyed, then the final suspend point */
bool Emitter::coroutine_return(const SemanticNode &n)
{
    if (!in_coroutine || resume_labels.empty())
        return refuse("a co_return outside a coroutine's body");
    {
        FullExpression whole(*this);
        if (!discard(
                n.as<SemanticNode::Kind::CoroutineReturn>().expression()) ||
            !whole.end())
            return false;
    }
    if (!leave(0, false))
        return false;
    b->branch(final_label);
    return true;
}

/* [dcl.fct.def.coroutine]/5: the final suspend point: if it does not
   suspend the frame is destroyed, otherwise the resume function is null (the
   handle is done) and the coroutine waits for its destroy function */
bool Emitter::coroutine_final_suspend(
    const SemanticAnalysis::CoroutineRecord &rec)
{
    b->place(final_label);
    auto mark = cleanups.size();
    auto final_point = node(rec.final_suspend).as<SemanticNode::Kind::Await>();
    if (!statement(final_point.declaration()))
        return false;
    Label destroy_now = b->label(), later = b->label(), suspended = b->label();
    if (!branch_on(final_point.ready(), destroy_now, later))
        return false;
    b->place(later);
    b->store({.address = coroutine_frame, .scalar = Scalar::Ptr, .align = 8},
             b->integer(vir::Type::Ptr, 0));
    b->store(
        {.address = state_address, .scalar = Scalar::I32, .align = 4},
        b->integer(vir::Type::I32, static_cast<int64_t>(resume_labels.size())));
    if (!await_suspend_call(final_point.suspend(), suspended, destroy_now,
                            true))
        return false;
    b->place(suspended);
    b->return_void();
    b->place(destroy_now);
    if (!discard(final_point.resume()) || !leave(mark, true))
        return false;
    uint32_t resume = 0, destroy = 0, frame_align = 16;
    uint64_t bytes = 0, shared_end = 0;
    r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes, &frame_align,
                           &shared_end);
    Signature call;
    call.parameter(Scalar::Ptr);
    b->call(b->symbol_address(destroy), call, &coroutine_frame, 1, Scalar::I64,
            false);
    b->return_void();
    return true;
}

bool Emitter::build_coroutine_resume(vir::Function *f)
{
    SemanticAnalysis::CoroutineRecord rec;
    if (!coroutine_find(rec))
        return refuse("a coroutine whose promise is not known");
    const Entity &x = a.entity_table[r.function];
    const SemanticNode &body = node(x.definition);
    auto parts = body.as<SemanticNode::Kind::FunctionBody>();
    if (parts.member_initializers() || parts.destructions())
        return refuse("a coroutine with member initializers");
    Signature signature;
    signature.parameter(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value frame = b->parameter(0, Scalar::Ptr);
    coroutine_frame = frame;
    in_coroutine = true;
    b->frame_reserve(frame, FrameHeader, FrameSlots);
    if (!coroutine_layout(rec))
        return false;
    /* the parameters, where the ramp copied them ([dcl.fct.def.coroutine]/13) */
    CheckedSpan<const uint32_t> items =
        a.semantics.items(parts.parameters_first());
    uint32_t declared = record(x.type).parameter_count;
    bool with_this = parts.parameters_count() == declared + 1;
    for (uint32_t i = 0; i < parts.parameters_count(); i++) {
        if (!items[i])
            continue;
        EntityIndex e = entity_index_in(items[i]);
        Local l;
        if (!add_local(a.declared_or_none(e), a.entity_table[e].type, l))
            return false;
        if (with_this && i == 0)
            this_entity = a.declared_or_none(e);
    }
    if (this_entity)
        for (const Local &l : locals)
            if (l.entity == this_entity && !l.reference)
                this_value = b->load(l.place);
    /* the initial suspend point's awaiter, which await_resume is called on
       when the coroutine first runs */
    auto initial = node(rec.initial_suspend).as<SemanticNode::Kind::Await>();
    EntityIndex awaiter = node(initial.declaration()).entity_a();
    Local awaiter_local;
    if (!add_local(a.declared_or_none(awaiter), a.entity_table[awaiter].type,
                   awaiter_local))
        return false;
    uint64_t shared_end = (b->frame_bytes() + 7) / 8 * 8;
    Label dispatch = b->label();
    b->branch(dispatch);
    Label first = b->label();
    resume_labels.append(first);
    final_label = b->label();
    b->place(first);
    if (!discard(initial.resume()))
        return false;
    Cleanup c;
    if (cleanup_of(a.entity_table[awaiter].type, awaiter_local.place.address,
                   c) &&
        !run(c))
        return false;
    debug_body = parts.block();
    /* [dcl.fct.def.coroutine]/5: a function-try-block is the body, a try
       statement inside the promise's own */
    /* /4: the body and the implicit co_return are in a try whose handler
       catch (...) calls unhandled_exception */
    bool catches = r.exceptions && rec.unhandled_exception;
    if (catches)
        begin_coroutine_try();
    if (parts.handlers())
        begin_try(node(parts.handlers()));
    if (!statement(parts.block()))
        return false;
    if (parts.handlers() && !end_try(node(parts.handlers()), false))
        return false;
    if (!b->is_terminated()) {
        /* [stmt.return.coroutine]/3: flowing off the end is co_return; */
        if (rec.return_void) {
            FullExpression whole(*this);
            if (!discard(rec.return_void) || !whole.end())
                return false;
        }
        if (!leave(0, false))
            return false;
        b->branch(final_label);
    }
    if (catches && !end_coroutine_try(rec))
        return false;
    if (!coroutine_final_suspend(rec))
        return false;
    b->place(dispatch);
    Value state =
        b->load({.address = state_address, .scalar = Scalar::U32, .align = 4});
    OwnedArray<::codegen::gen::SwitchArm> arms;
    for (uint32_t i = 0; i < resume_labels.size(); i++)
        arms.append({.lo = i, .hi = i, .target = resume_labels[i]});
    Label bad = b->label();
    b->switch_on(state, bad, arms.data(), arms.size());
    b->place(bad);
    b->trap();
    if (needs_flags)
        return refuse("a conditional temporary in a coroutine");
    if (!finish_function({}, {}))
        return false;
    if (b->frame_failed)
        return refuse("a coroutine with more frame objects than are reserved");
    uint32_t frame_align = b->frame_alignment();
    r.unit.coroutine_frame_size(r.function,
                                (b->frame_bytes() + frame_align - 1) /
                                    frame_align * frame_align,
                                frame_align, shared_end);
    return true;
}

void Emitter::begin_coroutine_try()
{
    tries.append({.mark = cleanups.size(),
                  .first_pad = try_pads.size(),
                  .handlers = {},
                  .coroutine_catch_all = true,
                  .dispatch = b->label(),
                  .exception = {.address = b->slot(8, 8),
                                .scalar = Scalar::Ptr,
                                .align = 8},
                  .selector = {.address = b->slot(4, 4),
                               .scalar = Scalar::I32,
                               .align = 4}});
}

/* [dcl.fct.def.coroutine]/4: catch (...) { promise.unhandled_exception(); },
   after which the coroutine goes on to its final suspend point */
bool Emitter::end_coroutine_try(const SemanticAnalysis::CoroutineRecord &rec)
{
    TryScope t = tries.back();
    if (try_pads.size() == t.first_pad && !t.reached) {
        tries.resize(tries.size() - 1);
        return true;
    }
    Label done = b->label();
    if (!b->is_terminated())
        b->branch(done);
    for (size_t i = t.first_pad; i < try_pads.size(); i++) {
        const Pad p = try_pads[i];
        OwnedArray<uint32_t> clauses;
        if (!catch_clauses(p.scope, clauses))
            return false;
        Value selector;
        Value exception =
            b->landing_pad(p.label, clauses.data(), clauses.size(),
                           p.count || t.mark, selector);
        if (!run_pad_cleanups(p, true))
            return false;
        b->store(t.exception, exception);
        b->store(t.selector, selector);
        b->branch(t.dispatch);
    }
    try_pads.resize(t.first_pad);
    tries.resize(tries.size() - 1);
    cleanups.resize(t.mark);
    b->place(t.dispatch);
    Signature begin;
    begin.parameter(Scalar::Ptr);
    begin.result(Scalar::Ptr);
    Value exception = b->load(t.exception);
    b->call(b->symbol_address(begin_catch_symbol), begin, &exception, 1,
            Scalar::Ptr, true);
    /* __cxa_end_catch when the handler is left, by any way (a rethrow in
       unhandled_exception leaves the resume function) */
    auto mark = cleanups.size();
    cleanups.append({.object = b->integer(vir::Type::Ptr, 0),
                     .destructor = {},
                     .function = end_catch_symbol});
    {
        FullExpression whole(*this);
        if (!discard(rec.unhandled_exception) || !whole.end())
            return false;
    }
    if (!leave(mark, true))
        return false;
    b->branch(final_label);
    b->place(done);
    b->branch(final_label);
    return true;
}

bool Emitter::build_coroutine_destroy(vir::Function *f)
{
    SemanticAnalysis::CoroutineRecord rec;
    if (!coroutine_find(rec))
        return refuse("a coroutine whose promise is not known");
    Signature signature;
    signature.parameter(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value frame = b->parameter(0, Scalar::Ptr);
    uint32_t align = align_of(rec.promise);
    uint64_t at = (FrameHeader + align - 1) / align * align;
    Value promise = b->offset(frame, static_cast<int64_t>(at));
    QualifiedType element;
    Optional<sema::Function> destructor =
        a.emitted_destructor(rec.promise, element);
    if (destructor && !destroy(promise, destructor.value(), {}))
        return false;
    /* [dcl.fct.def.coroutine]/13: then the parameter copies, last first, found
       by the layout the ramp and the resume function made them in */
    {
        struct Copy {
            uint64_t at;
            sema::Function destructor;
        };
        OwnedArray<Copy> copies;
        uint64_t cursor = FrameHeader;
        auto place = [&](uint64_t size, uint32_t alignment) {
            uint64_t placed = (cursor + alignment - 1) / alignment * alignment;
            cursor = placed + size;
            return placed;
        };
        uint64_t promise_size = a.size_of_type(rec.promise);
        if (!promise_size)
            promise_size = 1;
        place(promise_size, align);
        place(8, 8);
        const Entity &coroutine = a.entity_table[r.function];
        auto parts =
            node(coroutine.definition).as<SemanticNode::Kind::FunctionBody>();
        CheckedSpan<const uint32_t> items =
            a.semantics.items(parts.parameters_first());
        for (uint32_t i = 0; i < parts.parameters_count(); i++) {
            if (!items[i])
                continue;
            EntityIndex e = entity_index_in(items[i]);
            QualifiedType t = a.entity_table[e].type;
            uint64_t size = 0;
            uint32_t alignment = 1;
            bool object = false;
            Scalar s = Scalar::I64;
            if (!local_footprint(a.declared_or_none(e), t, size, alignment,
                                 object, s))
                return false;
            uint64_t placed = place(size, alignment);
            QualifiedType part;
            Optional<sema::Function> d = a.emitted_destructor(t, part);
            if (object && d && record(t).kind == Type::Kind::ClassType)
                copies.append({.at = placed, .destructor = d.value()});
        }
        for (uint32_t i = copies.size(); i-- > 0;)
            if (!destroy(b->offset(frame, static_cast<int64_t>(copies[i].at)),
                         copies[i].destructor, {}))
                return false;
    }
    uint32_t resume = 0, destroy_function = 0, frame_align = 16;
    uint64_t bytes = 0;
    uint64_t shared_end = 0;
    r.unit.coroutine_parts(r.function, &resume, &destroy_function, &bytes,
                           &frame_align, &shared_end);
    Signature release;
    release.parameter(Scalar::Ptr);
    std::array<Value, 2> released = {frame,
                                     b->integer(vir::Type::I64, frame_align)};
    const char *deallocator = "_ZdlPv";
    uint32_t arguments = 1;
    if (frame_align > 16) {
        deallocator = "_ZdlPvSt11align_val_t";
        release.parameter(Scalar::I64);
        arguments = 2;
    }
    if (rec.deallocation_function) {
        /* [dcl.fct.def.coroutine]/12: the promise's operator delete, with
           the frame's size when it takes one */
        SymbolIndex symbol =
            r.unit.symbol_of(a.declared_of(rec.deallocation_function));
        if (!symbol)
            return refuse("a promise's operator delete without a symbol");
        Signature own;
        own.parameter(Scalar::Ptr);
        std::array<Value, 2> own_values = {
            frame, b->integer(vir::Type::I64, static_cast<int64_t>(bytes))};
        uint32_t own_count = 1;
        if (rec.deallocation_sized) {
            own.parameter(Scalar::I64);
            own_count = 2;
        }
        b->call(b->symbol_address(symbol.index), own, own_values.data(),
                own_count, Scalar::I64, false);
    } else {
        b->call(coroutine_symbol_address(deallocator), release, released.data(),
                arguments, Scalar::I64, false);
    }
    b->return_void();
    return finish_function({}, {});
}

} // namespace cplusplus::codegen::virbuild
