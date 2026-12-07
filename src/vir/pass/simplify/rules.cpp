/* The simplifier's rewrite rules: what one instruction becomes, given its operands (ported from
 * the pre-IR's, removed with its simplifier). */
#include <array>
#include "common/constant-arithmetic.h"
#include "common/softfloat.h"
#include "simplify-internal.h"

namespace vir::simplify
{

void use_count_increment(State *S, uint32_t v)
{
    if (!S->is_constant(v))
        S->use_counts[v]++;
}

void use_count_decrement(State *S, uint32_t v)
{
    if (!S->is_constant(v) && S->use_counts[v])
        S->use_counts[v]--;
}

bool value_integer_constant(const State *S, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &S->f->insns[v];

    if (in->op != vir::Op::Iconst)
        return false;
    if (in->type == vir::Type::I32) {
        *k = static_cast<int64_t>(static_cast<int32_t>(in->b));
    } else {
        *k = static_cast<int64_t>(static_cast<uint64_t>(in->b) |
                                  static_cast<uint64_t>(in->c) << 32);
    }
    return true;
}

/* the constant table's slot for (op, ty, a, b, c): the one that holds it, or the empty one it
   would go in */
static uint32_t constant_slot(const State *S, vir::Op op, vir::Type ty,
                              uint32_t a, uint32_t b, uint32_t c)
{
    const vir::Function *f = S->f;
    uint64_t h = (static_cast<uint64_t>(op) << 8 | std::to_underlying(ty)) *
                 0x9e3779b97f4a7c15ull;

    h = (h ^ a ^ static_cast<uint64_t>(b) << 32) * 0xff51afd7ed558ccdull;
    h = (h ^ c) * 0xc4ceb9fe1a85ec53ull;
    for (uint32_t i = static_cast<uint32_t>(h >> 40) & S->constant_table_mask;;
         i = (i + 1) & S->constant_table_mask) {
        uint32_t k = S->constant_table[i];

        if (!k)
            return i;
        const vir::Insn *x = &f->insns[k - 1];
        if (x->op == op && x->type == ty && x->a == a && x->b == b && x->c == c)
            return i;
    }
}

/* the function's constant v, in the table */
void constant_seed(State *S, uint32_t v)
{
    const vir::Insn *in = &S->f->insns[v];
    uint32_t i = constant_slot(S, in->op, in->type, in->a, in->b, in->c);

    if (!S->constant_table[i]) {
        S->constant_table[i] = v + 1;
        S->constant_entry_count++;
    }
}

/* the constant (op, ty, a, b, c): the function's own, or one the pass makes (one value per
   constant, as the pre-IR numbered them); 0 when the array or the table is full */
uint32_t constant_make(State *S, vir::Op op, vir::Type ty, uint32_t a,
                       uint32_t b, uint32_t c)
{
    vir::Function *f = S->f;
    uint32_t i = constant_slot(S, op, ty, a, b, c), v = f->insn_count;

    if (S->constant_table[i])
        return S->constant_table[i] - 1;
    if (v >= VIR_MAX_INS ||
        2 * (S->constant_entry_count + 1) > S->constant_table_mask) {
        S->full = true;
        return 0;
    }
    f->insns[v] =
        vir::Insn{.op = op, .type = ty, .flags = 0, .a = a, .b = b, .c = c};
    f->insn_count = v + 1;
    S->block_of[v] = NONE, S->forward[v] = v, S->next[v] = 0;
    S->use_counts[v] = 0, S->positions[v] = 0;
    S->inserted_before[v] = 0;
    S->new_constants[S->new_constant_count++] = v;
    S->constant_table[i] = v + 1;
    S->constant_entry_count++;
    return v;
}

uint32_t constant_integer(State *S, vir::Type ty, int64_t k)
{
    auto u = static_cast<uint64_t>(k);
    uint32_t hi = 0;

    if (ty != vir::Type::I32)
        hi = static_cast<uint32_t>(u >> 32);
    return constant_make(S, vir::Op::Iconst, ty, 0, static_cast<uint32_t>(u),
                         hi);
}

namespace
{

/* v is 0 or 1: a comparison, those constants, or what only chooses between or combines such
 * values (depth bounds the search, round a loop too) */
bool value_is_boolean(const State *S, uint32_t v, unsigned depth)
{
    const vir::Function *f = S->f;
    uint32_t at = S->resolve(v);
    const vir::Insn *in = &f->insns[at];
    int64_t k;

    if (vir::type_is_vector(in->type))
        return false;
    if (in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp)
        return true;
    if (value_integer_constant(S, at, &k))
        return k == 0 || k == 1;
    if (!depth--)
        return false;
    switch (in->op) {
    case vir::Op::Select:
        return value_is_boolean(S, in->b, depth) &&
               value_is_boolean(S, in->c, depth);
    case vir::Op::And:
        return value_is_boolean(S, in->a, depth) ||
               value_is_boolean(S, in->b, depth);
    case vir::Op::Or:
    case vir::Op::Xor:
        return value_is_boolean(S, in->a, depth) &&
               value_is_boolean(S, in->b, depth);
    case vir::Op::Ext:
    case vir::Op::Trunc:
        return value_is_boolean(S, in->a, depth);
    case vir::Op::Bparam: {
        /* what each predecessor's br passes it (rule C4: a parameter's predecessors end in br) */
        uint32_t b = S->block_of[at];

        if (b == NONE || !f->blocks[b].predecessor_count)
            return false;
        const vir::Block *block = &f->blocks[b];
        for (uint32_t j = 0; j < block->predecessor_count; j++) {
            uint32_t t = vir::block_terminator(
                f, f->extra[block->predecessor_first + j]);

            if (!t || f->insns[t].op != vir::Op::Br ||
                !value_is_boolean(
                    S, f->extra[f->insns[t].c + (at - block->first)], depth))
                return false;
        }
        return true;
    }
    default:
        return false;
    }
}

/* bytes v is zero-extended from (its type's size: nothing known) */
uint32_t value_zero_extended_bytes(const State *S, uint32_t v)
{
    const vir::Insn *in = &S->f->insns[v];
    uint32_t sz = vir::type_size(in->type);
    int64_t k;

    switch (in->op) {
    case vir::Op::Load:
        if (vir::type_is_vector(in->type) || (in->flags & vir::VirInsnFlagMs))
            return sz;
        if (1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags) < sz)
            return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
        return sz;
    case vir::Op::Ext:
        if (in->flags & vir::VirInsnFlagMs)
            return sz;
        return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
    case vir::Op::Icmp:
    case vir::Op::Fcmp:
        return 1;
    case vir::Op::Select:
    case vir::Op::Bparam:
    case vir::Op::Trunc:
        if (value_is_boolean(S, v, 4))
            return 1;
        return sz;
    case vir::Op::And:
        if (value_integer_constant(S, in->b, &k) && k >= 0) {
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

/* bytes v is sign-extended from */
uint32_t value_sign_extended_bytes(const State *S, uint32_t v)
{
    const vir::Insn *in = &S->f->insns[v];
    uint32_t sz = vir::type_size(in->type), z;

    if ((in->op == vir::Op::Load || in->op == vir::Op::Ext) &&
        (in->flags & vir::VirInsnFlagMs)) {
        if (1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags) < sz)
            return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
        return sz;
    }
    z = value_zero_extended_bytes(S, v);
    if (z < sz)
        return 2 * z; /* (zero-extended from z bytes: a signed 2z-byte value) */
    return sz;
}

bool x86_operator_is(const State *S, uint32_t code, const char *name)
{
    return S->host && S->host->x86_operator_is(code, name);
}

/* v's instruction when it is the x86 operator named, in a block; else nullptr */
const vir::Insn *x86_operator(const State *S, uint32_t v, const char *named)
{
    uint32_t x = S->resolve(v);
    const vir::Insn *in = &S->f->insns[x];

    if (in->op != vir::Op::X86 || S->is_constant(x) ||
        !x86_operator_is(S, in->c, named))
        return nullptr;
    return in;
}

/* the value in front of `at` in its block's list, 0 if `at` is first */
uint32_t list_previous(const State *S, uint32_t b, uint32_t at)
{
    uint32_t previous = 0;

    for (uint32_t i = S->first[b]; i && i != at; i = S->next[i])
        previous = i;
    return previous;
}

/*
 * x + (y - z) as (x + y) - z, integer lanes (wrapping: the same value): the sum takes y from
 * memory and the difference z, with no register for y - z.  An accumulator updated by a
 * column's difference (Stockfish's acc[k] = vec_add_16(acc[k], vec_sub_16(a[k], r[k])) over 16
 * registers) then fits in the 16 vector registers.  The difference, used only here, becomes
 * the sum in place; x must be defined before it.
 */
bool vector_add_reassociate(State *S, uint32_t q)
{
    static const auto adds =
        std::to_array<const char *const>({"paddb", "paddw", "paddd", "paddq"});
    static const auto subs =
        std::to_array<const char *const>({"psubb", "psubw", "psubd", "psubq"});
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int width = -1;

    for (int w = 0; w < 4; w++)
        if (x86_operator_is(S, in.c, adds[static_cast<size_t>(w)]))
            width = w;
    if (width < 0)
        return false;
    for (int side = 0; side < 2; side++) {
        uint32_t d = S->resolve(in.b), x = S->resolve(in.a);

        if (side) {
            d = S->resolve(in.a);
            x = S->resolve(in.b);
        }
        vir::Insn *difference = &f->insns[d];
        uint32_t block = S->block_of[d];

        if (difference->op != vir::Op::X86 ||
            !x86_operator_is(S, difference->c,
                             subs[static_cast<size_t>(width)]) ||
            difference->type != in.type || d == x || block != S->block_of[q] ||
            S->use_counts[d] != 1)
            continue;
        /* x before the difference: a parameter, a constant, from another block (which then
           dominates it), or earlier in its block */
        bool before =
            S->block_of[x] != block || f->insns[x].op == vir::Op::Bparam;
        for (uint32_t k = S->first[block]; k && k != d && !before;
             k = S->next[k])
            before = k == x;
        if (!before)
            continue;
        uint32_t y = difference->a, z = difference->b;

        difference->c =
            S->host->x86_operator_code(adds[static_cast<size_t>(width)]);
        difference->a = x;
        difference->b = y;
        f->insns[q].c =
            S->host->x86_operator_code(subs[static_cast<size_t>(width)]);
        f->insns[q].a = d;
        f->insns[q].b = z;
        /* load y, load z, sum, difference: z's load goes behind the sum, so that each load is
           next to its only user, which takes it as a memory operand (nothing between them
           touches memory) */
        uint32_t zl = S->resolve(z);
        if (f->insns[zl].op == vir::Op::Load &&
            !(f->insns[zl].flags & vir::VirInsnFlagVol) &&
            S->use_counts[zl] == 1 && S->next[zl] == d && S->next[d] == q) {
            uint32_t previous = list_previous(S, block, zl);

            if (previous)
                S->next[previous] = d;
            else
                S->first[block] = d;
            S->next[zl] = q;
            S->next[d] = zl;
            S->reordered[block] = 1;
        }
        return true;
    }
    return false;
}

/*
 * y ^ ((x ^ y) & (a > b)), words, {a, b} = {x, y}: the front end's elementwise max or min
 * (__builtin_elementwise_max: _mm_max_epi16), one instruction on x86-64.
 */
bool minmax_simplify(State *S, uint32_t q)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];

