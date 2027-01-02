/*
 * arm64 lowering of VIR: constant vectors and shuffles, and what is no instruction at all: a float as the low
 * lane of a vector with zeros above it.
 */
module;

#include <array>
#include <bit>
#include <stdint.h>
#include <string.h>
#include <utility>

#include "vir/pass.h"

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

namespace
{

/* the scratch register of the lowering: v31, never allocated */
constexpr int SCRATCH = 31;

/* an instruction's three registers: Rm, Rn and Rd */
uint32_t registers(int m, int n, int d)
{
    return static_cast<uint32_t>(m) << 16 | static_cast<uint32_t>(n) << 5 |
           static_cast<uint32_t>(d);
}

/* mov vD.16b, vN.16b */
uint32_t vector_move(int d, int n)
{
    return 0x4ea01c00u | registers(n, n, d);
}

/* imm8 of movi, mvni and fmov: a b c in bits 16-18, d to h in 5-9 */
uint32_t immediate_field(uint32_t imm8)
{
    return (imm8 >> 5) << 16 | (imm8 & 31) << 5;
}

/* the one instruction that puts `bits` in both halves of a register; 0: none does */
uint32_t splat_word(uint64_t bits)
{
    const auto low = static_cast<uint32_t>(bits);
    uint32_t mask = 0;
    bool is_mask = true;

    for (uint32_t i = 0; i < 8; i++) {
        const uint32_t byte = bits >> (8 * i) & 0xff;
        is_mask = is_mask && (!byte || byte == 0xff);
        mask |= (byte & 1) << i;
    }
    if (is_mask)
        return 0x6f00e400u | immediate_field(mask); /* movi .2d */
    /* fmov .2d, #imm: a, not b, b eight times, c to h and 48 zeros */
    const uint64_t wide = bits >> 54 & 0x1ff;
    if (!(bits << 16) && (wide == 0xff || wide == 0x100))
        return 0x6f00f400u | immediate_field(static_cast<uint32_t>(
                                 (bits >> 56 & 0x80) | (bits >> 48 & 0x7f)));
    if (bits >> 32 != low)
        return 0;
    if (low == (low & 0xff) * 0x01010101u)
        return 0x4f00e400u | immediate_field(low & 0xff); /* movi .16b */
    for (uint32_t shift = 0; shift < 32; shift += 8) {
        const uint32_t place = (shift / 8) << 13;
        if (!(low & ~(0xffu << shift))) /* movi .4s, #imm8, lsl #shift */
            return 0x4f000400u | place | immediate_field(low >> shift);
        if (!(~low & ~(0xffu << shift))) /* mvni */
            return 0x6f000400u | place | immediate_field(~low >> shift & 0xff);
    }
    /* fmov .4s, #imm: a, not b, b five times, c to h and 19 zeros */
    const uint32_t exponent = low >> 25 & 0x3f;
    if (!(low & 0x7ffff) && (exponent == 0x1f || exponent == 0x20))
        return 0x4f00f400u |
               immediate_field((low >> 24 & 0x80) | (low >> 19 & 0x7f));
    return 0;
}

/* lanes of `size` bytes: lane i of the result is lane choice[i] of the two vectors in a row */
struct LaneChoice {
    uint32_t size = 0, count = 0;
    std::array<uint8_t, 16> choice = {};
    bool has_zero = false;

    static constexpr uint8_t ZERO = 0xff;

