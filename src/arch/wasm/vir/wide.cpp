/*
 * WebAssembly lowering: values wider than a WebAssembly value.
 *
 * A vector (a binary128 among them, SPEC-vir.md 7.6) and a call's result of
 * several words are in the frame, 16, 32 or 64 bytes each, not in a local:
 * every WebAssembly engine runs that, and a vector operation is its scalar
 * one on each lane.  (Where the unit has simd128 a vector of 16 bytes is a
 * v128 in a local: simd.cpp.)
 *
 * In a signature such a value is two i64, low word first, and a result of
 * them comes back in memory whose address is the first parameter, which is
 * what clang does with __int128 and binary128.
 */
#include "lowering-internal.h"

namespace codegen::wasm
{

namespace
{
struct Lanes {
    char letter; /* of a lane on the operand stack */
    uint32_t bytes, count;
    const char *load, *load_signed, *store;
};

Lanes lanes_of(Lowering *lowering, vir::Type type)
{
    switch (type) {
    case vir::Type::F32x4:
        return {.letter = 'f',
                .bytes = 4,
                .count = 4,
                .load = "f32.load",
                .load_signed = "f32.load",
                .store = "f32.store"};
    case vir::Type::I32x4:
        return {.letter = 'i',
                .bytes = 4,
                .count = 4,
                .load = "i32.load",
                .load_signed = "i32.load",
                .store = "i32.store"};
    case vir::Type::F64x2:
        return {.letter = 'd',
                .bytes = 8,
                .count = 2,
                .load = "f64.load",
                .load_signed = "f64.load",
                .store = "f64.store"};
    case vir::Type::I64x2:
        return {.letter = 'l',
                .bytes = 8,
                .count = 2,
                .load = "i64.load",
                .load_signed = "i64.load",
                .store = "i64.store"};
    case vir::Type::I16x8:
        return {.letter = 'i',
                .bytes = 2,
                .count = 8,
                .load = "i32.load16_u",
                .load_signed = "i32.load16_s",
                .store = "i32.store16"};
    case vir::Type::I64x4:
        return {.letter = 'l',
                .bytes = 8,
                .count = 4,
                .load = "i64.load",
                .load_signed = "i64.load",
                .store = "i64.store"};
    case vir::Type::I64x8:
        return {.letter = 'l',
                .bytes = 8,
                .count = 8,
                .load = "i64.load",
                .load_signed = "i64.load",
                .store = "i64.store"};
    default:
        fail(lowering, "lanes of a type that is no vector");
    }
}

vir::Type type_of(const Lowering *lowering, uint32_t value)
{
    return lowering->function->insns[value].type;
}

/* "\tOPERATION\tOFFSET:p2align=0\n": an access of the address on the stack */
void access(Lowering *lowering, const char *operation, uint64_t offset)
{
    common::buffer_format_append(lowering->out, "\t%s\t%llu:p2align=0\n",
                                 operation,
                                 static_cast<unsigned long long>(offset));
}

uint64_t place(Lowering *lowering, uint32_t value)
{
    if (lowering->wide_offsets[value] == UINT64_MAX)
        fail(lowering, "a wide value without a place");
    return lowering->wide_offsets[value];
}

/* the frame's address: what an access of a wide value is relative to */
void base_push(Lowering *lowering)
{
    line_unsigned(lowering, "local.get", lowering->frame_local);
}

void lane_push(Lowering *lowering, uint32_t value, const Lanes &lanes,
               uint32_t lane, bool is_signed = false)
{
    base_push(lowering);
    const char *load = lanes.load;
    if (is_signed)
        load = lanes.load_signed;
    access(lowering, load,
           place(lowering, value) + uint64_t{lane} * lanes.bytes);
}

void lane_pop(Lowering *lowering, uint32_t value, const Lanes &lanes,
              uint32_t lane)
{
    access(lowering, lanes.store,
           place(lowering, value) + uint64_t{lane} * lanes.bytes);
}

void operation(Lowering *lowering, char letter, const char *name)
{
    common::buffer_format_append(lowering->out, "\t%s.%s\n",
                                 letter_name(letter), name);
}

/* the scalar on the stack, of type `have`, as a lane's */
void scalar_to_lane(Lowering *lowering, char have, char want)
{
    if (have == want)
        return;
    if (have == 'l' && want == 'i')
        line(lowering, "i32.wrap_i64");
    else if (have == 'i' && want == 'l')
        line(lowering, "i64.extend_i32_s");
    else
        fail(lowering, "a scalar of another type than the lane");
}

/* the i64 on the stack, a part of a multi value, as a scalar */
void piece_of_word(Lowering *lowering, char want)
{
    if (want == 'd')
        line(lowering, "f64.reinterpret_i64");
    else if (want == 'f')
        line(lowering, "i32.wrap_i64\n\tf32.reinterpret_i32");
    else
        scalar_to_lane(lowering, 'l', want);
}

void scalar_push(Lowering *lowering, uint32_t value, char want)
{
    value_push(lowering, value);
    scalar_to_lane(lowering, type_letter(lowering, type_of(lowering, value)),
                   want);
}

using LaneBody = void (*)(Lowering *, const vir::Insn *, const Lanes &,
                          uint32_t lane);

/* for each lane of the result: the frame, what body pushes, the store */
void each_lane(Lowering *lowering, uint32_t value, LaneBody body)
{
    const vir::Insn *in = &lowering->function->insns[value];
    Lanes lanes = lanes_of(lowering, in->type);

    for (uint32_t lane = 0; lane < lanes.count; lane++) {
        base_push(lowering);
        body(lowering, in, lanes, lane);
        lane_pop(lowering, value, lanes, lane);
    }
}

const char *binary_name(vir::Op op)
{
    switch (op) {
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
    case vir::Op::Udiv:
        return "div_u";
    case vir::Op::And:
        return "and";
    case vir::Op::Or:
        return "or";
    case vir::Op::Xor:
        return "xor";
    case vir::Op::Shl:
        return "shl";
    case vir::Op::Lshr:
        return "shr_u";
    case vir::Op::Ashr:
        return "shr_s";
    default:
        return nullptr;
    }
}

void binary_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                 uint32_t lane)
{
    lane_push(lowering, in->a, lanes, lane);
    lane_push(lowering, in->b, lanes, lane);
    operation(lowering, lanes.letter, binary_name(in->op));
}

void fused_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                uint32_t lane)
{
    const char *name = "fma", *parameters = "ddd";

    if (lanes.letter == 'f') {
        name = "fmaf";
        parameters = "fff";
    }
    lane_push(lowering, in->a, lanes, lane);
    lane_push(lowering, in->b, lanes, lane);
    lane_push(lowering, in->c, lanes, lane);
    library_call(lowering, name, parameters, lanes.letter);
}

