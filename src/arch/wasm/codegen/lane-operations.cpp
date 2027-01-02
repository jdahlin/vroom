/* lane-operations.cpp: WebAssembly's SIMD instructions for the vector
   operators, and clang's __builtin_wasm_ functions
   (include/codegen/lane-operations.h) */
#include <algorithm>
#include <array>
#include <string_view>

#include "arch/wasm/vector-operators.h"
#include "common/fail.h"
#include "codegen/lane-operations.h"

namespace codegen::gen
{

namespace
{
constexpr vir::Type any_lanes = vir::Type::I64x2;
} // namespace

Value WasmLaneOperations::instruction(const char *shape, const char *operation,
                                      Value x, Value y, vir::Type type,
                                      uint32_t /*bytes*/)
{
    const uint32_t at = ::wasm::vector_operator_find(shape, operation);

    if (at == ::wasm::vector_operator_none)
        VBUG("no such instruction in arch/wasm/vector-operators.h");
    return b.wasm(type, x, y, ::wasm::vector_operator_code(at));
}

/* ---- clang's __builtin_wasm_ functions ---- */

static vir::Type result_type(char letter, uint32_t pointer_bytes)
{
    switch (letter) {
    case 'i':
    case ' ': /* (none: a value nobody reads) */
        return vir::Type::I32;
    case 'l':
        return vir::Type::I64;
    case 'f':
        return vir::Type::F32;
    case 'd':
        return vir::Type::F64;
    case 'e':
        return vir::Type::Externref;
    case 'n':
        if (pointer_bytes == 4)
            return vir::Type::I32;
        return vir::Type::I64;
    default:
        return any_lanes;
    }
}

std::optional<Value> WasmLaneOperations::call(const frontend::WasmBuiltin &row,
                                              BuiltinCall &e)
{
    std::array<Value, 3> values = {};
    std::array<uint8_t, 16> bytes = {};
    uint32_t operands = 0;
    uint32_t choices = 0;
    for (uint32_t i = 0; i < e.count(); i++) {
        if (frontend::wasm_builtin_takes_constant(row, i)) {
            auto choice = e.constant(i);
            if (!choice || (row.form == frontend::WasmBuiltinForm::Throw &&
                            static_cast<uint64_t>(*choice) >=
                                frontend::wasm_throw_instructions.size()))
                return std::nullopt;
            bytes[choices++] = static_cast<uint8_t>(*choice & 31);
            continue;
        }
        Value v = e.value(i);
        if (e.shape(i).is_vector())
            v = b.load_vector(v, any_lanes, e.shape(i).align);
        values[operands++] = v;
    }
    const Value made = builtin(row, values.data(), operands, bytes);
    if (!e.result().is_vector())
        return made;
    Value to = e.destination();
    b.store_vector(to, made, 16);
    return to;
}

Value WasmLaneOperations::builtin(const frontend::WasmBuiltin &row,
                                  const Value *arguments, uint32_t count,
                                  const std::array<uint8_t, 16> &bytes)
{
    using Form = frontend::WasmBuiltinForm;

    if (row.form == Form::Shuffle)
        return b.shuffle_bytes(any_lanes, arguments[0], arguments[1], bytes);
    if (row.form == Form::Select)
        return b.bit_select(any_lanes, arguments[2], arguments[0],
                            arguments[1]);
    if (row.form == Form::Memory) {
        arguments++;
        count--;
    }
    std::string_view instruction = row.instruction;
    if (row.form == Form::Throw)
        instruction = frontend::wasm_throw_instructions[bytes[0]];
    std::array<Value, 3> x{};
    for (uint32_t k = 0; k < count; k++)
        x[k] = arguments[k];
    if (row.form == Form::Operator) {
        const uint32_t at =
            ::wasm::operator_named(::wasm::vector_operators, row.instruction);
        if (!count)
            x[0] = b.integer(vir::Type::I32, 0);
        if (count < 2)
            x[1] = x[0];
        return b.wasm(
            result_type(::wasm::vector_operators[at].result, b.pointer_size()),
            x[0], x[1], ::wasm::vector_operator_code(at));
    }
    /* (the operands the instruction has not are values all the same) */
    for (uint32_t k = count; k < x.size(); k++)
        x[k] = b.integer(vir::Type::I32, 0);
    const uint32_t at =
        ::wasm::operator_named(::wasm::effect_operators, instruction);
    return b.wasm_effect(
        result_type(::wasm::effect_operators[at].result, b.pointer_size()),
        x[0], x[1], x[2], at);
}

Value WasmLaneOperations::null_reference()
{
    return builtin(*frontend::wasm_builtin_named("__builtin_wasm_ref_null_"
                                                 "extern"),
                   nullptr, 0, {});
}

/* (each row names an instruction, and has its count of operands) */
static_assert(std::ranges::all_of(
    frontend::wasm_builtins, [](const frontend::WasmBuiltin &row) {
        using Form = frontend::WasmBuiltinForm;
        if (row.form == Form::Operator)
            return ::wasm::operator_named(::wasm::vector_operators,
                                          row.instruction) !=
                   ::wasm::vector_operator_none;
        return row.form == Form::Shuffle || row.form == Form::Select ||
               row.form == Form::Half || row.form == Form::Throw ||
               ::wasm::operator_named(::wasm::effect_operators,
                                      row.instruction) !=
                   ::wasm::vector_operator_none;
    }));
static_assert(std::ranges::is_sorted(frontend::wasm_builtins, {},
                                     [](const frontend::WasmBuiltin &row) {
                                         return std::string_view(row.name);
                                     }));

} // namespace codegen::gen
