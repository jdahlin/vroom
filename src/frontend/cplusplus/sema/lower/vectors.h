/*
 * vectors.h: [ext:gnu_vector_size], [ext:clang_ext_vector_type] vectors to
 * VIR.  A vector's value is the address of an object of the frame that holds
 * it, as a class's is; an operator is one instruction where VIR has the
 * lanes' operation (SPEC-vir.md 7.5.2), else one per lane.
 */
#pragma once

#include "lowering.h"

namespace cplusplus::sema
{

/* codegen/vector-code.h's, of expressions */
class VectorLowering : public codegen::gen::VectorCode
{
  public:
    using Value = codegen::gen::Value;
    using Scalar = codegen::gen::Scalar;
    using Vector = codegen::gen::Vector;

    VectorLowering(Lowering &lowering, codegen::gen::FunctionBuilder &builder)
        : VectorCode(builder, lowering.back_end, lowering.back_end.target(),
                     lowering.vectors, lowering.passing_rules(),
                     !lowering.back_end.is_unoptimized()),
          lowering(lowering)
    {
    }
    /* the vector prvalue `e` stored at `at`, aligned as its type is; false:
       `e` is not of a kind only vectors have */
    bool initialize(Expression e, Value at);
    bool half_scalar(Expression e, Value at);
    /* ... of a scalar of two words: a reduction, or an elementwise
       builtin */
    bool words_scalar(Expression e, Value at);
    /* a VectorOperation of scalar type: a reduction, or an elementwise
       builtin of scalars */
    Value scalar(Expression e);
    /* e.left()[e.right()]: the lane's address, or a packed bit's value */
    Value lane_address(Expression e);
    Value packed_lane(Expression e, Scalar to);
    /* a vector's bytes read as `to` */
    Value bits(Expression e, Scalar to);
    /* a compound assignment's operand `e` of half lanes that keeps excess
       precision: the slot of its float lanes; none: no such operand */
    Optional<Value> excess_lanes(Expression e);
    Optional<Vector> vector(Type type, Value at);
    Optional<Vector> operand(Expression e);

  private:
    using Binary = codegen::gen::Binary;
    using Compare = codegen::gen::Compare;
    using Operands = std::array<Vector, 3>;

    /* ... which may be a scalar in every lane still */
    Optional<Vector> operand_or_splat(Expression e);
    Vector object(const Vector &x, Type type);
    bool refuse(Expression e, const char *what);
    /* an elementwise builtin of `given`, objects of `kind`, made at `at`;
       false: it is not lowered */
    bool words_elementwise(VectorOperator which, WideKind kind, Value at,
                           CheckedSpan<const Value> given);
    bool integer_elementwise(VectorOperator which, WideKind kind, Value at,
                             Value x, Value y);
    bool long_double_elementwise(VectorOperator which, WideKind kind, Value at,
                                 CheckedSpan<const Value> given);
    bool words_reduction(Expression e, const Vector &x, Value at);
    Value float_operand(Expression e, const Vector &shape);
    bool half_binary(Expression e, const Vector &out);
    bool list(Expression e, const Vector &out);
    bool unary(Expression e, const Vector &out);
    bool binary(Expression e, const Vector &out);
    bool operation(Expression e, const Vector &out);
    bool select_registers(const Vector &out, const Operands &from,
                          Expression condition, Compare chosen, Scalar lane);
    bool elementwise_instruction(VectorOperator which, const Vector &out,
                                 const Operands &from);
    /* one lane of an elementwise builtin; none, refused, of one there is no
       code for */
    Optional<Value> elementwise(Expression e, Scalar s, Value x, Value y,
                                Value z, uint32_t count);
    Value saturated(Expression e, Scalar s, Value x, Value y);
    Value funnel(bool right, Scalar s, Value x, Value y, Value z);
    Optional<Value> packed_reduction(Expression e, const Vector &x);

    Lowering &lowering;
};

} // namespace cplusplus::sema