/* every lane by the one scalar count b */
void shift_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                uint32_t lane)
{
    lane_push(lowering, in->a, lanes, lane, in->op == vir::Op::Ashr);
    scalar_push(lowering, in->b, lanes.letter);
    operation(lowering, lanes.letter, binary_name(in->op));
}

void multiply_high_lane(Lowering *lowering, const vir::Insn *in,
                        const Lanes &lanes, uint32_t lane)
{
    if (lanes.bytes != 2)
        fail(lowering, "umulhi of lanes that are not 16 bits");
    lane_push(lowering, in->a, lanes, lane);
    lane_push(lowering, in->b, lanes, lane);
    line(lowering, "i32.mul\n\ti32.const\t16\n\ti32.shr_u");
}

void unary_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                uint32_t lane)
{
    switch (in->op) {
    case vir::Op::Neg:
        common::buffer_format_append(lowering->out, "\t%s.const\t0\n",
                                     letter_name(lanes.letter));
        lane_push(lowering, in->a, lanes, lane);
        operation(lowering, lanes.letter, "sub");
        return;
    case vir::Op::Not:
        lane_push(lowering, in->a, lanes, lane);
        common::buffer_format_append(lowering->out, "\t%s.const\t-1\n",
                                     letter_name(lanes.letter));
        operation(lowering, lanes.letter, "xor");
        return;
    case vir::Op::Fneg:
        lane_push(lowering, in->a, lanes, lane);
        operation(lowering, lanes.letter, "neg");
        return;
    case vir::Op::Fabs:
        lane_push(lowering, in->a, lanes, lane);
        operation(lowering, lanes.letter, "abs");
        return;
    case vir::Op::Fsqrt:
        lane_push(lowering, in->a, lanes, lane);
        operation(lowering, lanes.letter, "sqrt");
        return;
    default:
        fail(lowering, "a vector operation of one operand");
    }
}