    bool set(const std::array<uint8_t, 16> &bytes, uint32_t lane_size)
    {
        size = lane_size, count = 16 / lane_size, has_zero = false;
        for (uint32_t i = 0; i < count; i++) {
            const uint32_t from = bytes[i * size];
            for (uint32_t k = 0; k < size; k++)
                if (from >= 32 ? bytes[i * size + k] < 32
                               : bytes[i * size + k] != from + k || from % size)
                    return false;
            choice[i] = from >= 32 ? ZERO : static_cast<uint8_t>(from / size);
            has_zero = has_zero || from >= 32;
        }
        return true;
    }
    uint32_t scale() const /* log2 of a lane's bytes */
    {
        return static_cast<uint32_t>(std::countr_zero(size));
    }
    /* the lanes are what `wanted` says of each */
    template <class F> bool is(F wanted) const
    {
        for (uint32_t i = 0; i < count; i++)
            if (choice[i] != wanted(i))
                return false;
        return true;
    }
    /* the vectors the other way round, or the first for both */
    void swap_vectors()
    {
        for (uint32_t i = 0; i < count; i++)
            choice[i] ^= static_cast<uint8_t>(count);
    }
};

/* the instruction with Rm, Rn and Rd to fill in, whose Rn is the first vector; 0: none */
uint32_t shuffle_word(const LaneChoice &lanes)
{
    const uint32_t n = lanes.count, size = lanes.scale() << 22;

    if (lanes.is([n](uint32_t i) { return i / 2 + (i & 1) * n; }))
        return 0x4e003800u | size; /* zip1 */
    if (lanes.is([n](uint32_t i) { return n / 2 + i / 2 + (i & 1) * n; }))
        return 0x4e007800u | size; /* zip2 */
    if (lanes.is([](uint32_t i) { return 2 * i; }))
        return 0x4e001800u | size; /* uzp1 */
    if (lanes.is([](uint32_t i) { return 2 * i + 1; }))
        return 0x4e005800u | size; /* uzp2 */
    if (lanes.is([n](uint32_t i) { return (i & ~1u) + (i & 1) * n; }))
        return 0x4e002800u | size; /* trn1 */
    if (lanes.is([n](uint32_t i) { return (i | 1) + (i & 1) * n; }))
        return 0x4e006800u | size; /* trn2 */
    for (uint32_t k = 1; k < n; k++)
        if (lanes.is([k](uint32_t i) { return i + k; }))
            return 0x6e000000u | (k * lanes.size) << 11; /* ext */
    return 0;
}

/* the instruction with Rn and Rd to fill in, of one vector; 0: none */
uint32_t shuffle_one_word(const LaneChoice &lanes)
{
    const uint32_t scale = lanes.scale();
    const uint32_t first = lanes.choice[0];

    if (lanes.is([first](uint32_t) { return first; }))
        return 0x4e000400u | ((2 * first + 1) << scale) << 16; /* dup */
    for (uint32_t bytes = 8; bytes > lanes.size; bytes /= 2) {
        const uint32_t last = bytes / lanes.size - 1;
        if (!lanes.is([last](uint32_t i) { return i ^ last; }))
            continue;
        if (bytes == 8)
            return 0x4e200800u | scale << 22; /* rev64 */
        if (bytes == 4)
            return 0x6e200800u | scale << 22; /* rev32 */
        return 0x4e201800u;                   /* rev16 */
    }
    return 0;
}

class Shuffle
{
  public:
    Shuffle(CodegenContext *context, int first, int second, int result)
        : e(context), a(first), b(second), d(result)
    {
    }

    void lower(std::array<uint8_t, 16> bytes) const
    {
        if (a == b)
            for (uint8_t &byte : bytes)
                if (byte < 32)
                    byte &= 15;
        LaneChoice lanes;
        uint32_t size = 8;
        while (!lanes.set(bytes, size))
            size /= 2;
        /* (an instruction for wider lanes is one for narrower ones too, but ext says bytes) */
        if (is_one(lanes))
            return;
        if (size >= 4)
            lanes_insert(lanes);
        else
            table_look_up(bytes);
    }

  private:
    CodegenContext *e;
    int a, b, d;

    void copy(int from, int to) const
    {
        if (from != to) /* mov .16b */
            a64_record_emit_word(e, 0x4ea01c00u | registers(from, from, to));
    }

    bool is_one(LaneChoice lanes) const
    {
        const uint32_t n = lanes.count;

        if (lanes.has_zero)
            return is_widened(lanes);
        /* (one vector named twice: each lane is the first's or the second's) */
        if (a == b && is_one_doubled(lanes))
            return true;
        for (int swapped = 0; swapped < 2; swapped++) {
            const int first = swapped ? b : a, second = swapped ? a : b;
            if (lanes.is([](uint32_t i) { return i; })) {
                copy(first, d);
                return true;
            }
            bool is_first = true;
            for (uint32_t i = 0; i < n; i++)
                is_first = is_first && lanes.choice[i] < n;
            uint32_t word = 0;
            if (is_first)
                word = shuffle_one_word(lanes);
            if (word) {
                a64_record_emit_word(e, word | registers(0, first, d));
                return true;
            }
            word = shuffle_word(lanes);
            if (!word && is_first) {
                LaneChoice doubled = lanes;
                word = doubled_word(&doubled);
                if (word) {
                    a64_record_emit_word(e, word | registers(first, first, d));
                    return true;
                }
            }
            if (word) {
                a64_record_emit_word(e, word | registers(second, first, d));
                return true;
            }
            lanes.swap_vectors();
        }
        return false;
    }

    /* one half's lanes with zeros between them: ushll, ushll2 */
    bool is_widened(const LaneChoice &lanes) const
    {
        const uint32_t n = lanes.count, low = lanes.choice[0];

        if (lanes.size == 8 || low == LaneChoice::ZERO || low % (n / 2) ||
            !lanes.is([low](uint32_t i) {
                return i & 1 ? LaneChoice::ZERO : low + i / 2;
            }))
            return false;
        const uint32_t word = low % n ? 0x6f00a400u : 0x2f00a400u;
        a64_record_emit_word(e, word | (8 * lanes.size) << 16 |
                                    registers(0, low < n ? a : b, d));
        return true;
    }

