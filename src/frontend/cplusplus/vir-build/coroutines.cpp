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

bool Emitter::coroutine_ramp_open()
{
    if (r.target == vir::Target::A64Darwin)
        return refuse("a coroutine on Apple's targets");
    SemanticAnalysis::CoroutineRecord rec;
    if (!coroutine_find(rec))
        return refuse("a coroutine whose promise is not known");
    uint32_t resume = 0, destroy = 0;
    uint64_t bytes = 0;
    if (!r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes) ||
        !bytes)
        return refuse("a coroutine without a resume function");
    /* [dcl.fct.def.coroutine]/9: the global operator new of the frame's size
       (a promise's own operator new is not looked for yet) */
    Signature allocate;
    allocate.result(Scalar::Ptr);
    allocate.parameter(Scalar::I64);
    Value size = b->integer(vir::Type::I64, static_cast<int64_t>(bytes));
    Value frame = b->call(coroutine_symbol_address("_Znwm"), allocate, &size, 1,
                          Scalar::Ptr, true);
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
    uint32_t resume = 0, destroy = 0;
    uint64_t bytes = 0;
    r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes);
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
    b->frame_pause(true);
    Label now = b->label(), later = b->label(), suspended = b->label(),
          out = b->label();
    if (!branch_on(initial.ready(), now, later))
        return false;
    b->place(later);
    if (!await_suspend_call(initial.suspend(), suspended, now))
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
                                 Label resume_now)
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
    return refuse("an await_suspend that returns a coroutine handle");
}

/* [expr.await]/5: the awaiter, await_ready and, if not ready, the state, the
   suspension and the return; the point the coroutine goes on from is a
   state of the resume function's switch */
bool Emitter::await_begin(const SemanticNode &n)
{
    if (!in_coroutine || resume_labels.empty())
        return refuse("an await expression outside a coroutine's body");
    auto awaited = n.as<SemanticNode::Kind::Await>();
    if (!statement(awaited.declaration()))
        return false;
    Label resume = b->label(), later = b->label(), suspended = b->label();
    auto state = static_cast<int64_t>(resume_labels.size());
    resume_labels.append(resume);
    if (!branch_on(awaited.ready(), resume, later))
        return false;
    b->place(later);
    b->store({.address = state_address, .scalar = Scalar::I32, .align = 4},
             b->integer(vir::Type::I32, state));
    if (!await_suspend_call(awaited.suspend(), suspended, resume))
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
    if (!await_suspend_call(final_point.suspend(), suspended, destroy_now))
        return false;
    b->place(suspended);
    b->return_void();
    b->place(destroy_now);
    if (!discard(final_point.resume()) || !leave(mark, true))
        return false;
    uint32_t resume = 0, destroy = 0;
    uint64_t bytes = 0;
    r.unit.coroutine_parts(r.function, &resume, &destroy, &bytes);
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
    if (parts.handlers() || parts.member_initializers() || parts.destructions())
        return refuse("a coroutine with a function-try-block");
    Signature signature;
    signature.parameter(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value frame = b->parameter(0, Scalar::Ptr);
    coroutine_frame = frame;
    in_coroutine = true;
    bool recording = frame_plan.empty();
    if (recording)
        b->frame_record(FrameHeader);
    else
        b->frame_replay(frame, FrameHeader, frame_plan.data(),
                        frame_plan.size());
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
        if (!add_local(e, a.entity_table[e].type, l))
            return false;
        if (with_this && i == 0)
            this_entity = e;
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
    if (!add_local(awaiter, a.entity_table[awaiter].type, awaiter_local))
        return false;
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
    if (!statement(parts.block()))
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
        return refuse("a coroutine frame object that is over-aligned");
    if (recording) {
        for (uint32_t i = 0; i < b->frame_slot_count(); i++)
            frame_plan.append(b->frame_slot(i));
        if (frame_plan.empty())
            frame_plan.append({.at = FrameHeader, .size = 0, .align = 1});
    }
    r.unit.coroutine_frame_size(r.function, (b->frame_bytes() + 15) / 16 * 16);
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
    EntityIndex destructor =
        a.index_of(a.emitted_destructor(rec.promise, element));
    if (destructor && !destroy(promise, destructor, {}))
        return false;
    Signature release;
    release.parameter(Scalar::Ptr);
    b->call(coroutine_symbol_address("_ZdlPv"), release, &frame, 1, Scalar::I64,
            false);
    b->return_void();
    return finish_function({}, {});
}

} // namespace cplusplus::codegen::virbuild