void splat_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                uint32_t)
{
    scalar_push(lowering, in->a, lanes.letter);
}

void series_lane(Lowering *lowering, const vir::Insn *, const Lanes &lanes,
                 uint32_t lane)
{
    common::buffer_format_append(lowering->out, "\t%s.const\t%u\n",
                                 letter_name(lanes.letter), lane);
}

void reverse_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                  uint32_t lane)
{
    lane_push(lowering, in->a, lanes, lanes.count - 1 - lane);
}

/* the i32 0 or 1 on the stack as a lane that is 0 or -1 */
void mask_lane(Lowering *lowering, const Lanes &lanes)
{
    if (lanes.letter == 'l')
        line(lowering, "i64.extend_i32_u\n\ti64.const\t-1\n\ti64.mul");
    else
        line(lowering, "i32.const\t-1\n\ti32.mul");
}

void integer_compare_lane(Lowering *lowering, const vir::Insn *in,
                          const Lanes &lanes, uint32_t lane)
{
    static constexpr std::array<const char *, 10> names = {
        "eq",   "ne",   "lt_s", "le_s", "gt_s",
        "ge_s", "lt_u", "le_u", "gt_u", "ge_u"};
    const uint32_t code = in->flags & 15;
    const bool is_signed = code >= 2 && code <= 5;
    Lanes operands = lanes_of(lowering, type_of(lowering, in->a));

    lane_push(lowering, in->a, operands, lane, is_signed);
    lane_push(lowering, in->b, operands, lane, is_signed);
    operation(lowering, operands.letter, names[code]);
    mask_lane(lowering, lanes);
}

void float_compare_lane(Lowering *lowering, const vir::Insn *in,
                        const Lanes &lanes, uint32_t lane)
{
    static constexpr std::array<const char *, 6> names = {"eq", "ne", "lt",
                                                          "le", "gt", "ge"};
    const uint32_t code = in->flags & 15;
    Lanes operands = lanes_of(lowering, type_of(lowering, in->a));
    char letter = operands.letter;

    if (code < 6) {
        lane_push(lowering, in->a, operands, lane);
        lane_push(lowering, in->b, operands, lane);
        operation(lowering, letter, names[code]);
    } else if (code == 6) {
        lane_push(lowering, in->a, operands, lane);
        lane_push(lowering, in->a, operands, lane);
        operation(lowering, letter, "ne");
        lane_push(lowering, in->b, operands, lane);
        lane_push(lowering, in->b, operands, lane);
        operation(lowering, letter, "ne");
        line(lowering, "i32.or");
    } else {
        lane_push(lowering, in->a, operands, lane);
        lane_push(lowering, in->b, operands, lane);
        operation(lowering, letter, "lt");
        lane_push(lowering, in->a, operands, lane);
        lane_push(lowering, in->b, operands, lane);
        operation(lowering, letter, "gt");
        line(lowering, "i32.or");
    }
    mask_lane(lowering, lanes);
}

void signed_to_float_lane(Lowering *lowering, const vir::Insn *in,
                          const Lanes &lanes, uint32_t lane)
{
    Lanes operands = lanes_of(lowering, type_of(lowering, in->a));

    lane_push(lowering, in->a, operands, lane);
    if (operands.letter == 'l')
        operation(lowering, lanes.letter, "convert_i64_s");
    else
        operation(lowering, lanes.letter, "convert_i32_s");
}

void float_to_signed_lane(Lowering *lowering, const vir::Insn *in,
                          const Lanes &lanes, uint32_t lane)
{
    Lanes operands = lanes_of(lowering, type_of(lowering, in->a));
    const bool saturating =
        (lowering->features & ::wasm::FeatureNontrappingFptoint) != 0;

    const char *kind = "";
    if (saturating)
        kind = "_sat";
    lane_push(lowering, in->a, operands, lane);
    common::buffer_format_append(lowering->out, "\t%s.trunc%s_%s_s\n",
                                 letter_name(lanes.letter), kind,
                                 letter_name(operands.letter));
}

