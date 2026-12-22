/*
 * coroutine-builtins.cpp: [ext:clang_builtin_functions] the coroutine handle
 * builtins std::coroutine_handle is written with.  The
 * frame, as clang's: the resume function, null once the coroutine is done, the destroy
 * function, then the promise at its own alignment.
 */
#include <algorithm>

#include "lowering.h"

namespace cplusplus::sema2
{

using codegen::gen::FunctionBuilder;
using codegen::gen::Scalar;
using codegen::gen::Value;

/* [impl.clang] the frame of __builtin_coro_noop: resuming and destroying it
   both call a function that does nothing */
Symbol Lowering::noop_coroutine(Location at)
{
    if (noop)
        return noop->frame;
    static constexpr const char *function_name = "__NoopCoro_ResumeDestroy";
    static constexpr const char *frame_name = ".L__NoopCoro_Frame";
    Symbol function =
        back_end.defined_function(function_name, strlen(function_name), true);
    std::array<uint8_t, 16> bytes{};
    std::array<cc::RawRelocation, 2> relocations{};
    for (uint32_t i = 0; i < 2; i++)
        relocations[i] = {.offset = 8 * i,
                          .reference = function.reference(),
                          .addend = 0,
                          .size = 8,
                          .image_relative = false};
    /* (writable, as any coroutine's frame) */
    Symbol frame = back_end.defined_contents(
        frame_name, strlen(frame_name), bytes.data(), bytes.size(), 8,
        CheckedSpan<const cc::RawRelocation>(relocations.data(),
                                             relocations.size()),
        false, ObjectLinkage::Internal);
    noop = NoopCoroutine{.frame = frame, .function = function, .at = at};
    return frame;
}

void Lowering::noop_coroutine_body()
{
    noop_defined = true;
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    vir::Function built{};
    FunctionBuilder b(&built, back_end.target(), noop->function.reference(),
                      signature, back_end.windows());
    begin_generated();
    (void)end_generated(noop->function, built, noop->at, b);
}

Value Lowering::coroutine_builtin(Expression e, BuiltinId which,
                                  const ScratchFrame<Value> &arguments,
                                  FunctionBuilder &b)
{
    if (which == BuiltinId::CoroutineNoop)
        return b.symbol_address(noop_coroutine(e.where()).reference());
    Value frame = arguments[0];
    if (which == BuiltinId::CoroutineDone) {
        Value resume =
            b.load({.address = frame, .scalar = Scalar::Ptr, .align = 8});
        return b.compare(codegen::gen::Compare::Eq, resume,
                         b.integer(vir::Type::Ptr, 0), false);
    }
    if (which == BuiltinId::CoroutinePromise) {
        auto alignment = constant(e.argument(1));
        auto from_promise = constant(e.argument(2));
        if (!alignment || !from_promise) {
            refuse(e.where(), "ext:clang_builtin_functions",
                   "a __builtin_coro_promise whose alignment or direction is "
                   "no constant");
            return frame;
        }
        int64_t offset = std::max(*alignment, int64_t{16});
        if (*from_promise)
            offset = -offset;
        return b.offset(frame, offset);
    }
    Value from = frame;
    if (which == BuiltinId::CoroutineDestroy)
        from = b.offset(frame, 8);
    Value code = b.load({.address = from, .scalar = Scalar::Ptr, .align = 8});
    codegen::gen::Signature signature;
    signature.parameter(Scalar::Ptr);
    /* (the coroutine's body can throw through unhandled_exception) */
    before_call(true, b);
    (void)b.call(code, signature, &frame, 1, Scalar::I32, false);
    b.unwind_to({});
    return b.integer(vir::Type::I32, 0);
}

} // namespace cplusplus::sema2