    if (!x86_operator_is(S, in.c, "pxor"))
        return false;
    uint32_t y = S->resolve(in.a);
    const vir::Insn *chosen = x86_operator(S, in.b, "pand");

    if (!chosen)
        return false;
    const vir::Insn *differ = x86_operator(S, chosen->a, "pxor");
    const vir::Insn *greater = x86_operator(S, chosen->b, "pcmpgtw");

    if (!differ || !greater)
        return false;
    uint32_t x = S->resolve(differ->a), other = S->resolve(differ->b);

    if (x == y)
        x = other;
    else if (other != y)
        return false;
    uint32_t a = S->resolve(greater->a), b = S->resolve(greater->b);
    const char *mnemonic;

    if (a == x && b == y)
        mnemonic = "pmaxsw";
    else if (a == y && b == x)
        mnemonic = "pminsw";
    else
        return false;
    use_count_decrement(S, in.a), use_count_decrement(S, in.b);
    use_count_increment(S, x), use_count_increment(S, y);
    f->insns[q].a = x;
    f->insns[q].b = y;
    f->insns[q].c = S->host->x86_operator_code(mnemonic);
    return true;
}

/* icmp's condition cc (eq ne slt sle sgt sge ult ule ugt uge) of two constants of type ty,
   through the shared constant arithmetic (common/constant-arithmetic.h) */
bool compare_constants(uint32_t cc, vir::Type ty, int64_t a, int64_t b)
{
    static constexpr common::Comparison comparisons[] = {
        common::Comparison::Equal,   common::Comparison::NotEqual,
        common::Comparison::Less,    common::Comparison::LessEqual,
        common::Comparison::Greater, common::Comparison::GreaterEqual,
        common::Comparison::Less,    common::Comparison::LessEqual,
        common::Comparison::Greater, common::Comparison::GreaterEqual};
    if (cc > 9)
        cc = 9; /* (as before: anything past uge is uge) */
    bool is_signed = cc >= 2 && cc <= 5;
    common::IntegerType type{.bits = 8 * vir::type_size(ty),
                             .is_signed = is_signed};

    return common::integer_compare(
        comparisons[cc], is_signed,
        common::integer_extend(type, static_cast<uint64_t>(a)),
        common::integer_extend(type, static_cast<uint64_t>(b)));
}

/* the F64 or F32 constant of bits */
uint32_t constant_float(State *S, vir::Type ty, uint64_t bits)
{
    if (ty == vir::Type::F32)
        return constant_make(S, vir::Op::Fconst, vir::Type::F32, 0,
                             static_cast<uint32_t>(bits), 0);
    return constant_make(S, vir::Op::Fconst, vir::Type::F64, 0,
                         static_cast<uint32_t>(bits),
                         static_cast<uint32_t>(bits >> 32));
}

/* an integer constant converted (s2f, u2f): the constant (to nearest, as the instruction) */
bool integer_to_float_fold(State *S, const vir::Insn &in, uint32_t *r)
{
    int64_t k;

    if (!value_integer_constant(S, in.a, &k))
        return false;
    bool wide = S->f->insns[in.a].type != vir::Type::I32;
    bool is_signed = in.op == vir::Op::S2f;
    double d;
    float fl;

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
    uint64_t bits;
    uint32_t fb;

    memcpy(&bits, &d, 8), memcpy(&fb, &fl, 4);
    if (in.type == vir::Type::F32)
        *r = constant_float(S, vir::Type::F32, fb);
    else
        *r = constant_float(S, vir::Type::F64, bits);
    return true;
}

/* two float constants: their result (round to nearest, as the instruction; a NaN is left to
   it) */
void float_arithmetic_fold(State *S, const vir::Insn &in, uint32_t *r)
{
    const vir::Function *f = S->f;
    const vir::Insn &x = f->insns[in.a], &y = f->insns[in.b];

    if (x.op != vir::Op::Fconst || y.op != vir::Op::Fconst ||
        !S->is_constant(in.a) || !S->is_constant(in.b) ||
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
        float lhs, rhs;
        uint32_t pb = x.b, qb = y.b, zb;

        memcpy(&lhs, &pb, 4), memcpy(&rhs, &qb, 4);
        common::FloatResult z = common::float_operate(
            operation, common::FloatFormat::Binary32,
            common::FloatRounding::NearestEven,
            common::softfloat_of_double(lhs), common::softfloat_of_double(rhs));
        if (common::softfloat_is_nan(z.value))
            return; /* (a NaN is left to the instruction) */
        auto zf = static_cast<float>(common::softfloat_to_double(z.value));
        memcpy(&zb, &zf, 4);
        *r = constant_float(S, vir::Type::F32, zb);
        return;
    }
    double lhs, rhs;
    uint64_t pb = static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c) << 32,
             qb = static_cast<uint64_t>(y.b) | static_cast<uint64_t>(y.c) << 32,
             zb;