void insert_lane(Lowering *lowering, const vir::Insn *in, const Lanes &lanes,
                 uint32_t lane)
{
    if (lane == in->c)
        scalar_push(lowering, in->b, lanes.letter);
    else
        lane_push(lowering, in->a, lanes, lane);
}

/* per bit: a set takes b, clear takes c; in words of 8 bytes */
void bit_select(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    const uint64_t to = place(lowering, value);
    const uint32_t words = type_wide_bytes(in->type) / 8;

    for (uint32_t word = 0; word < words; word++) {
        const uint64_t at = uint64_t{word} * 8;

        base_push(lowering);
        base_push(lowering);
        access(lowering, "i64.load", place(lowering, in->a) + at);
        base_push(lowering);
        access(lowering, "i64.load", place(lowering, in->b) + at);
        line(lowering, "i64.and");
        base_push(lowering);
        access(lowering, "i64.load", place(lowering, in->a) + at);
        line(lowering, "i64.const\t-1\n\ti64.xor");
        base_push(lowering);
        access(lowering, "i64.load", place(lowering, in->c) + at);
        line(lowering, "i64.and\n\ti64.or");
        access(lowering, "i64.store", to + at);
    }
}

void reduce(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    Lanes lanes = lanes_of(lowering, type_of(lowering, in->a));

    for (uint32_t lane = 0; lane < lanes.count; lane++) {
        lane_push(lowering, in->a, lanes, lane);
        if (lane)
            operation(lowering, lanes.letter, "add");
    }
    scalar_to_lane(lowering, lanes.letter, type_letter(lowering, in->type));
    value_pop(lowering, value);
}

void extract(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    Lanes lanes = lanes_of(lowering, type_of(lowering, in->a));

    lane_push(lowering, in->a, lanes, in->b);
    scalar_to_lane(lowering, lanes.letter, type_letter(lowering, in->type));
    value_pop(lowering, value);
}

/* the 8 bytes of the f64 a, each zero-extended to a lane of 16 bits */
void widen(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];

    for (uint32_t lane = 0; lane < 8; lane++) {
        base_push(lowering);
        value_push(lowering, in->a);
        common::buffer_format_append(
            lowering->out,
            "\ti64.reinterpret_f64\n\ti64.const\t%u\n\ti64.shr_u\n"
            "\ti64.const\t255\n\ti64.and\n\ti32.wrap_i64\n",
            lane * 8);
        access(lowering, "i32.store16", place(lowering, value) + lane * 2);
    }
}

/* the lanes as signed numbers clamped to 0..255, a byte each, in an f64 */
void narrow(Lowering *lowering, uint32_t value)
{
    const vir::Insn *in = &lowering->function->insns[value];
    const uint32_t lane_local = local_new(lowering, 'i');

    line(lowering, "i64.const\t0");
    for (uint32_t lane = 0; lane < 8; lane++) {
        base_push(lowering);
        access(lowering, "i32.load16_s", place(lowering, in->a) + lane * 2);
        line_unsigned(lowering, "local.tee", lane_local);
        /* max(x, 0), then min(that, 255) */
        line(lowering, "i32.const\t0");
        line_unsigned(lowering, "local.get", lane_local);
        line(lowering, "i32.const\t0\n\ti32.gt_s\n\ti32.select");
        line_unsigned(lowering, "local.tee", lane_local);
        line(lowering, "i32.const\t255");
        line_unsigned(lowering, "local.get", lane_local);
        line(lowering, "i32.const\t255\n\ti32.lt_s\n\ti32.select");
        common::buffer_format_append(
            lowering->out,
            "\ti64.extend_i32_u\n\ti64.const\t%u\n\ti64.shl\n\ti64.or\n",
            lane * 8);
    }
    line(lowering, "f64.reinterpret_i64");
    value_pop(lowering, value);
}

/* a constant vector: its 32-bit words from extra[a] */
void constant(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    const uint32_t words = type_wide_bytes(in->type) / 4;

    for (uint32_t word = 0; word < words; word++) {
        base_push(lowering);
        common::buffer_format_append(
            lowering->out, "\ti32.const\t%d\n",
            static_cast<int32_t>(f->extra[in->a + word]));
        access(lowering, "i32.store",
               place(lowering, value) + uint64_t{word} * 4);
    }
}
} // namespace

VPRIV bool vector_is_wide(const Lowering *lowering, vir::Type type)
{
    return vir::type_is_vector(type) && !type_letter(lowering, type);
}

