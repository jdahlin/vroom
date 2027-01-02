/*
 * processor-builtins.cpp: C's calls of the builtins that are instructions of x86-64 or WebAssembly, which the library
 * has the code of (codegen/x86-builtins.h, WasmLaneOperations).
 */
#include <optional>
#include <stdint.h>

#include "arch/wasm/features.h"
#include "codegen/lane-operations.h"
#include "codegen/x86-builtins.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "frontend/wasm-builtins.h"
#include "lowering.h"

namespace cc::lower
{

using codegen::X86BuiltinCall;
using codegen::X86StencilCode;
using codegen::gen::BuiltinCall;
using codegen::gen::WasmLaneOperations;
using codegen::gen::X86BuiltinCode;

/* `count` of the arguments are operands: what follows them is the front end's */
class Lowering::CalledBuiltin final : public BuiltinCall
{
  public:
    CalledBuiltin(Lowering &function_lowering, BuiltinTree call, uint32_t count)
        : BuiltinCall(count), lowering(function_lowering), e(call)
    {
    }
    Shape shape(uint32_t i) const override
    {
        return shape_of(e.arguments()[i].type());
    }
    Shape result() const override
    {
        return shape_of(e.type());
    }
    std::optional<int64_t> constant(uint32_t i) override
    {
        if (const auto known = lowering.constant(e.arguments()[i]))
            return static_cast<int64_t>(*known);
        return {};
    }
    Value value(uint32_t i) override
    {
        return lowering.value(e.arguments()[i]);
    }
    void discard(uint32_t i) override
    {
        lowering.discard(e.arguments()[i]);
    }
    Value destination() override
    {
        return lowering.record_slot(e.type());
    }

  private:
    Shape shape_of(AstQualifiedType t) const
    {
        const Ctype &type = lowering.type_of(t);
        if (type.kind == AstTypeKind::Void)
            return {};
        Shape made = {.size = type.size, .align = type.align};
        if (lowering.is_vector(t)) {
            made.kind = Shape::Kind::Vector;
        } else if (codegen::gen::is_half(lowering.wide_kind(t))) {
            made.kind = Shape::Kind::Half;
        } else if (const auto s = lowering.scalar_of(t)) {
            made.kind = Shape::Kind::Scalar;
            made.scalar = *s;
        }
        return made;
    }
    Lowering &lowering;
    BuiltinTree e;
};

static codegen::X86Shape table_shape(const BuiltinCall::Shape &of)
{
    return {.bytes = static_cast<uint32_t>(of.size),
            .is_vector = of.is_vector()};
}

/* a builtin of the tables, whose row is the last argument */
std::optional<Value> Lowering::table_builtin(BuiltinTree e)
{
    const TreeList arguments = e.arguments();
    if (!arguments.size() ||
        arguments.size() > X86BuiltinCall::MOST_ARGUMENTS + 1)
        return {};
    CalledBuiltin called(*this, e, arguments.size() - 1);
    X86BuiltinCall call;
    call.table = e.builtin() == BuiltinId::X86Stencil
                     ? X86BuiltinCall::Table::Stencils
                     : X86BuiltinCall::Table::Instructions;
    call.count = called.count();
    call.row =
        static_cast<uint32_t>(constant(arguments[call.count]).value_or(0));
    call.result = table_shape(called.result());
    for (uint32_t i = 0; i < call.count; i++) {
        X86BuiltinCall::Argument &argument = call.arguments[i];
        argument.shape = table_shape(called.shape(i));
        if (argument.shape.is_vector)
            continue;
        const auto known = called.constant(i);
        argument.is_constant = known.has_value();
        argument.value = known.value_or(0);
    }
    const auto meaning = codegen::gen::x86_builtin_meaning(
        call, x86_features_get(unit, static_cast<uint32_t>(function)));
    codegen::gen::VectorCode code = vectors();
    if (auto made = X86BuiltinCode(*b, code).call(called, meaning))
        return made;
    switch (meaning.code.problem) {
    case X86StencilCode::Problem::None:
        break;
    case X86StencilCode::Problem::Feature:
        refuse(e.location(), "'%s' needs target feature %s", meaning.name,
               meaning.code.feature);
        break;
    case X86StencilCode::Problem::NotConstant:
        refuse(e.location(), "argument to '%s' must be a constant integer",
               meaning.name);
        break;
    case X86StencilCode::Problem::OutOfRange:
        refuse(e.location(), "constant argument to '%s' is out of range",
               meaning.name);
        break;
    }
    return {};
}

/* ... and WebAssembly's */
std::optional<Value> Lowering::wasm_builtin(BuiltinTree e)
{
    const TreeList arguments = e.arguments();
    if (e.builtin() == BuiltinId::WasmFunctionTest) {
        const Value pointer = value(arguments[0]);
        if (is_declined())
            return Value{};
        return b->function_test(pointer,
                                static_cast<uint32_t>(arguments[0].type()));
    }
    if (e.builtin() != BuiltinId::Wasm || !arguments.size())
        return {};
    CalledBuiltin called(*this, e, arguments.size() - 1);
    const frontend::WasmBuiltin &row =
        frontend::wasm_builtins[static_cast<size_t>(
            constant(arguments[called.count()]).value_or(0))];
    if (row.feature && !ast_builder_has_wasm_feature(unit, row.feature)) {
        refuse(e.location(), "'%s' needs target feature %s", row.name,
               ::wasm::feature_name(row.feature));
        return {};
    }
    if (row.form == frontend::WasmBuiltinForm::Half) {
        refuse(e.location(), "'%s': vcc has no half-precision instructions",
               row.name);
        return {};
    }
    auto made = WasmLaneOperations(*b).call(row, called);
    if (!made)
        refuse(e.location(), "argument to '%s' must be a constant integer",
               row.name);
    return made;
}

std::optional<Value> Lowering::processor_builtin(BuiltinTree e)
{
    if (vir::target_is_wasm(target))
        return wasm_builtin(e);
    if (target != vir::Target::X8664linux)
        return {};
    const BuiltinId id = e.builtin();
    if (id == BuiltinId::X86Stencil || id == BuiltinId::X86Instruction)
        return table_builtin(e);
    const X86Features features =
        x86_features_get(unit, static_cast<uint32_t>(function));
    CalledBuiltin called(*this, e, e.arguments().size());
    codegen::gen::VectorCode code = vectors();
    if (id == BuiltinId::X86Crc32 &&
        x86_feature_has(features, X86_FEATURE_CRC32))
        return X86BuiltinCode(*b, code).checksum(called);
    if (id == BuiltinId::X86Blendvb &&
        x86_feature_has(features, X86_FEATURE_SSE41))
        return X86BuiltinCode(*b, code).blend_bytes(called);
    return {};
}

} // namespace cc::lower