    /* the lanes of one vector as of the two that are both it */
    static uint32_t doubled_word(LaneChoice *lanes)
    {
        const LaneChoice one = *lanes;
        const uint32_t n = one.count;

        /* (zip, trn: the odd lanes from the second; uzp: the upper half; ext: where it goes round) */
        for (uint32_t i = 0; i < n; i++)
            lanes->choice[i] =
                static_cast<uint8_t>(one.choice[i] + (i & 1) * n);
        if (const uint32_t word = shuffle_word(*lanes))
            return word;
        for (uint32_t i = 0; i < n; i++)
            lanes->choice[i] =
                static_cast<uint8_t>(one.choice[i] + (i >= n / 2) * n);
        if (const uint32_t word = shuffle_word(*lanes))
            return word;
        for (uint32_t i = 0; i < n; i++)
            lanes->choice[i] = static_cast<uint8_t>(
                one.choice[i] + (one.choice[i] < one.choice[0]) * n);
        return shuffle_word(*lanes);
    }
    bool is_one_doubled(const LaneChoice &lanes) const
    {
        if (lanes.is([](uint32_t i) { return i; })) {
            copy(a, d);
            return true;
        }
        uint32_t word = shuffle_one_word(lanes);
        if (!word) {
            LaneChoice doubled = lanes;
            word = doubled_word(&doubled);
        }
        if (!word)
            return false;
        uint32_t second = 0;
        if (!shuffle_one_word(lanes))
            second = static_cast<uint32_t>(a) << 16;
        a64_record_emit_word(e, word | second | registers(0, a, d));
        return true;
    }

    /* lanes of 4 or 8 bytes: put one by one into the vector that has most of them in place */
    void lanes_insert(const LaneChoice &lanes) const
    {
        const uint32_t n = lanes.count, scale = lanes.scale();
        uint32_t of_first = 0, of_second = 0;

        for (uint32_t i = 0; i < n; i++) {
            of_first += lanes.choice[i] == i;
            of_second += lanes.choice[i] == i + n;
        }
        int base = a;
        uint32_t in_place = 0;
        if (of_second > of_first)
            base = b, in_place = n;
        /* (the result's register is written first: it must not be read behind that) */
        int to = d;
        if ((d == a || d == b) && (d != base || reads_moved(lanes, in_place)))
            to = SCRATCH;
        copy(base, to);
        for (uint32_t i = 0; i < n; i++) {
            const uint32_t from = lanes.choice[i];
            const uint32_t place = ((2 * i + 1) << scale) << 16;
            if (from == i + in_place)
                continue;
            if (from == LaneChoice::ZERO) /* ins lane, xzr */
                a64_record_emit_word(e, 0x4e001c00u | place |
                                            registers(0, 31, to));
            else /* ins lane, lane */
                a64_record_emit_word(e, 0x6e000400u | place |
                                            (from % n << scale) << 11 |
                                            registers(0, from < n ? a : b, to));
        }
        copy(to, d);
    }
    /* a lane that stays nowhere in its place is read from the vector that the others go into */
    static bool reads_moved(const LaneChoice &lanes, uint32_t in_place)
    {
        for (uint32_t i = 0; i < lanes.count; i++)
            if (lanes.choice[i] != LaneChoice::ZERO &&
                lanes.choice[i] != i + in_place &&
                lanes.choice[i] / lanes.count == in_place / lanes.count)
                return true;
        return false;
    }

    /* tbl, and tbx for the bytes of the second: the choices in v31 (one out of range is 0, or stays) */
    void table_look_up(const std::array<uint8_t, 16> &bytes) const
    {
        int first = a, second = b;
        uint32_t flip = 0;
        bool is_both = false;

        for (const uint8_t byte : bytes)
            is_both = is_both || (byte >= 16 && byte < 32);
        if (d == second && first != second) /* (written first) */
            first = b, second = a, flip = 16, is_both = true;
        choices_load(bytes, flip);
        a64_record_emit_word(e, 0x4e000000u | registers(SCRATCH, first, d));
        if (!is_both)
            return;
        choices_load(bytes, flip ^ 16);
        a64_record_emit_word(e, 0x4e001000u | registers(SCRATCH, second, d));
    }
    void choices_load(const std::array<uint8_t, 16> &bytes, uint32_t flip) const
    {
        std::array<uint64_t, 2> halves = {};

        for (uint32_t i = 0; i < 16; i++) {
            uint32_t byte = bytes[i] ^ flip;
            if (bytes[i] >= 32 || byte >= 16)
                byte = 0xff;
            halves[i / 8] |= uint64_t{byte} << (i % 8 * 8);
        }
        a64_vir_vector_constant(e, halves[0], halves[1], SCRATCH);
    }
};

} // namespace