    memcpy(&lhs, &pb, 8), memcpy(&rhs, &qb, 8);
    common::FloatResult z = common::float_operate(
        operation, common::FloatFormat::Binary64,
        common::FloatRounding::NearestEven, common::softfloat_of_double(lhs),
        common::softfloat_of_double(rhs));
    if (common::softfloat_is_nan(z.value))
        return;
    double zd = common::softfloat_to_double(z.value);
    memcpy(&zb, &zd, 8);
    *r = constant_float(S, vir::Type::F64, zb);
}

/* fext, ftrunc of a constant */
void float_conversion_fold(State *S, const vir::Insn &in, uint32_t *r)
{
    const vir::Insn &x = S->f->insns[in.a];

    if (x.op != vir::Op::Fconst || !S->is_constant(in.a))
        return;
    uint64_t bits = static_cast<uint64_t>(x.b) | static_cast<uint64_t>(x.c)
                                                     << 32;
    auto fb = static_cast<uint32_t>(bits);
    double d;
    float fl;

    if (in.op == vir::Op::Fext) {
        memcpy(&fl, &fb, 4);
        d = fl;
        if (d != d)
            return; /* (a NaN's payload: left to the instruction) */
        memcpy(&bits, &d, 8);
        *r = constant_float(S, vir::Type::F64, bits);
    } else {
        memcpy(&d, &bits, 8);
        if (d != d)
            return;
        fl = static_cast<float>(common::softfloat_to_double(common::float_round(
            common::FloatFormat::Binary32, common::softfloat_of_double(d))));
        memcpy(&fb, &fl, 4);
        *r = constant_float(S, vir::Type::F32, fb);
    }
}