VPRIV bool type_is_wide(const Lowering *lowering, vir::Type type)
{
    return type == vir::Type::Multi || vector_is_wide(lowering, type);
}

/* (a result of inline assembly may be a v128) */
VPRIV uint32_t wide_piece_offset(const Lowering *lowering, const vir::Insn *in,
                                 uint32_t piece)
{
    if (lowering->has_simd && in->op == vir::Op::Asm)
        return 16 * piece;
    return 8 * piece;
}

VPRIV uint32_t type_wide_bytes(vir::Type type)
{
    switch (type) {
    case vir::Type::I64x4:
        return 32;
    case vir::Type::I64x8:
        return 64;
    default:
        return 16;
    }
}

VPRIV void wide_address_push(Lowering *lowering, uint32_t value)
{
    base_push(lowering);
    address_constant(lowering, static_cast<int64_t>(place(lowering, value)));
    address_add(lowering);
    address_widen(lowering);
}

/* word `word` of the wide value, an i64 */
VPRIV void wide_word_push(Lowering *lowering, uint32_t value, uint32_t word)
{
    if (type_letter(lowering, type_of(lowering, value)) == 'v') {
        value_push(lowering, value);
        line_unsigned(lowering, "i64x2.extract_lane", word);
        return;
    }
    base_push(lowering);
    access(lowering, "i64.load", place(lowering, value) + uint64_t{word} * 8);
}

/* the i64 on the stack to word `word`: through the scratch local, the
   address goes below it */
VPRIV void wide_word_pop(Lowering *lowering, uint32_t value, uint32_t word)
{
    line_unsigned(lowering, "local.set", lowering->scratch_local);
    base_push(lowering);
    line_unsigned(lowering, "local.get", lowering->scratch_local);
    access(lowering, "i64.store", place(lowering, value) + uint64_t{word} * 8);
}

VPRIV void wide_piece_pop(Lowering *lowering, uint32_t value, uint32_t piece,
                          char letter)
{
    const uint32_t at =
        wide_piece_offset(lowering, &lowering->function->insns[value], piece);

    if (letter == 'v') {
        const uint32_t vector = local_new(lowering, 'v');

        line_unsigned(lowering, "local.set", vector);
        base_push(lowering);
        line_unsigned(lowering, "local.get", vector);
        access(lowering, "v128.store", place(lowering, value) + at);
        return;
    }
    if (letter == 'd')
        line(lowering, "i64.reinterpret_f64");
    else if (letter == 'f')
        line(lowering, "i32.reinterpret_f32\n\ti64.extend_i32_u");
    else
        scalar_to_lane(lowering, letter, 'l');
    wide_word_pop(lowering, value, at / 8);
}

/* the wide value to the address in local `address` plus offset */
VPRIV void wide_store_to(Lowering *lowering, uint32_t value,
                         uint32_t address_local, uint64_t offset)
{
    if (type_letter(lowering, type_of(lowering, value)) == 'v') {
        line_unsigned(lowering, "local.get", address_local);
        value_push(lowering, value);
        access(lowering, "v128.store", offset);
        return;
    }
    const uint32_t words =
        type_wide_bytes(lowering->function->insns[value].type) / 8;

    for (uint32_t word = 0; word < words; word++) {
        line_unsigned(lowering, "local.get", address_local);
        wide_word_push(lowering, value, word);
        access(lowering, "i64.store", offset + uint64_t{word} * 8);
    }
}

VPRIV void wide_copy(Lowering *lowering, uint32_t to, uint32_t from)
{
    const uint32_t words =
        type_wide_bytes(lowering->function->insns[to].type) / 8;

    for (uint32_t word = 0; word < words; word++) {
        base_push(lowering);
        wide_word_push(lowering, from, word);
        access(lowering, "i64.store", place(lowering, to) + uint64_t{word} * 8);
    }
}

