/*
 * vectors.h: [ext:gnu_vector_size], [ext:clang_ext_vector_type] vectors to
 * VIR.  A vector's value is the address of an object of the frame that holds
 * it, as a class's is; an operator is one instruction where VIR has the
 * lanes' operation (SPEC-vir.md 7.5.2), else one per lane.
 */
#pragma once

#include "builtin-code.h"
#include "codegen/lane-operations.h"
#include "codegen/x86-stencil.h"
#include "lowering.h"

namespace cplusplus::sema2
{

class VectorLowering
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;

    VectorLowering(Lowering &lowering, codegen::gen::FunctionBuilder &b)
        : lowering(lowering), b(b), x64_lanes(x64_operations()), wasm_lanes(b)
    {
    }
    /* the vector prvalue `e` stored at `at`, aligned as its type is; false:
       `e` is not of a kind only vectors have */
    bool half_scalar(Expression e, Value at);
    /* ... of a scalar of two words: a reduction, or an elementwise
       builtin */
    bool words_scalar(Expression e, Value at);
    bool initialize(Expression e, Value at);
    /* a VectorOperation of scalar type: a reduction, or an elementwise
       builtin of scalars */
    Value scalar(Expression e);
    /* e.left()[e.right()]: the lane's address, or a packed bit's value */
    Value lane_address(Expression e);
    Value packed_lane(Expression e, Scalar to);
    /* a vector's bytes read as `to` */
    Value bits(Expression e, Scalar to);
    /* an object of vector type copied, as one value where a register holds
       it */
    void volatile_copy(Value to, uint32_t to_align, Value from,
                       uint32_t from_align, uint64_t size);
    void copy(Value to, uint32_t to_align, Value from, uint32_t from_align,
              uint64_t size);
    /* `size` bytes copied through whole registers; false: they are not */
    bool copy_bytes(Value to, Value from, uint64_t size)
    {
        return operations().copy({.address = to}, {.address = from}, size);
    }
    /* a compound assignment's operand `e` of half lanes that keeps excess
       precision: the slot of its float lanes; none: no such operand */
    Optional<Value> excess_lanes(Expression e);

  private:
    friend class X86Builtins;
    friend class WasmBuiltins;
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
        /* lanes of __int128 or of a 16-byte floating-point type, each an
           object of two words */
        WideKind words = WideKind::None;
        /* a scalar in every lane: no object yet (object()) */
        Value every;
        codegen::gen::LaneOperand lane_operand() const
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
    };
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    using Operands = std::array<Vector, 3>;

    Optional<Vector> vector(Type type, Value at);
    Optional<Vector> operand(Expression e);
    /* ... which may be a scalar in every lane still */
    Optional<Vector> operand_or_splat(Expression e);
    Vector object(const Vector &x, Type type);
    void fill_lanes(const Vector &out, Value v);
    Value nonzero(const Vector &x, uint32_t i);
    void pack(const Vector &out, const Vector &from);
    void unpack(const Vector &out, const Vector &from);
    /* (the function's target's) */
    codegen::gen::LaneOperations &operations();
    codegen::gen::X64LaneOperations x64_operations() const;
    bool refuse(Expression e, const char *what);
    Value lane_value(Expression lane, const Vector &out);
    /* an elementwise builtin of `given`, objects of `kind`, made at `at`;
       false: it is not lowered */
    bool words_elementwise(VectorOperator which, WideKind kind, Value at,
                           CheckedSpan<const Value> given);
    bool integer_elementwise(VectorOperator which, WideKind kind, Value at,
                             Value x, Value y);
    bool long_double_elementwise(VectorOperator which, WideKind kind, Value at,
                                 CheckedSpan<const Value> given);
    bool words_reduction(Expression e, const Vector &x, Value at);
    Value float_lanes(Expression e, const Vector &shape);
    Value float_lane(Value slot, uint32_t i);
    bool half_binary(Expression e, const Vector &out);
    bool half_convert_lanes(const Vector &out, const Vector &from,
                            Expression e);
    vir::Type whole_register(uint64_t bytes) const;
    vir::Type integer_register(uint64_t bytes) const;
    Value load(const Vector &x, uint64_t i);
    void store(const Vector &x, uint64_t i, Value v);
    Value load_as(const Vector &x, Scalar s, uint64_t i);
    Value constant(Scalar s, int64_t value);
    Value mask(Value truth, Scalar to);
    Value choose(Value first_wins, Value x, Value y);

    Value lane_at(const Vector &x, uint64_t i);
    void copy_lane(const Vector &out, uint64_t i, Value from);
    /* every bit of lane i of `out` as the i64 0 or -1 */
    void fill_lane(const Vector &out, uint64_t i, Value truth);
    bool words_unary(Expression e, const Vector &out, const Vector &x);
    bool words_binary(Expression e, const Vector &out, const Vector &x,
                      const Vector &y);
    void words_convert(const Vector &out, const Vector &from);
    bool list(Expression e, const Vector &out);
    bool splat(Expression e, const Vector &out);
    bool convert(const Vector &out, const Vector &from, Expression e);
    bool unary(Expression e, const Vector &out);
    bool binary(Expression e, const Vector &out);
    bool registers(BinaryOperator which, const Vector &out, const Vector &x,
                   const Vector &y);
    bool lane_operation(BinaryOperator which, const Vector &out,
                        const Vector &x, const Vector &y);
    bool unary_operation(UnaryOperator which, const Vector &out,
                         const Vector &x);
    void instruction(const Vector &out, vir::Type type, uint32_t code,
                     const Vector &x, const Vector &y);
    bool packed_binary(Expression e, const Vector &out, const Vector &x,
                       const Vector &y);
    bool operation(Expression e, const Vector &out);
    bool select_registers(const Vector &out, const Operands &from,
                          Expression condition, Compare chosen,
                          codegen::gen::Scalar lane);
    bool shuffle(Expression e, const Vector &out, const Operands &from,
                 const OwnedArray<int64_t> &lanes);
    bool shuffle_instruction(const Vector &out, const Operands &from,
                             const OwnedArray<int64_t> &lanes);
    bool elementwise_instruction(VectorOperator which, const Vector &out,
                                 const Operands &from);
    /* one lane of an elementwise builtin; none, refused, of one there is no
       code for */
    Value math_call(VectorOperator op, Scalar s, Value x, Value y);
    Optional<Value> elementwise(Expression e, Scalar s, Value x, Value y,
                                Value z, uint32_t count);
    Value saturated(Expression e, Scalar s, Value x, Value y);
    Value funnel(bool right, Scalar s, Value x, Value y, Value z);
    Value word(uint64_t value);
    Value op(Binary o, Value x, Value y);
    Optional<Value> packed_reduction(Expression e, const Vector &x);

    Lowering &lowering;
    codegen::gen::FunctionBuilder &b;
    codegen::gen::X64LaneOperations x64_lanes;
    codegen::gen::WasmLaneOperations wasm_lanes;
};

} // namespace cplusplus::sema2
