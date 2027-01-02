/* The simplifier's rewrite rules: what one instruction becomes, given its operands (ported from
 * the pre-IR's, removed with its simplifier). */
#include "common/hash.h"
#include "common/int128.h"
#include <algorithm>
#include <bit>
#include <array>
#include "common/checked-arithmetic.h"
#include "common/constant-arithmetic.h"
#include "common/softfloat.h"
#include "../../float-constants.h"
#include "vir/integer-fold.h"
#include "../nonnegative.h"
#include "simplify-internal.h"
#include "vir/alias.h"

namespace vir::simplify
{

/* a conversion that has no use left does not use its operand either: the
   folds of a value that is used once would else wait for the next pass
   (the ext of `trunc (ext x)`, each int variable's).  It stays, as it may be
   found again as a value: a use takes the operand's back */
void conversion_release(State *state, uint32_t v)
{
    while (!state->is_constant(v) && !state->use_counts[v] &&
           !state->released[v] &&
           (state->f->insns[v].op == vir::Op::Ext ||
            state->f->insns[v].op == vir::Op::Trunc)) {
        state->released[v] = 1;
        v = state->resolve(state->f->insns[v].a);
        use_count_decrement(state, v);
    }
}

void use_count_increment(State *state, uint32_t v)
{
    while (!state->is_constant(v)) {
        state->use_counts[v]++;
        if (!state->released[v])
            break;
        state->released[v] = 0;
        v = state->resolve(state->f->insns[v].a);
    }
}

void use_count_decrement(State *state, uint32_t v)
{
    if (!state->is_constant(v) && state->use_counts[v])
        state->use_counts[v]--;
}

bool value_integer_constant(const State *state, uint32_t v, int64_t *k)
{
    return vir::alias::signed_constant(state->f, v, k);
}

/* the value of the constant (op, ty, a, b, c), or v, which is it from now on */
static common::IndexResult constant_enter(const State *state, vir::Op op,
                                          vir::Type ty, uint32_t a, uint32_t b,
                                          uint32_t c, uint32_t v)
{
    const vir::Function *f = state->f;
    uint64_t h = common::hash_combine(0, common::pair_key(a, b));
    h = common::hash_combine(
        h, common::pair_key(
               static_cast<uint32_t>(op) << 8 | std::to_underlying(ty), c));
    return state->constant_table->try_emplace(
        static_cast<uint32_t>(h), v, [&](uint32_t i) {
            const vir::Insn *x = &f->insns[i];
            return x->op == op && x->type == ty && x->a == a && x->b == b &&
                   x->c == c;
        });
}

/* the function's constant v, in the table */
void constant_seed(State *state, uint32_t v)
{
    const vir::Insn *in = &state->f->insns[v];
    constant_enter(state, in->op, in->type, in->a, in->b, in->c, v);
}

/* the constant (op, ty, a, b, c): the function's own, or one the pass makes (one value per
   constant, as the pre-IR numbered them); 0 when the array is full */
uint32_t constant_make(State *state, vir::Op op, vir::Type ty, uint32_t a,
                       uint32_t b, uint32_t c)
{
    vir::Function *f = state->f;
    uint32_t v = f->insn_count;
    auto [known, added] = constant_enter(state, op, ty, a, b, c, v);

    if (!added)
        return known;
    if (v >= vir::MAX_INS) {
        state->full = true;
        return 0;
    }
    f->insns[v] =
        vir::Insn{.op = op, .type = ty, .flags = 0, .a = a, .b = b, .c = c};
    f->insn_count = v + 1;
    state->block_of[v] = NONE, state->forward[v] = v, state->next[v] = 0;
    state->use_counts[v] = 0, state->positions[v] = 0;
    state->released[v] = 0;
    state->inserted_before[v] = 0;
    state->new_constants[state->new_constant_count++] = v;
    return v;
}

uint32_t constant_integer(State *state, vir::Type ty, int64_t k)
{
    auto u = static_cast<uint64_t>(k);
    uint32_t hi = 0;

    if (ty != vir::Type::I32)
        hi = static_cast<uint32_t>(u >> 32);
    return constant_make(state, vir::Op::Iconst, ty, 0,
                         static_cast<uint32_t>(u), hi);
}

namespace
{

/* v is 0 or 1: a comparison, those constants, or what only chooses between or combines such
 * values (depth bounds the search, round a loop too) */
bool value_is_boolean(const State *state, uint32_t v, unsigned depth)
{
    const vir::Function *f = state->f;
    uint32_t at = state->resolve(v);
    const vir::Insn *in = &f->insns[at];
    int64_t k = 0;

    if (vir::type_is_vector(in->type))
        return false;
    if (in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp)
        return true;
    if (value_integer_constant(state, at, &k))
        return k == 0 || k == 1;
    if (!depth--)
        return false;
    switch (in->op) {
    case vir::Op::Load:
        /* (a bool in memory) */
        return vir::load_facts(in->c).bits == 1;
    case vir::Op::Select:
        return value_is_boolean(state, in->b, depth) &&
               value_is_boolean(state, in->c, depth);
    case vir::Op::And:
        return value_is_boolean(state, in->a, depth) ||
               value_is_boolean(state, in->b, depth);
    case vir::Op::Or:
    case vir::Op::Xor:
        return value_is_boolean(state, in->a, depth) &&
               value_is_boolean(state, in->b, depth);
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return value_is_boolean(state, in->a, depth);
    case vir::Op::Bparam: {
        /* what each predecessor's br passes it (rule C4: a parameter's predecessors end in br) */
        uint32_t b = state->block_of[at];

        if (b == NONE || !f->blocks[b].predecessor_count)
            return false;
        const vir::Block *block = &f->blocks[b];
        for (uint32_t j = 0; j < block->predecessor_count; j++) {
            uint32_t t = vir::block_terminator(
                f, f->extra[block->predecessor_first + j]);

            if (!t || f->insns[t].op != vir::Op::Br ||
                !value_is_boolean(state,
                                  f->extra[f->insns[t].c + (at - block->first)],
                                  depth))
                return false;
        }
        return true;
    }
    default:
        return false;
    }
}

/* bytes v is zero-extended from (its type's size: nothing known) */
uint32_t value_zero_extended_bytes(const State *state, uint32_t v)
{
    const vir::Insn *in = &state->f->insns[v];
    uint32_t sz = vir::type_size(in->type);
    int64_t k = 0;

    switch (in->op) {
    case vir::Op::Aload:
        return std::min(1U << vir::insn_width_log2(in->flags), sz);
    case vir::Op::Load:
        if (vir::type_is_vector(in->type) || (in->flags & vir::VirInsnFlagMs))
            return sz;
        if (1u << vir::insn_width_log2(in->flags) < sz)
            return 1u << vir::insn_width_log2(in->flags);
        return sz;
    case vir::Op::Ext:
        if (in->flags & vir::VirInsnFlagMs)
            return sz;
        return 1u << vir::insn_width_log2(in->flags);
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
        return 1;
    case vir::Op::P2i: /* (SPEC-vir 6.7) */
        return std::min(sz, state->traits->pointer_bytes);
    case vir::Op::Select:
    case vir::Op::Bparam:
    case vir::Op::Trunc:
        if (value_is_boolean(state, v, 4))
            return 1;
        return sz;
    case vir::Op::And:
        if (value_integer_constant(state, in->b, &k) && k >= 0) {
            if (k <= 0xff)
                return 1;
            if (k <= 0xffff)
                return 2;
            if (k <= 0xffffffffll)
                return 4;
        }
        return sz;
    default:
        return sz;
    }
}

/* bytes v is sign-extended from, looking through `depth` operations */
uint32_t value_sign_extended_bytes(const State *state, uint32_t v,
                                   uint32_t depth = 4)
{
    const vir::Insn *in = &state->f->insns[v];
    uint32_t sz = vir::type_size(in->type), z = 0;
    int64_t k = 0;

    if ((in->op == vir::Op::Load || in->op == vir::Op::Ext) &&
        (in->flags & vir::VirInsnFlagMs)) {
        if (1u << vir::insn_width_log2(in->flags) < sz)
            return 1u << vir::insn_width_log2(in->flags);
        return sz;
    }
    if (value_integer_constant(state, v, &k)) {
        if (k == static_cast<int8_t>(k))
            return 1;
        if (k == static_cast<int16_t>(k))
            return 2;
        if (k == static_cast<int32_t>(k))
            return 4;
        return sz;
    }
    z = value_zero_extended_bytes(state, v);
    if (z < sz)
        return 2 * z; /* (zero-extended from z bytes: a signed 2z-byte value) */
    /* (copies of the sign in both operands are copies of the result's) */
    if (depth && !vir::type_is_vector(in->type) &&
        (in->op == vir::Op::And || in->op == vir::Op::Or ||
         in->op == vir::Op::Xor))
        return std::max(value_sign_extended_bytes(state, in->a, depth - 1),
                        value_sign_extended_bytes(state, in->b, depth - 1));
    return sz;
}

/* the F64 or F32 constant of bits */
uint32_t constant_float(State *state, vir::Type ty, uint64_t bits)
{
    if (ty == vir::Type::F32)
        return constant_make(state, vir::Op::Fconst, vir::Type::F32, 0,
                             static_cast<uint32_t>(bits), 0);
    return constant_make(state, vir::Op::Fconst, vir::Type::F64, 0,
                         static_cast<uint32_t>(bits),
                         static_cast<uint32_t>(bits >> 32));
}

/* an integer constant converted (s2f, u2f): the constant (to nearest, as the instruction) */
bool integer_to_float_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    int64_t k = 0;

    if (!value_integer_constant(state, in.a, &k))
        return false;
    bool wide = state->f->insns[in.a].type != vir::Type::I32;
    bool is_signed = in.op == vir::Op::S2f;
    double d = 0.0;
    float fl = 0.0;

    if (is_signed && wide) {
        d = static_cast<double>(k), fl = static_cast<float>(k);
    } else if (is_signed) {
        d = static_cast<double>(static_cast<int32_t>(k));
        fl = static_cast<float>(static_cast<int32_t>(k));
    } else if (wide) {
        d = static_cast<double>(static_cast<uint64_t>(k));
        fl = static_cast<float>(static_cast<uint64_t>(k));
    } else {
        d = static_cast<double>(static_cast<uint32_t>(k));
        fl = static_cast<float>(static_cast<uint32_t>(k));
    }
    uint64_t bits = 0;
    uint32_t fb = 0;

    memcpy(&bits, &d, 8), memcpy(&fb, &fl, 4);
    if (in.type == vir::Type::F32)
        *r = constant_float(state, vir::Type::F32, fb);
    else
        *r = constant_float(state, vir::Type::F64, bits);
    return true;
}

/* fabs(x) < 0, or 0 > fabs(x), of which neither holds, also of a NaN */
static bool is_magnitude_below_zero(const State *state,
                                    const vir::Insn &compare)
{
    constexpr uint16_t less = 2, greater = 4;
    const uint32_t condition = compare.flags & 15u;
    uint32_t magnitude = compare.a, zero = compare.b;
    if (condition == greater)
        std::swap(magnitude, zero);
    else if (condition != less)
        return false;
    const vir::Insn &constant = state->f->insns[zero];
    if (state->f->insns[magnitude].op != vir::Op::Fabs ||
        constant.op != vir::Op::Fconst || !state->is_constant(zero))
        return false;
    /* (either zero) */
    if (constant.type == vir::Type::F32)
        return !(constant.b << 1);
    return !constant.b && !(constant.c << 1);
}

/* two float constants: their result (round to nearest, as the instruction; a NaN is left to
   it) */
/* a constant rounded, by a mode that the program cannot change */
void float_round_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    const auto mode = static_cast<vir::RoundingMode>(in.flags);
    double x = 0;

    if ((state->f->flags & vir::VirFunctionFlagFenv) &&
        (mode == vir::RoundingMode::Current ||
         mode == vir::RoundingMode::Quiet))
        return;
    if (!state->is_constant(in.a) || !vir::float_constant(state->f, in.a, &x) ||
        x != x)
        return;
    x = vir::number_round(x, mode);
    auto bits = std::bit_cast<uint64_t>(x);
    if (in.type == vir::Type::F32)
        bits = std::bit_cast<uint32_t>(static_cast<float>(x));
    *r = constant_float(state, in.type, bits);
}

void float_arithmetic_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    const vir::Function *f = state->f;
    const vir::Insn &x = f->insns[in.a], &y = f->insns[in.b];

    if (x.op != vir::Op::Fconst || y.op != vir::Op::Fconst ||
        !state->is_constant(in.a) || !state->is_constant(in.b) ||
        (in.type != vir::Type::F32 && in.type != vir::Type::F64))
        return;
    common::FloatOperation operation = common::FloatOperation::Divide;
    if (in.op == vir::Op::Fadd)
        operation = common::FloatOperation::Add;
    else if (in.op == vir::Op::Fsub)
        operation = common::FloatOperation::Subtract;
    else if (in.op == vir::Op::Fmul)
        operation = common::FloatOperation::Multiply;
    if (in.type == vir::Type::F32) {
        float lhs = 0.0, rhs = 0.0;
        uint32_t pb = x.b, qb = y.b, zb = 0;

        memcpy(&lhs, &pb, 4), memcpy(&rhs, &qb, 4);
        common::FloatResult z = common::float_operate(
            operation, common::FloatFormat::Binary32,
            common::FloatRounding::NearestEven,
            common::softfloat_of_double(lhs), common::softfloat_of_double(rhs));
        if (common::softfloat_is_nan(z.value))
            return; /* (a NaN is left to the instruction) */
        auto zf = static_cast<float>(common::softfloat_to_double(z.value));
        memcpy(&zb, &zf, 4);
        *r = constant_float(state, vir::Type::F32, zb);
        return;
    }
    double lhs = 0.0, rhs = 0.0;
    uint64_t pb = static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c) << 32,
             qb = static_cast<uint64_t>(y.b) | static_cast<uint64_t>(y.c) << 32,
             zb = 0;

    memcpy(&lhs, &pb, 8), memcpy(&rhs, &qb, 8);
    common::FloatResult z = common::float_operate(
        operation, common::FloatFormat::Binary64,
        common::FloatRounding::NearestEven, common::softfloat_of_double(lhs),
        common::softfloat_of_double(rhs));
    if (common::softfloat_is_nan(z.value))
        return;
    double zd = common::softfloat_to_double(z.value);
    memcpy(&zb, &zd, 8);
    *r = constant_float(state, vir::Type::F64, zb);
}

/* two float constants compared (a NaN is unordered, as the instruction has it) */
void float_compare_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    double x = 0, y = 0;

    if (in.type != vir::Type::I32 || !state->is_constant(in.a) ||
        !state->is_constant(in.b) || !vir::float_constant(state->f, in.a, &x) ||
        !vir::float_constant(state->f, in.b, &y))
        return;
    int64_t holds = 0;
    if (vir::float_compare(in.flags & 15, x, y))
        holds = 1;
    *r = constant_integer(state, vir::Type::I32, holds);
}

/* fneg of a constant: its sign bit flipped (exact, a NaN's too, and raises nothing) */
void float_negation_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    const vir::Insn &x = state->f->insns[in.a];

    if (x.op != vir::Op::Fconst || !state->is_constant(in.a))
        return;
    if (in.type == vir::Type::F32)
        *r = constant_float(state, vir::Type::F32, x.b ^ 0x80000000u);
    else if (in.type == vir::Type::F64)
        *r = constant_float(
            state, vir::Type::F64,
            (static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c) << 32) ^
                (UINT64_C(1) << 63));
}

/* fext, ftrunc of a constant */
/* the float that the double v is, exactly: an extension's operand, a constant that a float holds;
   0: it is none.  *widened: v is an extension */