/* the x86 operator rules (minmax, reassociation, pand with all ones, a shift by a constant
   vector count); q rewritten in place (true), or *r */
bool x86_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int64_t k, k2;

    if (!S->host)
        return false;
    if (minmax_simplify(S, q) || vector_add_reassociate(S, q))
        return true;
    /* pand with all ones: the other operand (a shift by a constant ANDs its mask of the counts
       in range) */
    if (x86_operator_is(S, in.c, "pand")) {
        for (int side = 0; side < 2; side++) {
            uint32_t mask = S->resolve(in.b), kept = S->resolve(in.a);

            if (side)
                mask = S->resolve(in.a), kept = S->resolve(in.b);
            const vir::Insn *ones = &f->insns[mask];

            if (ones->op == vir::Op::Vsplat &&
                value_integer_constant(S, S->resolve(ones->a), &k) && k == -1 &&
                f->insns[kept].type == in.type) {
                *r = kept;
                return false;
            }
        }
    }
    /* a shift by a constant in a vector: by an immediate */
    vir::Insn count = f->insns[in.b];
    uint32_t code = 0;

    if (count.op != vir::Op::Vinsert || count.c ||
        !value_integer_constant(S, S->resolve(count.b), &k))
        return false;
    vir::Insn rest = f->insns[S->resolve(count.a)];
    /* (a count past every lane's width is 255 for the immediate: 0x100000001 is no shift by 1) */
    uint32_t immediate = 255;
    if (k >= 0 && k <= 255)
        immediate = static_cast<uint32_t>(k);
    if (rest.op != vir::Op::Vsplat ||
        !value_integer_constant(S, S->resolve(rest.a), &k2) || k2 ||
        !S->host->x86_shift_immediate_code(in.c, immediate, &code))
        return false;
    use_count_decrement(S, in.b), use_count_increment(S, in.a);
    f->insns[q].b = in.a;
    f->insns[q].c = code;
    return true;
}

