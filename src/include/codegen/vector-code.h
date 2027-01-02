/*
 * vector-code.h: vectors (GNU's vector_size, clang's ext_vector_type) for every front end: an object of lanes, its
 * lanes read and written, operators, conversions and shuffles (gen/vector-code.cpp).  An operator is in whole
 * registers where the function has an instruction for it (lane-operations.h), else one operation for each lane.
 *
 * What returns false has no code for these vectors, and has built nothing that matters: the front end says so.
 */
#ifndef VCC_CODEGEN_VECTOR_CODE_H
#define VCC_CODEGEN_VECTOR_CODE_H

#include <array>
#include <cstdint>
#include <optional>

/* (read before gen.h imports vir, which has it too) */
#include "common/span.h"

#include "codegen/lane-operations.h"
#include "codegen/wide-values.h"

namespace codegen::gen
{

/* the vector registers a function may use: the widest, and the widest with integer instructions, in bytes (x86-64: 0
   without SSE2) */
struct VectorRegisters {
    uint32_t bytes = 16;
    uint32_t integer_bytes = 16;
    /* pshufb is there */
    bool byte_shuffle = false;
    /* WebAssembly with simd128 */
    bool is_wasm = false;
    /* arm64 with its vector registers */
    bool is_arm64 = false;
};

/* a vector in memory */
struct Vector {
    Value at;
    uint32_t align = 1;
    Scalar lane = Scalar::I32;
    uint32_t lanes = 0;
    uint32_t step = 1;
    uint64_t size = 0;
    /* packed bits: the lanes are its bytes */
    bool packed = false;
    /* _Float16 or __bf16 lanes, held as their bits */
    WideKind half = WideKind::None;
    /* lanes of __int128 or of a 16-byte floating-point type, each an object of two words */
    WideKind words = WideKind::None;
    /* a scalar in every lane: there is no object yet */
    Value every;

    LaneOperand lane_operand() const
    {
        return {.address = at, .align = align, .every = every};
    }
    bool has_scalar_lanes() const
    {
        return !packed && half == WideKind::None && words == WideKind::None;
    }
    /* (... in an object registers are read from) */
    bool plain() const
    {
        return has_scalar_lanes() && align >= 8;
    }
    /* what a lane that is no scalar is */
    WideKind wide() const
    {
        if (half != WideKind::None)
            return half;
        return words;
    }
    /* of packed bits: those of byte i that are lanes */
    uint32_t lanes_of_byte(uint32_t i) const
    {
        const uint32_t rest = lanes - i * 8;
        return rest < 8 ? (1U << rest) - 1 : 0xff;
    }
};

/* a vector of `lanes`, whose element is `scalar`, or `wide` if that is no scalar's kind; packed: a bit for each */
Vector vector_shape(uint32_t lanes, Scalar scalar, WideKind wide, bool packed,
                    uint64_t size, uint32_t align);

/* an operator of two lanes: arithmetic, or a comparison, which makes all ones or zero */
class LaneOperator
{
  public:
    constexpr LaneOperator(Binary operation) : binary(operation)
    {
    }
    constexpr LaneOperator(Compare comparison)
        : condition(comparison), compares(true)
    {
    }
    constexpr std::optional<Binary> arithmetic() const
    {
        if (compares)
            return std::nullopt;
        return binary;
    }
    constexpr std::optional<Compare> comparison() const
    {
        if (!compares)
            return std::nullopt;
        return condition;
    }

  private:
    Binary binary = Binary::Add;
    Compare condition = Compare::Eq;
    bool compares = false;
};

enum class LaneUnary : uint8_t {
    Negate,
    Complement,
    /* all ones where a lane is zero */
    Not,
};

class VectorCode
{
  public:
    using Pair = std::array<Vector, 2>;

    VectorCode(FunctionBuilder &builder, vir::Target vir_target,
               VectorRegisters vector_registers,
               const PassingRules &passing_rules, bool is_optimized)
        : b(builder), target(vir_target), registers(vector_registers),
          rules(passing_rules), x64_lanes(x64_operations(is_optimized)),
          wasm_lanes(builder), arm64_lanes(builder)
    {
    }

    /* ---- registers ---- */
    /* the operators in whole registers: each is false, with nothing built, where the function has no instruction
       for it */
    LaneOperations &operations()
    {
        if (registers.is_wasm)
            return wasm_lanes;
        if (registers.is_arm64)
            return arm64_lanes;
        return x64_lanes;
    }
    /* the x86 register type that holds `bytes`, or Void: the function has none so wide */
    vir::Type whole_register(uint64_t bytes) const;
    /* ... and with the integer instructions of its width: AVX2's, AVX-512BW's */
    vir::Type integer_register(uint64_t bytes) const;