static uint32_t float_of_double(State *state, uint32_t v, bool *widened)
{
    const vir::Insn &in = state->f->insns[v];

    if (in.op == vir::Op::Fext && in.type == vir::Type::F64) {
        *widened = true;
        return state->resolve(in.a);
    }
    double d = 0;
    if (in.type != vir::Type::F64 || !state->is_constant(v) ||
        !vir::float_constant(state->f, v, &d) || !(d - d == 0))
        return 0;
    const auto narrow =
        static_cast<float>(common::softfloat_to_double(common::float_round(
            common::FloatFormat::Binary32, common::softfloat_of_double(d))));
    if (static_cast<double>(narrow) != d)
        return 0;
    return constant_float(state, vir::Type::F32,
                          std::bit_cast<uint32_t>(narrow));
}

/* q compares two floats as doubles: the order of the floats is the same */
static bool float_compare_narrow(State *state, uint32_t q)
{
    vir::Insn &in = state->f->insns[q];
    const uint32_t old_a = in.a, old_b = in.b;
    bool widened = false;
    const uint32_t a = float_of_double(state, old_a, &widened);
    uint32_t b = 0;

    if (a)
        b = float_of_double(state, old_b, &widened);
    if (!a || !b || !widened)
        return false;
    use_count_increment(state, a), use_count_increment(state, b);
    use_count_decrement(state, old_a), use_count_decrement(state, old_b);
    state->f->insns[q].a = a;
    state->f->insns[q].b = b;
    return true;
}

/* q, the magnitude or the negation of an extended float that nothing else reads, is the extension
   of the float's: a compare or a conversion back then does without the double.  The two
   instructions trade places.  Not on WebAssembly, whose f64.promote_f32 may give a NaN any
   sign: made last, the sign the program asked for is lost. */
static bool float_sign_narrow(State *state, uint32_t q)
{
    vir::Insn &in = state->f->insns[q];
    vir::Insn &wide = state->f->insns[in.a];

    if (!state->traits->keeps_nan_signs || in.type != vir::Type::F64 ||
        wide.op != vir::Op::Fext || wide.type != vir::Type::F64 ||
        state->use_counts[in.a] != 1)
        return false;
    debug_values_forget(state, in.a);
    wide = vir::Insn{.op = in.op, .type = vir::Type::F32, .a = wide.a};
    in = vir::Insn{.op = vir::Op::Fext, .type = vir::Type::F64, .a = in.a};
    return true;
}

/* -x + y and y + -x are y - x, y - -x is y + x: the same number, rounded alike, without the sign's
   exclusive or, whose mask x86-64 has in memory (Misc/whetstone) */
static bool float_negated_operand(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    vir::Op without = vir::Op::Fsub;

    if (in.op == vir::Op::Fsub)
        without = vir::Op::Fadd;
    else if (in.op != vir::Op::Fadd)
        return false;
    uint32_t negated = state->resolve(in.b);
    if (in.op == vir::Op::Fadd && f->insns[negated].op != vir::Op::Fneg) {
        std::swap(in.a, in.b);
        negated = state->resolve(in.b);
    }
    if (f->insns[negated].op != vir::Op::Fneg)
        return false;
    const uint32_t plain = state->resolve(f->insns[negated].a);
    use_count_decrement(state, in.b);
    use_count_increment(state, plain);
    in.op = without;
    in.b = plain;
    f->insns[q] = in;
    return true;
}

/* x * 1, 1 * x, x / 1 and x - 0 are x, whatever x is, as clang has it (x + 0 is not: -0) */
static void float_identity_find(State *state, const vir::Insn &in, uint32_t *r)
{
    double k = 0;

    if (in.op == vir::Op::Fmul && vir::float_constant(state->f, in.a, &k) &&
        k == 1) {
        *r = in.b;
        return;
    }
    if (!vir::float_constant(state->f, in.b, &k))
        return;
    double identity = 1;
    if (in.op == vir::Op::Fsub)
        identity = 0;
    if (in.op != vir::Op::Fadd &&
        std::bit_cast<uint64_t>(k) == std::bit_cast<uint64_t>(identity))
        *r = in.a;
}

/* q, a division by a power of two, is the product by its reciprocal, which is exact: the same
   number, rounded and flagged alike, for a fraction of the time.  Not where either is subnormal */
static bool float_reciprocal_make(State *state, uint32_t q)
{
    const uint32_t by = state->f->insns[q].b;
    const vir::Insn divisor = state->f->insns[by];
    const vir::Type type = divisor.type;
    if (divisor.op != vir::Op::Fconst || !state->is_constant(by))
        return false;
    uint32_t bits = 23, bias = 127, upper = divisor.b, rest = 0;
    if (type == vir::Type::F64) {
        bits = 20;
        bias = 1023;
        upper = divisor.c;
        rest = divisor.b;
    } else if (type != vir::Type::F32) {
        return false;
    }
    const uint32_t exponent = (upper & 0x7fffffffU) >> bits;
    /* (2 to the exponent - bias, and its reciprocal's 2 * bias - exponent, neither the first nor
       the last) */
    if (rest || (upper & ((1U << bits) - 1)) || !exponent ||
        exponent >= 2 * bias)
        return false;
    upper = (upper & 0x80000000U) | (2 * bias - exponent) << bits;
    uint64_t reciprocal = upper;
    if (type == vir::Type::F64)
        reciprocal <<= 32;
    const uint32_t made = constant_float(state, type, reciprocal);
    if (!made)
        return false;
    state->f->insns[q].op = vir::Op::Fmul;
    state->f->insns[q].b = made;
    return true;
}

void float_conversion_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    const vir::Insn &x = state->f->insns[in.a];

    if (in.op == vir::Op::Ftrunc && x.op == vir::Op::Fext &&
        state->f->insns[state->resolve(x.a)].type == in.type) {
        *r = state->resolve(x.a);
        return;
    }
    if (x.op != vir::Op::Fconst || !state->is_constant(in.a))
        return;
    uint64_t bits = static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c)
                                                     << 32;
    auto fb = static_cast<uint32_t>(bits);
    double d = 0.0;
    float fl = 0.0;

    if (in.op == vir::Op::Fext) {
        memcpy(&fl, &fb, 4);
        d = fl;
        if (d != d) {
            /* a quiet NaN keeps its sign and its payload and raises nothing;
               a signalling one is left to the instruction */
            if (!(fb & 0x00400000u))
                return;
            bits = static_cast<uint64_t>(fb & 0x80000000u) << 32 |
                   UINT64_C(0x7ff) << 52 |
                   static_cast<uint64_t>(fb & 0x007fffffu) << 29;
        } else {
            memcpy(&bits, &d, 8);
        }
        *r = constant_float(state, vir::Type::F64, bits);
    } else {
        memcpy(&d, &bits, 8);
        if (d != d)
            return;
        fl = static_cast<float>(common::softfloat_to_double(common::float_round(
            common::FloatFormat::Binary32, common::softfloat_of_double(d))));
        memcpy(&fb, &fl, 4);
        *r = constant_float(state, vir::Type::F32, fb);
    }
}

/* f2s, f2u of a constant whose truncation is in range (NaN or out of range is
   undefined: left to the instruction) */
void float_to_integer_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    const vir::Insn &x = state->f->insns[in.a];

    if (x.op != vir::Op::Fconst || !state->is_constant(in.a) ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return;
    uint64_t bits = static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c)
                                                     << 32;
    double d = 0;
    if (x.type == vir::Type::F32) {
        auto fb = static_cast<uint32_t>(bits);
        float fl = 0;
        memcpy(&fl, &fb, 4);
        d = fl;
    } else if (x.type == vir::Type::F64) {
        memcpy(&d, &bits, 8);
    } else {
        return;
    }
    /* the value truncated toward zero fits: the bounds are powers of two,
       exact as doubles, and d + half > -1 says d > -half - 1 without
       rounding it away at half = 2^63 */
    double half = 0x1p31;
    if (in.type == vir::Type::I64)
        half = 0x1p63;
    bool in_range = d + half > -1 && d < half;
    if (in.op == vir::Op::F2u)
        in_range = d > -1 && d < 2 * half;
    if (!in_range) /* (a NaN too) */
        return;
    int64_t k = 0;
    if (in.op == vir::Op::F2u && d >= half)
        k = static_cast<int64_t>(static_cast<uint64_t>(d));
    else
        k = static_cast<int64_t>(d);
    *r = constant_integer(state, in.type, k);
}

/* a shift that leaves its first operand as it is whatever the count: 0, and
   for ashr -1 (all ones) */
bool shifted_unchanged(const State *state, const vir::Insn &in, bool arithmetic)
{
    int64_t k = 0;
    if (!value_integer_constant(state, in.a, &k))
        return false;
    if (!k)
        return true;
    if (!arithmetic)
        return false;
    return k == -1 || (in.type == vir::Type::I32 &&
                       static_cast<uint32_t>(k) == 0xffffffffu);
}

bool value_below(const State *state, uint32_t v, uint32_t depth,
                 uint64_t *below);

bool ext_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    uint32_t x = in.a, k_value = 1u << vir::insn_width_log2(in.flags),
             ts = vir::type_size(in.type);
    bool s = in.flags & vir::VirInsnFlagMs;
    vir::Insn xi = f->insns[x];
    uint32_t xs = vir::type_size(xi.type);
    int64_t k = 0;

    if (value_integer_constant(state, x, &k)) {
        auto u = static_cast<uint64_t>(k);

        if (k_value < 8)
            u &= (1ull << 8 * k_value) - 1;
        if (s && k_value < 8 && (u >> (8 * k_value - 1)) & 1)
            u |= ~0ull << 8 * k_value;
        *r = constant_integer(state, in.type, static_cast<int64_t>(u));
        return false;
    }
    if (k_value >= ts &&
        xs == ts) { /* (the whole value: a copy or a plain widening) */
        *r = x;
        return false;
    }
    /* all of a wasm32 address is its low half */
    if (!s && k_value == 4 && xi.op == vir::Op::Trunc &&
        f->insns[xi.a].op == vir::Op::P2i &&
        state->traits->pointer_bytes == 4) {
        *r = xi.a;
        return false;
    }
    if (xs == ts) {
        uint32_t extended = value_zero_extended_bytes(state, x);

        if (s)
            extended = value_sign_extended_bytes(state, x);
        if (extended <= k_value ||
            (s && value_zero_extended_bytes(state, x) < k_value)) {
            *r = x;
            return false;
        }
    }
    /* (int)(p >> 49) as an index: the 64-bit value is that already.  A value that is not negative
       is extended without its sign, which costs nothing when its 32 bits were just made */
    uint64_t below = 0;
    if (xi.op == vir::Op::Trunc && f->insns[xi.a].type == in.type &&
        k_value == 4 && value_below(state, xi.a, 4, &below) &&
        below <= uint64_t{1} << (s ? 31 : 32)) {
        *r = xi.a;
        return false;
    }
    if (s && k_value < 8 && xi.op != vir::Op::Load &&
        value_below(state, x, 4, &below) &&
        below <= uint64_t{1} << (8 * k_value - 1)) {
        f->insns[q].flags &= static_cast<uint16_t>(~vir::VirInsnFlagMs);
        return true;
    }
    if (xi.op == vir::Op::Ext && vir::type_size(f->insns[xi.a].type) <= ts) {
        uint32_t m = 1u << vir::insn_width_log2(xi.flags);

        if (k_value <= m) { /* the low K bytes of x are y's */
            use_count_decrement(state, x), use_count_increment(state, xi.a);
            f->insns[q].a = xi.a;
            return true;
        }
        if (s == !!(xi.flags & vir::VirInsnFlagMs) ||
            !(xi.flags & vir::VirInsnFlagMs)) { /* x's extension is q's */
            use_count_decrement(state, x), use_count_increment(state, xi.a);
            f->insns[q].a = xi.a;
            f->insns[q].flags = xi.flags;
            return true;
        }
    }
    /* a load only q reads: the load extends */
    if (xi.op == vir::Op::Load && !(xi.flags & vir::VirInsnFlagVol) &&
        state->use_counts[x] == 1 && k_value <= ts &&
        (1u << vir::insn_width_log2(xi.flags)) == k_value) {
        uint16_t sign = 0;

        /* (what is said to be of fewer bits, a bool, has no sign to extend) */
        if (s && !vir::load_facts(xi.c).bits)
            sign = vir::VirInsnFlagMs;
        /* (the bytes past those loaded are the extension's now: an int that
           was all loaded is the same int) */
        bool whole =
            xi.type == vir::Type::I32 && vir::insn_width_log2(xi.flags) == 2;
        if (!whole && sign != (xi.flags & vir::VirInsnFlagMs))
            debug_values_forget(state, x);
        if (xi.type == vir::Type::I32 && in.type == vir::Type::I64)
            debug_values_widen(state, x);
        f->insns[x].type = in.type;
        f->insns[x].flags =
            static_cast<uint16_t>((xi.flags & ~vir::VirInsnFlagMs) | sign);
        *r = x;
        return false;
    }
    /* (a narrower load in the wider type extends as it did only when its extension is q's: a
       sign-extending one made wider fills the bytes past x's with its sign, where a
       zero-extending q has zeros; int16_t -1 as unsigned, then uint64_t, is 0xffffffff, LLVM's
       hexDigitValue) */
    if (xi.op == vir::Op::Load && !(xi.flags & vir::VirInsnFlagVol) &&
        state->use_counts[x] == 1 &&
        (1u << vir::insn_width_log2(xi.flags)) < k_value &&
        (s || !(xi.flags & vir::VirInsnFlagMs))) {
        uint32_t extended = value_zero_extended_bytes(state, x);

        if (s)
            extended = value_sign_extended_bytes(state, x);
        if (extended <= k_value) {
            f->insns[x].type = in.type;
            *r = x;
        }
    }
    return false;
}

/* x, a load of 4 bytes or fewer whose low half alone is read, and once, loads an i32 */
static bool load_narrow(State *state, uint32_t x)
{
    vir::Insn &load = state->f->insns[x];

    if (load.op != vir::Op::Load || load.flags & vir::VirInsnFlagVol ||
        state->use_counts[x] != 1 || vir::insn_width_log2(load.flags) > 2)
        return false;
    /* (a long with its upper half gone is not that long) */
    if (load.type != vir::Type::I32)
        debug_values_narrow(state, x);
    load.type = vir::Type::I32;
    if (vir::insn_width_log2(load.flags) == 2)
        load.flags &= static_cast<uint16_t>(~vir::VirInsnFlagMs);
    return true;
}

/* q, the low half of x & k, x >> k or (x >> j) & k, where nothing else reads those: the operations on the low half of x
   (for a shift, of an x with nothing above it).  C's bit-fields are read as 64-bit numbers, and a branch or a compare
   asks for an int.  x is narrowed itself (*r is q's value), or the instructions move up by one, q the last of them */