bool ext_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    uint32_t x = in.a, K = 1u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags),
             ts = vir::type_size(in.type);
    bool s = in.flags & vir::VirInsnFlagMs;
    vir::Insn xi = f->insns[x];
    uint32_t xs = vir::type_size(xi.type);
    int64_t k;

    if (value_integer_constant(S, x, &k)) {
        auto u = static_cast<uint64_t>(k);

        if (K < 8)
            u &= (1ull << 8 * K) - 1;
        if (s && K < 8 && (u >> (8 * K - 1)) & 1)
            u |= ~0ull << 8 * K;
        *r = constant_integer(S, in.type, static_cast<int64_t>(u));
        return false;
    }
    if (K >= ts &&
        xs == ts) { /* (the whole value: a copy or a plain widening) */
        *r = x;
        return false;
    }
    if (xs == ts) {
        uint32_t extended = value_zero_extended_bytes(S, x);

        if (s)
            extended = value_sign_extended_bytes(S, x);
        if (extended <= K || (s && value_zero_extended_bytes(S, x) < K)) {
            *r = x;
            return false;
        }
    }
    if (xi.op == vir::Op::Ext && vir::type_size(f->insns[xi.a].type) <= ts) {
        uint32_t M = 1u << VIR_INSN_FLAG_WIDTH_LOG2(xi.flags);

        if (K <= M) { /* the low K bytes of x are y's */
            use_count_decrement(S, x), use_count_increment(S, xi.a);
            f->insns[q].a = xi.a;
            return true;
        }
        if (s == !!(xi.flags & vir::VirInsnFlagMs) ||
            !(xi.flags & vir::VirInsnFlagMs)) { /* x's extension is q's */
            use_count_decrement(S, x), use_count_increment(S, xi.a);
            f->insns[q].a = xi.a;
            f->insns[q].flags = xi.flags;
            return true;
        }
    }
    /* a load only q reads: the load extends */
    if (xi.op == vir::Op::Load && !(xi.flags & vir::VirInsnFlagVol) &&
        S->use_counts[x] == 1 && K <= ts &&
        (1u << VIR_INSN_FLAG_WIDTH_LOG2(xi.flags)) == K) {
        uint16_t sign = 0;

        if (s)
            sign = vir::VirInsnFlagMs;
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
        S->use_counts[x] == 1 &&
        (1u << VIR_INSN_FLAG_WIDTH_LOG2(xi.flags)) < K &&
        (s || !(xi.flags & vir::VirInsnFlagMs))) {
        uint32_t extended = value_zero_extended_bytes(S, x);

        if (s)
            extended = value_sign_extended_bytes(S, x);
        if (extended <= K) {
            f->insns[x].type = in.type;
            *r = x;
        }
    }
    return false;
}

bool trunc_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    uint32_t x = in.a;
    vir::Insn xi = f->insns[x];
    int64_t k;

    if (value_integer_constant(S, x, &k)) {
        *r = constant_integer(S, vir::Type::I32,
                              static_cast<int64_t>(static_cast<uint32_t>(k)));
        return false;
    }
    if (xi.op == vir::Op::Ext && f->insns[xi.a].type == vir::Type::I32 &&
        VIR_INSN_FLAG_WIDTH_LOG2(xi.flags) >= 2) {
        *r = xi.a;
        return false;
    }
    if (xi.op == vir::Op::Ext &&
        f->insns[xi.a].type ==
            vir::Type::I32) { /* a narrower extension, in i32 */
        use_count_decrement(S, x), use_count_increment(S, xi.a);
        f->insns[q] = vir::Insn{.op = vir::Op::Ext,
                                .type = vir::Type::I32,
                                .flags = xi.flags,
                                .a = xi.a,
                                .b = 0,
                                .c = 0};
        return true;
    }
    if (xi.op == vir::Op::Ext &&
        VIR_INSN_FLAG_WIDTH_LOG2(xi.flags) >=
            2) { /* trunc of a widening of the low half */
        use_count_decrement(S, x), use_count_increment(S, xi.a);
        f->insns[q].a = xi.a;
        return true;
    }
    if (xi.op == vir::Op::Load && !(xi.flags & vir::VirInsnFlagVol) &&
        S->use_counts[x] == 1 && VIR_INSN_FLAG_WIDTH_LOG2(xi.flags) <= 2) {
        f->insns[x].type = vir::Type::I32;
        if (VIR_INSN_FLAG_WIDTH_LOG2(xi.flags) == 2)
            f->insns[x].flags &= static_cast<uint16_t>(~vir::VirInsnFlagMs);
        *r = x;
    }
    return false;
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