void a64_vir_vector_constant(CodegenContext *e, uint64_t low, uint64_t high,
                             int vd)
{
    if (low == high) {
        const uint32_t word = splat_word(low);
        if (word) {
            a64_record_emit_word(e, word | static_cast<uint32_t>(vd));
            return;
        }
        a64_record_emit_move_immediate(e, 1, RX16, static_cast<int64_t>(low));
        /* dup .2d, x16 */
        a64_record_emit_word(e, 0x4e080c00u | registers(0, RX16, vd));
        return;
    }
    a64_record_emit_move_immediate(e, 1, RX16, static_cast<int64_t>(low));
    a64_record_emit_word(e, a64_word_fmov_to_vector(1, vd, RX16));
    if (!high)
        return;
    a64_record_emit_move_immediate(e, 1, RX16, static_cast<int64_t>(high));
    a64_record_emit_word(e, a64_word_fmov_high_to_vector(vd, RX16));
}

void a64_vir_neon_lower(A64VirContext *context, const vir::Insn &in, int vd)
{
    const vir::Function *f = context->function;
    if (in.op == vir::Op::Neoninto || (in.flags & vir::VirInsnFlagInto)) {
        const int from = a64_vir_operand_float_register(context, 0);
        const int first = a64_vir_operand_float_register(context, 1);
        uint32_t changes = in.c;
        int second = 0, into = vd;
        bool is_read = first == vd;
        if (in.op == vir::Op::Neoninto) {
            changes = vir::neon_into_word(in.flags);
            second = a64_vir_operand_float_register(context, 2);
            is_read = is_read || second == vd;
        }
        /* (where the allocator has a already, unless a is read again) */
        if (from != vd && is_read)
            into = SCRATCH;
        if (from != into)
            a64_record_emit_word(context->context, vector_move(into, from));
        a64_record_emit_word(context->context,
                             changes | registers(second, first, into));
        if (into != vd)
            a64_record_emit_word(context->context, vector_move(vd, into));
        return;
    }
    const uint32_t word = in.c & ~vir::NeonUnary;

    if (!vir::register_class(f->insns[in.a].type)) { /* dup .16b, w */
        if (context->operand_registers[0] == vir::VirRegisterNone &&
            a64_vir_value_is_number(f, in.a)) {
            const uint64_t bits =
                (f->insns[in.a].b & 0xffu) * 0x0101010101010101u;
            a64_vir_vector_constant(context->context, bits, bits, vd);
            return;
        }
        a64_record_emit_word(
            context->context,
            word |
                registers(0, a64_vir_operand_general_register(context, 0, RX16),
                          vd));
        return;
    }
    int second = 0;
    if (!(in.c & vir::NeonUnary))
        second = a64_vir_operand_float_register(context, 1);
    a64_record_emit_word(
        context->context,
        word |
            registers(second, a64_vir_operand_float_register(context, 0), vd));
}

void a64_vir_shuffle_lower(A64VirContext *context, const vir::Insn &in, int vd)
{
    std::array<uint8_t, 16> bytes = {};

    for (uint32_t i = 0; i < 16; i++)
        bytes[i] = static_cast<uint8_t>(
            context->function->extra[in.c + i / 4] >> (i % 4 * 8));
    Shuffle(context->context, a64_vir_operand_float_register(context, 0),
            a64_vir_operand_float_register(context, 1), vd)
        .lower(bytes);
}

namespace
{

/* the instruction writes a float register, which clears what is above the float */
bool clears_above(const vir::Insn &in)
{
    switch (in.op) {
    case vir::Op::Load:
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
    case vir::Op::Fround:
    case vir::Op::Fma:
    case vir::Op::S2f:
    case vir::Op::U2f:
    case vir::Op::Fext:
        return true;
    case vir::Op::Vextract: /* (lane 0 is a copy of them all) */
        return in.b != 0;
    default:
        return false;
    }
}

} // namespace

/* in, a store, stores what it is a cast of, whichever kind of register that is in */
static void store_prepare(vir::Function *f, vir::Insn &in)
{
    const vir::Insn &value = f->insns[in.b];

    if (value.op == vir::Op::Bitcast &&
        (1u << vir::insn_width_log2(in.flags)) == vir::type_size(value.type) &&
        vir::type_size(value.type) == vir::type_size(f->insns[value.a].type) &&
        !vir::type_is_vector(value.type) &&
        !vir::type_is_vector(f->insns[value.a].type))
        in.b = value.a;
}

/* a load that a cast alone reads is one to the cast's kind of register */
static void cast_prepare(vir::Function *f, vir::Insn &cast)
{
    vir::Insn &load = f->insns[cast.a];

    if (load.op != vir::Op::Load || f->scratch[cast.a] != 1 ||
        vir::type_is_vector(cast.type) || vir::type_is_vector(load.type) ||
        vir::type_size(cast.type) != vir::type_size(load.type) ||
        (1u << vir::insn_width_log2(load.flags)) != vir::type_size(load.type))
        return;
    load.type = cast.type;
    cast.op =
        vir::Op::P2i; /* (a copy, which copies_bypass takes out of the way) */
}