static bool trunc_of_field(State *state, uint32_t q, uint32_t outer,
                           uint32_t *r)
{
    vir::Function *f = state->f;
    std::array<uint32_t, 2> chain{};   /* outermost first */
    std::array<uint32_t, 2> numbers{}; /* k, as i32 */
    uint32_t count = 0;
    uint32_t x = outer;

    while (count < chain.size() && !state->is_constant(x)) {
        const vir::Insn &in = f->insns[x];
        const bool shift = in.op == vir::Op::Lshr;
        int64_t k = 0;
        if ((!shift && in.op != vir::Op::And) || in.type != vir::Type::I64 ||
            state->use_counts[x] != 1 ||
            !value_integer_constant(state, state->resolve(in.b), &k))
            break;
        const uint32_t under = state->resolve(in.a);
        if (shift &&
            (k < 0 || k > 31 || value_zero_extended_bytes(state, under) > 4))
            break;
        numbers[count] =
            constant_integer(state, vir::Type::I32,
                             static_cast<int64_t>(static_cast<uint32_t>(k)));
        if (!numbers[count])
            return false;
        chain[count++] = x;
        x = under;
    }
    if (!count)
        return false;
    std::array<vir::Insn, 2> narrow{};
    for (uint32_t i = 0; i < count; i++) {
        const vir::Insn &in = f->insns[chain[i]];
        use_count_decrement(state, in.b),
            use_count_increment(state, numbers[i]);
        debug_values_forget(state, chain[i]);
        narrow[i] = vir::Insn{
            .op = in.op, .type = vir::Type::I32, .a = in.a, .b = numbers[i]};
    }
    if (!state->is_constant(x) && load_narrow(state, x)) {
        for (uint32_t i = 0; i < count; i++)
            f->insns[chain[i]] = narrow[i];
        *r = outer;
        return false;
    }
    uint32_t to = q;
    for (uint32_t i = 0; i < count; i++) {
        narrow[i].a = chain[i];
        f->insns[to] = narrow[i];
        to = chain[i];
    }
    f->insns[to] =
        vir::Insn{.op = vir::Op::Trunc, .type = vir::Type::I32, .a = x};
    return true;
}

bool trunc_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    uint32_t x = in.a;
    vir::Insn xi = f->insns[x];
    int64_t k = 0;

    if (value_integer_constant(state, x, &k)) {
        *r = constant_integer(state, vir::Type::I32,
                              static_cast<int64_t>(static_cast<uint32_t>(k)));
        return false;
    }
    if (xi.op == vir::Op::Ext && f->insns[xi.a].type == vir::Type::I32 &&
        vir::insn_width_log2(xi.flags) >= 2) {
        *r = xi.a;
        return false;
    }
    if (xi.op == vir::Op::Ext &&
        f->insns[xi.a].type ==
            vir::Type::I32) { /* a narrower extension, in i32 */
        use_count_decrement(state, x), use_count_increment(state, xi.a);
        f->insns[q] = vir::Insn{.op = vir::Op::Ext,
                                .type = vir::Type::I32,
                                .flags = xi.flags,
                                .a = xi.a,
                                .b = 0,
                                .c = 0};
        return true;
    }
    if (xi.op == vir::Op::Ext &&
        vir::insn_width_log2(xi.flags) >=
            2) { /* trunc of a widening of the low half */
        use_count_decrement(state, x), use_count_increment(state, xi.a);
        f->insns[q].a = xi.a;
        return true;
    }
    if (xi.op == vir::Op::Or || xi.op == vir::Op::Xor ||
        xi.op == vir::Op::Add) {
        /* an operand whose low half is zero (a high-half mask, as promotion merges a field into
           its word) does not reach the low half: the trunc is of the other one */
        auto high_only = [&](uint32_t v) {
            const vir::Insn &m = f->insns[state->resolve(v)];
            int64_t mask = 0;

            if (value_integer_constant(state, v, &mask))
                return static_cast<uint32_t>(mask) == 0;
            return m.op == vir::Op::And &&
                   ((value_integer_constant(state, m.b, &mask) &&
                     static_cast<uint32_t>(mask) == 0) ||
                    (value_integer_constant(state, m.a, &mask) &&
                     static_cast<uint32_t>(mask) == 0));
        };
        uint32_t other = 0;

        if (high_only(xi.a))
            other = xi.b;
        else if (high_only(xi.b))
            other = xi.a;
        if (other) {
            use_count_decrement(state, x), use_count_increment(state, other);
            f->insns[q].a = other;
            return true;
        }
    }
    if (load_narrow(state, x)) {
        *r = x;
        return false;
    }
    return trunc_of_field(state, q, x, r);
}

/* the value that x == k ? k : x, or x != k ? x : k, always is: x (k an integer, or a null pointer); 0 if
   in is not one.  A pointer may be compared as itself and chosen as its integer */
uint32_t choice_of_equal(const State *state, const vir::Insn &in)
{
    const vir::Function *f = state->f;
    const vir::Insn &compare = f->insns[state->resolve(in.a)];
    int64_t k = 0, other = 0;

    if (compare.op != vir::Op::Icmp || (compare.flags & 15U) > 1 ||
        !value_integer_constant(state, state->resolve(compare.b), &k))
        return 0;
    const bool chosen_when_equal = !(compare.flags & 15U);
    const uint32_t value = state->resolve(chosen_when_equal ? in.c : in.b);
    const uint32_t constant = state->resolve(chosen_when_equal ? in.b : in.c);
    const uint32_t compared = state->resolve(compare.a);
    const vir::Insn &x = f->insns[value];

    if (!value_integer_constant(state, constant, &other) || other != k ||
        (k && f->insns[compared].type == vir::Type::Ptr))
        return 0;
    if (value == compared ||
        (x.op == vir::Op::P2i && state->resolve(x.a) == compared &&
         state->traits->pointer_bytes == 8))
        return value;
    return 0;
}

/* v is a slotaddr inside its slot, or one past its end */
bool slot_address_inside(const vir::Function *f, uint32_t v)
{
    const vir::Insn &x = f->insns[v];

    if (x.op != vir::Op::Slotaddr || x.a >= f->slot_count)
        return false;
    auto offset = static_cast<int64_t>(static_cast<uint64_t>(x.b) |
                                       static_cast<uint64_t>(x.c) << 32);
    return offset >= 0 && static_cast<uint64_t>(offset) <= f->slot[x.a].size;
}

/* ... a symaddr inside the variable or the string literal it names, or one past its end */
bool symbol_address_inside(const State *state, uint32_t v)
{
    const vir::Insn &x = state->f->insns[v];
    uint64_t size = 0;

    if (x.op != vir::Op::Symaddr || !state->host || !state->host->object_size ||
        !state->host->object_size(state->host->host, x.a, true, &size))
        return false;
    const auto offset = static_cast<int64_t>(uint64_t{x.c} << 32 | x.b);
    return offset >= 0 && static_cast<uint64_t>(offset) <= size;
}

/* the address of an object, or what a new-expression allocates */
bool is_never_null(const State *state, uint32_t v)
{
    const vir::Function *f = state->f;
    if (f->insns[v].op == vir::Op::I2p || f->insns[v].op == vir::Op::P2i)
        v = state->resolve(f->insns[v].a);
    const vir::Insn &in = f->insns[v];

    if (vir::op_is_call(in.op) && in.type != vir::Type::Void &&
        (in.flags & vir::VirInsnFlagCallAllocation))
        return true;
    if (in.op == vir::Op::Param && (in.flags & vir::VirInsnFlagNonnull))
        return true;
    return slot_address_inside(f, v) || symbol_address_inside(state, v);
}

/* how many of v's low bits are known to be 0: the alignment of an address, a scaled number */
static uint32_t value_low_zero_bits(const State *state, uint32_t v,
                                    uint32_t depth)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (value_integer_constant(state, v, &k))
        return static_cast<uint32_t>(
            std::countr_zero(static_cast<uint64_t>(k)));
    if (!depth)
        return 0;
    switch (in.op) {
    case vir::Op::Param:
        return vir::insn_align_log2(in.flags);
    case vir::Op::Load:
        return vir::load_facts(in.c).zeros;
    case vir::Op::I2p:
    case vir::Op::P2i:
        return value_low_zero_bits(state, state->resolve(in.a), depth - 1);
    case vir::Op::Slotaddr: {
        const auto offset =
            static_cast<uint64_t>(in.b) | static_cast<uint64_t>(in.c) << 32;
        if (in.a >= f->slot_count)
            return 0;
        return static_cast<uint32_t>(
            std::countr_zero(offset | f->slot[in.a].align));
    }
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Ptradd:
        return std::min(
            value_low_zero_bits(state, state->resolve(in.a), depth - 1),
            value_low_zero_bits(state, state->resolve(in.b), depth - 1));
    case vir::Op::And:
        return std::max(
            value_low_zero_bits(state, state->resolve(in.a), depth - 1),
            value_low_zero_bits(state, state->resolve(in.b), depth - 1));
    case vir::Op::Shl:
        if (value_integer_constant(state, in.b, &k) && k > 0 && k < 32)
            return static_cast<uint32_t>(k);
        return 0;
    default:
        return 0;
    }
}

/* what has v's low `kept` bits, when no more of it is read: x of `x + y`, `x - y`, `x | y` and
   `x ^ y` when those of y are zero.  V8's `(cage base | compressed)` as an int is the compressed one */
static uint32_t value_without_high(const State *state, uint32_t v,
                                   uint32_t kept)
{
    const vir::Insn &in = state->f->insns[v];

    if (in.op != vir::Op::Add && in.op != vir::Op::Sub &&
        in.op != vir::Op::Or && in.op != vir::Op::Xor)
        return v;
    const uint32_t a = state->resolve(in.a);
    const uint32_t b = state->resolve(in.b);
    if (value_low_zero_bits(state, b, 4) >= kept)
        return a;
    if (in.op != vir::Op::Sub && value_low_zero_bits(state, a, 4) >= kept)
        return b;
    return v;
}

/* the values x of type ty (signed or unsigned, by the domain) for which
   `icmp cc x, k` holds, as [lo, hi]; false for ne, which is not one range */
struct ValueRange {
    common::Int128 lo = 0, hi = 0;
    bool is_signed = false;
};

common::Int128 domain_value(vir::Type ty, bool is_signed, int64_t k)
{
    if (is_signed)
        return static_cast<common::Int128>(k);
    if (ty != vir::Type::I32)
        return static_cast<common::Int128>(static_cast<uint64_t>(k));
    return static_cast<common::Int128>(static_cast<uint32_t>(k));
}

bool range_of(uint32_t cc, vir::Type ty, int64_t k, ValueRange *out)
{
    if (cc == 1 || cc > 9)
        return false;
    bool is_signed = cc >= 2 && cc <= 5;
    unsigned bits = 8 * vir::type_size(ty);
    common::Int128 min = 0, max = (static_cast<common::Int128>(1) << bits) - 1;
    if (is_signed) {
        min = -(static_cast<common::Int128>(1) << (bits - 1));
        max = (static_cast<common::Int128>(1) << (bits - 1)) - 1;
    }
    common::Int128 v = domain_value(ty, is_signed, k);
    ValueRange x = {.lo = min, .hi = max, .is_signed = is_signed};
    switch (cc) {
    case 0: /* eq */
        x.lo = x.hi = v;
        break;
    case 2: /* slt */
    case 6: /* ult */
        x.hi = v - 1;
        break;
    case 3: /* sle */
    case 7: /* ule */
        x.hi = v;
        break;
    case 4: /* sgt */
    case 8: /* ugt */
        x.lo = v + 1;
        break;
    default: /* sge, uge */
        x.lo = v;
        break;
    }
    *out = x;
    return true;
}

/* the same values as numbers of the other signedness, where they are one range there too: all with
   the sign bit or all without; false where they are not */
bool range_resign(vir::Type ty, ValueRange *range)
{
    const common::Int128 all = static_cast<common::Int128>(1)
                               << (8 * vir::type_size(ty));
    const common::Int128 sign = all / 2;
    common::Int128 moved = 0;

    if (range->is_signed && range->hi < 0)
        moved = all;
    else if (!range->is_signed && range->lo >= sign)
        moved = -all;
    else if (range->lo < 0 || range->hi >= sign)
        return false;
    *range = {.lo = range->lo + moved,
              .hi = range->hi + moved,
              .is_signed = !range->is_signed};
    return true;
}

/* the conditions eq ne slt sle sgt sge ult ule ugt uge: when false, and of the operands exchanged */
constexpr std::array<uint8_t, 10> opposite_condition = {1, 0, 5, 4, 3,
                                                        2, 9, 8, 7, 6};
constexpr std::array<uint8_t, 10> exchanged_condition = {0, 1, 4, 5, 2,
                                                         3, 8, 9, 6, 7};
/* which of less, equal and greater (1, 2, 4) each holds for */
constexpr std::array<uint8_t, 10> orders = {2, 5, 1, 3, 4, 6, 1, 3, 4, 6};

/* what the branches into a block say: each dominator entered from a single predecessor's brif, the
   nearest first (a bounded walk: those hold the facts that matter) */
struct DominatingBranches {
    const State *state = nullptr;
    uint32_t block = 0; /* the one whose entry is asked next */
    int left = 16;
    uint32_t condition = 0; /* the value branched on */
    bool holds = false;     /* it was not zero */

    bool next()
    {
        const vir::Function *f = state->f;

        while (left-- > 0 && block) {
            const vir::Block &k = f->blocks[block];
            const uint32_t entered = block;

            block = k.immediate_dominator;
            if (block == vir::BLOCK_NONE)
                return false;
            if (k.predecessor_count != 1)
                continue;
            const uint32_t t =
                vir::block_terminator(f, f->extra[k.predecessor_first]);
            if (!t || f->insns[t].op != vir::Op::Brif ||
                f->insns[t].b == f->insns[t].c)
                continue;
            condition = state->resolve(f->insns[t].a);
            holds = f->insns[t].c != entered;
            return true;
        }
        return false;
    }
};

/* `icmp cc x, k` in block b decided (0 or 1) by those branches on `icmp x, K` or on x itself
   (gcc's 20041114-1: var - 1 after `var <= 0` was false); -1 unknown */
int dominating_comparison(const State *state, uint32_t b, uint32_t x,
                          uint32_t cc, int64_t k)
{
    const vir::Function *f = state->f;
    vir::Type ty = f->insns[x].type;
    if (ty == vir::Type::Ptr)
        ty = vir::Type::I64;
    if (state->constants_only ||
        (ty != vir::Type::I32 && ty != vir::Type::I64) || cc > 9 || b == NONE)
        return -1;
    DominatingBranches branch = {.state = state, .block = b};
    while (branch.next()) {
        const vir::Insn &c = f->insns[branch.condition];
        int64_t fk = 0;
        uint32_t fcc = 1; /* (a branch on x: x ne 0) */
        if (branch.condition != x) {
            if (c.op != vir::Op::Icmp || state->resolve(c.a) != x ||
                !value_integer_constant(state, state->resolve(c.b), &fk))
                continue;
            fcc = c.flags & 15;
        }
        if (fcc > 9)
            continue;
        if (!branch.holds)
            fcc = opposite_condition[fcc];
        /* the fact x ne K: eq and ne of the same K are decided, and of 0 what is unsigned */
        if (fcc == 1) {
            if (cc <= 1 && fk == k)
                return cc == 1;
            if (cc < 6 || fk)
                continue;
            fcc = 8; /* (unsigned, not 0 is above 0) */
        }
        ValueRange known;
        if (!range_of(fcc, ty, fk, &known))
            continue;
        if (cc <= 1) {
            common::Int128 v = domain_value(ty, known.is_signed, k);
            bool inside = v >= known.lo && v <= known.hi;
            if (!inside)
                return cc == 1;
            if (known.lo == known.hi)
                return cc == 0;
            continue;
        }
        ValueRange asked;
        if (!range_of(cc, ty, k, &asked) ||
            (asked.is_signed != known.is_signed && !range_resign(ty, &known)))
            continue;
        if (known.lo >= asked.lo && known.hi <= asked.hi)
            return 1;
        if (known.hi < asked.lo || known.lo > asked.hi)
            return 0;
    }
    return -1;
}

/* `icmp cc x, y` of two values, decided by a branch on a compare of the same two (an index checked
   by the caller, then by the container); -1 unknown */
