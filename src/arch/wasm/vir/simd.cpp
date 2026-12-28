/*
 * WebAssembly lowering: vectors with the simd128 feature.
 *
 * A vector of 16 bytes is a v128, in a local as any value and computed on
 * the operand stack (expression.cpp).  A VIR operation is the SIMD
 * instruction of its lanes; what has none (a division, a fused product, an
 * i64x2 converted to double) is the scalar one on each lane.  Without the
 * feature, and wider than 16 bytes, a vector is in the frame (wide.cpp).
 */
module;

#include <array>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;
import :wasm_lowering;

extern "C++" {

namespace codegen::wasm
{

namespace
{
struct Shape {
    const char *name;
    char letter; /* of a lane on the operand stack */
    uint32_t lanes;
};

Shape shape_of(Lowering *lowering, vir::Type type)
{
    switch (type) {
    case vir::Type::F32x4:
        return {.name = "f32x4", .letter = 'f', .lanes = 4};
    case vir::Type::F64x2:
        return {.name = "f64x2", .letter = 'd', .lanes = 2};
    case vir::Type::I32x4:
        return {.name = "i32x4", .letter = 'i', .lanes = 4};
    case vir::Type::I64x2:
        return {.name = "i64x2", .letter = 'l', .lanes = 2};
    case vir::Type::I16x8:
        return {.name = "i16x8", .letter = 'i', .lanes = 8};
    default:
        fail(lowering, "lanes of a type that is no vector of 16 bytes");
    }
}

vir::Type type_of(const Lowering *lowering, uint32_t value)
{
    return lowering->function->insns[value].type;
}

void shaped(Lowering *lowering, const Shape &shape, const char *operation)
{
    common::buffer_format_append(lowering->out, "\t%s.%s\n", shape.name,
                                 operation);
}

/* the scalar value as one of a lane's type */
void scalar_push(Lowering *lowering, uint32_t value, char want)
{
    const char have = type_letter(lowering, type_of(lowering, value));

    if (have == 'l' && want == 'i') {
        low_push(lowering, value);
        return;
    }
    value_push(lowering, value);
    if (have == 'i' && want == 'l')
        line(lowering, "i64.extend_i32_s");
    else if (have != want)
        fail(lowering, "a scalar of another type than the lane");
}

/* the lane on the stack as a scalar of type `want` */
void lane_to_scalar(Lowering *lowering, char have, char want)
{
    if (have == 'i' && want == 'l')
        line(lowering, "i64.extend_i32_u");
    else if (have == 'l' && want == 'i')
        line(lowering, "i32.wrap_i64");
    else if (have != want)
        fail(lowering, "a lane read as another type");
}

void lane_push(Lowering *lowering, uint32_t value, const Shape &shape,
               uint32_t lane, bool is_signed = false)
{
    value_push(lowering, value);
    const char *suffix = "";
    if (shape.lanes == 8 && is_signed)
        suffix = "_s";
    else if (shape.lanes == 8)
        suffix = "_u";
    common::buffer_format_append(lowering->out, "\t%s.extract_lane%s\t%u\n",
                                 shape.name, suffix, lane);
}

/* the operations with an instruction for every shape that has them */
const char *instruction_name(const vir::Insn *in, const Shape &shape)
{
    switch (in->op) {
    case vir::Op::Add:
    case vir::Op::Fadd:
        return "add";
    case vir::Op::Sub:
    case vir::Op::Fsub:
        return "sub";
    case vir::Op::Mul:
    case vir::Op::Fmul:
        return "mul";
    case vir::Op::Fdiv:
        return "div";
    case vir::Op::Neg:
    case vir::Op::Fneg:
        return "neg";
    case vir::Op::Fabs:
        return "abs";
    case vir::Op::Fsqrt:
        return "sqrt";
    case vir::Op::Vs2f:
        if (shape.lanes == 4)
            return "convert_i32x4_s";
        return nullptr;
    case vir::Op::Vf2s:
        if (shape.lanes == 4)
            return "trunc_sat_f32x4_s";
        return nullptr;
    default:
        return nullptr;
    }
}

const char *shift_name(vir::Op op)
{
    if (op == vir::Op::Shl)
        return "shl";
    if (op == vir::Op::Lshr)
        return "shr_u";
    return "shr_s";
}

void integer_compare(Lowering *lowering, const vir::Insn *in)
{
    static constexpr std::array<const char *, 10> names = {
        "eq",   "ne",   "lt_s", "le_s", "gt_s",
        "ge_s", "lt_u", "le_u", "gt_u", "ge_u"};
    const Shape shape = shape_of(lowering, type_of(lowering, in->a));
    uint32_t code = in->flags & 15;
    /* (i64x2 has the signed orders alone: the sign bits flipped) */
    const bool flips = shape.lanes == 2 && code >= 6;

    for (uint32_t operand : {in->a, in->b}) {
        value_push(lowering, operand);
        if (flips)
            line(lowering, "v128.const\t0x8000000000000000, "
                           "0x8000000000000000\n\tv128.xor");
    }
    if (flips)
        code -= 4;
    shaped(lowering, shape, names[code]);
}

void float_compare(Lowering *lowering, const vir::Insn *in)
{
    static constexpr std::array<const char *, 6> names = {"eq", "ne", "lt",
                                                          "le", "gt", "ge"};
    const Shape shape = shape_of(lowering, type_of(lowering, in->a));
    const uint32_t code = in->flags & 15;

    if (code < 6) {
        value_push(lowering, in->a);
        value_push(lowering, in->b);
        shaped(lowering, shape, names[code]);
        return;
    }
    if (code == 6) { /* unordered: one of them is not itself */
        for (uint32_t operand : {in->a, in->b}) {
            value_push(lowering, operand);
            value_push(lowering, operand);
            shaped(lowering, shape, "ne");
        }
    } else { /* ordered and different */
        for (const char *name : {"lt", "gt"}) {
            value_push(lowering, in->a);
            value_push(lowering, in->b);
            shaped(lowering, shape, name);
        }
    }
    line(lowering, "v128.or");
}

/* the scalar operation on lane `lane` of the operands */
void scalar_lane(Lowering *lowering, const vir::Insn *in, const Shape &shape,
                 uint32_t lane)
{
    const Shape from = shape_of(lowering, type_of(lowering, in->a));

    lane_push(lowering, in->a, from, lane);
    switch (in->op) {
    case vir::Op::Udiv:
        lane_push(lowering, in->b, from, lane);
        common::buffer_format_append(lowering->out, "\t%s.div_u\n",
                                     letter_name(shape.letter));
        return;
    case vir::Op::Fma:
        lane_push(lowering, in->b, from, lane);
        lane_push(lowering, in->c, from, lane);
        if (shape.letter == 'f')
            library_call(lowering, "fmaf", "fff", 'f');
        else
            library_call(lowering, "fma", "ddd", 'd');
        return;
    case vir::Op::Vs2f:
        line(lowering, "f64.convert_i64_s");
        return;
    case vir::Op::Vf2s:
        float_truncate(lowering, 'd', 'l', true);
        return;
    default:
        fail(lowering, "a vector operation of one lane");
    }
}

void lane_by_lane(Lowering *lowering, const vir::Insn *in)
{
    const Shape shape = shape_of(lowering, in->type);

    for (uint32_t lane = 0; lane < shape.lanes; lane++) {
        scalar_lane(lowering, in, shape, lane);
        if (lane)
            common::buffer_format_append(
                lowering->out, "\t%s.replace_lane\t%u\n", shape.name, lane);
        else
            shaped(lowering, shape, "splat");
    }
}

void constant_push(Lowering *lowering, const vir::Insn *in)
{
    const uint32_t *words = &lowering->function->extra[in->a];

    common::buffer_format_append(
        lowering->out, "\tv128.const\t%d, %d, %d, %d\n",
        static_cast<int32_t>(words[0]), static_cast<int32_t>(words[1]),
        static_cast<int32_t>(words[2]), static_cast<int32_t>(words[3]));
}

void series_push(Lowering *lowering, const Shape &shape)
{
    common::vtext_string_append(lowering->out, "\tv128.const\t");
    for (uint32_t lane = 0; lane < shape.lanes; lane++) {
        if (lane)
            common::vtext_string_append(lowering->out, ", ");
        common::vtext_unsigned_append(lowering->out, lane);
    }
    common::vtext_char_append(lowering->out, '\n');
}

/* byte k of the result is byte choices[k] of a (0-15) or b (16-31), or 0 (32) */
void shuffle_push(Lowering *lowering, uint32_t a, uint32_t b,
                  const std::array<uint8_t, 16> &choices)
{
    bool reads_a = false, reads_b = false, reads_zero = false;

    for (uint8_t choice : choices) {
        reads_a = reads_a || choice < 16;
        reads_b = reads_b || (choice >= 16 && choice < 32);
        reads_zero = reads_zero || choice >= 32;
    }
    /* (the zeros are the operand that is not read; with both read, a mask) */
    const bool masks = reads_a && reads_b && reads_zero;
    if (reads_a || !reads_zero)
        value_push(lowering, a);
    else
        line(lowering, "v128.const\t0, 0, 0, 0");
    if (reads_b || !reads_zero)
        value_push(lowering, b);
    else
        line(lowering, "v128.const\t0, 0, 0, 0");
    uint8_t zero = 0;
    if (reads_a)
        zero = 16;
    const char *separator = "\ti8x16.shuffle\t";
    for (uint8_t choice : choices) {
        if (choice >= 32)
            choice = zero;
        common::vtext_string_append(lowering->out, separator);
        common::vtext_unsigned_append(lowering->out, choice);
        separator = ", ";
    }
    common::vtext_char_append(lowering->out, '\n');
    if (!masks)
        return;
    separator = "\tv128.const\t";
    for (uint8_t choice : choices) {
        int kept = -1;
        if (choice >= 32)
            kept = 0;
        common::vtext_string_append(lowering->out, separator);
        common::vtext_signed_append(lowering->out, kept);
        separator = ", ";
    }
    line(lowering, "\n\tv128.and");
}

/* the high 16 bits of each product */
void multiply_high(Lowering *lowering, const vir::Insn *in)
{
    for (const char *half : {"low", "high"}) {
        value_push(lowering, in->a);
        value_push(lowering, in->b);
        common::buffer_format_append(lowering->out,
                                     "\ti32x4.extmul_%s_i16x8_u\n", half);
    }
    line(lowering, "i8x16.shuffle\t2, 3, 6, 7, 10, 11, 14, 15, 18, 19, 22, 23, "
                   "26, 27, 30, 31");
}

void reduce(Lowering *lowering, const vir::Insn *in)
{
    const Shape shape = shape_of(lowering, type_of(lowering, in->a));

    for (uint32_t lane = 0; lane < shape.lanes; lane++) {
        lane_push(lowering, in->a, shape, lane);
        if (lane)
            common::buffer_format_append(lowering->out, "\t%s.add\n",
                                         letter_name(shape.letter));
    }
    lane_to_scalar(lowering, shape.letter, type_letter(lowering, in->type));
}

/* VIR's `wasm` and `wasmeffect`: the instruction that c or the flags name */
void operator_push(Lowering *lowering, const vir::Insn *in)
{
    const bool is_effect = in->op == vir::Op::Wasmeffect;
    const ::wasm::VectorOperator *row = nullptr;
    if (is_effect)
        row = &::wasm::effect_operators[in->flags];
    else
        row = &::wasm::vector_operator_of(in->c);
    const ::wasm::VectorOperator &op = *row;
    const std::array<uint32_t, 3> operands = {in->a, in->b, in->c};

    for (uint32_t k = 0; k < op.operands.size(); k++) {
        if (op.operands[k] == 'v' || op.operands[k] == 'e')
            value_push(lowering, operands[k]);
        else if (op.operands[k] == 'p')
            address_push(lowering, operands[k]);
        else if (op.operands[k] == 'n')
            scalar_push(lowering, operands[k], address_letter(lowering));
        else
            scalar_push(lowering, operands[k], op.operands[k]);
    }
    common::vtext_char_append(lowering->out, '\t');
    common::vtext_append(lowering->out, op.name.data(), op.name.size());
    if (op.lanes) {
        common::vtext_char_append(lowering->out, '\t');
        common::vtext_unsigned_append(lowering->out,
                                      ::wasm::vector_operator_lane(in->c));
    }
    common::vtext_char_append(lowering->out, '\n');
    if (op.result == ' ') { /* (throws) */
        tag_declare(lowering, op.name.data() + strlen("throw\t"));
        line(lowering, "unreachable");
        return;
    }
    if (op.name.starts_with("global.get"))
        thread_global_declare(lowering,
                              op.name.data() + strlen("global.get\t"));
    char result = op.result;
    if (result == 'n')
        result = address_letter(lowering);
    if (result != 'v' && result != 'e')
        lane_to_scalar(lowering, result, type_letter(lowering, in->type));
}

/* an operation whose result is a vector */
bool vector_push(Lowering *lowering, const vir::Insn *in)
{
    const Shape shape = shape_of(lowering, in->type);

    if (const char *name = instruction_name(in, shape)) {
        value_push(lowering, in->a);
        switch (in->op) {
        case vir::Op::Neg:
        case vir::Op::Fneg:
        case vir::Op::Fabs:
        case vir::Op::Fsqrt:
        case vir::Op::Vs2f:
        case vir::Op::Vf2s:
            break;
        default:
            value_push(lowering, in->b);
        }
        shaped(lowering, shape, name);
        return true;
    }
    switch (in->op) {
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor: {
        const char *name = "v128.and";
        if (in->op == vir::Op::Or)
            name = "v128.or";
        else if (in->op == vir::Op::Xor)
            name = "v128.xor";
        value_push(lowering, in->a);
        value_push(lowering, in->b);
        line(lowering, name);
        return true;
    }
    case vir::Op::Not:
        value_push(lowering, in->a);
        line(lowering, "v128.not");
        return true;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        value_push(lowering, in->a);
        scalar_push(lowering, in->b, 'i');
        shaped(lowering, shape, shift_name(in->op));
        return true;
    case vir::Op::Umulhi:
        if (shape.lanes != 8)
            fail(lowering, "umulhi of lanes that are not 16 bits");
        multiply_high(lowering, in);
        return true;
    case vir::Op::Udiv:
    case vir::Op::Fma:
    case vir::Op::Vs2f:
    case vir::Op::Vf2s:
        lane_by_lane(lowering, in);
        return true;
    case vir::Op::Vsplat:
        scalar_push(lowering, in->a, shape.letter);
        shaped(lowering, shape, "splat");
        return true;
    case vir::Op::Vseries:
        series_push(lowering, shape);
        return true;
    case vir::Op::Vrev: {
        std::array<uint8_t, 16> choices{};
        const uint32_t bytes = 16 / shape.lanes;
        for (uint32_t k = 0; k < 16; k++)
            choices[k] = static_cast<uint8_t>(
                (shape.lanes - 1 - k / bytes) * bytes + k % bytes);
        shuffle_push(lowering, in->a, in->a, choices);
        return true;
    }
    case vir::Op::Vshuffle: {
        std::array<uint8_t, 16> choices{};
        for (uint32_t k = 0; k < 16; k++)
            choices[k] = static_cast<uint8_t>(
                lowering->function->extra[in->c + k / 4] >> 8 * (k % 4));
        shuffle_push(lowering, in->a, in->b, choices);
        return true;
    }
    case vir::Op::Vicmp:
        integer_compare(lowering, in);
        return true;
    case vir::Op::Vfcmp:
        float_compare(lowering, in);
        return true;
    case vir::Op::Vbitsel:
        value_push(lowering, in->b);
        value_push(lowering, in->c);
        value_push(lowering, in->a);
        line(lowering, "v128.bitselect");
        return true;
    case vir::Op::Fmin: /* a < b ? a : b; pmin(x, y) is y < x ? y : x */
    case vir::Op::Fmax:
        value_push(lowering, in->b);
        value_push(lowering, in->a);
        if (in->op == vir::Op::Fmin)
            shaped(lowering, shape, "pmin");
        else
            shaped(lowering, shape, "pmax");
        return true;
    case vir::Op::Vinsert:
        value_push(lowering, in->a);
        scalar_push(lowering, in->b, shape.letter);
        common::buffer_format_append(lowering->out, "\t%s.replace_lane\t%u\n",
                                     shape.name, in->c);
        return true;
    case vir::Op::Vconst:
        constant_push(lowering, in);
        return true;
    case vir::Op::Vwiden:
        value_push(lowering, in->a);
        line(lowering, "f64x2.splat\n\ti16x8.extend_low_i8x16_u");
        return true;
    case vir::Op::Bitcast:
        value_push(lowering, in->a);
        return true;
    case vir::Op::Select:
        value_push(lowering, in->b);
        value_push(lowering, in->c);
        condition_push(lowering, in->a);
        line(lowering, "v128.select");
        return true;
    default:
        return false;
    }
}
} // namespace

bool simd_push(Lowering *lowering, const vir::Insn *in)
{
    if (in->op == vir::Op::Wasm || in->op == vir::Op::Wasmeffect) {
        operator_push(lowering, in);
        return true;
    }
    if (!lowering->has_simd)
        return false;
    switch (in->op) {
    case vir::Op::Vreduce:
        reduce(lowering, in);
        return true;
    case vir::Op::Vextract: {
        const Shape shape = shape_of(lowering, type_of(lowering, in->a));

        lane_push(lowering, in->a, shape, in->b);
        lane_to_scalar(lowering, shape.letter, type_letter(lowering, in->type));
        return true;
    }
    case vir::Op::Vnarrow: /* (the low half is what is read) */
        value_push(lowering, in->a);
        line(lowering, "v128.const\t0, 0, 0, 0\n\ti8x16.narrow_i16x8_u\n"
                       "\tf64x2.extract_lane\t0");
        return true;
    default:
        return type_letter(lowering, in->type) == 'v' &&
               vector_push(lowering, in);
    }
}

/* whether the lowering of the vector operation `in` reads each operand once */
bool simd_reads_once(const Lowering *lowering, const vir::Insn *in)
{
    if (in->op == vir::Op::Wasm)
        return in->a != in->b ||
               ::wasm::vector_operator_of(in->c).operands.size() < 2;
    if (!lowering->has_simd)
        return false;
    switch (in->op) {
    case vir::Op::Vextract:
    case vir::Op::Vnarrow:
        return true;
    case vir::Op::Udiv:
    case vir::Op::Umulhi:
    case vir::Op::Fma:
    case vir::Op::Vreduce:
    case vir::Op::Vrev:
    case vir::Op::Vshuffle:
    case vir::Op::Vconst:
        return false;
    case vir::Op::Vs2f:
    case vir::Op::Vf2s:
        return in->type == vir::Type::F32x4 || in->type == vir::Type::I32x4;
    case vir::Op::Vfcmp:
        return (in->flags & 15) < 6;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fmin:
    case vir::Op::Fmax:
    case vir::Op::Vicmp:
    case vir::Op::Vbitsel:
    case vir::Op::Vinsert:
    case vir::Op::Vsplat:
    case vir::Op::Vwiden:
    case vir::Op::Bitcast:
    case vir::Op::Select:
        return true;
    default:
        return false;
    }
}

} // namespace codegen::wasm

} // extern "C++"
