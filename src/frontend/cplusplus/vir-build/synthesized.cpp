/* function.cpp: the synthesized functions (thunks, deleting destructors, ...) and build_function */
#include "function-internal.h"

namespace cplusplus::codegen::virbuild
{

/* the parameters forwarded as they came, so that no object is copied */
bool Emitter::build_thunk(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    Signature signature, called;
    Argument result;
    bool returns = false;
    OwnedArray<Argument> parameters, again;
    if (record(x.type).variadic)
        return refuse("a thunk of a variadic function");
    if (!signature_of(x.type, true, signature, result, returns, parameters) ||
        !signature_of(x.type, true, called, result, returns, again))
        return refuse(signature_reason);
    /* Apple's arm64: the destructor the thunk calls returns this, and so
       does the thunk */
    bool returns_this = r.synthesis.returns_this && structors_return_this();
    if (returns_this) {
        signature.result(Scalar::Ptr);
        called.result(Scalar::Ptr);
    }
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    OwnedArray<Value> arguments;
    bool in_result = returns && result.aggregate &&
                     result.passing.kind == Passing::Kind::Result;
    if (in_result)
        arguments.append(b->result_pointer());
    size_t object = arguments.size();
    arguments.append(b->parameter(0, Scalar::Ptr));
    for (uint32_t i = 0; i < parameters.size(); i++) {
        const Argument &p = parameters[i];
        if (!p.aggregate || p.indirect) {
            arguments.append(b->parameter(i + 1, p.scalar));
        } else if (p.passing.kind == Passing::Kind::Registers) {
            for (uint32_t k = 0; k < p.passing.pieces; k++)
                arguments.append(
                    b->parameter_piece(i + 1, k, p.passing.classes[k]));
        } else {
            arguments.append(b->parameter(i + 1, Scalar::Ptr));
        }
    }
    Value self = arguments[object];
    Value adjusted = self;
    if (r.synthesis.adjustment)
        adjusted = b->offset(self, r.synthesis.adjustment);
    /* (a Microsoft vcall thunk's `vcall` is the slot it calls through, not an
       adjustment of this) */
    if (r.synthesis.vcall && !r.synthesis.through_table) {
        Value table =
            b->load({.address = self, .scalar = Scalar::Ptr, .align = 8});
        Value by = b->load({.address = b->offset(table, r.synthesis.vcall),
                            .scalar = Scalar::I64,
                            .align = 8});
        adjusted = b->offset(adjusted, by);
    }
    arguments[object] = adjusted;
    Value callee;
    if (r.synthesis.through_table) {
        /* (the table of the object itself: no adjustment) */
        Value table =
            b->load({.address = self, .scalar = Scalar::Ptr, .align = 8});
        callee = b->load({.address = b->offset(table, r.synthesis.vcall),
                          .scalar = Scalar::Ptr,
                          .align = 8});
    } else {
        callee = b->symbol_address(r.synthesis.target);
    }
    auto count = arguments.size();
    if (returns_this) {
        b->return_value(b->call(callee, called, arguments.data(), count,
                                Scalar::Ptr, true));
    } else if (returns && result.aggregate) {
        std::array<Value, 4> pieces;
        b->call(callee, called, arguments.data(), count, &result.passing,
                pieces.data());
        b->return_pieces(result.passing, pieces.data());
    } else {
        Value v = b->call(callee, called, arguments.data(), count,
                          result.scalar, returns);
        if (returns && r.synthesis.result_adjustment)
            return_adjusted(v, x.type);
        else if (returns)
            b->return_value(b->to_piece(v, result.scalar));
        else
            b->return_void();
    }
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

/* a covariant thunk's return of v, the overrider's pointer or reference:
   the base's address in it; [class.virtual]/8's pointer may be null, which
   stays null */
void Emitter::return_adjusted(Value v, QualifiedType function)
{
    const struct Type &returned =
        a.type_table[record(function).operand.unqualified()];
    if (returned.kind == Type::Kind::Pointer) {
        Label adjust = b->label(), null = b->label();
        b->branch_if(truth(v, Scalar::Ptr), adjust, null);
        b->place(null);
        b->return_value(v);
        b->place(adjust);
    }
    b->return_value(b->offset(v, r.synthesis.result_adjustment));
}

bool Emitter::build_deleting(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    /* [expr.delete]/7: the storage of one that throws is released on the way
       out, by a pad */
    bool throwing = r.exceptions && !function_cannot_throw(x);
    Signature signature, one, released;
    signature.parameter(Scalar::Ptr);
    one.parameter(Scalar::Ptr);
    released.parameter(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value self = b->parameter(0, Scalar::Ptr);
    /* (declared as the destructor has it, its result not used) */
    if (structors_return_this())
        one.result(Scalar::Ptr);
    Label pad;
    if (throwing) {
        uint32_t personality = 0;
        if (!r.unit.eh_symbols(&personality, &begin_catch_symbol,
                               &terminate_symbol, &end_catch_symbol,
                               &rethrow_symbol))
            return refuse("a deleting destructor without exception symbols");
        b->personality(personality);
        pad = b->label();
        b->unwind_to(pad);
    }
    /* [expr.delete]/6: a destroying operator delete destroys the object
       itself (its tag argument, an empty class, takes no register) */
    if (r.synthesis.destroying) {
        b->call(b->symbol_address(r.synthesis.deallocation), released, &self, 1,
                Scalar::Ptr, false);
        b->return_void();
        if (!b->finish())
            return refuse("a VIR limit");
        return true;
    }
    b->call(b->symbol_address(r.synthesis.target), one, &self, 1, Scalar::Ptr,
            structors_return_this());
    if (throwing)
        b->unwind_to({});
    std::array<Value, 2> arguments = {self, {}};
    uint32_t count = 1;
    if (r.synthesis.sized) {
        released.parameter(Scalar::U64);
        arguments[1] = word(r.synthesis.size);
        count = 2;
    }
    b->call(b->symbol_address(r.synthesis.deallocation), released,
            arguments.data(), count, Scalar::Ptr, false);
    b->return_void();
    if (throwing) {
        Value exception = b->landing_pad(pad, false);
        b->call(b->symbol_address(r.synthesis.deallocation), released,
                arguments.data(), count, Scalar::Ptr, false);
        b->resume(exception);
    }
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_calls(vir::Function *f)
{
    Signature signature, none;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Label done = b->label();
    if (r.synthesis.guard) {
        Place guard = {
            .address = b->thread_address(r.synthesis.guard, r.synthesis.model),
            .scalar = Scalar::U8,
            .align = 1};
        Label first = b->label();
        b->branch_if(truth(b->load(guard), Scalar::U8), done, first);
        b->place(first);
        b->store(guard, b->integer(vir::Type::I32, 1));
    }
    for (uint32_t called : r.synthesis.calls)
        b->call(b->symbol_address(called), none, Scalar::Ptr, false);
    b->branch(done);
    b->place(done);
    b->return_void();
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_destroy_array(vir::Function *f)
{
    Signature signature;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    Value first;
    if (r.synthesis.per_thread)
        first = b->thread_address(r.synthesis.object, r.synthesis.model);
    else
        first = b->symbol_address(r.synthesis.object);
    cleanups.append({.object = first,
                     .destructor = r.synthesis.destructor,
                     .count = r.synthesis.count,
                     .step = r.synthesis.size});
    if (!leave(0, true))
        return false;
    b->return_void();
    if (!emit_pads())
        return false;
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_thread_wrapper(vir::Function *f)
{
    Signature signature, none;
    signature.result(Scalar::Ptr);
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    if (r.synthesis.target) {
        Value init = b->symbol_address(r.synthesis.target);
        Label done = b->label();
        if (r.synthesis.weak) {
            Label there = b->label();
            b->branch_if(truth(init, Scalar::Ptr), there, done);
            b->place(there);
        }
        b->call(init, none, Scalar::Ptr, false);
        b->branch(done);
        b->place(done);
    }
    Value object = b->thread_address(r.synthesis.object, r.synthesis.model);
    if (r.synthesis.reference)
        object =
            b->load({.address = object, .scalar = Scalar::Ptr, .align = 8});
    b->return_value(b->to_piece(object, Scalar::Ptr));
    if (!b->finish())
        return refuse("a VIR limit");
    return true;
}

bool Emitter::build_initializer(vir::Function *f)
{
    const Entity &x = a.entity_table[r.function];
    SemanticIndex init = x.definition;
    QualifiedType element, referee;
    Optional<sema::Function> destructor = a.emitted_destructor(x.type, element);
    bool constant = r.synthesis.constant;
    Type::Kind k = record(x.type).kind;
    Scalar s = Scalar::I64;
    bool reference = referee_of(x.type, referee);
    bool object_like = in_memory(x.type) || k == Type::Kind::Array;
    if (!constant && !reference && !object_like && !scalar_of(x.type, s))
        return refuse("a static of this type with dynamic initialization");
    StaticGuard g;
    SymbolIndex object_symbol = r.unit.symbol_of(a.declared_of(r.function));
    if (!guard_of(a.declared_of(r.function), &g) || !object_symbol)
        return refuse("a static without a symbol");
    Signature signature;
    FunctionBuilder builder(f, r.target, r.symbol, signature, r.windows);
    b = builder;
    static_root = init;
    Label entry, start;
    open_entry(entry, start);
    Label done = b->label();
    if (r.synthesis.guard) {
        Place guard = {.address = b->symbol_address(r.synthesis.guard),
                       .scalar = Scalar::I64,
                       .align = 8};
        Label first = b->label();
        b->branch_if(truth(b->load(guard), Scalar::I64), done, first);
        b->place(first);
        b->store(guard, word(1));
    }
    Value object;
    if (r.synthesis.per_thread)
        object = b->thread_address(object_symbol.index, r.synthesis.model);
    else
        object = b->symbol_address(object_symbol.index);
    if (!static_object(a.variable_of(r.function), init, g, object, {}, constant,
                       destructor, s))
        return false;
    b->branch(done);
    b->place(done);
    b->return_void();
    return finish_function(entry, start);
}

} // namespace cplusplus::codegen::virbuild

namespace cplusplus::codegen
{
using virbuild::Emitter;

bool build_function(const FunctionRequest &request, vir::Function *f,
                    const char **why)
{
    if (request.synthesis.kind == Synthesis::Kind::Calls ||
        request.synthesis.kind == Synthesis::Kind::Initialize ||
        request.synthesis.kind == Synthesis::Kind::DestroyArray ||
        request.synthesis.kind == Synthesis::Kind::ThreadWrapper) {
        auto synthesize = [&](Emitter &e) {
            if (request.synthesis.kind == Synthesis::Kind::Calls)
                return e.build_calls(f);
            if (request.synthesis.kind == Synthesis::Kind::DestroyArray)
                return e.build_destroy_array(f);
            if (request.synthesis.kind == Synthesis::Kind::ThreadWrapper)
                return e.build_thread_wrapper(f);
            return e.build_initializer(f);
        };
        Emitter e(request, false);
        bool built = synthesize(e);
        *why = e.why;
        if (built && e.needs_flags) {
            /* (built again, with the conditional temporaries' flags
               cleared at entry; the first build's debug events dropped) */
            request.named_blocks.debug_events.clear();
            Emitter again(request, true);
            built = synthesize(again);
            *why = again.why;
        }
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::CoroutineResume) {
        /* (built twice: the first build's slots are the frame's plan) */
        Emitter first(request, false);
        bool built = first.build_coroutine_resume(f);
        *why = first.why;
        if (!built)
            return false;
        Emitter second(request, false);
        for (const auto &slot : first.frame_plan)
            second.frame_plan.append(slot);
        built = second.build_coroutine_resume(f);
        *why = second.why;
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::CoroutineDestroy) {
        Emitter e(request, false);
        bool built = e.build_coroutine_destroy(f);
        *why = e.why;
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::Deleting) {
        Emitter e(request, false);
        bool built = e.build_deleting(f);
        *why = e.why;
        return built;
    }
    if (request.synthesis.kind == Synthesis::Kind::Thunk) {
        Emitter e(request, false);
        bool built = e.build_thunk(f);
        *why = e.why;
        return built;
    }
    {
        Emitter e(request, false);
        bool built = e.build(f);
        *why = e.why;
        if (!built || !e.needs_flags) {
            e.protector_facts(request.named_blocks);
            return built;
        }
    }
    request.named_blocks.debug_events.clear();
    Emitter again(request, true);
    bool built = again.build(f);
    *why = again.why;
    again.protector_facts(request.named_blocks);
    return built;
}

} // namespace cplusplus::codegen