int dominating_same_comparison(const State *state, uint32_t q, uint32_t x,
                               uint32_t y, uint32_t cc)
{
    const vir::Function *f = state->f;

    if (state->constants_only || cc > 9 || q >= state->value_count ||
        state->block_of[q] == NONE)
        return -1;
    DominatingBranches branch = {.state = state, .block = state->block_of[q]};
    while (branch.next()) {
        const vir::Insn &c = f->insns[branch.condition];
        uint32_t fact = c.flags & 15;

        if (c.op != vir::Op::Icmp || fact > 9)
            continue;
        const uint32_t a = state->resolve(c.a), b = state->resolve(c.b);
        if (a == y && b == x)
            fact = exchanged_condition[fact];
        else if (a != x || b != y)
            continue;
        if (!branch.holds)
            fact = opposite_condition[fact];
        /* (below as signed says nothing of below as unsigned) */
        if (fact > 1 && cc > 1 && (fact >= 6) != (cc >= 6))
            continue;
        if (!(orders[fact] & ~orders[cc]))
            return 1;
        if (!(orders[fact] & orders[cc]))
            return 0;
    }
    return -1;
}

/* q, `xor c, 1` or `icmp eq c, 0` of a compare c, is the compare of the opposite condition, which
   a branch on it reads directly (the compare only q reads).  Of the float conditions equal and
   unequal are each other's; the opposite of `<`, true when unordered, is none of them. */
bool compare_negate(State *state, uint32_t q, const vir::Insn &in)
{
    static constexpr std::array<uint8_t, 10> OPPOSITE = {1, 0, 5, 4, 3,
                                                         2, 9, 8, 7, 6};
    vir::Function *f = state->f;
    const uint32_t from = state->resolve(in.a);

    if (state->is_constant(from) || state->use_counts[from] != 1)
        return false;
    const vir::Insn cmp = f->insns[from];
    const uint32_t condition = cmp.flags & 15;

    if (cmp.op != vir::Op::Icmp && (cmp.op != vir::Op::Fcmp || condition > 1))
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, cmp.a), use_count_increment(state, cmp.b);
    f->insns[q] = vir::Insn{.op = cmp.op,
                            .type = vir::Type::I32,
                            .flags = static_cast<uint16_t>((cmp.flags & ~15u) |
                                                           OPPOSITE[condition]),
                            .a = cmp.a,
                            .b = cmp.b,
                            .c = 0};
    return true;
}

/* v is the exact quotient of *dividend, by *divisor > 0 or, as the shift it is for a power of
   two, by 2^*shift (*divisor then): what the difference of two pointers is */
static bool exact_quotient(const State *state, uint32_t v, uint32_t *dividend,
                           int64_t *divisor)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[state->resolve(v)];
    int64_t k = 0;

    if ((in.op != vir::Op::Sdiv && in.op != vir::Op::Ashr) ||
        !(in.flags & vir::VirInsnFlagExact) || vir::type_is_vector(in.type) ||
        !value_integer_constant(state, state->resolve(in.b), &k) || k <= 0)
        return false;
    if (in.op == vir::Op::Ashr) {
        if (k >= 8 * vir::type_size(in.type) - 1)
            return false;
        k = int64_t{1} << k;
    }
    *dividend = state->resolve(in.a);
    *divisor = k;
    return true;
}

/* q, a product (or shift) by k: of an exact quotient by k, the dividend; of one's negation, the
   dividend's (a vector's `end - size` when it moves its elements) */
static bool product_of_quotient(State *state, uint32_t q, int64_t k,
                                uint32_t *r)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const uint32_t x = state->resolve(in.a);
    uint32_t dividend = 0;
    int64_t divisor = 0;

    if (exact_quotient(state, x, &dividend, &divisor) && divisor == k) {
        *r = dividend;
        return false;
    }
    if (f->insns[x].op != vir::Op::Neg ||
        !exact_quotient(state, f->insns[x].a, &dividend, &divisor) ||
        divisor != k)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, dividend);
    f->insns[q] = vir::Insn{.op = vir::Op::Neg,
                            .type = in.type,
                            .flags = 0,
                            .a = dividend,
                            .b = 0,
                            .c = 0};
    return true;
}

/* exact quotients by one divisor compare as their dividends, signed or not (the quotients of
   negative dividends are negative too), and one compares with 0 as its dividend, signed or for
   equality */
static bool quotients_compare(State *state, uint32_t q, const vir::Insn &in,
                              uint32_t cc)
{
    vir::Function *f = state->f;
    uint32_t left = 0, right = 0;
    int64_t by = 0, by_right = 0, k = 0;

    if (cc > 9 || !exact_quotient(state, in.a, &left, &by))
        return false;
    if (value_integer_constant(state, in.b, &k)) {
        if (k || cc >= 6)
            return false;
        use_count_decrement(state, in.a);
        use_count_increment(state, left);
        f->insns[q].a = left;
        return true;
    }
    if (!exact_quotient(state, in.b, &right, &by_right) || by != by_right)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, left), use_count_increment(state, right);
    f->insns[q].a = left;
    f->insns[q].b = right;
    return true;
}

/* q, `e * m cc k` where e is a value of at most 32 bits widened to 64 and 0 < m <= 2^31 (or the
   shift): the product is exact, so e is compared with k / m, rounded to the side cc asks for
   (`n * 4 >= 1024`, a byte count from an int).  Unsigned conditions too where k has no sign: a
   negative e and its product are both above every such constant. */
static bool widened_product_compare(State *state, uint32_t q,
                                    const vir::Insn &in, uint32_t cc, int64_t k,
                                    uint32_t *r)
{
    vir::Function *f = state->f;
    const uint32_t x = state->resolve(in.a);
    const vir::Insn product = f->insns[x];
    int64_t m = 0;

    if (cc > 9 || (cc >= 6 && k < 0) || product.type != vir::Type::I64 ||
        (product.op != vir::Op::Shl && product.op != vir::Op::Mul) ||
        state->use_counts[x] != 1 ||
        !value_integer_constant(state, state->resolve(product.b), &m))
        return false;
    if (product.op == vir::Op::Shl) {
        if (m < 1 || m > 31)
            return false;
        m = int64_t{1} << m;
    }
    const uint32_t e = state->resolve(product.a);
    if (m < 2 || m > INT64_C(0x80000000) || f->insns[e].op != vir::Op::Ext ||
        vir::insn_width_log2(f->insns[e].flags) > 2)
        return false;
    int64_t below = k / m; /* rounded down */
    const bool whole = k % m == 0;
    if (!whole && k < 0)
        below--;
    if (cc <= 1 && !whole) {
        *r = constant_integer(state, vir::Type::I32, cc == 1);
        return false;
    }
    /* `< k` and `>= k` split the products at k rounded up, `<= k` and `> k` at k rounded down */
    const bool splits_above = cc == 2 || cc == 5 || cc == 6 || cc == 9;
    if (splits_above && !whole)
        below++;
    const uint32_t bound = constant_integer(state, vir::Type::I64, below);
    if (!bound)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, e), use_count_increment(state, bound);
    f->insns[q].a = e;
    f->insns[q].b = bound;
    return true;
}

/* q, a 32-bit value sign-extended and compared with a constant of 32 bits: the value itself is
   compared (unsigned where the constant has no sign: a negative value is above it either way) */
static bool sign_extended_compare(State *state, uint32_t q, const vir::Insn &in,
                                  uint32_t cc, int64_t k)
{
    vir::Function *f = state->f;
    const vir::Insn extension = f->insns[state->resolve(in.a)];

    if (cc > 9 || extension.op != vir::Op::Ext ||
        !(extension.flags & vir::VirInsnFlagMs) ||
        vir::insn_width_log2(extension.flags) != 2 ||
        extension.type != vir::Type::I64 || k < INT32_MIN || k > INT32_MAX ||
        (cc >= 6 && k < 0))
        return false;
    const uint32_t value = state->resolve(extension.a);
    if (f->insns[value].type != vir::Type::I32)
        return false;
    const uint32_t narrow = constant_integer(state, vir::Type::I32, k);
    if (!narrow)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, value), use_count_increment(state, narrow);
    f->insns[q].a = value;
    f->insns[q].b = narrow;
    return true;
}

/* v's compare of integers, when it is one */
static const vir::Insn *integer_compare(const State *state, uint32_t v)
{
    const vir::Insn *in = &state->f->insns[state->resolve(v)];

    if (in->op != vir::Op::Icmp || (in->flags & 15) > 9)
        return nullptr;
    return in;
}

/* one and other, compares of the same two values, never hold together */
static bool compares_exclude(const State *state, const vir::Insn *one,
                             const vir::Insn *other)
{
    if (!one || !other)
        return false;
    const uint32_t a = state->resolve(one->a), b = state->resolve(one->b);
    const uint32_t x = state->resolve(other->a), y = state->resolve(other->b);
    const uint32_t first = one->flags & 15;
    uint32_t second = other->flags & 15;

    if (a == y && b == x)
        second = exchanged_condition[second];
    else if (a != x || b != y)
        return false;
    /* (below as signed says nothing of below as unsigned) */
    if (first > 1 && second > 1 && (first >= 6) != (second >= 6))
        return false;
    return !(orders[first] & orders[second]);
}

/* The order of two numbers, x < y ? -1 : x > y and x > y ? 1 : x < y ? -1 : 0, is
   (x > y) - (x < y): one compare, two setcc.  x86-64 only: arm64's csinv takes the choice itself. */
static bool order_simplify(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const uint32_t other = state->resolve(in.c);
    int64_t yes = 0, below = 0, equal = 0;

    if (!state->traits->orders_by_difference || in.type != vir::Type::I32 ||
        !value_integer_constant(state, in.b, &yes))
        return false;
    uint32_t greater = other, less = in.a;
    if (static_cast<int32_t>(yes) == 1) {
        const vir::Insn &inner = f->insns[other];
        if (inner.op != vir::Op::Select || state->use_counts[other] != 1 ||
            !value_integer_constant(state, inner.b, &below) ||
            !value_integer_constant(state, inner.c, &equal) ||
            static_cast<int32_t>(below) != -1 || equal)
            return false;
        greater = in.a;
        less = state->resolve(inner.a);
    } else if (static_cast<int32_t>(yes) != -1) {
        return false;
    }
    if (!compares_exclude(state, integer_compare(state, greater),
                          integer_compare(state, less)))
        return false;
    use_count_increment(state, greater), use_count_increment(state, less);
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_decrement(state, in.c);
    f->insns[q] = vir::Insn{.op = vir::Op::Sub,
                            .type = vir::Type::I32,
                            .flags = vir::VirInsnFlagNsw,
                            .a = greater,
                            .b = less,
                            .c = 0};
    return true;
}

/* x + 1 > y is x >= y, x + 1 <= y is x < y, and the like with x - 1 and with the step on y, when the
   step cannot overflow and nothing else reads it */
bool compare_without_step(State *state, uint32_t q)
{
    /* by condition: what it is without a step up of a, and without one down */
    static constexpr std::array<uint8_t, 6> without_up = {0, 0, 0, 2, 5, 0};
    static constexpr std::array<uint8_t, 6> without_down = {0, 0, 3, 0, 0, 4};
    vir::Function *f = state->f;
    vir::Insn &in = f->insns[q];
    const std::array<uint32_t, 2> sides = {in.a, in.b};
    int64_t k = 0;

    for (uint32_t side = 0; side < 2 && (in.flags & 15) < 6; side++) {
        const uint32_t v = state->resolve(sides[side]);
        const vir::Insn &step = f->insns[v];
        uint32_t cc = in.flags & 15;

        if (step.op != vir::Op::Add || !(step.flags & vir::VirInsnFlagNsw) ||
            state->use_counts[v] != 1 ||
            !value_integer_constant(state, step.b, &k) || (k != 1 && k != -1))
            continue;
        if (side)
            cc = exchanged_condition[cc];
        if (k == 1)
            cc = without_up[cc];
        else
            cc = without_down[cc];
        if (!cc)
            continue;
        const uint32_t x = state->resolve(step.a);
        use_count_decrement(state, v);
        use_count_increment(state, x);
        if (side) {
            cc = exchanged_condition[cc];
            in.b = x;
        } else {
            in.a = x;
        }
        in.flags = static_cast<uint16_t>((in.flags & ~15U) | cc);
        return true;
    }
    return false;
}

/* the address of a pointer compared, with a constant or another such, is the pointer compared: its
   address as an integer is a second value that lives beside it (`mov`, then `test`) */
bool addresses_compare(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    const vir::Insn left = f->insns[in.a], right = f->insns[in.b];
    const uint32_t code = in.flags & 15u;
    int64_t k = 0;
    uint32_t to = 0;

    /* (pointers have no signed order) */
    if (left.op != vir::Op::P2i || in.flags & ~15u || (code > 1 && code < 6))
        return false;
    if (right.op == vir::Op::P2i)
        to = right.a;
    else if (value_integer_constant(state, in.b, &k))
        to = constant_integer(state, vir::Type::Ptr, k);
    if (!to)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, left.a), use_count_increment(state, to);
    f->insns[q].a = left.a;
    f->insns[q].b = to;
    return true;
}

/* q, a value with two outcomes compared with the constant k, is a constant or the choice itself
   compared with 0: a choice between two constants (`c ? 3 : 2`, then `<= 2`: Misc/whetstone's
   conditional jumps), or a value of 0 or 1 (`b < 1`) */
static bool outcomes_compare(State *state, uint32_t q, const vir::Insn &in,
                             uint32_t cc, int64_t k, uint32_t *r)
{
    vir::Function *f = state->f;
    const uint32_t value = state->resolve(in.a);
    const vir::Insn choice = f->insns[value];
    const vir::Type type = choice.type;
    uint32_t condition = value;
    int64_t yes = 1, no = 0;

    if (in.flags & ~15u || cc > 9 ||
        (type != vir::Type::I32 && type != vir::Type::I64))
        return false;
    if (choice.op == vir::Op::Select &&
        value_integer_constant(state, choice.b, &yes) &&
        value_integer_constant(state, choice.c, &no)) {
        condition = state->resolve(choice.a);
        if (f->insns[condition].type != vir::Type::I32)
            return false;
    } else if (type != vir::Type::I32 || cc <= 1 ||
               !value_is_boolean(state, value, 4)) {
        return false; /* (eq and ne of a boolean: its own comparison already) */
    }
    const bool holds_yes = compare_constants(cc, type, yes, k),
               holds_no = compare_constants(cc, type, no, k);
    if (holds_yes == holds_no) {
        *r = constant_integer(state, vir::Type::I32, holds_yes);
        return false;
    }
    const uint32_t zero = constant_integer(state, vir::Type::I32, 0);
    if (!zero)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, condition), use_count_increment(state, zero);
    f->insns[q] = vir::Insn{.op = vir::Op::Icmp,
                            .type = vir::Type::I32,
                            .flags = static_cast<uint16_t>(holds_yes),
                            .a = condition,
                            .b = zero};
    return true;
}

/* a value of few bits (a narrow unsigned load, a mask) compared with the constant k, when every number
   of that many bits answers the same: an unsigned short is never below 0, a byte never 300 */
static bool narrow_value_compare(State *state, const vir::Insn &in, uint32_t cc,
                                 int64_t k, uint32_t *r)
{
    const vir::Function *f = state->f;
    const uint32_t value = state->resolve(in.a);
    const vir::Type type = f->insns[value].type;

    if (cc > 9 || in.flags & ~15u ||
        (type != vir::Type::I32 && type != vir::Type::I64))
        return false;
    const auto bits = static_cast<unsigned>(
        std::bit_width(vir::value_possible_bits(f, value, 4)));
    /* (from 0 to `most` signed and unsigned order are one, so an ordered compare that both ends answer
       alike has that answer) */
    if (bits >= 8 * vir::type_size(type))
        return false;
    const auto most = static_cast<int64_t>((UINT64_C(1) << bits) - 1);
    const bool least_holds = compare_constants(cc, type, 0, k),
               most_holds = compare_constants(cc, type, most, k);
    if (least_holds != most_holds)
        return false;
    if (cc <= 1 &&
        !compare_constants(static_cast<uint32_t>(vir::IntCondition::Ugt), type,
                           k, most))
        return false;
    *r = constant_integer(state, vir::Type::I32, least_holds);
    return true;
}