/* the number that is in every lane of v, as wide as a lane: its low byte */
static bool lanes_number(const vir::Function *f, uint32_t v, int32_t *number)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    if ((in.op != vir::Op::Vsplat &&
         (in.op != vir::Op::Neon ||
          vir::register_class(f->insns[in.a].type))) ||
        !a64_vir_value_is_number(f, in.a))
        return false;
    *number = static_cast<int8_t>(f->insns[in.a].b);
    return true;
}

/* ushl and sshl by one known count are shl, ushr and sshr */
static void shift_prepare(const vir::Function *f, vir::Insn &in)
{
    constexpr uint32_t SIZE = 3u << 22;
    const bool is_signed = (in.c & ~SIZE) == 0x4e204400u;
    int32_t count = 0;

    if ((!is_signed && (in.c & ~SIZE) != 0x6e204400u) ||
        !lanes_number(f, in.b, &count))
        return;
    const int32_t bits = 8 << (in.c >> 22 & 3);
    uint32_t word = 0;
    if (count >= 0 && count < bits)
        word = 0x4f005400u | static_cast<uint32_t>(bits + count) << 16;
    else if (count < 0 && count >= -bits && is_signed)
        word = 0x4f000400u | static_cast<uint32_t>(2 * bits + count) << 16;
    else if (count < 0 && count >= -bits)
        word = 0x6f000400u | static_cast<uint32_t>(2 * bits + count) << 16;
    else
        return;
    in.c = word | vir::NeonUnary;
    in.b = in.a;
}

/* x & ~y is bic, x | ~y orn */
static void complement_prepare(const vir::Function *f, vir::Insn &in)
{
    if (!vir::type_is_vector(in.type))
        return;
    auto complement = [f](uint32_t v) {
        while (f->insns[v].op == vir::Op::Bitcast &&
               vir::type_is_vector(f->insns[f->insns[v].a].type))
            v = f->insns[v].a;
        const vir::Insn &made = f->insns[v];
        if (made.op == vir::Op::Neon &&
            made.c == (0x6e205800u | vir::NeonUnary))
            return made.a;
        return 0u;
    };
    uint32_t kept = in.a, inverted = complement(in.b);
    if (!inverted)
        kept = in.b, inverted = complement(in.a);
    if (!inverted)
        return;
    uint32_t word = 0x4e601c00u;
    if (in.op == vir::Op::Or)
        word = 0x4ee01c00u;
    in = {.op = vir::Op::Neon,
          .type = in.type,
          .a = kept,
          .b = inverted,
          .c = word};
}

/* which 8 bytes of in's operands its own low 8 bytes come from, and which it reads for the others */
enum class Halves : uint8_t {
    Any,    /* all of them, as far as is known here */
    Same,   /* the low from the low, the high from the high */
    LowOnly /* the low alone */
};

static Halves neon_halves(uint32_t c)
{
    const uint32_t word = c & ~vir::NeonUnary;

    if (!(c >> 30 & 1)) { /* an instruction on d registers, or sshll */
        const bool widens = (word & 0x9f80fc00u) == 0x0f00a400u;
        if (word == 0x2e20fc00u || word == 0x1e601800u || widens) /* fdiv */
            return Halves::LowOnly;
        return Halves::Any;
    }
    if ((word & 0x9f20fc00u) == 0x0e20b800u || /* abs, neg */
        (word & 0xbf3ffc00u) == 0x2e205800u || /* mvn */
        (word & 0x9f80ec00u) == 0x0f004400u || /* shl */
        (word & 0x9f80fc00u) == 0x0f000400u)   /* sshr, ushr */
        return Halves::Same;
    if ((word & 0x9f200400u) != 0x0e200400u)
        return Halves::Any;
    /* three registers alike: those of integer lanes that are no pairs */
    switch (word >> 11 & 31) {
    case 0x01: /* sqadd */
    case 0x03: /* and, orr, eor, bic, orn */
    case 0x05: /* sqsub */
    case 0x06: /* cmgt */
    case 0x07: /* cmge */
    case 0x08: /* sshl */
    case 0x0c: /* smax */
    case 0x0d: /* smin */
    case 0x10: /* add, sub */
    case 0x11: /* cmeq */
    case 0x13: /* mul */
        return Halves::Same;
    default:
        return Halves::Any;
    }
}

/* an operation on four floats as the one on the lower two, of a d register; 0: none.  Its operands
   come the other way round with *is_swapped */