/* an instruction whose result or operand is a vector; false: it is none */
VPRIV bool wide_instruction_lower(Lowering *lowering, uint32_t value)
{
    const vir::Function *f = lowering->function;
    const vir::Insn *in = &f->insns[value];
    const bool wide = vector_is_wide(lowering, in->type);

    switch (in->op) {
    case vir::Op::Store:
        if (!vector_is_wide(lowering, type_of(lowering, in->b)))
            return false;
        /* (the address once: a store of words may not be to a constant's) */
        for (uint32_t word = 0;
             word < type_wide_bytes(type_of(lowering, in->b)) / 8; word++) {
            address_push(lowering, in->a);
            wide_word_push(lowering, in->b, word);
            access(lowering, "i64.store", uint64_t{word} * 8);
        }
        return true;
    case vir::Op::Vreduce:
        reduce(lowering, value);
        return true;
    case vir::Op::Vextract:
        extract(lowering, value);
        return true;
    case vir::Op::Vnarrow:
        narrow(lowering, value);
        return true;
    case vir::Op::Proj: {
        const vir::Insn *source = &f->insns[in->a];

        if (source->op ==
            vir::Op::Landingpad) { /* the exception, its selector */
            if (in->b) {
                line_unsigned(lowering, "local.get", lowering->selector_local);
                if (type_letter(lowering, in->type) == 'l')
                    line(lowering, "i64.extend_i32_s");
            } else {
                line_unsigned(lowering, "local.get", lowering->exception_local);
                address_widen(lowering);
            }
            value_pop(lowering, value);
            return true;
        }
        if (source->op != vir::Op::Call && source->op != vir::Op::Invoke &&
            source->op != vir::Op::Asm)
            fail(lowering, "a part of what is no call's result");
        if (wide)
            fail(lowering, "a vector as a part of a result");
        const uint64_t at =
            place(lowering, in->a) + wide_piece_offset(lowering, source, in->b);
        base_push(lowering);
        if (type_letter(lowering, in->type) == 'v') {
            access(lowering, "v128.load", at);
            value_pop(lowering, value);
            return true;
        }
        access(lowering, "i64.load", at);
        piece_of_word(lowering, type_letter(lowering, in->type));
        value_pop(lowering, value);
        return true;
    }
    default:
        break;
    }
    if (!wide)
        return false;
    switch (in->op) {
    case vir::Op::Bparam:
        return true;
    case vir::Op::Load:
        for (uint32_t word = 0; word < type_wide_bytes(in->type) / 8; word++) {
            base_push(lowering);
            address_push(lowering, in->a);
            access(lowering, "i64.load", uint64_t{word} * 8);
            access(lowering, "i64.store",
                   place(lowering, value) + uint64_t{word} * 8);
        }
        return true;
    case vir::Op::Bitcast:
        wide_copy(lowering, value, in->a);
        return true;
    case vir::Op::Select:
        condition_push(lowering, in->a);
        line(lowering, "if");
        wide_copy(lowering, value, in->b);
        line(lowering, "else");
        wide_copy(lowering, value, in->c);
        line(lowering, "end_if");
        return true;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::Udiv:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        each_lane(lowering, value, binary_lane);
        return true;
    case vir::Op::Fma:
        each_lane(lowering, value, fused_lane);
        return true;
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
        each_lane(lowering, value, shift_lane);
        return true;
    case vir::Op::Umulhi:
        each_lane(lowering, value, multiply_high_lane);
        return true;
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
        each_lane(lowering, value, unary_lane);
        return true;
    case vir::Op::Vsplat:
        each_lane(lowering, value, splat_lane);
        return true;
    case vir::Op::Vseries:
        each_lane(lowering, value, series_lane);
        return true;
    case vir::Op::Vrev:
        each_lane(lowering, value, reverse_lane);
        return true;
    case vir::Op::Vicmp:
        each_lane(lowering, value, integer_compare_lane);
        return true;
    case vir::Op::Vfcmp:
        each_lane(lowering, value, float_compare_lane);
        return true;
    case vir::Op::Vs2f:
        each_lane(lowering, value, signed_to_float_lane);
        return true;
    case vir::Op::Vf2s:
        each_lane(lowering, value, float_to_signed_lane);
        return true;
    case vir::Op::Vinsert:
        each_lane(lowering, value, insert_lane);
        return true;
    case vir::Op::Vbitsel:
        bit_select(lowering, value);
        return true;
    case vir::Op::Vconst:
        constant(lowering, value);
        return true;
    case vir::Op::Vwiden:
        widen(lowering, value);
        return true;
    default:
        return false;
    }
}

} // namespace codegen::wasm