/* k of `x - k` or `x + -k`, a number above 0; 0: v is not such */
static int64_t taken_from(const State *state, uint32_t v, uint32_t x)
{
    const vir::Insn &step = state->f->insns[v];
    int64_t k = 0;

    if ((step.op != vir::Op::Add && step.op != vir::Op::Sub) ||
        state->resolve(step.a) != x ||
        !value_integer_constant(state, state->resolve(step.b), &k) ||
        k <= INT32_MIN || k > INT32_MAX)
        return 0;
    if (step.op == vir::Op::Add)
        k = -k;
    return std::max<int64_t>(k, 0);
}

/* `x - k` compared with x, where a branch that leads here says that k <= x: it is the smaller.  A string_view asks so
   of what substr left; -1 unknown */
static int difference_compare(const State *state, uint32_t q, uint32_t cc)
{
    const vir::Insn &in = state->f->insns[q];
    const uint32_t a = state->resolve(in.a), b = state->resolve(in.b);

    if (q >= state->value_count || cc > 9 || (cc >= 2 && cc < 6))
        return -1;
    uint32_t whole = b;
    int64_t k = taken_from(state, a, b);
    if (!k) {
        whole = a;
        k = taken_from(state, b, a);
        cc = exchanged_condition[cc];
    }
    if (!k || dominating_comparison(
                  state, state->block_of[q], whole,
                  static_cast<uint32_t>(vir::IntCondition::Uge), k) != 1)
        return -1;
    return compare_constants(cc, vir::Type::I64, 0, 1);
}

/* `icmp cc p, k` of a block's parameter that every way in passes a constant for, when all of them give one answer; -1
   unknown */
static int parameter_compare(const State *state, uint32_t x, uint32_t cc,
                             int64_t k)
{
    const vir::Function *f = state->f;
    const vir::Insn &p = f->insns[x];
    int found = -1;

    if (p.op != vir::Op::Bparam || state->constants_only ||
        x >= state->value_count || cc > 9 || state->block_of[x] == NONE)
        return -1;
    const vir::Block &block = f->blocks[state->block_of[x]];
    for (uint32_t j = 0; j < block.predecessor_count; j++) {
        const uint32_t t =
            vir::block_terminator(f, f->extra[block.predecessor_first + j]);
        int64_t passed = 0;

        if (!t || f->insns[t].op != vir::Op::Br ||
            !value_integer_constant(
                state,
                state->resolve(f->extra[f->insns[t].c + (x - block.first)]),
                &passed))
            return -1;
        const int one = compare_constants(cc, p.type, passed, k);
        if (found >= 0 && one != found)
            return -1;
        found = one;
    }
    return found;
}

/* q, ((x >> down) & mask) == k or != k where nothing else reads the field: the field compared where it lies, without the
   shift, (x & mask << down) == k << down.  The numbers are immediates of either target */
static bool field_compared_in_place(State *state, uint32_t q,
                                    const vir::Insn &in, uint32_t cc, int64_t k)
{
    vir::Function *f = state->f;
    int64_t mask = 0, down = 0;

    if (cc > 1 || state->is_constant(in.a) || state->use_counts[in.a] != 1)
        return false;
    const vir::Insn field = f->insns[in.a];
    if (field.op != vir::Op::And ||
        !value_integer_constant(state, state->resolve(field.b), &mask))
        return false;
    const uint32_t shifted = state->resolve(field.a);
    if (state->is_constant(shifted) || state->use_counts[shifted] != 1)
        return false;
    const vir::Insn shift = f->insns[shifted];
    if (shift.op != vir::Op::Lshr || shift.type != field.type ||
        !value_integer_constant(state, state->resolve(shift.b), &down) ||
        down <= 0 || down > 11 || mask <= 0 || mask & (mask + 1) ||
        mask << down > 4095 || k < 0 || k > mask)
        return false;
    const uint32_t mask_there =
        constant_integer(state, field.type, mask << down);
    const uint32_t k_there = constant_integer(state, field.type, k << down);
    if (!mask_there || !k_there)
        return false;
    use_count_decrement(state, field.a), use_count_decrement(state, field.b);
    use_count_increment(state, shift.a), use_count_increment(state, mask_there);
    use_count_decrement(state, in.b), use_count_increment(state, k_there);
    debug_values_forget(state, in.a);
    f->insns[in.a].a = shift.a;
    f->insns[in.a].b = mask_there;
    f->insns[q].b = k_there;
    return true;
}

bool icmp_simplify(State *state, uint32_t q, uint32_t *r)
{
    const vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    int64_t k = 0, k2 = 0;
    uint32_t cc = in.flags & 15;

    if (value_integer_constant(state, in.a, &k) &&
        value_integer_constant(state, in.b, &k2)) {
        *r =
            constant_integer(state, vir::Type::I32,
                             compare_constants(cc, f->insns[in.a].type, k, k2));
        return false;
    }
    /* the constant goes to the right, where the rules below look for it and an instruction has it */
    if (in.type == vir::Type::I32 && cc <= 9 &&
        value_integer_constant(state, in.a, &k)) {
        f->insns[q].a = in.b;
        f->insns[q].b = in.a;
        f->insns[q].flags =
            static_cast<uint16_t>((in.flags & ~15u) | exchanged_condition[cc]);
        return true;
    }
    if (addresses_compare(state, q))
        return true;
    if (in.type == vir::Type::I32 && quotients_compare(state, q, in, cc))
        return true;
    /* a value compared with itself: equal (an integer has no NaN) */
    if (in.type == vir::Type::I32 &&
        state->resolve(in.a) == state->resolve(in.b)) {
        *r = constant_integer(state, vir::Type::I32,
                              compare_constants(cc, vir::Type::I64, 0, 0));
        return false;
    }
    /* an object's address is never null (an address inside it, up to one past its end:
       another addend may wrap to 0), nor is what a new-expression allocates */
    if ((cc == 0 /* eq */ || cc == 1 /* ne */) &&
        ((is_never_null(state, in.a) &&
          value_integer_constant(state, in.b, &k) && !k) ||
         (is_never_null(state, in.b) &&
          value_integer_constant(state, in.a, &k) && !k))) {
        *r = constant_integer(state, vir::Type::I32, cc == 1);
        return false;
    }
    /* a value that is 0 or 1 is its own comparison with zero (an unordered float comparison's
       result too, as it is) */
    if (cc <= 1 && value_integer_constant(state, in.b, &k) &&
        (k == 0 || k == 1) && f->insns[in.a].type == vir::Type::I32 &&
        value_is_boolean(state, in.a, 4)) {
        if ((cc == 1 /* ne */) == !k) {
            *r = in.a;
            return false;
        }
        if (compare_negate(state, q, in))
            return true;
    }
    if (in.type != vir::Type::I32)
        return false;
    if (!value_integer_constant(state, in.b, &k)) {
        if (compare_without_step(state, q))
            return true;
        int same = dominating_same_comparison(state, q, state->resolve(in.a),
                                              state->resolve(in.b), cc);
        if (same < 0)
            same = difference_compare(state, q, cc);
        if (same >= 0)
            *r = constant_integer(state, vir::Type::I32, same);
        return false;
    }
    const uint32_t undecided = *r;
    if (outcomes_compare(state, q, in, cc, k, r))
        return true;
    if (*r != undecided)
        return false;
    if (widened_product_compare(state, q, in, cc, k, r))
        return true;
    if (*r != undecided)
        return false;
    if (sign_extended_compare(state, q, in, cc, k))
        return true;
    if (narrow_value_compare(state, in, cc, k, r))
        return false;
    uint32_t x = state->resolve(in.a);
    const int passed = parameter_compare(state, x, cc, k);
    if (passed >= 0) {
        *r = constant_integer(state, vir::Type::I32, passed);
        return false;
    }
    const vir::Insn &xi = f->insns[x];
    vir::Type ty = xi.type;
    /* a 32-bit value zero-extended, compared with a constant it can equal:
       the value compared unsigned (signed too: both sides are nonnegative) */
    if (xi.op == vir::Op::Ext && !(xi.flags & vir::VirInsnFlagMs) &&
        vir::insn_width_log2(xi.flags) == 2 && ty == vir::Type::I64 &&
        f->insns[state->resolve(xi.a)].type == vir::Type::I32 && cc <= 9 &&
        k >= 0 && k <= INT64_C(0xffffffff)) {
        static constexpr std::array<uint8_t, 10> as_unsigned = {0, 1, 6, 7, 8,
                                                                9, 6, 7, 8, 9};
        uint32_t narrow = constant_integer(state, vir::Type::I32, k);
        if (!narrow)
            return false;
        use_count_decrement(state, in.a), use_count_decrement(state, in.b);
        use_count_increment(state, state->resolve(xi.a)),
            use_count_increment(state, narrow);
        f->insns[q].a = state->resolve(xi.a);
        f->insns[q].b = narrow;
        f->insns[q].flags =
            static_cast<uint16_t>((in.flags & ~15u) | as_unsigned[cc]);
        return true;
    }
    /* no unsigned value is below 0, and only 0 is not above it */
    if (!k && cc >= 6 && cc <= 9) {
        if (cc == 6 || cc == 9) {
            *r = constant_integer(state, vir::Type::I32, cc == 9);
            return false;
        }
        uint32_t now = 0; /* ule: eq */
        if (cc == 8)
            now = 1; /* ugt: ne */
        f->insns[q].flags = static_cast<uint16_t>((in.flags & ~15u) | now);
        return true;
    }
    /* x ult the largest value is x ne it, x uge it is x eq it */
    bool largest = k == -1 || (ty == vir::Type::I32 &&
                               static_cast<uint32_t>(k) == 0xffffffffu);
    if (largest && (cc == 6 || cc == 9)) {
        uint32_t now = 0; /* eq */
        if (cc == 6)
            now = 1; /* ne */
        f->insns[q].flags = static_cast<uint16_t>((in.flags & ~15u) | now);
        return true;
    }
    /* x + c eq k is x eq k - c (modulo the width, so nsw or not) */
    int64_t c = 0;
    if (cc <= 1 && (xi.op == vir::Op::Add || xi.op == vir::Op::Sub) &&
        xi.type == ty && (ty == vir::Type::I32 || ty == vir::Type::I64) &&
        value_integer_constant(state, state->resolve(xi.b), &c)) {
        auto u = static_cast<uint64_t>(k);
        if (xi.op == vir::Op::Add)
            u -= static_cast<uint64_t>(c);
        else
            u += static_cast<uint64_t>(c);
        uint32_t moved = constant_integer(state, ty, static_cast<int64_t>(u));
        if (!moved)
            return false;
        uint32_t base = state->resolve(xi.a);
        use_count_decrement(state, in.a), use_count_decrement(state, in.b);
        use_count_increment(state, base), use_count_increment(state, moved);
        f->insns[q].a = base;
        f->insns[q].b = moved;
        return true;
    }
    int decided = -1;
    if (q < state->value_count)
        decided = dominating_comparison(state, state->block_of[q], x, cc, k);
    if (decided < 0)
        return field_compared_in_place(state, q, in, cc, k);
    *r = constant_integer(state, vir::Type::I32, decided);
    return false;
}

/* a bound below which the integer value v is, and at least zero (depth levels of its making
   looked through): a masked value, a byte or two loaded, the extension or truncation of one, a
   remainder */
bool value_below(const State *state, uint32_t v, uint32_t depth,
                 uint64_t *below)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[state->resolve(v)];
    int64_t k = 0;

    if (value_integer_constant(state, v, &k) && k >= 0) {
        *below = static_cast<uint64_t>(k) + 1;
        return true;
    }
    if (!depth)
        return false;
    switch (in.op) {
    case vir::Op::And:
        if (value_integer_constant(state, in.b, &k) && k >= 0) {
            *below = static_cast<uint64_t>(k) + 1;
            return true;
        }
        return false;
    case vir::Op::Lshr: {
        const uint32_t bits = 8 * vir::type_size(in.type);

        if (vir::type_is_vector(in.type) ||
            !value_integer_constant(state, in.b, &k) || k <= 0 || k >= bits)
            return false;
        *below = uint64_t{1} << (bits - static_cast<uint32_t>(k));
        return true;
    }
    case vir::Op::Load:
        if ((in.flags & vir::VirInsnFlagMs) ||
            vir::insn_width_log2(in.flags) > 1)
            return false;
        *below = uint64_t{1} << (8U << vir::insn_width_log2(in.flags));
        return in.type == vir::Type::I32 || in.type == vir::Type::I64;
    case vir::Op::Ext:
    case vir::Op::Trunc:
        /* (a sign extension of fewer bytes than the source has reads a byte's sign) */
        if (in.op == vir::Op::Ext && (in.flags & vir::VirInsnFlagMs) &&
            (uint32_t{1} << vir::insn_width_log2(in.flags)) <
                vir::type_size(f->insns[in.a].type))
            return false;
        if (!value_below(state, in.a, depth - 1, below))
            return false;
        return *below <= uint64_t{1} << 31;
    case vir::Op::Urem:
        if (value_integer_constant(state, in.b, &k) && k > 0) {
            *below = static_cast<uint64_t>(k);
            return true;
        }
        return false;
    default:
        return false;
    }
}

/* q becomes op of value and the constant k; false: no room for the constant */
static bool with_constant(State *state, uint32_t q, vir::Op op, uint32_t value,
                          uint64_t k)
{
    vir::Insn &in = state->f->insns[q];
    const uint32_t constant =
        constant_integer(state, in.type, static_cast<int64_t>(k));

    if (!constant)
        return false;
    use_count_increment(state, value), use_count_increment(state, constant);
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    state->f->insns[q] =
        vir::Insn{.op = op, .type = in.type, .a = value, .b = constant};
    return true;
}

/* q, (x << up) >> down without a sign, is a bit-field read as the front end writes it: one shift
   when x has no bits that the first loses, a mask when it only cuts them off */
static bool field_read(State *state, uint32_t q, const vir::Insn &in,
                       const vir::Insn &shifted, int64_t down, int64_t width,
                       uint32_t *r)
{
    int64_t up = 0;

    if (in.op != vir::Op::Lshr || shifted.op != vir::Op::Shl ||
        shifted.type != in.type ||
        !value_integer_constant(state, state->resolve(shifted.b), &up) ||
        up <= 0 || down < up || down >= width)
        return false;
    const uint32_t x = state->resolve(shifted.a);
    if (8 * static_cast<int64_t>(value_zero_extended_bytes(state, x)) + up <=
        width) {
        if (down == up) {
            *r = x;
            return false;
        }
        return with_constant(state, q, vir::Op::Lshr, x,
                             static_cast<uint64_t>(down - up));
    }
    /* (a mask that is an immediate of either target) */
    if (down != up || width - down > 31)
        return false;
    return with_constant(state, q, vir::Op::And, x,
                         (uint64_t{1} << (width - down)) - 1);
}

/* q, (x & mask) >> down of a field whose lowest bit is `down`, is (x >> down) & low bits, as
   (x >> down) & 0xff is written elsewhere: one zero extension of a byte (x86-64's %ah), or a bit-field
   extract.  The mask, which only the shift reads, becomes the shift */