static uint32_t two_floats_word(const vir::Insn &in, bool *is_swapped)
{
    *is_swapped = false;
    if (in.op == vir::Op::Vfcmp && in.type == vir::Type::I32x4) {
        static constexpr std::array<uint32_t, 6> compares = {
            0x0e20e400u, 0,           0x2ea0e400u,  /* oeq, une, olt */
            0x2e20e400u, 0x2ea0e400u, 0x2e20e400u}; /* ole, ogt, oge */
        const uint32_t code = in.flags & 15;
        *is_swapped = code == 2 || code == 3;
        if (code < compares.size())
            return compares[code];
        return 0;
    }
    if (in.type != vir::Type::F32x4)
        return 0;
    switch (in.op) {
    case vir::Op::Fadd:
        return 0x0e20d400u;
    case vir::Op::Fsub:
        return 0x0ea0d400u;
    case vir::Op::Fmul:
        return 0x2e20dc00u;
    case vir::Op::Fdiv:
        return 0x2e20fc00u;
    case vir::Op::Fneg:
        return 0x2ea0f800u | vir::NeonUnary;
    default:
        return 0;
    }
}

static Halves insn_halves(const vir::Function *f, const vir::Insn &in)
{
    bool is_swapped = false;
    if (two_floats_word(in, &is_swapped))
        return Halves::Same;
    switch (in.op) {
    case vir::Op::Vextract:
        if (vir::type_size(in.type) * (in.b + 1) <= 8)
            return Halves::LowOnly;
        return Halves::Any;
    case vir::Op::Neon:
        return neon_halves(in.c);
    case vir::Op::Bitcast:
        if (!vir::type_is_vector(f->insns[in.a].type))
            return Halves::Any;
        return Halves::Same;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Neg:
    case vir::Op::Not:
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr:
    case vir::Op::Vicmp:
    case vir::Op::Vbitsel:
        return Halves::Same;
    default: /* (a float above may raise an exception) */
        return Halves::Any;
    }
}

/* a float whose upper half nobody reads needs no zeros there */
static void zeros_drop(vir::Function *f)
{
    uint32_t *is_read = f->scratch;
    bool any = false, changes = true;

    for (uint32_t i = f->constant_count; i < f->insn_count; i++)
        any = any || (f->insns[i].op == vir::Op::Bitcast &&
                      f->insns[i].flags & A64_VIR_CLEARS_ABOVE);
    if (!any)
        return;
    memset(is_read, 0, f->insn_count * sizeof *is_read);
    while (changes) {
        changes = false;
        for (uint32_t i = f->insn_count; i-- > f->constant_count;) {
            vir::Insn &in = f->insns[i];
            const Halves halves = insn_halves(f, in);
            if (halves == Halves::LowOnly ||
                (halves == Halves::Same && !is_read[i]))
                continue;
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *v = vir::operand_iterator_next(&it)) {
                changes = changes || !is_read[*v];
                is_read[*v] = 1;
            }
        }
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        if (is_read[i])
            continue;
        if (in.op == vir::Op::Bitcast)
            in.flags &= static_cast<uint16_t>(~A64_VIR_CLEARS_ABOVE);
        /* (nothing is above its operands now: four lanes might raise an exception) */
        bool is_swapped = false;
        const uint32_t word = two_floats_word(in, &is_swapped);
        if (!word)
            continue;
        in.op = vir::Op::Neon;
        in.flags = 0;
        in.c = word;
        if (word & vir::NeonUnary)
            in.b = in.a;
        if (is_swapped)
            std::swap(in.a, in.b);
    }
}

/* a lane of a vector in every lane: dup, from the vector itself */
static void splat_prepare(const vir::Function *f, vir::Insn &in)
{
    if (in.a < f->constant_count || vir::type_size(in.type) != 16)
        return;
    const vir::Insn &lane = f->insns[in.a];
    if (lane.op != vir::Op::Vextract ||
        vir::type_size(lane.type) != vir::type_lane_size(in.type))
        return;
    uint32_t imm5 = lane.b << 3 | 4;
    if (vir::type_size(lane.type) == 8)
        imm5 = lane.b << 4 | 8;
    in.op = vir::Op::Neon;
    in.flags = 0;
    in.a = lane.a;
    in.b = lane.a;
    in.c = 0x4e000400u | imm5 << 16 | vir::NeonUnary;
}

/* the i32 that v, lanes of such a type, was made from */
static bool lanes_splat(const vir::Function *f, uint32_t v, vir::Type lanes,
                        uint32_t *number)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Vsplat || in.type != lanes ||
        !a64_vir_value_is_number(f, in.a))
        return false;
    *number = f->insns[in.a].b;
    return true;
}

/* v is x's lanes of 32 bits shifted by op, 16 bits */
static bool moves_half(const vir::Function *f, uint32_t v, vir::Op op,
                       uint32_t *x)
{
    const vir::Insn &in = f->insns[v];

    *x = in.a;
    return in.op == op && in.type == vir::Type::I32x4 &&
           a64_vir_value_is_number(f, in.b) && f->insns[in.b].b == 16;
}

