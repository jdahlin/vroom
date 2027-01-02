/* arm64 lowering of VIR: vector instructions (NEON as encoded words). */
module;

#include <array>
#include <stdint.h>
#include <utility>

module codegen;

import :internal;
import :a64_lowering;

extern "C++" {

namespace codegen
{

#define A64_VIR_VECTOR_WORD3(op, m, n, d)                                      \
    a64_record_emit_word(e, (op) | (unsigned)(m) << 16 | (unsigned)(n) << 5 |  \
                                (unsigned)(d))

#define A64_VIR_VECTOR_WORD2(op, n, d)                                         \
    a64_record_emit_word(e, (op) | (unsigned)(n) << 5 | (unsigned)(d))

/* the condition as a mask of 128 bits, which then chooses: no branch, as csel for a scalar */
static void a64_vir_vector_select(A64VirContext *context, const vir::Insn *in,
                                  int vd)
{
    CodegenContext *e = context->context;
    const auto condition =
        static_cast<unsigned>(a64_vir_condition_flags_get(context, in));
    const int b = a64_vir_operand_float_register(context, 1),
              c = a64_vir_operand_float_register(context, 2);
    int mask = vd;

    if (vd == b || vd == c)
        mask = 31;
    a64_record_emit_word(e, 0xda9f03e0u | (condition ^ 1) << 12 |
                                RX16);             /* csetm x16, condition */
    A64_VIR_VECTOR_WORD2(0x4e080c00u, RX16, mask); /* dup v.2d, x16 */
    if (vd == c)
        A64_VIR_VECTOR_WORD3(0x6ea01c00u, mask, b, vd); /* bit */
    else if (vd == b)
        A64_VIR_VECTOR_WORD3(0x6ee01c00u, mask, c, vd); /* bif */
    else
        A64_VIR_VECTOR_WORD3(0x6e601c00u, c, b, vd); /* bsl */
}

/* instruction i if it makes or consumes a vector: true when it was lowered here.  v31 is the
 * scratch of the two compares that need one, and of a select */
bool a64_vir_vector_lower(A64VirContext *context, const vir::Insn *in,
                          uint8_t res)
{
    CodegenContext *e = context->context;
    int vd = 0;
    if (res == vir::VirRegisterNone) {
        vd = 31;
    } else {
        vd = a64_vir_vector_register(res);
    }
    /* two 64-bit lanes: the size bit of every lane-wise instruction used here */
    uint32_t d_value = 0;
    if (in->type == vir::Type::F64x2 || in->type == vir::Type::I64x2 ||
        (in->op == vir::Op::Vreduce && in->type == vir::Type::I64)) {
        d_value = 0x00400000u;
    } else {
        d_value = 0;
    }

    switch (in->op) {
    case vir::Op::Bitcast:
        if (!vir::type_is_vector(in->type))
            return false;
        if (in->flags & A64_VIR_CLEARS_ABOVE) /* fmov d, d */
            A64_VIR_VECTOR_WORD2(
                0x1e604000u, a64_vir_operand_float_register(context, 0), vd);
        else if (a64_vir_operand_float_register(context, 0) != vd)
            A64_VIR_VECTOR_WORD3(
                0x4ea01c00u, a64_vir_operand_float_register(context, 0),
                a64_vir_operand_float_register(context, 0), vd); /* mov v.16b */
        return true;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv: {
        static constexpr uint32_t op[] = {0x4e20d400u, 0x4ea0d400u, 0x6e20dc00u,
                                          0x6e20fc00u};

        if (!vir::type_is_vector(in->type))
            return false;
        A64_VIR_VECTOR_WORD3(
            op[std::to_underlying(in->op) - std::to_underlying(vir::Op::Fadd)] |
                d_value,
            a64_vir_operand_float_register(context, 1),
            a64_vir_operand_float_register(context, 0), vd);
        return true;
    }
    case vir::Op::Fmin:
    case vir::Op::Fmax: {
        if (!vir::type_is_vector(in->type))
            return false;
        const bool is_smaller = in->op == vir::Op::Fmin;
        const int a = a64_vir_operand_float_register(context, 0),
                  b = a64_vir_operand_float_register(context, 1);
        if (in->flags & vir::VirInsnFlagNumber) { /* fminnm, fmaxnm */
            A64_VIR_VECTOR_WORD3(
                (is_smaller ? 0x4ea0c400u : 0x4e20c400u) | d_value, b, a, vd);
            return true;
        }
        /* fcmgt v31: a is the one; bsl */
        A64_VIR_VECTOR_WORD3(0x6ea0e400u | d_value, is_smaller ? a : b,
                             is_smaller ? b : a, 31);
        A64_VIR_VECTOR_WORD3(0x6e601c00u, b, a, 31);
        A64_VIR_VECTOR_WORD3(0x4ea01c00u, 31, 31, vd);
        return true;
    }
    case vir::Op::
        Fma: { /* fmla, fmls: into the addend's register (negated first for negc), through v31 when the result's is a factor's */
        int a = 0, b = 0, c = 0, t = 0;

        if (!vir::type_is_vector(in->type))
            return false;
        a = a64_vir_operand_float_register(context, 0),
        b = a64_vir_operand_float_register(context, 1),
        c = a64_vir_operand_float_register(context, 2);
        if (vd == c) {
            t = vd;
        } else if (vd == a || vd == b) {
            t = 31;
        } else {
            t = vd;
        }
        if (t == 31 && (a == 31 || b == 31))
            a64_vir_fail(context, virbuild_failure(
                                      VirbuildFailureVectorFmaWithoutRegister));
        if (t != c)
            A64_VIR_VECTOR_WORD3(0x4ea01c00u, c, c, t);
        if (in->flags & vir::VirInsnFlagNegc)
            A64_VIR_VECTOR_WORD2(0x6ea0f800u | d_value, t, t);
        /* (t is the addend as it is added: what is left is the product's sign) */
        A64_VIR_VECTOR_WORD3(
            ((in->flags & vir::VirInsnFlagNegp) ? 0x4ea0cc00u : 0x4e20cc00u) |
                d_value,
            b, a, t);
        if (t != vd)
            A64_VIR_VECTOR_WORD3(0x4ea01c00u, t, t, vd);
        return true;
    }
    case vir::Op::Fneg:
    case vir::Op::Fabs:
    case vir::Op::Fsqrt:
        if (!vir::type_is_vector(in->type))
            return false;
        A64_VIR_VECTOR_WORD2((in->op == vir::Op::Fneg   ? 0x6ea0f800u
                              : in->op == vir::Op::Fabs ? 0x4ea0f800u
                                                        : 0x6ea1f800u) |
                                 d_value,
                             a64_vir_operand_float_register(context, 0), vd);
        return true;
    case vir::Op::Fround: {
        static constexpr std::array<uint32_t, 7> words = {
            0x4e218800, 0x4ea18800, 0x4e219800, 0x4ea19800,
            0x6e218800, 0x6e219800, 0x6ea19800};
        if (!vir::type_is_vector(in->type))
            return false;
        A64_VIR_VECTOR_WORD2(words[in->flags] | d_value,
                             a64_vir_operand_float_register(context, 0), vd);
        return true;
    }
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Mul:
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor: {
        // NOLINTNEXTLINE(modernize-avoid-c-arrays): a table indexed by its designators
        static constexpr auto op =
            common::indexed_table<uint32_t,
                                  (std::to_underlying(vir::Op::Xor)) + 1>(
                {{std::to_underlying(vir::Op::Add), 0x4ea08400u},
                 {std::to_underlying(vir::Op::Sub), 0x6ea08400u},
                 {std::to_underlying(vir::Op::Mul), 0x4ea09c00u},
                 {std::to_underlying(vir::Op::And), 0x4e201c00u},
                 {std::to_underlying(vir::Op::Or), 0x4ea01c00u},
                 {std::to_underlying(vir::Op::Xor), 0x6e201c00u}});

        if (!vir::type_is_vector(in->type))
            return false;
        uint32_t word = op[std::to_underlying(in->op)];

        if (in->op == vir::Op::Add || in->op == vir::Op::Sub ||
            in->op == vir::Op::Mul) {
            word |= d_value;
            if (in->type == vir::Type::I16x8)
                word ^= 0x00c00000u; /* .4s to .8h */
        }
        A64_VIR_VECTOR_WORD3(word, a64_vir_operand_float_register(context, 1),
                             a64_vir_operand_float_register(context, 0), vd);
        return true;
    }
    case vir::Op::Shl:
    case vir::Op::Lshr:
    case vir::Op::Ashr: { /* (by a constant) */
        if (!vir::type_is_vector(in->type))
            return false;
        uint32_t lane = 32;
        if (in->type == vir::Type::I16x8)
            lane = 16;
        else if (in->type == vir::Type::I64x2)
            lane = 64; /* (immh:immb is 64 + count, or 128 - count) */
        const uint32_t count = context->function->insns[in->b].b & (lane - 1);
        uint32_t word = 0x4f005400u | (lane + count) << 16; /* shl */

        /* (sshr and ushr have no count 0: shl by 0 is the copy) */
        if (count && in->op == vir::Op::Ashr)
            word = 0x4f000400u | (2 * lane - count) << 16;
        else if (count && in->op == vir::Op::Lshr)
            word = 0x6f000400u | (2 * lane - count) << 16;
        A64_VIR_VECTOR_WORD2(word, a64_vir_operand_float_register(context, 0),
                             vd);
        return true;
    }
    case vir::Op::Neg:
    case vir::Op::Not:
        if (!vir::type_is_vector(in->type))
            return false;
        A64_VIR_VECTOR_WORD2(in->op == vir::Op::Neg ? 0x6ea0b800u | d_value
                                                    : 0x6e205800u,
                             a64_vir_operand_float_register(context, 0), vd);
        return true;
    case vir::Op::Select:
        if (!vir::type_is_vector(in->type))
            return false;
        a64_vir_vector_select(context, in, vd);
        return true;
    case vir::Op::Vsplat:
        if (context->operand_registers[0] == vir::VirRegisterNone &&
            a64_vir_value_is_number(context->function,
                                    context->operand_values[0])) {
            auto bits = static_cast<uint64_t>(a64_vir_constant_bits(
                &context->function->insns[context->operand_values[0]]));
            if (in->type == vir::Type::I16x8)
                bits = (bits & 0xffff) * 0x0001000100010001u;
            else if (!d_value)
                bits = (bits & 0xffffffffu) * 0x0000000100000001u;
            a64_vir_vector_constant(e, bits, bits, vd);
            return true;
        }
        if (in->type == vir::Type::I16x8) {
            if (context->operand_registers[0] != vir::VirRegisterNone &&
                a64_vir_register_is_float(context->operand_registers[0]))
                A64_VIR_VECTOR_WORD2(
                    0x4e020400u,
                    a64_vir_vector_register(context->operand_registers[0]),
                    vd); /* dup v.8h, v.h[0] */
            else
                A64_VIR_VECTOR_WORD2(
                    0x4e020c00u,
                    a64_vir_operand_general_register(context, 0, RX16),
                    vd); /* dup v.8h, w */
            return true;
        }
        if (context->operand_registers[0] != vir::VirRegisterNone &&
            a64_vir_register_is_float(context->operand_registers[0]))
            A64_VIR_VECTOR_WORD2(
                d_value ? 0x4e080400u : 0x4e040400u,
                a64_vir_vector_register(context->operand_registers[0]),
                vd); /* dup v.4s, v.s[0] (.2d, .d[0]) */
        else         /* (a constant: its bits, an fconst's too, through x16) */
            A64_VIR_VECTOR_WORD2(
                d_value ? 0x4e080c00u : 0x4e040c00u,
                a64_vir_operand_general_register(context, 0, RX16),
                vd); /* dup v.4s, w (.2d, x) */
        return true;
    case vir::Op::Vconst: {
        const uint32_t *words = context->function->extra + in->a;
        a64_vir_vector_constant(e, words[0] | uint64_t{words[1]} << 32,
                                words[2] | uint64_t{words[3]} << 32, vd);
        return true;
    }
    case vir::Op::Neon:
    case vir::Op::Neoninto:
        a64_vir_neon_lower(context, *in, vd);
        return true;
    case vir::Op::Vshuffle:
        a64_vir_shuffle_lower(context, *in, vd);
        return true;
    case vir::Op::Vseries: {
        int64_t selected = 0;
        if (d_value) {
            selected = 0;
        } else {
            selected = 0x0000000100000000ll;
        }
        a64_record_emit_move_immediate(e, 1, RX16, selected);
    }
        a64_record_emit_word(e, a64_word_fmov_to_vector(1, vd, RX16));
        {
            int64_t selected_2 = 0;
            if (d_value) {
                selected_2 = 1;
            } else {
                selected_2 = 0x0000000300000002ll;
            }
            a64_record_emit_move_immediate(e, 1, RX16, selected_2);
            a64_record_emit_word(e, a64_word_fmov_high_to_vector(vd, RX16));
            return true;
        }
    case vir::Op::Vicmp: {
        /* eq ne slt sle sgt sge ult ule ugt uge: the instruction, operands swapped, inverted */
        static const struct {
            uint32_t op;
            uint8_t sw, inv;
        } t[10] = {
            {.op = 0x6ea08c00u, .sw = 0, .inv = 0},
            {.op = 0x6ea08c00u, .sw = 0, .inv = 1},
            {.op = 0x4ea03400u, .sw = 1, .inv = 0},
            {.op = 0x4ea03c00u, .sw = 1, .inv = 0},
            {.op = 0x4ea03400u, .sw = 0, .inv = 0},
            {.op = 0x4ea03c00u, .sw = 0, .inv = 0},
            {.op = 0x6ea03400u, .sw = 1, .inv = 0},
            {.op = 0x6ea03c00u, .sw = 1, .inv = 0},
            {.op = 0x6ea03400u, .sw = 0, .inv = 0},
            {.op = 0x6ea03c00u, .sw = 0, .inv = 0},
        };
        int a = a64_vir_operand_float_register(context, 0),
            b = a64_vir_operand_float_register(context, 1), c = in->flags & 15;

        uint32_t word = t[c].op | d_value;
        if (in->type == vir::Type::I16x8) /* size 01 in place of 10 */
            word ^= 0x00c00000u;
        A64_VIR_VECTOR_WORD3(word, t[c].sw ? a : b, t[c].sw ? b : a, vd);
        if (t[c].inv)
            A64_VIR_VECTOR_WORD2(0x6e205800u, vd, vd);
        return true;
    }
    case vir::Op::Vfcmp: {
        int a = a64_vir_operand_float_register(context, 0),
            b = a64_vir_operand_float_register(context, 1);

        switch (in->flags & 15) {
        case 0:
            A64_VIR_VECTOR_WORD3(0x4e20e400u | d_value, b, a, vd);
            break; /* oeq */
        case 1:
            A64_VIR_VECTOR_WORD3(0x4e20e400u | d_value, b, a, vd);
            A64_VIR_VECTOR_WORD2(0x6e205800u, vd, vd);
            break; /* une */
        case 2:
            A64_VIR_VECTOR_WORD3(0x6ea0e400u | d_value, a, b, vd);
            break; /* olt: b > a */
        case 3:
            A64_VIR_VECTOR_WORD3(0x6e20e400u | d_value, a, b, vd);
            break; /* ole: b >= a */
        case 4:
            A64_VIR_VECTOR_WORD3(0x6ea0e400u | d_value, b, a, vd);
            break; /* ogt */
        case 5:
            A64_VIR_VECTOR_WORD3(0x6e20e400u | d_value, b, a, vd);
            break; /* oge */
        default:   /* uno: not (a == a and b == b); one: a > b or b > a */
            if (a == 31 || b == 31 || vd == 31)
                a64_vir_fail(context,
                             virbuild_failure(
                                 VirbuildFailureVectorCompareWithoutScratch));
            if ((in->flags & 15) == 6) {
                A64_VIR_VECTOR_WORD3(0x4e20e400u | d_value, a, a, 31);
                A64_VIR_VECTOR_WORD3(0x4e20e400u | d_value, b, b, vd);
                A64_VIR_VECTOR_WORD3(0x4e201c00u, 31, vd, vd);
                A64_VIR_VECTOR_WORD2(0x6e205800u, vd, vd);
            } else {
                A64_VIR_VECTOR_WORD3(0x6ea0e400u | d_value, b, a, 31);
                A64_VIR_VECTOR_WORD3(0x6ea0e400u | d_value, a, b, vd);
                A64_VIR_VECTOR_WORD3(0x4ea01c00u, 31, vd, vd);
            }
            break;
        }
        return true;
    }
    case vir::Op::Vbitsel: {
        int m = a64_vir_operand_float_register(context, 0),
            b = a64_vir_operand_float_register(context, 1),
            c = a64_vir_operand_float_register(context, 2);

        if (vd == c && vd != m) {
            A64_VIR_VECTOR_WORD3(0x6ea01c00u, m, b,
                                 vd); /* bit: b where the mask is set */
        } else if (vd == b && vd != m) {
            A64_VIR_VECTOR_WORD3(0x6ee01c00u, m, c,
                                 vd); /* bif: c where it is clear */
        } else {
            if (vd != m)
                A64_VIR_VECTOR_WORD3(0x4ea01c00u, m, m, vd);
            A64_VIR_VECTOR_WORD3(0x6e601c00u, c, b, vd); /* bsl */
        }
        return true;
    }
    case vir::Op::Vwiden:
        A64_VIR_VECTOR_WORD2(0x2f08a400u,
                             a64_vir_operand_float_register(context, 0),
                             vd); /* ushll v.8h, v.8b, #0 */
        return true;
    case vir::Op::Vnarrow:
        A64_VIR_VECTOR_WORD2(0x2e212800u,
                             a64_vir_operand_float_register(context, 0),
                             vd); /* sqxtun v.8b, v.8h */
        return true;
    case vir::Op::Vf2s:
        A64_VIR_VECTOR_WORD2(0x4ea1b800u,
                             a64_vir_operand_float_register(context, 0),
                             vd); /* fcvtzs */
        return true;
    case vir::Op::Vs2f:
        A64_VIR_VECTOR_WORD2(0x4e21d800u | d_value,
                             a64_vir_operand_float_register(context, 0),
                             vd); /* scvtf */
        return true;
    case vir::Op::Vinsert: {
        uint32_t wide =
            in->type == vir::Type::F64x2 || in->type == vir::Type::I64x2;
        uint32_t imm5 = (wide ? 8u : 4u) | (in->c << (wide ? 4 : 3));
        int a = a64_vir_operand_float_register(context, 0);
        bool fp = context->operand_registers[1] != vir::VirRegisterNone &&
                  a64_vir_register_is_float(context->operand_registers[1]);
        int b = 0;
        if (fp) {
            b = a64_vir_operand_float_register(context, 1);
        } else {
            b = a64_vir_operand_general_register(context, 1, RX16);
        }
        if (fp && b == vd && a != vd) {
            A64_VIR_VECTOR_WORD3(0x4ea01c00u, b, b, 31);
            b = 31;
        }
        if (a != vd)
            A64_VIR_VECTOR_WORD3(0x4ea01c00u, a, a, vd);
        A64_VIR_VECTOR_WORD2((fp ? 0x6e000400u : 0x4e001c00u) | imm5 << 16, b,
                             vd);
        return true;
    }
    case vir::Op::Vextract: {
        if (!in->b && vir::register_class(in->type) &&
            a64_vir_operand_float_register(context, 0) == vd)
            return true;
        uint32_t wide =
            in->type == vir::Type::F64 || in->type == vir::Type::I64;
        uint32_t imm5 = (wide ? 8u : 4u) | (in->b << (wide ? 4 : 3));
        if (in->type == vir::Type::F32 || in->type == vir::Type::F64)
            A64_VIR_VECTOR_WORD2(0x5e000400u | imm5 << 16,
                                 a64_vir_operand_float_register(context, 0),
                                 vd);
        else
            A64_VIR_VECTOR_WORD2(
                (wide ? 0x4e003c00u : 0x0e003c00u) | imm5 << 16,
                a64_vir_operand_float_register(context, 0),
                res == vir::VirRegisterNone ? RX16
                                            : a64_vir_general_register(res));
        return true;
    }
    case vir::Op::Vrev:
        if (d_value) { /* (two lanes: the halves swapped) */
            int a = a64_vir_operand_float_register(context, 0);

            a64_record_emit_word(e, 0x6e004000u |
                                        static_cast<unsigned>(a) << 16 |
                                        static_cast<unsigned>(a) << 5 |
                                        static_cast<unsigned>(vd));
            return true;
        }
        A64_VIR_VECTOR_WORD2(
            0x4ea00800u, a64_vir_operand_float_register(context, 0),
            vd); /* rev64 .4s, then the halves swapped: ext #8 */
        a64_record_emit_word(e, 0x6e004000u | static_cast<unsigned>(vd) << 16 |
                                    static_cast<unsigned>(vd) << 5 |
                                    static_cast<unsigned>(vd));
        return true;
    case vir::Op::Vreduce:
        A64_VIR_VECTOR_WORD2(d_value ? 0x5ef1b800u : 0x4eb1b800u,
                             a64_vir_operand_float_register(context, 0),
                             31); /* addv s31, v.4s (addp d31, v.2d) */
        a64_record_emit_word(
            e, a64_word_fmov_from_vector(d_value != 0,
                                         res == vir::VirRegisterNone
                                             ? RX16
                                             : a64_vir_general_register(res),
                                         31));
        return true;
    default:
        return false;
    }
}

#undef A64_VIR_VECTOR_WORD3

#undef A64_VIR_VECTOR_WORD2
} // namespace codegen

} // extern "C++"