static bool masked_field_shift(State *state, uint32_t q, const vir::Insn &in,
                               const vir::Insn &masked, int64_t down)
{
    int64_t mask = 0;

    if (in.op != vir::Op::Lshr || masked.op != vir::Op::And ||
        masked.type != in.type || down <= 0 || state->is_constant(in.a) ||
        state->use_counts[in.a] != 1 ||
        !value_integer_constant(state, masked.b, &mask))
        return false;
    auto bits = static_cast<uint64_t>(mask);
    if (in.type == vir::Type::I32)
        bits = static_cast<uint32_t>(mask);
    bits >>= down;
    /* (a mask that is an immediate of either target) */
    if (!bits || bits & (bits + 1) || bits > INT32_MAX)
        return false;
    const uint32_t low =
        constant_integer(state, in.type, static_cast<int64_t>(bits));
    if (!low)
        return false;
    use_count_decrement(state, masked.b);
    use_count_increment(state, low);
    debug_values_forget(state, in.a);
    vir::Insn &shift = state->f->insns[in.a];
    shift.op = vir::Op::Lshr;
    shift.b = in.b;
    shift.flags = 0;
    vir::Insn &field = state->f->insns[q];
    field.op = vir::Op::And;
    field.b = low;
    field.flags = 0;
    return true;
}

/* q, `and` or `or` with k, of the other one with a constant: the inner one goes when it changes
   only bits that q sets or clears itself (a bit-field's old value) */
static bool field_overwritten(State *state, uint32_t q, const vir::Insn &in,
                              uint64_t k)
{
    int64_t j = 0;

    if (state->is_constant(in.a))
        return false;
    const vir::Insn inner = state->f->insns[in.a];
    if (inner.type != in.type || !value_integer_constant(state, inner.b, &j))
        return false;
    uint64_t changed = 0;
    if (in.op == vir::Op::Or && inner.op == vir::Op::And)
        changed = ~static_cast<uint64_t>(j) & ~k;
    else if (in.op == vir::Op::And && inner.op == vir::Op::Or)
        changed = static_cast<uint64_t>(j) & k;
    else
        return false;
    if (in.type == vir::Type::I32)
        changed &= 0xffffffffu;
    if (changed)
        return false;
    const uint32_t value = state->resolve(inner.a);
    use_count_increment(state, value), use_count_decrement(state, in.a);
    state->f->insns[q].a = value;
    return true;
}

/* the mask k of q's operand, whose bytes above the low `bytes` are zero: a wide constant without
   the bits it need not say, and all of 1, 2 or 4 bytes where only zeros that a shift brought in
   were left out (what reads no more than those then does without it: demanded-bytes) */
static bool mask_simplify(State *state, uint32_t q, const vir::Insn &in,
                          uint64_t k, uint32_t bytes)
{
    const vir::Insn &from = state->f->insns[in.a];
    int64_t up = 0;

    if (from.op == vir::Op::Shl && from.type == in.type &&
        value_integer_constant(state, state->resolve(from.b), &up) && up > 0 &&
        up < 32) {
        const uint64_t full = k | ((uint64_t{1} << up) - 1);
        if (full != k && (full == 0xff || full == 0xffff ||
                          (full == 0xffffffffu && in.type == vir::Type::I64)))
            return with_constant(state, q, vir::Op::And, in.a, full);
    }
    if (in.type != vir::Type::I64 || bytes > 4 ||
        static_cast<int64_t>(k) == static_cast<int32_t>(k))
        return false;
    const uint64_t held = k & ((uint64_t{1} << 8 * bytes) - 1);
    if (held == k || held > 0x7fffffff)
        return false;
    return with_constant(state, q, vir::Op::And, in.a, held);
}

bool shift_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    int64_t k = 0, j = 0, width = 64;

    if (!value_integer_constant(state, in.b, &k))
        return false;
    if (!k) {
        *r = in.a;
        return false;
    }
    /* the sign bit of a value that is never negative is zero (the bias of a signed division by
       two of a product of counters) */
    int64_t sign_shift = 63;

    if (in.type == vir::Type::I32)
        sign_shift = 31;
    if (in.op != vir::Op::Shl && k == sign_shift &&
        vir::is_nonnegative(f, in.a, state->forward)) {
        *r = constant_integer(state, in.type, 0);
        return false;
    }
    /* every bit of a small number is shifted out (c - (c >> 8) of a byte c) */
    uint64_t below = 0;
    if (in.op != vir::Op::Shl && k > 0 && k <= sign_shift &&
        value_below(state, in.a, 4, &below) &&
        below <= uint64_t{1} << static_cast<uint64_t>(k)) {
        *r = constant_integer(state, in.type, 0);
        return false;
    }
    /* two shifts the same way by constants are one */
    vir::Insn inner = f->insns[state->resolve(in.a)];

    if (in.type == vir::Type::I32)
        width = 32;
    /* the sign bit of the sign bits: lshr (ashr x, w-1), w-1 is lshr x, w-1 (the bias of a
       signed division by two) */
    if (in.op == vir::Op::Lshr && inner.op == vir::Op::Ashr &&
        inner.type == in.type && k == width - 1 &&
        value_integer_constant(state, state->resolve(inner.b), &j) &&
        j == width - 1) {
        uint32_t value = state->resolve(inner.a);

        use_count_decrement(state, in.a);
        use_count_increment(state, value);
        f->insns[q].a = value;
        f->insns[q].flags = 0;
        return true;
    }
    if (field_read(state, q, in, inner, k, width, r))
        return true;
    if (*r != q)
        return false;
    if (masked_field_shift(state, q, in, inner, k))
        return true;
    if (inner.op != in.op || inner.type != in.type ||
        !value_integer_constant(state, state->resolve(inner.b), &j) || j < 0 ||
        k < 0 || j >= width || k >= width || j + k >= width)
        return false;
    uint32_t value = state->resolve(inner.a);
    uint32_t count = constant_integer(state, in.type, j + k);

    if (!count)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, value), use_count_increment(state, count);
    f->insns[q].a = value;
    f->insns[q].b = count;
    /* nsw, nuw, exact: what both shifts promised (an exact outer shift over a plain inner one
       says nothing about the bits the inner one dropped) */
    f->insns[q].flags = static_cast<uint16_t>(in.flags & inner.flags);
    return true;
}

bool ptradd_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    int64_t k = 0, k2 = 0;

    if (!value_integer_constant(state, in.b, &k))
        return false;
    if (!k) {
        *r = in.a;
        return false;
    }
    vir::Insn a = f->insns[in.a];
    if (a.op == vir::Op::Slotaddr &&
        state->is_constant(in.a)) { /* $s+k2 + k: $s+(k2+k) */
        k2 = static_cast<int64_t>(
            (static_cast<uint64_t>(a.b) | static_cast<uint64_t>(a.c) << 32) +
            static_cast<uint64_t>(k));
        /* (an addend no lowering places stays a ptradd) */
        if (k2 < INT32_MIN / 2 || k2 > INT32_MAX / 2)
            return false;
        *r = constant_make(
            state, vir::Op::Slotaddr, vir::Type::Ptr, a.a,
            static_cast<uint32_t>(k2),
            static_cast<uint32_t>(static_cast<uint64_t>(k2) >> 32));
        return false;
    }
    if (a.op == vir::Op::Ptradd && !state->is_constant(in.a) &&
        value_integer_constant(state, a.b, &k2)) {
        uint32_t y = a.a, c = constant_integer(
                              state, vir::Type::I64,
                              static_cast<int64_t>(static_cast<uint64_t>(k) +
                                                   static_cast<uint64_t>(k2)));

        if (!c)
            return false;
        use_count_decrement(state, in.a), use_count_increment(state, y);
        f->insns[q].a = y, f->insns[q].b = c;
        return true;
    }
    return false;
}

/* how far two pointers are apart that are one and a constant each, or one and that one + i */
void psub_simplify(State *state, uint32_t q, uint32_t *r)
{
    const vir::Function *f = state->f;
    const vir::Insn &in = f->insns[q];
    const vir::Insn &a = f->insns[in.a];
    uint64_t x = 0, y = 0;

    if (vir::alias::without_constants(f, in.a, &x) ==
        vir::alias::without_constants(f, in.b, &y))
        *r = constant_integer(state, vir::Type::I64,
                              static_cast<int64_t>(x - y));
    else if (a.op == vir::Op::Ptradd && a.a == in.b)
        *r = a.b;
}

/* c1 + c2 overflows type t (i32 or i64), signed or unsigned */
bool constant_sum_overflows(vir::Type t, int64_t c1, int64_t c2, bool is_signed)
{
    if (t == vir::Type::I32) {
        if (is_signed) {
            int32_t r = 0;
            return !common::checked_add(static_cast<int32_t>(c1),
                                        static_cast<int32_t>(c2), &r);
        }
        uint32_t r = 0;
        return !common::checked_add(static_cast<uint32_t>(c1),
                                    static_cast<uint32_t>(c2), &r);
    }
    if (is_signed) {
        int64_t r = 0;
        return !common::checked_add(c1, c2, &r);
    }
    uint64_t r = 0;
    return !common::checked_add(static_cast<uint64_t>(c1),
                                static_cast<uint64_t>(c2), &r);
}

/* `in` adds a constant to its first operand or takes one from it: the constant added, and the
   no-overflow promises that hold for the addition */
static bool constant_added(const State *state, const vir::Insn &in, int64_t *k,
                           uint16_t *promises)
{
    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub) ||
        !value_integer_constant(state, in.b, k))
        return false;
    *promises = in.flags;
    if (in.op == vir::Op::Add)
        return true;
    /* (x - k does not overflow when x + -k does not, but for the k that has no negation) */
    int64_t least = INT64_MIN;
    if (in.type == vir::Type::I32)
        least = INT32_MIN;
    *promises &= static_cast<uint16_t>(~vir::VirInsnFlagNuw);
    if (*k == least)
        *promises &= static_cast<uint16_t>(~vir::VirInsnFlagNsw);
    *k = static_cast<int64_t>(0 - static_cast<uint64_t>(*k));
    return true;
}

/* q = (x + c1) + c2: x + (c1 + c2), an addition less, or where the inner sum has another reader in
   this block, one that does not wait for it.  `a[i++] = x; a[i++] = x; ...` is a chain of such
   sums, each extended for its address (Shootout-C++/ary2): with every index i and a constant, one
   extension and displacements do.  A no-overflow promise survives only when both additions had it
   and c1 + c2 does not overflow itself (x + c1 and then + c2 not overflowing says nothing about
   x + (c1 + c2) then) */
bool add_chain_simplify(State *state, uint32_t q, const vir::Insn &in)
{
    vir::Function *f = state->f;
    int64_t k = 0, j = 0;
    uint16_t keep = 0, inner_keeps = 0;

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !constant_added(state, in, &k, &keep) || state->is_constant(in.a))
        return false;
    const vir::Insn inner = f->insns[in.a];

    if (inner.type != in.type ||
        !constant_added(state, inner, &j, &inner_keeps))
        return false;
    keep &= inner_keeps;
    if (constant_sum_overflows(in.type, j, k, true))
        keep &= static_cast<uint16_t>(~vir::VirInsnFlagNsw);
    if (constant_sum_overflows(in.type, j, k, false))
        keep &= static_cast<uint16_t>(~vir::VirInsnFlagNuw);
    if (state->use_counts[in.a] != 1 &&
        (!(keep & vir::VirInsnFlagNsw) ||
         state->block_of[in.a] != state->block_of[q]))
        return false;
    uint32_t sum =
        constant_integer(state, in.type,
                         static_cast<int64_t>(static_cast<uint64_t>(j) +
                                              static_cast<uint64_t>(k)));
    if (!sum)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, inner.a), use_count_increment(state, sum);
    f->insns[q].op = vir::Op::Add;
    f->insns[q].a = inner.a;
    f->insns[q].b = sum;
    f->insns[q].flags = keep;
    return true;
}

/* (x op j) op k is x op (j op k) for the bitwise and, or and xor */
bool bitwise_chain_simplify(State *state, uint32_t q, const vir::Insn &in)
{
    vir::Function *f = state->f;
    int64_t k = 0, j = 0;

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !value_integer_constant(state, in.b, &k) || state->is_constant(in.a))
        return false;
    vir::Insn inner = f->insns[in.a];

    if (inner.op != in.op || inner.type != in.type ||
        !value_integer_constant(state, inner.b, &j))
        return false;
    uint64_t joined = static_cast<uint64_t>(j) & static_cast<uint64_t>(k);

    if (in.op == vir::Op::Or)
        joined = static_cast<uint64_t>(j) | static_cast<uint64_t>(k);
    if (in.op == vir::Op::Xor)
        joined = static_cast<uint64_t>(j) ^ static_cast<uint64_t>(k);
    uint32_t constant =
        constant_integer(state, in.type, static_cast<int64_t>(joined));

    if (!constant)
        return false;
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    use_count_increment(state, inner.a), use_count_increment(state, constant);
    f->insns[q].a = inner.a;
    f->insns[q].b = constant;
    return true;
}

/* x - (x + j) is -j and x - (x - j) is j: the constant, with no register read */
bool sub_of_self_simplify(State *state, const vir::Insn &in, uint32_t *r)
{
    int64_t j = 0;

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        state->is_constant(in.b))
        return false;
    vir::Insn inner = state->f->insns[in.b];

    if ((inner.op != vir::Op::Add && inner.op != vir::Op::Sub) ||
        inner.type != in.type || inner.a != in.a ||
        !value_integer_constant(state, inner.b, &j))
        return false;
    uint64_t negated = 0 - static_cast<uint64_t>(j);

    if (inner.op == vir::Op::Sub)
        negated = static_cast<uint64_t>(j);
    uint32_t constant =
        constant_integer(state, in.type, static_cast<int64_t>(negated));

    if (!constant)
        return false;
    *r = constant;
    return true;
}

/* (x + j) * k is x * k + j * k (the wrapping products agree): the inner addition, which only this
   product reads, becomes the product, and the product the addition of the constant */
bool mul_add_distribute(State *state, uint32_t q, const vir::Insn &in)
{
    bool shift = in.op == vir::Op::Shl;
    vir::Function *f = state->f;
    int64_t k = 0, j = 0;

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !value_integer_constant(state, in.b, &k) || state->is_constant(in.a))
        return false;
    if (shift) {
        unsigned bits = 64;

        if (in.type == vir::Type::I32)
            bits = 32;

        if (k < 0 || k >= static_cast<int64_t>(bits))
            return false;
    }
    vir::Insn inner = f->insns[in.a];

    if ((shift && inner.op != vir::Op::Add) ||
        (inner.op != vir::Op::Add && inner.op != vir::Op::Sub &&
         inner.op != vir::Op::Mul) ||
        inner.type != in.type || state->use_counts[in.a] != 1 ||
        !value_integer_constant(state, inner.b, &j))
        return false;
    if (inner.op == vir::Op::Mul) { /* (x * j) * k is x * (j * k) */
        uint32_t both =
            constant_integer(state, in.type,
                             static_cast<int64_t>(static_cast<uint64_t>(j) *
                                                  static_cast<uint64_t>(k)));

        if (!both)
            return false;
        use_count_decrement(state, in.a), use_count_decrement(state, in.b);
        use_count_increment(state, inner.a), use_count_increment(state, both);
        f->insns[q].a = inner.a;
        f->insns[q].b = both;
        f->insns[q].flags = 0;
        return true;
    }
    if (inner.op == vir::Op::Sub) /* (x - j) is x + -j */
        j = static_cast<int64_t>(0 - static_cast<uint64_t>(j));
    uint64_t scaled = static_cast<uint64_t>(j) * static_cast<uint64_t>(k);

    if (shift)
        scaled = static_cast<uint64_t>(j) << k;
    auto product = static_cast<int64_t>(scaled);
    uint32_t constant = constant_integer(state, in.type, product);

    if (!constant)
        return false;
    use_count_decrement(state, inner.b), use_count_decrement(state, in.b);
    use_count_increment(state, in.b), use_count_increment(state, constant);
    uint32_t multiplier = in.b, inner_value = in.a;

    debug_values_forget(state, inner_value);
    f->insns[inner_value].op = in.op;
    f->insns[inner_value].b = multiplier;
    f->insns[inner_value].flags = 0;
    int64_t earlier = 0;
    vir::Insn below = f->insns[inner.a];

    if (!shift && below.op == vir::Op::Mul && below.type == in.type &&
        value_integer_constant(state, below.b,
                               &earlier)) { /* (the product of products) */
        uint32_t both = constant_integer(
            state, in.type,
            static_cast<int64_t>(static_cast<uint64_t>(earlier) *
                                 static_cast<uint64_t>(k)));

        if (both) {
            use_count_decrement(state, inner.a),
                use_count_decrement(state, multiplier);
            use_count_increment(state, below.a),
                use_count_increment(state, both);
            f->insns[inner_value].a = below.a;
            f->insns[inner_value].b = both;
        }
    }
    f->insns[q].op = vir::Op::Add;
    f->insns[q].a = inner_value;
    f->insns[q].b = constant;
    f->insns[q].flags = 0;
    return true;
}