bool icmp_simplify(State *S, const vir::Insn &in, uint32_t *r)
{
    const vir::Function *f = S->f;
    int64_t k, k2;
    uint32_t cc = in.flags & 15;

    if (value_integer_constant(S, in.a, &k) &&
        value_integer_constant(S, in.b, &k2)) {
        *r =
            constant_integer(S, vir::Type::I32,
                             compare_constants(cc, f->insns[in.a].type, k, k2));
        return false;
    }
    /* a stack slot's address is never null (an address inside it, up to one past its end:
       another addend may wrap to 0) */
    if ((cc == 0 /* eq */ || cc == 1 /* ne */) &&
        ((slot_address_inside(f, in.a) && value_integer_constant(S, in.b, &k) &&
          !k) ||
         (slot_address_inside(f, in.b) && value_integer_constant(S, in.a, &k) &&
          !k))) {
        *r = constant_integer(S, vir::Type::I32, cc == 1);
        return false;
    }
    /* a value that is 0 or 1 is its own comparison with zero (an unordered float comparison's
       result too, as it is) */
    if (cc == 1 /* ne */ && value_integer_constant(S, in.b, &k) && !k &&
        f->insns[in.a].type == vir::Type::I32 && value_is_boolean(S, in.a, 4))
        *r = in.a;
    return false;
}

bool shift_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int64_t k, j = 0, width = 64;

    if (!value_integer_constant(S, in.b, &k))
        return false;
    if (!k) {
        *r = in.a;
        return false;
    }
    /* two shifts the same way by constants are one */
    vir::Insn inner = f->insns[S->resolve(in.a)];

    if (in.type == vir::Type::I32)
        width = 32;
    if (inner.op != in.op || inner.type != in.type ||
        !value_integer_constant(S, S->resolve(inner.b), &j) || j < 0 || k < 0 ||
        j >= width || k >= width || j + k >= width)
        return false;
    uint32_t value = S->resolve(inner.a);
    uint32_t count = constant_integer(S, in.type, j + k);

    if (!count)
        return false;
    use_count_decrement(S, in.a), use_count_decrement(S, in.b);
    use_count_increment(S, value), use_count_increment(S, count);
    f->insns[q].a = value;
    f->insns[q].b = count;
    /* nsw, nuw, exact: what both shifts promised (an exact outer shift over a plain inner one
       says nothing about the bits the inner one dropped) */
    f->insns[q].flags = static_cast<uint16_t>(in.flags & inner.flags);
    return true;
}

bool ptradd_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int64_t k, k2;

    if (!value_integer_constant(S, in.b, &k))
        return false;
    if (!k) {
        *r = in.a;
        return false;
    }
    vir::Insn a = f->insns[in.a];
    if (a.op == vir::Op::Slotaddr &&
        S->is_constant(in.a)) { /* $s+k2 + k: $s+(k2+k) */
        k2 = static_cast<int64_t>(
            (static_cast<uint64_t>(a.b) | static_cast<uint64_t>(a.c) << 32) +
            static_cast<uint64_t>(k));
        /* (an addend no lowering places stays a ptradd: to-vir's bound) */
        if (k2 < INT32_MIN / 2 || k2 > INT32_MAX / 2)
            return false;
        *r = constant_make(
            S, vir::Op::Slotaddr, vir::Type::Ptr, a.a,
            static_cast<uint32_t>(k2),
            static_cast<uint32_t>(static_cast<uint64_t>(k2) >> 32));
        return false;
    }
    if (a.op == vir::Op::Ptradd && !S->is_constant(in.a) &&
        value_integer_constant(S, a.b, &k2)) {
        uint32_t y = a.a, c = constant_integer(
                              S, vir::Type::I64,
                              static_cast<int64_t>(static_cast<uint64_t>(k) +
                                                   static_cast<uint64_t>(k2)));

        if (!c)
            return false;
        use_count_decrement(S, in.a), use_count_increment(S, y);
        f->insns[q].a = y, f->insns[q].b = c;
        return true;
    }
    return false;
}

/* c1 + c2 overflows type t (i32 or i64), signed or unsigned */
bool constant_sum_overflows(vir::Type t, int64_t c1, int64_t c2, bool is_signed)
{
    if (t == vir::Type::I32) {
        if (is_signed) {
            int32_t r;
            return __builtin_add_overflow(static_cast<int32_t>(c1),
                                          static_cast<int32_t>(c2), &r);
        }
        uint32_t r;
        return __builtin_add_overflow(static_cast<uint32_t>(c1),
                                      static_cast<uint32_t>(c2), &r);
    }
    if (is_signed) {
        int64_t r;
        return __builtin_add_overflow(c1, c2, &r);
    }
    uint64_t r;
    return __builtin_add_overflow(static_cast<uint64_t>(c1),
                                  static_cast<uint64_t>(c2), &r);
}

