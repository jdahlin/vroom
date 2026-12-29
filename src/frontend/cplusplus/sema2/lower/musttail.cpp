/*
 * musttail.cpp: [ext:clang_musttail] a return statement's call made by a
 * jump.  clang's rules on the signatures and the scopes are the analysis's
 * (rules/statement/musttail.cpp); what only the code made can tell is
 * refused here: never an ordinary call.
 */
module;

#include <array>

module cplusplus;

import :internal;
import :lower;

extern "C++" {

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Passing;
using codegen::gen::Scalar;
using codegen::gen::Value;

void Lowering::refuse_tail(Location at, const char *what)
{
    refuse(at, "ext:clang_musttail", what);
}

/* nothing of this frame is left to destroy after the call */
bool Lowering::nothing_to_destroy() const
{
    bool nothing = true;
    for (const LiveObject &entry : live) {
        bool destroyed = entry.kind != LiveObject::Kind::Done &&
                         (entry.kind != LiveObject::Kind::Object || !entry.of ||
                          !trivially_destructible(*entry.of));
        nothing = nothing && !destroyed;
    }
    return nothing;
}

void Lowering::tail_return(Statement s, FunctionBuilder &b)
{
    Expression returned_value = s.operand()->returned_call();
    if (!returned_value.is_call()) {
        refuse_tail(s.where(), "a musttail call of this form");
        return;
    }
    if (lowered && lowered->name().is_destructor()) {
        refuse_tail(s.where(), "a musttail call in a destructor");
        return;
    }
    if (back_end.instruments_functions()) {
        refuse_tail(s.where(), "a musttail call under -finstrument-functions");
        return;
    }
    bool in_memory = returned.aggregate;
    /* (WebAssembly: a tail call passes the caller's result object on) */
    const bool passes_memory = vir::target_is_wasm(back_end.target());
    const bool by_address =
        in_memory && returned.passing.kind != Passing::Kind::Registers;
    if (by_address && (!passes_memory || !result_object)) {
        refuse_tail(s.where(), "a musttail call with a result in memory");
        return;
    }
    Optional<Value> into;
    if (by_address)
        into = result_object;
    else if (in_memory)
        into = temporary(lowered->return_type(), b);
    pending_tail = true;
    Value value = call(returned_value, b, into);
    if (pending_tail)
        refuse_tail(s.where(), "a musttail call of this form");
    pending_tail = false;
    if (failed)
        return;
    if (by_address) {
        b.return_void();
        return;
    }
    if (in_memory) {
        std::array<Value, 4> pieces{};
        b.load_pieces(returned.passing, *into, returned.passing.align,
                      pieces.data());
        b.return_pieces(returned.passing, pieces.data());
        return;
    }
    if (returned_value.type().is_void()) {
        b.return_void();
        return;
    }
    Scalar scalar = *scalar_of(lowered->return_type());
    b.return_scalar(value, scalar);
}

/* the call a musttail return makes, its arguments about to be passed: why
   the frame cannot go before it ("" when it can) */
const char *Lowering::no_tail_call(Expression e, bool non_throwing_callee,
                                   const AbiSignature &abi, bool variadic)
{
    if (back_end.exceptions() && !non_throwing_callee && function_terminates)
        return "a musttail call that needs a terminate pad";
    if (function_filters && !non_throwing_callee)
        return "a musttail call in a function with a dynamic exception "
               "specification";
    if (variadic)
        return "a musttail call to a variadic function";
    const bool passes_memory = vir::target_is_wasm(back_end.target());
    if (!passes_memory && abi.has_result && abi.result.aggregate &&
        abi.result.passing.kind != Passing::Kind::Registers)
        return "a musttail call with a result in memory";
    for (const AbiSignature::Group &group : abi.groups)
        if (!passes_memory && group.passed.aggregate &&
            group.passed.passing.kind != Passing::Kind::Registers)
            return "a musttail call with a class argument in memory";
    for (Expression argument : e.arguments())
        if (argument.kind() == ExpressionKind::Materialize)
            return "a musttail call with a temporary argument";
    if (!nothing_to_destroy())
        return "a musttail return with objects to destroy";
    return "";
}

} // namespace cplusplus::sema2

} // extern "C++"