/* two integer constants of an operation (vir/integer-fold.h): what became constant only here (an
   inlined argument, a directly built function's constant expression) */
bool integer_fold(State *state, const vir::Insn &in, uint32_t *r)
{
    int64_t k = 0, k2 = 0, result = 0;

    if (!vir::integer_operands(in) ||
        !value_integer_constant(state, in.a, &k) ||
        (vir::integer_operands(in) == 2 &&
         !value_integer_constant(state, in.b, &k2)) ||
        !vir::integer_fold(in, k, k2, &result))
        return false;
    *r = constant_integer(state, in.type, result);
    return true;
}

} // namespace

/* a commutative q with one integer constant gets it second, where a target takes an
   immediate (clang's IR builder does the same as it builds, at -O0 too) */
void constant_second(State *state, uint32_t q)
{
    vir::Insn *in = &state->f->insns[q];
    int64_t k = 0, k2 = 0;

    if (opcode_is_commutative(in->op) &&
        value_integer_constant(state, in->a, &k) &&
        !value_integer_constant(state, in->b, &k2)) {
        uint32_t a = in->a;

        in->a = in->b;
        in->b = a;
    }
}

/* vector lanes and lanes of zeros, added, subtracted, or'ed or xor'ed: the lanes (a vector filled
   with a scalar is written `V{} + s`).  Lanes of zeros shifted right: zeros */
static void zero_lanes_simplify(State *state, const vir::Insn &in, uint32_t *r)
{
    const vir::Function *f = state->f;
    const std::array<uint32_t, 2> sides = {state->resolve(in.b),
                                           state->resolve(in.a)};

    for (uint32_t side = 0; side < 2; side++) {
        uint32_t v = sides[side];
        int64_t k = 0;

        while (f->insns[v].op == vir::Op::Bitcast)
            v = state->resolve(f->insns[v].a);
        const vir::Insn &zeros = f->insns[v];

        if ((side && in.op == vir::Op::Sub) || zeros.op != vir::Op::Vsplat ||
            !value_integer_constant(state, zeros.a, &k) || k)
            continue;
        *r = sides[1 - side];
        if (in.op == vir::Op::Ashr) /* (zeros moved by any count) */
            *r = in.a;
        return;
    }
}

/* a floating-point value whose sign bit is masked off as an integer is its magnitude, as
   __builtin_fabs is built: the target then keeps it in its register */
static bool magnitude_simplify(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn &in = f->insns[q];
    int64_t mask = 0;

    if (in.op != vir::Op::Bitcast ||
        (in.type != vir::Type::F64 && in.type != vir::Type::F32))
        return false;
    const vir::Insn &masked = f->insns[in.a];
    if (masked.op != vir::Op::And || state->use_counts[in.a] != 1 ||
        !value_integer_constant(state, masked.b, &mask))
        return false;
    const vir::Insn &bits = f->insns[masked.a];
    if (bits.op != vir::Op::Bitcast || f->insns[bits.a].type != in.type)
        return false;
    if (in.type == vir::Type::F64) {
        if (mask != INT64_MAX)
            return false;
    } else if (static_cast<uint32_t>(mask) != INT32_MAX) {
        return false;
    }
    const uint32_t x = bits.a;
    const vir::Insn from = f->insns[x];
    if (from.op == vir::Op::Fext && from.type == vir::Type::F64 &&
        state->use_counts[masked.a] == 1) {
        /* (of a float: its magnitude, in the place of the bits, extended) */
        const uint32_t narrow = masked.a, wide = in.a;
        debug_values_forget(state, narrow);
        use_count_increment(state, state->resolve(from.a));
        use_count_decrement(state, x);
        f->insns[narrow] = vir::Insn{.op = vir::Op::Fabs,
                                     .type = vir::Type::F32,
                                     .a = state->resolve(from.a)};
        use_count_increment(state, narrow);
        use_count_decrement(state, wide);
        f->insns[q] =
            vir::Insn{.op = vir::Op::Fext, .type = vir::Type::F64, .a = narrow};
        return true;
    }
    use_count_decrement(state, in.a);
    use_count_increment(state, x);
    f->insns[q] = vir::Insn{.op = vir::Op::Fabs, .type = in.type, .a = x};
    return true;
}

/* the other operand of `in`, an `op` of two integers one of which is v; 0: it is none */
static uint32_t other_operand(const State *state, const vir::Insn &in,
                              vir::Op op, uint32_t v)
{
    if (in.op != op)
        return 0;
    const uint32_t a = state->resolve(in.a), b = state->resolve(in.b);
    if (b == v)
        return a;
    return a == v ? b : 0;
}

/* x is ~y, or y is ~x */
static bool are_complements(const State *state, uint32_t x, uint32_t y)
{
    const auto is_complement_of = [state](uint32_t v, uint32_t of) {
        const vir::Insn &in = state->f->insns[v];
        int64_t k = 0;
        if (state->resolve(in.a) != of)
            return false;
        return in.op == vir::Op::Not ||
               (in.op == vir::Op::Xor &&
                value_integer_constant(state, state->resolve(in.b), &k) &&
                (in.type == vir::Type::I32 ? static_cast<int32_t>(k) : k) ==
                    -1);
    };
    return is_complement_of(x, y) || is_complement_of(y, x);
}

/* what is left where the second of two operations undoes the first, or adds nothing to it: 0 if neither.
   one and other: operand and the other of an operation that has no order, asked both ways */
static uint32_t pair_identity(const State *state, vir::Op op, uint32_t one,
                              uint32_t other)
{
    const vir::Insn &in = state->f->insns[one];

    switch (op) {
    case vir::Op::Add: /* (x - y) + y */
        if (in.op == vir::Op::Sub && state->resolve(in.b) == other)
            return state->resolve(in.a);
        return 0;
    case vir::Op::Xor: /* (x ^ y) ^ y */
        return other_operand(state, in, vir::Op::Xor, other);
    case vir::Op::And: /* (x & y) & y, (x | y) & y */
        if (other_operand(state, in, vir::Op::And, other))
            return one;
        return other_operand(state, in, vir::Op::Or, other) ? other : 0;
    case vir::Op::Or: /* (x | y) | y, (x & y) | y */
        if (other_operand(state, in, vir::Op::Or, other))
            return one;
        return other_operand(state, in, vir::Op::And, other) ? other : 0;
    default:
        return 0;
    }
}

/* what integer operation or choice `in` gives whatever its other operand is, or with two equal ones: a value,
   0 if nothing is known.  The front end folds what the source has; these come of inlining (`address & (size - 1)`
   with size 1).  A division by zero is undefined: x / x is 1 */
static uint32_t integer_identity(State *state, const vir::Insn &in)
{
    if (in.op == vir::Op::Select) {
        int64_t chosen = 0;
        if (in.b == in.c)
            return in.b;
        /* x == k ? k : x, x != k ? x : k */
        const vir::Insn &test = state->f->insns[in.a];
        if (test.op == vir::Op::Icmp && (test.flags & 15) < 2 &&
            in.type != vir::Type::Ptr &&
            other_operand(state, test, vir::Op::Icmp, in.b) == in.c)
            return test.flags & 15 ? in.b : in.c;
        if (!value_integer_constant(state, in.a, &chosen))
            return 0;
        return chosen ? in.b : in.c;
    }
    if (in.type != vir::Type::I32 && in.type != vir::Type::I64)
        return 0;
    const bool same = in.a == in.b;
    int64_t left = 1, right = 0;
    const bool by_constant = value_integer_constant(state, in.b, &right);
    if (in.type == vir::Type::I32)
        right = static_cast<int32_t>(right);
    if ((in.op == vir::Op::And || in.op == vir::Op::Or ||
         in.op == vir::Op::Xor) &&
        are_complements(state, in.a, in.b))
        return constant_integer(state, in.type, in.op == vir::Op::And ? 0 : -1);
    if (const uint32_t v = pair_identity(state, in.op, in.a, in.b))
        return v;
    if (const uint32_t v = pair_identity(state, in.op, in.b, in.a))
        return v;

    switch (in.op) {
    case vir::Op::And:
        if (same)
            return in.a;
        if (by_constant && !right)
            return in.b;
        return 0;
    case vir::Op::Or:
        if (same)
            return in.a;
        if (by_constant && right == -1)
            return in.b;
        return 0;
    case vir::Op::Sub: { /* (x + y) - y, x - (x - y) */
        const vir::Insn &less = state->f->insns[in.b];
        if (const uint32_t v =
                other_operand(state, state->f->insns[in.a], vir::Op::Add, in.b))
            return v;
        if (less.op == vir::Op::Sub && state->resolve(less.a) == in.a)
            return state->resolve(less.b);
        [[fallthrough]];
    }
    case vir::Op::Xor:
        if (same)
            return constant_integer(state, in.type, 0);
        return 0;
    case vir::Op::Sdiv:
    case vir::Op::Udiv:
        if (by_constant && right == 1)
            return in.a;
        if (same)
            return constant_integer(state, in.type, 1);
        break;
    case vir::Op::Srem:
    case vir::Op::Urem:
        if (same || (by_constant && right == 1))
            return constant_integer(state, in.type, 0);
        break;
    default:
        return 0;
    }
    if (value_integer_constant(state, in.a, &left) && !left)
        return in.a; /* 0 / x, 0 % x */
    return 0;
}

/* c ? ext x : ext y is ext (c ? x : y): one extension, which the choice of two words may do itself.  Either way
   may be a constant.  The choice goes where the later extension is, which nothing else reads */
static bool choice_of_extended(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];

    if (in.type != vir::Type::I64)
        return false;
    const uint32_t last = std::max(in.b, in.c), other = std::min(in.b, in.c);
    const vir::Insn extension = f->insns[last], first = f->insns[other];
    const bool is_signed = (extension.flags & vir::VirInsnFlagMs) != 0;
    int64_t k = 0;
    if (extension.op != vir::Op::Ext || state->use_counts[last] != 1 ||
        vir::insn_width_log2(extension.flags) != 2 ||
        f->insns[extension.a].type != vir::Type::I32 ||
        state->block_of[last] != state->block_of[q] || in.a >= last)
        return false;
    uint32_t word = 0;
    if (first.op == vir::Op::Ext && first.flags == extension.flags &&
        f->insns[first.a].type == vir::Type::I32)
        word = state->resolve(first.a);
    else if (value_integer_constant(state, other, &k) &&
             k == (is_signed ? int64_t{static_cast<int32_t>(k)}
                             : int64_t{static_cast<uint32_t>(k)}))
        word = constant_integer(state, vir::Type::I32, k);
    if (!word)
        return false;
    const uint32_t x = state->resolve(extension.a);
    debug_values_forget(state, last);
    use_count_increment(state, word), use_count_increment(state, in.a);
    use_count_decrement(state, in.a), use_count_decrement(state, other);
    f->insns[last] = vir::Insn{.op = vir::Op::Select,
                               .type = vir::Type::I32,
                               .a = in.a,
                               .b = last == in.b ? x : word,
                               .c = last == in.b ? word : x};
    f->insns[q] = vir::Insn{.op = vir::Op::Ext,
                            .type = vir::Type::I64,
                            .flags = extension.flags,
                            .a = last};
    return true;
}

/* (x - y) == 0 and (x ^ y) == 0 are x == y, when nothing else reads the difference (whose instruction has
   the flags already) */
static bool difference_compared(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    int64_t k = 0;

    if (in.op != vir::Op::Icmp || (in.flags & 15) > 1 ||
        !value_integer_constant(state, in.b, &k) || k ||
        state->use_counts[in.a] != 1)
        return false;
    const vir::Insn difference = f->insns[in.a];
    if ((difference.op != vir::Op::Sub && difference.op != vir::Op::Xor) ||
        (difference.type != vir::Type::I32 &&
         difference.type != vir::Type::I64))
        return false;
    const uint32_t x = state->resolve(difference.a),
                   y = state->resolve(difference.b);
    use_count_increment(state, x), use_count_increment(state, y);
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    f->insns[q].a = x, f->insns[q].b = y;
    return true;
}

/* x == (x + bias & -2^k), what x % 2^k == 0 is when x may be negative, is (x & 2^k - 1) == 0: with any bias below 2^k the right
   side is a multiple of 2^k, and x itself when x is one */
static bool multiple_compared(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];

    if (in.op != vir::Op::Icmp || (in.flags & 15) > 1)
        return false;
    for (uint32_t side = 0; side < 2; side++) {
        const uint32_t x = side ? in.b : in.a, multiple = side ? in.a : in.b;
        const vir::Insn masked = f->insns[multiple];
        int64_t mask = 0, shift = 0;

        if (state->is_constant(multiple) || masked.op != vir::Op::And ||
            state->use_counts[multiple] != 1 ||
            !value_integer_constant(state, state->resolve(masked.b), &mask) ||
            mask >= 0 || mask == INT64_MIN || (-mask & (-mask - 1)))
            continue;
        const vir::Insn sum = f->insns[state->resolve(masked.a)];
        if (sum.op != vir::Op::Add)
            continue;
        uint32_t bias = state->resolve(sum.b);
        if (bias == x)
            bias = state->resolve(sum.a);
        else if (state->resolve(sum.a) != x)
            continue;
        const vir::Insn shifted = f->insns[bias];
        if (shifted.op != vir::Op::Lshr ||
            !value_integer_constant(state, state->resolve(shifted.b), &shift))
            continue;
        const auto width =
            static_cast<int64_t>(8 * vir::type_size(masked.type));
        /* (the bias has the bits of x that are left: fewer than the mask clears) */
        if (shift <= 0 || shift >= width ||
            (width - shift < 63 && (int64_t{1} << (width - shift)) > -mask))
            continue;
        const uint32_t low = constant_integer(state, masked.type, -mask - 1);
        const uint32_t zero = constant_integer(state, masked.type, 0);
        if (!low || !zero)
            return false;
        debug_values_forget(state, multiple);
        use_count_increment(state, x), use_count_increment(state, low);
        use_count_increment(state, zero);
        use_count_decrement(state, masked.a),
            use_count_decrement(state, masked.b);
        use_count_decrement(state, x);
        f->insns[multiple].a = x, f->insns[multiple].b = low;
        f->insns[q].a = multiple, f->insns[q].b = zero;
        return true;
    }
    return false;
}

/* base | x is base + x where a load promised that base has zeros for all of x's bits: a sum is a part of an address
   (V8's compressed pointers, whose 32 bits go below those of their cage's base) */