/* x where `low` is the lower halves of its lanes of 32 bits and `high` the upper ones, both with the
   sign or without it, and what adds them up in pairs: uaddlp or saddlp of lanes of 16 bits; 0: not so */
static uint32_t pairs_word(const vir::Function *f, uint32_t low, uint32_t high,
                           uint32_t *x)
{
    const vir::Insn &even = f->insns[low];
    uint32_t y = 0, z = 0, mask = 0;

    if (even.type != vir::Type::I32x4)
        return 0;
    if (moves_half(f, high, vir::Op::Lshr, x) && even.op == vir::Op::And &&
        ((even.a == *x && lanes_splat(f, even.b, even.type, &mask)) ||
         (even.b == *x && lanes_splat(f, even.a, even.type, &mask))) &&
        mask == 0xffff)
        return 0x6e602800u | vir::NeonUnary;
    if (moves_half(f, high, vir::Op::Ashr, x) &&
        moves_half(f, low, vir::Op::Ashr, &y) &&
        moves_half(f, y, vir::Op::Shl, &z) && z == *x)
        return 0x4e602800u | vir::NeonUnary;
    return 0;
}

/* the halves of each lane added to each other, and maybe to a sum: by one instruction */
static void pairs_prepare(vir::Function *f, vir::Insn &in)
{
    if (in.type != vir::Type::I32x4)
        return;
    for (const auto &[first, last] :
         {std::pair{in.a, in.b}, std::pair{in.b, in.a}}) {
        uint32_t x = 0;
        if (const uint32_t word = pairs_word(f, first, last, &x)) {
            in = {.op = vir::Op::Neon,
                  .type = vir::Type::I32x4,
                  .a = x,
                  .b = x,
                  .c = word};
            return;
        }
        /* (sum + one) + other */
        vir::Insn &inner = f->insns[first];
        if (inner.op != vir::Op::Add || f->scratch[first] != 1)
            continue;
        for (const auto &[sum, one] :
             {std::pair{inner.a, inner.b}, std::pair{inner.b, inner.a}}) {
            uint32_t word = pairs_word(f, one, last, &x);
            if (!word)
                word = pairs_word(f, last, one, &x);
            if (!word)
                continue;
            /* (x is in front of both halves, one of which the inner sum reads) */
            const uint32_t total = sum;
            inner = {.op = vir::Op::Neon,
                     .type = vir::Type::I32x4,
                     .a = x,
                     .b = x,
                     .c = word};
            in.flags = 0;
            in.a = total;
            in.b = first;
            return;
        }
    }
}

/* sshll of 8 bytes by 0 */
static constexpr uint32_t BYTES_WIDENED_SIGNED = 0x0f08a400u | vir::NeonUnary;

/* bytes widened without their sign, which (x ^ 0x80) - 0x80 brings in: widened with it (sshll) */
static void widened_prepare(const vir::Function *f, vir::Insn &in)
{
    const vir::Insn &turned = f->insns[in.a];
    uint32_t sign = 0, flipped = 0;

    if (in.type != vir::Type::I16x8 || turned.op != vir::Op::Xor ||
        f->insns[turned.a].op != vir::Op::Vwiden ||
        !lanes_splat(f, in.b, in.type, &sign) ||
        !lanes_splat(f, turned.b, in.type, &flipped) ||
        (sign & 0xffff) != 0x80 || (flipped & 0xffff) != 0x80)
        return;
    const uint32_t bytes = f->insns[turned.a].a;
    in = {.op = vir::Op::Neon,
          .type = vir::Type::I16x8,
          .a = bytes,
          .b = bytes,
          .c = BYTES_WIDENED_SIGNED};
}

/* the 8 bytes that v is, widened, with their sign or without it; 0: not so */
static uint32_t widened_bytes(const vir::Function *f, uint32_t v,
                              bool *is_signed)
{
    const vir::Insn &in = f->insns[v];

    *is_signed = in.op == vir::Op::Neon;
    if (in.type != vir::Type::I16x8 ||
        (in.op != vir::Op::Vwiden &&
         (in.op != vir::Op::Neon || in.c != BYTES_WIDENED_SIGNED)))
        return 0;
    return in.a;
}

/* a product of widened bytes, in one instruction: smull or umull */
static void product_prepare(const vir::Function *f, vir::Insn &in)
{
    constexpr uint32_t SMULL = 0x0e20c000, UMULL = 0x2e20c000;
    bool is_signed = false, is_other_signed = false;
    const uint32_t x = widened_bytes(f, in.a, &is_signed),
                   y = widened_bytes(f, in.b, &is_other_signed);

    if (in.type != vir::Type::I16x8 || !x || !y || is_signed != is_other_signed)
        return;
    in = {.op = vir::Op::Neon,
          .type = vir::Type::I16x8,
          .a = x,
          .b = y,
          .c = is_signed ? SMULL : UMULL};
}