/* q = (x + c1) + c2 with the inner sum of one use: x + (c1 + c2), one addition.  A no-overflow
   promise survives only when both additions had it and c1 + c2 does not overflow itself
   (x + c1 and then + c2 not overflowing says nothing about x + (c1 + c2) then) */
bool add_chain_simplify(State *S, uint32_t q, const vir::Insn &in)
{
    vir::Function *f = S->f;
    int64_t k, j;

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !value_integer_constant(S, in.b, &k) || S->is_constant(in.a))
        return false;
    vir::Insn inner = f->insns[in.a];

    if (inner.op != vir::Op::Add || inner.type != in.type ||
        S->use_counts[in.a] != 1 || !value_integer_constant(S, inner.b, &j))
        return false;
    uint32_t sum =
        constant_integer(S, in.type,
                         static_cast<int64_t>(static_cast<uint64_t>(j) +
                                              static_cast<uint64_t>(k)));
    if (!sum)
        return false;
    auto keep = static_cast<uint16_t>(in.flags & inner.flags);
    if (constant_sum_overflows(in.type, j, k, true))
        keep &= static_cast<uint16_t>(~vir::VirInsnFlagNsw);
    if (constant_sum_overflows(in.type, j, k, false))
        keep &= static_cast<uint16_t>(~vir::VirInsnFlagNuw);
    use_count_decrement(S, in.a), use_count_decrement(S, in.b);
    use_count_increment(S, inner.a), use_count_increment(S, sum);
    f->insns[q].a = inner.a;
    f->insns[q].b = sum;
    f->insns[q].flags = keep;
    return true;
}

/* two integer constants of add sub and or xor shl mul: what became constant only here (an
   inlined argument; the walker folded the rest) */
bool integer_fold(State *S, const vir::Insn &in, uint32_t *r)
{
    int64_t k, k2;

    if ((in.op != vir::Op::Add && in.op != vir::Op::Sub &&
         in.op != vir::Op::And && in.op != vir::Op::Or &&
         in.op != vir::Op::Xor && in.op != vir::Op::Shl &&
         in.op != vir::Op::Mul) ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        !value_integer_constant(S, in.a, &k) ||
        !value_integer_constant(S, in.b, &k2))
        return false;
    common::IntegerOperation operation;

    switch (in.op) {
    case vir::Op::Add:
        operation = common::IntegerOperation::Add;
        break;
    case vir::Op::Sub:
        operation = common::IntegerOperation::Subtract;
        break;
    case vir::Op::And:
        operation = common::IntegerOperation::And;
        break;
    case vir::Op::Or:
        operation = common::IntegerOperation::Or;
        break;
    case vir::Op::Mul:
        operation = common::IntegerOperation::Multiply;
        break;
    case vir::Op::Shl:
        operation = common::IntegerOperation::ShiftLeft;
        k2 &= 8 * vir::type_size(in.type) -
              1; /* (VIR's shl reads its count modulo the width) */
        break;
    default:
        operation = common::IntegerOperation::Xor;
        break;
    }
    common::IntegerType type{.bits = 8 * vir::type_size(in.type),
                             .is_signed = false};
    auto v = static_cast<uint64_t>(
        common::integer_operate(operation, type, k, k2).value);

    *r = constant_integer(S, in.type, static_cast<int64_t>(v));
    return true;
}

} // namespace