    /* ---- objects ---- */
    /* an object of vector type copied, as one value where a register holds it */
    void copy(Value to, uint32_t to_align, Value from, uint32_t from_align,
              uint64_t size);
    void volatile_copy(const Place &to, const Place &from, uint64_t size);
    /* `size` bytes copied through whole registers; false: they are not */
    bool copy_bytes(Value to, Value from, uint64_t size)
    {
        return operations().copy({.address = to}, {.address = from}, size);
    }

    /* ---- lanes ---- */
    Value lane_at(const Vector &x, uint64_t i);
    Value load_as(const Vector &x, Scalar s, uint64_t i);
    Value load(const Vector &x, uint64_t i);
    void store(const Vector &x, uint64_t i, Value v);
    void copy_lane(const Vector &out, uint64_t i, Value from);
    /* every bit of lane i of `out`, of two words, as the i32 0 or 1 */
    void fill_lane(const Vector &out, uint64_t i, Value truth);
    /* a scalar, or the object of a wide one, as the lanes of `out` hold it */
    Value lane_value(Value scalar, const Vector &out);
    /* that in every lane of `out` */
    void splat(const Vector &out, Value lane);
    /* packed bit `index`, an I64, of the vector at `at`, as an I64 */
    Value packed_lane(Value at, Value index);
    /* whether lane i is not zero: 0 or 1 */
    Value nonzero(const Vector &x, uint32_t i);

    /* ---- operators ---- */
    /* x op y in whole registers, where either may be a scalar in every lane; false: not with the function's
       instructions */
    bool whole(LaneOperator which, const Vector &out, const Vector &x,
               const Vector &y);
    /* ... of two objects, by whatever code there is */
    bool binary(LaneOperator which, const Vector &out, const Vector &x,
                const Vector &y);
    bool unary(LaneUnary which, const Vector &out, const Vector &x);
    bool convert(const Vector &out, const Vector &from);
    /* the lanes numbered through both operands; negative: any value */
    bool shuffle(const Vector &out, const Pair &from,
                 common::VspanRange<const int64_t> lanes);

    /* half lanes are computed in float: x's, in a slot of the frame */
    Value float_lanes(const Vector &x);
    /* ... of their operation, not rounded, in another slot */
    Value float_arithmetic(Binary which, uint32_t lanes, Value x, Value y);
    Value float_negated(uint32_t lanes, Value x);
    /* `which` of the floats in two slots, rounded into half lanes, or a comparison's */
    void of_floats(LaneOperator which, const Vector &out, Value x, Value y);

    /* ---- values ---- */
    Value constant(Scalar s, int64_t value);
    Value word(uint64_t value);
    Value op(Binary o, Value x, Value y);
    /* an i32 0 or 1 as a lane of all zeros or all ones */
    Value mask(Value truth, Scalar to);
    /* x where the i32 first_wins (0 or 1) is 1, else y: integers */
    Value choose(Value first_wins, Value x, Value y);
    WideValues wide()
    {
        return {b, rules};
    }

  protected:
    FunctionBuilder &b;
    vir::Target target;
    VectorRegisters registers;
    PassingRules rules;

    /* an x86 instruction of whole registers */
    void instruction(const Vector &out, vir::Type type, uint32_t code,
                     const Vector &x, const Vector &y);

  private:
    Value float_lane(Value slot, uint32_t i);
    void store_float_lane(Value slot, uint32_t i, Value v);
    X64LaneOperations x64_operations(bool is_optimized) const;
    void pack(const Vector &out, const Vector &from);
    void unpack(const Vector &out, const Vector &from);
    void words_convert(const Vector &out, const Vector &from);
    void half_convert(const Vector &out, const Vector &from);
    void shuffle_bits(const Vector &out, const Pair &from,
                      common::VspanRange<const int64_t> lanes);
    bool words_unary(LaneUnary which, const Vector &out, const Vector &x);
    bool words_binary(LaneOperator which, const Vector &out, const Vector &x,
                      const Vector &y);
    bool packed_binary(LaneOperator which, const Vector &out, const Vector &x,
                       const Vector &y);
    bool whole_unary(LaneUnary which, const Vector &out, const Vector &x);
    bool in_sixteens(Binary which, const Vector &out, const Vector &x,
                     const Vector &y);
    bool whole_shuffle(const Vector &out, const Pair &from,
                       common::VspanRange<const int64_t> lanes);

    X64LaneOperations x64_lanes;
    WasmLaneOperations wasm_lanes;
    Arm64LaneOperations arm64_lanes;
};

} // namespace codegen::gen

#endif