/* how far widened bytes x and y are apart, `((x - y) ^ m) - m` of m, whether x < y: uabdl */
static void distance_prepare(const vir::Function *f, vir::Insn &in)
{
    constexpr uint32_t UABDL = 0x2e207000, LESS_UNSIGNED = 6;
    const vir::Insn &turned = f->insns[in.a], &less = f->insns[in.b];

    if (in.type != vir::Type::I16x8 || turned.op != vir::Op::Xor ||
        less.op != vir::Op::Vicmp || less.type != vir::Type::I16x8 ||
        less.flags != LESS_UNSIGNED || turned.b != in.b)
        return;
    const vir::Insn &difference = f->insns[turned.a];
    if (difference.op != vir::Op::Sub || difference.a != less.a ||
        difference.b != less.b)
        return;
    bool is_signed = false, is_other_signed = false;
    const uint32_t x = widened_bytes(f, less.a, &is_signed),
                   y = widened_bytes(f, less.b, &is_other_signed);
    if (!x || !y || is_signed || is_other_signed)
        return;
    in = {.op = vir::Op::Neon,
          .type = vir::Type::I16x8,
          .a = x,
          .b = y,
          .c = UABDL};
}

/* the word of mla, or of mls, on lanes of this type; 0: there is none */
static uint32_t joined_product_word(vir::Type lanes, bool is_less)
{
    uint32_t word = 0;
    if (lanes == vir::Type::I32x4)
        word = 0x4ea09400u;
    else if (lanes == vir::Type::I16x8)
        word = 0x4e609400u;
    if (word && is_less)
        word |= 1u << 29;
    return word;
}

/* x * y + sum in one instruction, mla, where nothing else reads the product.  Not when the sum is one that a
   loop carries: mla waits for it a cycle longer than add does (Apple's M4: 3 cycles and 2), and the products
   of such a loop are done side by side */
static void products_join(vir::Function *f)
{
    constexpr uint32_t CARRIED = 1u << 31;
    uint32_t *uses = f->scratch;

    vir::uses_count(f, uses);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &block = f->blocks[b];
        for (uint32_t i = block.first; i < block.first + block.insn_count;
             i++) {
            vir::Insn &in = f->insns[i];
            if (i < block.first + block.parameter_count) {
                uses[i] |= CARRIED;
                continue;
            }
            if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) ||
                !vir::type_is_vector(in.type))
                continue;
            if ((uses[in.a] | uses[in.b]) & CARRIED) {
                uses[i] |= CARRIED;
                continue;
            }
            const uint32_t word =
                joined_product_word(in.type, in.op == vir::Op::Sub);
            auto is_product = [&](uint32_t v) {
                return v >= block.first && v < i && uses[v] == 1 &&
                       f->insns[v].op == vir::Op::Mul &&
                       f->insns[v].type == in.type;
            };
            uint32_t sum = in.a, product = in.b;
            if (!is_product(product) && in.op == vir::Op::Add)
                std::swap(sum, product);
            if (!word || !is_product(product))
                continue;
            in = {.op = vir::Op::Neoninto,
                  .type = in.type,
                  .flags = vir::neon_into_flags(word),
                  .a = sum,
                  .b = f->insns[product].a,
                  .c = f->insns[product].b};
        }
    }
}

void a64_vir_lanes_prepare(vir::Function *f)
{
    vir::uses_count(f, f->scratch);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];

        if (in.op == vir::Op::Store)
            store_prepare(f, in);
        else if (in.op == vir::Op::Bitcast)
            cast_prepare(f, in);
        else if (in.op == vir::Op::Neon)
            shift_prepare(f, in);
        else if (in.op == vir::Op::Vsplat)
            splat_prepare(f, in);
        else if (in.op == vir::Op::And || in.op == vir::Op::Or)
            complement_prepare(f, in);
        else if (in.op == vir::Op::Add)
            pairs_prepare(f, in);
        else if (in.op == vir::Op::Sub)
            widened_prepare(f, in), distance_prepare(f, in);
        else if (in.op == vir::Op::Mul)
            product_prepare(f, in);
        if (in.op != vir::Op::Vinsert || in.type != vir::Type::F64x2 ||
            in.c != 1 || !a64_vir_value_is_zero(f, in.b))
            continue;
        const vir::Insn &splat = f->insns[in.a];
        if (splat.op != vir::Op::Vsplat ||
            a64_vir_value_is_constant(f, splat.a))
            continue;
        in = {.op = vir::Op::Bitcast,
              .type = vir::Type::F64x2,
              .flags = static_cast<uint16_t>(
                  clears_above(f->insns[splat.a]) ? 0 : A64_VIR_CLEARS_ABOVE),
              .a = splat.a};
    }
    zeros_drop(f);
    products_join(f);
    vir::dead_values_remove(f);
}

} // namespace codegen

} // extern "C++"