/* q rewritten in place (true), or the value that replaces it in *r (q itself: none) */
bool insn_simplify(State *S, uint32_t q, uint32_t *r)
{
    vir::Function *f = S->f;
    vir::Insn in = f->insns[q];
    int64_t k, k2;

    *r = q;
    if (opcode_is_commutative(in.op) && value_integer_constant(S, in.a, &k) &&
        !value_integer_constant(S, in.b, &k2)) {
        f->insns[q].a = in.b,
        f->insns[q].b = in.a; /* the constant second (an immediate) */
        in = f->insns[q];
    }
    if (integer_fold(S, in, r)) {
        if (!*r)
            *r = q;
        return false;
    }
    bool rewritten = false;
    switch (in.op) {
    case vir::Op::I2p:
    case vir::Op::
        P2i: { /* a pointer and its address as an integer are the same bits */
        if (in.op == vir::Op::I2p && f->insns[in.a].type == vir::Type::Ptr) {
            *r = in.a;
            break;
        }
        vir::Op inverse = vir::Op::I2p;

        if (in.op == vir::Op::I2p)
            inverse = vir::Op::P2i;
        if (f->insns[in.a].op == inverse)
            *r = f->insns[in.a].a;
        break;
    }
    case vir::Op::
        Store: { /* only the low bytes go to memory: not their extension, nor a
                              truncation to more */
        vir::Insn xi = f->insns[in.b];

        if (!S->is_constant(in.b) &&
            ((xi.op == vir::Op::Ext &&
              VIR_INSN_FLAG_WIDTH_LOG2(xi.flags) >=
                  VIR_INSN_FLAG_WIDTH_LOG2(in.flags)) ||
             (xi.op == vir::Op::Trunc &&
              VIR_INSN_FLAG_WIDTH_LOG2(in.flags) <= 2))) {
            use_count_decrement(S, in.b), use_count_increment(S, xi.a);
            f->insns[q].b = xi.a;
            rewritten = true;
        } else if (!S->is_constant(in.b) && xi.op == vir::Op::And &&
                   VIR_INSN_FLAG_WIDTH_LOG2(in.flags) < 3 &&
                   value_integer_constant(S, xi.b, &k)) {
            /* a mask that keeps every stored bit: the store takes the unmasked value (then
               the extension under it goes, above) */
            uint64_t stored =
                (UINT64_C(1) << (8u << VIR_INSN_FLAG_WIDTH_LOG2(in.flags))) - 1;

            if ((static_cast<uint64_t>(k) & stored) == stored) {
                use_count_decrement(S, in.b), use_count_increment(S, xi.a);
                f->insns[q].b = xi.a;
                rewritten = true;
            }
        }
        break;
    }
    case vir::Op::Icmp:
        icmp_simplify(S, in, r);
        break;
    case vir::Op::Select: {
        /* c ? 1 : 0 and c ? 0 : 1 are comparisons of c with zero (c itself when it is 0 or 1
           already) */
        if (in.type != vir::Type::I32 || !value_integer_constant(S, in.b, &k) ||
            !value_integer_constant(S, in.c, &k2) || (k | k2) != 1 ||
            (k & k2) != 0 || f->insns[in.a].type != vir::Type::I32)
            break;
        if (k && value_is_boolean(S, in.a, 4)) {
            *r = in.a;
            break;
        }
        uint32_t zero = constant_integer(S, vir::Type::I32, 0);

        if (!zero)
            break;
        use_count_decrement(S, in.b), use_count_decrement(S, in.c);
        use_count_increment(S, zero);
        f->insns[q] = vir::Insn{.op = vir::Op::Icmp,
                                .type = vir::Type::I32,
                                .flags = static_cast<uint16_t>(k != 0),
                                .a = in.a,
                                .b = zero,
                                .c = 0};
        rewritten = true;
        break;
    }
    case vir::Op::X86:
        rewritten = x86_simplify(S, q, r);
        break;
    case vir::Op::Ext:
        rewritten = ext_simplify(S, q, r);
        break;
    case vir::Op::Trunc:
        rewritten = trunc_simplify(S, q, r);
        break;
    /* (in a fenv function each of these rounds and may raise at run time: SPEC 7.3) */
    case vir::Op::S2f:
    case vir::Op::U2f:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            integer_to_float_fold(S, in, r);
        break;
    case vir::Op::Fadd:
    case vir::Op::Fsub:
    case vir::Op::Fmul:
    case vir::Op::Fdiv:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_arithmetic_fold(S, in, r);
        break;
    case vir::Op::Fext:
    case vir::Op::Ftrunc:
        if (!(f->flags & vir::VirFunctionFlagFenv))
            float_conversion_fold(S, in, r);
        break;
    case vir::Op::Add:
    case vir::Op::Sub:
    case vir::Op::Or:
    case vir::Op::Xor:
    case vir::Op::Ashr:
        if (value_integer_constant(S, in.b, &k) && !k)
            *r = in.a;
        else if (in.op == vir::Op::Add)
            rewritten = add_chain_simplify(S, q, in);
        break;
    case vir::Op::Shl:
    case vir::Op::Lshr:
        rewritten = shift_simplify(S, q, r);
        break;
    case vir::Op::Mul:
        if (value_integer_constant(S, in.b, &k) && k == 1)
            *r = in.a;
        else if (value_integer_constant(S, in.b, &k) && !k)
            *r = in.b; /* (a 128-bit product's zero high halves) */
        break;
    case vir::Op::And: {
        if (!value_integer_constant(S, in.b, &k))
            break;
        if (k == -1 || (in.type == vir::Type::I32 &&
                        static_cast<uint32_t>(k) == 0xffffffffu)) {
            *r = in.a;
            break;
        }
        uint32_t z = value_zero_extended_bytes(S, in.a);
        auto mask = static_cast<uint64_t>(k);

        if (k > 0 && !(mask & (mask + 1)) && z < 8 &&
            mask >= (1ull << 8 * z) - 1)
            *r = in.a; /* the mask keeps every bit that can be set */
        break;
    }
    case vir::Op::Ptradd:
        rewritten = ptradd_simplify(S, q, r);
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
           op == vir::Op::Smulhi;
}

} // namespace vir::simplify