static bool zero_bits_filled(State *state, uint32_t q)
{
    vir::Insn &in = state->f->insns[q];
    const vir::Insn &a = state->f->insns[in.a], &b = state->f->insns[in.b];
    const uint32_t zeros_a = vir::load_facts(a.c).zeros,
                   zeros_b = vir::load_facts(b.c).zeros;
    const bool fits = (a.op == vir::Op::Load && zeros_a &&
                       zeros_a >= 8 * value_zero_extended_bytes(state, in.b)) ||
                      (b.op == vir::Op::Load && zeros_b &&
                       zeros_b >= 8 * value_zero_extended_bytes(state, in.a));

    if (!fits)
        return false;
    in.op = vir::Op::Add;
    return true;
}

/* the integer of p - k, and k added to it, is that of p (a tagged pointer without its tag, and with it) */
static bool address_steps_back(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    int64_t k = 0, step = 0;

    if (in.op != vir::Op::Add || in.type != vir::Type::I64 ||
        f->insns[in.a].op != vir::Op::P2i ||
        !value_integer_constant(state, in.b, &k))
        return false;
    const vir::Insn &address = f->insns[state->resolve(f->insns[in.a].a)];
    if (address.op != vir::Op::Ptradd ||
        !value_integer_constant(state, state->resolve(address.b), &step) ||
        static_cast<uint64_t>(k) + static_cast<uint64_t>(step) != 0)
        return false;
    const uint32_t p = state->resolve(address.a);
    use_count_increment(state, p);
    use_count_decrement(state, in.a), use_count_decrement(state, in.b);
    f->insns[q] = vir::Insn{.op = vir::Op::P2i, .type = vir::Type::I64, .a = p};
    return true;
}

/* q rewritten in place (true), or the value that replaces it in *r (q itself: none) */
bool insn_simplify(State *state, uint32_t q, uint32_t *r)
{
    vir::Function *f = state->f;
    int64_t k = 0, k2 = 0;

    *r = q;
    constant_second(state, q);
    vir::Insn in = f->insns[q];
    if (integer_fold(state, in, r)) {
        if (!*r)
            *r = q;
        return false;
    }
    if (const uint32_t known = integer_identity(state, in)) {
        *r = known;
        return false;
    }
    if (difference_compared(state, q) || multiple_compared(state, q) ||
        address_steps_back(state, q))
        return true;
    bool rewritten = false;
    /* a divisor that became a constant 2^k only here */
    if ((in.op == vir::Op::Udiv || in.op == vir::Op::Urem) &&
        value_integer_constant(state, in.b, &k) && k > 1 &&
        std::has_single_bit(static_cast<uint64_t>(k))) {
        int64_t count = 0;
        while (k >> (count + 1))
            count++;
        if (in.op == vir::Op::Udiv) {
            f->insns[q].op = vir::Op::Lshr;
            f->insns[q].b = constant_integer(state, in.type, count);
        } else {
            f->insns[q].op = vir::Op::And;
            f->insns[q].b = constant_integer(state, in.type, k - 1);
        }
        f->insns[q].flags = 0;
        return true;
    }
    /* a dividend below a constant divisor: the quotient is 0 and the remainder the dividend
       (a mask, then `x / 100000`: clang knows it from the known bits) */
    if ((in.op == vir::Op::Sdiv || in.op == vir::Op::Udiv ||
         in.op == vir::Op::Srem || in.op == vir::Op::Urem) &&
        value_integer_constant(state, in.b, &k) && k > 0) {
        uint64_t below = 0;

        if (value_below(state, in.a, 4, &below) &&
            below <= static_cast<uint64_t>(k)) {
            if (in.op == vir::Op::Sdiv || in.op == vir::Op::Udiv) {
                *r = constant_integer(state, in.type, 0);
                return false;
            }
            *r = in.a;
            return false;
        }
    }
    switch (in.op) {
    case vir::Op::Isconst: {
        const vir::Op asked = f->insns[in.a].op;
        if (asked == vir::Op::Iconst || asked == vir::Op::Fconst)
            *r = constant_integer(state, in.type, 1);
        break;
    }
    case vir::Op::Objsize:
        if (const auto bytes = object_bytes_known(f, state->host, in))
            *r = constant_integer(state, in.type, static_cast<int64_t>(*bytes));
        break;
    case vir::Op::I2p:
    case vir::Op::
        P2i: { /* a pointer and its address as an integer are the same bits, and the round trip is the pointer (SPEC-vir 6.7) */
        if (in.op == vir::Op::I2p && f->insns[in.a].type == vir::Type::Ptr) {
            *r = in.a;
            break;
        }
        /* (the null pointer, which is no object's) */
        if (f->insns[in.a].op == vir::Op::Iconst && !f->insns[in.a].b &&
            !f->insns[in.a].c) {
            if (in.op == vir::Op::I2p)
                *r = constant_make(state, vir::Op::Iconst, in.type, 0, 0, 0);
            else
                *r = constant_integer(state, in.type, 0);
            break;
        }
        vir::Op inverse = vir::Op::I2p;

        if (in.op == vir::Op::I2p && (in.flags & vir::VirInsnFlagExposed))
            break;
        if (in.op == vir::Op::I2p)
            inverse = vir::Op::P2i;
        /* (wasm32: an integer of more than 32 bits is not its pointer's
           address) */
        if (f->insns[in.a].op == inverse &&
            (inverse == vir::Op::P2i || state->traits->pointer_bytes != 4 ||
             value_zero_extended_bytes(state, f->insns[in.a].a) <= 4))
            *r = f->insns[in.a].a;
        break;
    }
    case vir::Op::Bitcast:
    case vir::Op::Vextract:
    case vir::Op::Vinsert:
        rewritten = magnitude_simplify(state, q) || lanes_simplify(state, q, r);
        break;
    case vir::Op::X86:
        rewritten = mask_choice_simplify(state, q, r);
        break;
    case vir::Op::Neon:
    case vir::Op::Neoninto:
        rewritten = neon_operands_simplify(state, q);
        break;
    case vir::Op::Vjoin:
    case vir::Op::Vhalf:
        rewritten = halves_simplify(state, q, r);
        break;
    case vir::Op::
        Store: { /* only the low bytes go to memory: not their extension, nor a
                              truncation to more */
        vir::Insn xi = f->insns[in.b];

        if (!state->is_constant(in.b) &&
            ((xi.op == vir::Op::Ext && vir::insn_width_log2(xi.flags) >=
                                           vir::insn_width_log2(in.flags)) ||
             (xi.op == vir::Op::Trunc &&
              vir::insn_width_log2(in.flags) <= 2))) {
            use_count_decrement(state, in.b), use_count_increment(state, xi.a);
            f->insns[q].b = xi.a;
            rewritten = true;
        } else if (!state->is_constant(in.b) && xi.op == vir::Op::And &&
                   vir::insn_width_log2(in.flags) < 3 &&
                   value_integer_constant(state, xi.b, &k)) {
            /* a mask that keeps every stored bit: the store takes the unmasked value (then
               the extension under it goes, above) */
            uint64_t stored =
                (UINT64_C(1) << (8u << vir::insn_width_log2(in.flags))) - 1;

            if ((static_cast<uint64_t>(k) & stored) == stored) {
                use_count_decrement(state, in.b),
                    use_count_increment(state, xi.a);
                f->insns[q].b = xi.a;
                rewritten = true;
            }
        }
        break;
    }
    case vir::Op::Icmp:
        rewritten = icmp_simplify(state, q, r);
        break;
    case vir::Op::Select: {
        if (const uint32_t same = choice_of_equal(state, in)) {
            *r = same;
            break;
        }
        if (order_simplify(state, q) || choice_of_extended(state, q)) {
            rewritten = true;
            break;
        }
        /* c ? 1 : 0 and c ? 0 : 1 are comparisons of c with zero (c itself when it is 0 or 1
           already) */
        if (in.type != vir::Type::I32 ||
            !value_integer_constant(state, in.b, &k) ||
            !value_integer_constant(state, in.c, &k2) || (k | k2) != 1 ||
            (k & k2) != 0 || f->insns[in.a].type != vir::Type::I32)
            break;
        if (k && value_is_boolean(state, in.a, 4)) {
            *r = in.a;
            break;
        }
        uint32_t zero = constant_integer(state, vir::Type::I32, 0);

        if (!zero)
            break;
        use_count_decrement(state, in.b), use_count_decrement(state, in.c);
        use_count_increment(state, zero);
        f->insns[q] = vir::Insn{.op = vir::Op::Icmp,
                                .type = vir::Type::I32,
                                .flags = static_cast<uint16_t>(k != 0),
                                .a = in.a,
                                .b = zero,
                                .c = 0};
        rewritten = true;
        break;
    }
    case vir::Op::Ext:
    case vir::Op::Trunc: {
        uint32_t kept = 32;
        if (in.op == vir::Op::Ext)
            kept = 8U << vir::insn_width_log2(in.flags);
        /* (whether an aligned address is aligned, asked with a cast) */
        const uint32_t whole = value_without_high(state, in.a, kept);
        if (value_low_zero_bits(state, in.a, 4) >= kept) {
            *r = constant_integer(state, in.type, 0);
        } else if (whole != in.a) {
            use_count_increment(state, whole);
            use_count_decrement(state, in.a);
            f->insns[q].a = whole;
            rewritten = true;
        } else if (in.op == vir::Op::Ext)
            rewritten = ext_simplify(state, q, r);
        else
            rewritten = trunc_simplify(state, q, r);
        break;
    }
    /* (in a fenv function each of these rounds and may raise at run time: SPEC 7.3) */
    case vir::Op::S2f:
    case vir::Op::U2f:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            integer_to_float_fold(state, in, r);
        /* (a byte or two are not negative: x86-64 converts signed integers) */
        if (*r == q && in.op == vir::Op::U2f &&
            f->insns[in.a].type == vir::Type::I32 &&
            value_zero_extended_bytes(state, in.a) <= 2) {
            f->insns[q].op = vir::Op::S2f;
            rewritten = true;
        }
        break;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_arithmetic_fold(state, in, r);
        if (*r == q && !(f->flags & vir::VirFunctionFlagFenv))
            float_identity_find(state, in, r);
        if (*r == q && in.op == vir::Op::Fdiv)
            rewritten = float_reciprocal_make(state, q);
        else if (*r == q)
            rewritten = float_negated_operand(state, q);
        break;
    case vir::Op::Fcmp:
        if (!(f->flags & vir::VirFunctionFlagFenv) &&
            is_magnitude_below_zero(state, in)) {
            if (const uint32_t none =
                    constant_integer(state, vir::Type::I32, 0))
                *r = none;
            break;
        }
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_compare_fold(state, in, r);
        if (*r == q && !(f->flags & vir::VirFunctionFlagFenv))
            rewritten = float_compare_narrow(state, q);
        break;
    case vir::Op::Fround:
        float_round_fold(state, in, r);
        break;
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_conversion_fold(state, in, r);
        break;
    case vir::Op::
        Fneg: /* (exact: no rounding, nothing raised, so under fenv too) */
        float_negation_fold(state, in, r);
        if (*r == q)
            rewritten = float_sign_narrow(state, q);
        break;
    case vir::Op::Fabs:
        rewritten = float_sign_narrow(state, q);
        break;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Ashr:
        if (vir::type_is_vector(in.type)) {
            zero_lanes_simplify(state, in, r);
            if (*r == q)
                rewritten = mask_choice_simplify(state, q, r);
            break;
        }
        if ((value_integer_constant(state, in.b, &k) && !k) ||
            (in.op == vir::Op::Ashr && shifted_unchanged(state, in, true)))
            *r = in.a;
        else if (in.op == vir::Op::Add || in.op == vir::Op::Sub)
            rewritten = add_chain_simplify(state, q, in);
        else if (in.op == vir::Op::Or || in.op == vir::Op::Xor)
            rewritten = bitwise_chain_simplify(state, q, in);
        if (!rewritten && *r == q && in.op == vir::Op::Or)
            rewritten = zero_bits_filled(state, q);
        if (!rewritten && *r == q && in.op == vir::Op::Or &&
            value_integer_constant(state, in.b, &k))
            rewritten =
                field_overwritten(state, q, in, static_cast<uint64_t>(k));
        if (!rewritten && in.op == vir::Op::Xor && in.type == vir::Type::I32 &&
            value_integer_constant(state, in.b, &k) && k == 1)
            rewritten = compare_negate(state, q, in);
        if (in.op == vir::Op::Sub && !rewritten && *r == q)
            sub_of_self_simplify(state, in, r);
        if (in.op == vir::Op::Ashr && *r == q)
            rewritten = shift_simplify(state, q, r);
        break;
    case vir::Op::Shl:
    case vir::Op::Lshr:
        if (vir::type_is_vector(in.type))
            break;
        if (shifted_unchanged(state, in, false))
            *r = in.a;
        else if (in.op == vir::Op::Shl &&
                 value_integer_constant(state, in.b, &k) && k > 0 && k < 63)
            rewritten = product_of_quotient(state, q, int64_t{1} << k, r);
        if (!rewritten && *r == q)
            rewritten = shift_simplify(state, q, r);
        if (!rewritten && *r == q && in.op == vir::Op::Shl)
            rewritten = mul_add_distribute(state, q, in);
        break;
    case vir::Op::F2s:
    case vir::Op::F2u:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_to_integer_fold(state, in, r);
        break;
    case vir::Op::Mul:
        if (value_integer_constant(state, in.b, &k) && k == 1)
            *r = in.a;
        else if (value_integer_constant(state, in.b, &k) && !k)
            *r = in.b; /* (a 128-bit product's zero high halves) */
        else if (k)
            rewritten = product_of_quotient(state, q, k, r);
        if (!rewritten && *r == q)
            rewritten = mul_add_distribute(state, q, in);
        break;
    case vir::Op::And: {
        if (vir::type_is_vector(in.type)) {
            rewritten = mask_choice_simplify(state, q, r);
            break;
        }
        if (!value_integer_constant(state, in.b, &k))
            break;
        if (k == -1 || (in.type == vir::Type::I32 &&
                        static_cast<uint32_t>(k) == 0xffffffffu)) {
            *r = in.a;
            break;
        }
        if (bitwise_chain_simplify(state, q, in)) {
            rewritten = true;
            break;
        }
        uint32_t z = value_zero_extended_bytes(state, in.a);
        auto mask = static_cast<uint64_t>(k);

        /* (whether an aligned address is aligned) */
        if (k > 0 && static_cast<uint32_t>(std::bit_width(mask)) <=
                         value_low_zero_bits(state, state->resolve(in.a), 4)) {
            *r = constant_integer(state, in.type, 0);
            break;
        }

        if (k > 0 && !(mask & (mask + 1)) && z < 8 &&
            mask >= (1ull << 8 * z) - 1)
            *r = in.a; /* the mask keeps every bit that can be set */
        else if (mask == 0xffffffff) {
            /* (an immediate of no x86-64 instruction, where the extension is a movl) */
            use_count_decrement(state, in.b);
            f->insns[q] = vir::Insn{
                .op = vir::Op::Ext, .type = in.type, .flags = 2, .a = in.a};
            rewritten = true;
        } else
            rewritten = field_overwritten(state, q, in, mask) ||
                        mask_simplify(state, q, in, mask, z);
        break;
    }
    case vir::Op::Ptradd:
        rewritten = ptradd_simplify(state, q, r);
        break;
    case vir::Op::Psub:
        psub_simplify(state, q, r);
        break;
    default:
        break;
    }
    if (!*r)
        *r = q; /* (a constant the full array could not take: q stays) */
    return rewritten;
}

bool opcode_is_commutative(vir::Op op)
{
    return op == vir::Op::Add || op == vir::Op::Mul || op == vir::Op::And ||
           op == vir::Op::Or || op == vir::Op::Xor || op == vir::Op::Umulhi ||
           op == vir::Op::Smulhi || op == vir::Op::Fadd || op == vir::Op::Fmul;
}

} // namespace vir::simplify
