/*
 * x86-operators: rules on VIR's x86 operators (Op::X86, the SSE/AVX intrinsics), a target-only
 * VIR pass (doc/PLAN-vir-passes.md: a target's passes live in arch/<cpu>/vir/, as rows of their
 * own; the shared passes never see a target's opcodes).  On a canonical function, after the
 * first simplify row, which folded the constants they read:
 *
 *   - a < b ? a : b and b < a ? a : b of float lanes, a strict compare whose mask chooses
 *     between the values it compares: minps a, b and maxps a, b, whose second operand is the
 *     result where the two are equal or unordered, as the choice's (Skia's min and max);
 *   - x < y ? x : y and the like of integer lanes, signed or unsigned, whatever the compare is
 *     made of, chosen in one operator or as y ^ ((x ^ y) & (x < y)) (the C front end's
 *     elementwise max and min): pmin or pmax of them (all but unsigned bytes and signed words need SSE4.1);
 *   - x + (y - z) as (x + y) - z, integer lanes: the sum takes y from memory and the
 *     difference z, with no register for y - z (Stockfish's accumulator updates fit the 16
 *     vector registers); z's load moves behind the sum when it is right before it;
 *   - pand with all ones: the other operand;
 *   - a sum, a difference, por or pxor with zeros: the other operand;
 *   - a shift by a constant count in a vector: by an immediate; by 0: what it shifts;
 *   - movq (64 bits to a vector's low lane, the high one unspecified) of a vector's low lane:
 *     that vector (an operator on 8-byte vectors reading another's result);
 *   - the low 64 bits of (x, y, x, x), two floats joined (vir/pass/slot-promotion.cpp): of
 *     unpcklps x, y;
 *   - the lanes chosen by a mask register that is a compare of a vector of all-ones and
 *     all-zero lanes with zero (_mm512_test_epi32_mask of a compare's result, then a masked
 *     blend: how Skia's stages choose): by that vector's bits, one vpternlogd; and such a
 *     compare whose result is lanes again: the vector it compares;
 *   - two vectors of dwords made words by a pack each and then joined (Skia's stages of 16
 *     lanes): one pack of both and a vpermq, not four and a vinsertf128;
 *   - an f64 copied to both halves where only the low one is read: itself (movq);
 *   - a broadcast of a constant: a constant vector; of a float's bits: of the float;
 *   - x ^ x, and zeros shifted: zeros; the high half of x and then zeros, or zeros and then the low
 *     half (shufps with a vector of zeros): x shifted by 8 bytes (_mm_srli_si128);
 *   - x + 2^31, 64 bits (half of a fixed-point number): x - -2^31, whose constant is an immediate;
 *     x - 2^31 the same way;
 *   - and, or, xor of a float's bits, for a float (copysign, a sign flipped by a bit): in the
 *     vector registers.
 *
 * What the rewrites leave unused goes through vir::dead_values_remove.
 */
module;

#include <utility>
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>

module codegen;

import :internal;
import :x64_lowering;
import :builder;

extern "C++" {

namespace codegen
{

namespace
{

struct Operators {
    vir::Function *f{};
    uint32_t *uses{}; /* f->scratch: uses per value */
    bool sse41 = false;
    uint32_t replaced_count = 0;
    std::array<std::array<uint32_t, 2>, 256>
        replaced{}; /* (value, its replacement) */
    uint32_t moved_count = 0;
    std::array<uint32_t, 64>
        moved{}; /* loads that go behind the instruction after them */
};

/* q's readers read v; false when no more fit, and q stays */
bool replace(Operators &operators, uint32_t q, uint32_t v)
{
    if (operators.replaced_count >= operators.replaced.size())
        return false;
    operators.replaced[operators.replaced_count++] = {q, v};
    return true;
}

/* v's block, vir::BLOCK_NONE for a constant (a canonical function's blocks hold consecutive
   ranges in block order) */
uint32_t block_of(const vir::Function *f, uint32_t v)
{
    uint32_t low = 0, high = f->block_count;

    if (v < f->constant_count)
        return vir::BLOCK_NONE;
    while (high - low > 1) {
        uint32_t middle = low + (high - low) / 2;

        if (f->blocks[middle].first <= v)
            low = middle;
        else
            high = middle;
    }
    return low;
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *k)
{
    const vir::Insn *in = &f->insns[v];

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

/* v's instruction when it is the x86 operator named, in a block; else nullptr */
const vir::Insn *x86_operator(const Operators &operators, uint32_t v,
                              const char *named)
{
    const vir::Insn *in = &operators.f->insns[v];

    if (in->op != vir::Op::X86 || v < operators.f->constant_count ||
        !x64_x86_operator_is(in->c, named))
        return nullptr;
    return in;
}

/* v's instruction when it is the bitwise `op` of vectors, VIR's or the x86 operator named */
const vir::Insn *lanes_bitwise(const vir::Function *f, uint32_t v, vir::Op op,
                               const char *named)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op == op && vir::type_is_vector(in.type)) ||
        (in.op == vir::Op::X86 && x64_x86_operator_is(in.c, named)))
        return &in;
    return nullptr;
}

void use_moved(Operators &operators, uint32_t from, uint32_t to)
{
    operators.uses[from]--;
    operators.uses[to]++;
}

/* the value whose bits v is */
uint32_t bits_of(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    return v;
}

bool float_minmax_combine(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn in = f->insns[q];

    if (in.op != vir::Op::Vbitsel)
        return false;
    const uint32_t mask = bits_of(f, in.a);
    const vir::Insn compare = f->insns[mask];
    uint32_t less = 0, less_double = 0;
    if (compare.op != vir::Op::X86 || compare.type != in.type ||
        !x64_operator_with_immediate("cmpps", 1, &less) ||
        !x64_operator_with_immediate("cmppd", 1, &less_double) ||
        (compare.c != less && compare.c != less_double))
        return false;
    const char *mnemonic = nullptr;
    uint32_t first = compare.a, second = compare.b;
    if (bits_of(f, in.b) == bits_of(f, first) &&
        bits_of(f, in.c) == bits_of(f, second)) {
        mnemonic = "minps";
        if (compare.c == less_double)
            mnemonic = "minpd";
    } else if (bits_of(f, in.b) == bits_of(f, second) &&
               bits_of(f, in.c) == bits_of(f, first)) {
        std::swap(first, second);
        mnemonic = "maxps";
        if (compare.c == less_double)
            mnemonic = "maxpd";
    } else {
        return false;
    }
    if (f->insns[first].type != in.type || f->insns[second].type != in.type)
        return false;
    operators.uses[in.a]--;
    use_moved(operators, in.b, first), use_moved(operators, in.c, second);
    f->insns[q] = {.op = vir::Op::X86,
                   .type = in.type,
                   .a = first,
                   .b = second,
                   .c = x64_x86_operator_code(mnemonic)};
    return true;
}

/* what `in`, a sum, a difference or bits joined, joins with zeros, else 0 (a vector filled with a
   scalar is written `V{} + s`) */
uint32_t joined_with_zeros(const vir::Function *f, const vir::Insn &in)
{
    static constexpr auto either = std::to_array<const char *>(
        {"paddb", "paddw", "paddd", "paddq", "por", "pxor"});
    static constexpr auto second =
        std::to_array<const char *>({"psubb", "psubw", "psubd", "psubq"});
    uint32_t sides = 0;

    if (in.op != vir::Op::X86)
        return 0;
    for (const char *name : either)
        if (x64_x86_operator_is(in.c, name))
            sides = 2;
    for (const char *name : second)
        if (x64_x86_operator_is(in.c, name))
            sides = 1;
    for (uint32_t side = 0; side < sides; side++) {
        uint32_t zeros = in.b, kept = in.a;
        int64_t k = 0;

        if (side)
            zeros = in.a, kept = in.b;
        const vir::Insn &splat = f->insns[bits_of(f, zeros)];
        if (splat.op == vir::Op::Vsplat && integer_constant(f, splat.a, &k) &&
            !k && f->insns[kept].type == in.type)
            return kept;
    }
    return 0;
}

/* ... and through what joins them with zeros */
uint32_t lanes_of(const vir::Function *f, uint32_t v)
{
    v = bits_of(f, v);
    while (const uint32_t kept = joined_with_zeros(f, f->insns[v]))
        v = bits_of(f, kept);
    return v;
}

/* what a mask of integer lanes says: set where a > b (or >=: the greater of equals is either) */
struct LaneOrder {
    uint32_t a = 0, b = 0;
    uint32_t log2 = 0; /* the lanes' size: bytes, words, dwords */
    bool is_unsigned = false;
};

static constexpr auto LANE_GREATER =
    std::to_array<const char *>({"pcmpgtb", "pcmpgtw", "pcmpgtd"});
static constexpr auto LANE_EQUAL =
    std::to_array<const char *>({"pcmpeqb", "pcmpeqw", "pcmpeqd"});
/* [unsigned][log2 of the lane's size] */
static constexpr std::array<std::array<const char *, 3>, 2> LANE_MIN = {
    {{"pminsb", "pminsw", "pminsd"}, {"pminub", "pminuw", "pminud"}}};
static constexpr std::array<std::array<const char *, 3>, 2> LANE_MAX = {
    {{"pmaxsb", "pmaxsw", "pmaxsd"}, {"pmaxub", "pmaxuw", "pmaxud"}}};
static constexpr std::array<uint64_t, 3> LANE_SIGNS = {
    0x8080808080808080, 0x8000800080008000, 0x8000000080000000};

/* v fills its lanes with the 64 bits *k */
bool splat_known(const vir::Function *f, uint32_t v, uint64_t *k)
{
    const vir::Insn &in = f->insns[lanes_of(f, v)];
    int64_t bits = 0;

    if (in.op != vir::Op::Vsplat || vir::type_size(f->insns[in.a].type) != 8 ||
        !integer_constant(f, in.a, &bits))
        return false;
    *k = static_cast<uint64_t>(bits);
    return true;
}

/* v is `pxor kept, k` with k in every 64 bits: kept, else 0 */
uint32_t flipped_by(const vir::Function *f, uint32_t v, uint64_t k)
{
    const vir::Insn *in =
        lanes_bitwise(f, lanes_of(f, v), vir::Op::Xor, "pxor");
    uint64_t known = 0;

    if (!in)
        return 0;
    if (splat_known(f, in->b, &known) && known == k)
        return in->a;
    if (splat_known(f, in->a, &known) && known == k)
        return in->b;
    return 0;
}

/* v holds the same bits as w, both with every lane's sign turned over when `flip` */
bool same_lanes(const vir::Function *f, uint32_t v, uint32_t w, uint64_t flip)
{
    uint64_t k = 0, chosen = 0;

    uint32_t kept = v;
    if (flip)
        kept = flipped_by(f, v, flip);
    if (kept && (flip || lanes_of(f, v) == lanes_of(f, w)))
        return lanes_of(f, kept) == lanes_of(f, w);
    return splat_known(f, v, &k) && splat_known(f, w, &chosen) &&
           k == (chosen ^ flip);
}

bool lane_order(const vir::Function *f, uint32_t mask, LaneOrder *order)
{
    bool negated = false;

    mask = lanes_of(f, mask);
    while (const uint32_t kept = flipped_by(f, mask, ~uint64_t{0})) {
        mask = lanes_of(f, kept);
        negated = !negated;
    }
    const vir::Insn &compare = f->insns[mask];
    if (compare.op == vir::Op::Vicmp && (compare.type == vir::Type::I32x4 ||
                                         compare.type == vir::Type::I16x8)) {
        /* (the vectorizer's) slt sle, sgt sge, ult ule, ugt uge */
        const uint32_t cc = compare.flags & 15;
        if (cc < 2)
            return false;
        *order = {
            .a = compare.a, .b = compare.b, .log2 = 2, .is_unsigned = cc >= 6};
        if (compare.type == vir::Type::I16x8)
            order->log2 = 1;
        if (cc == 2 || cc == 3 || cc == 6 || cc == 7)
            negated = !negated;
        if (negated)
            std::swap(order->a, order->b);
        return true;
    }
    if (compare.op != vir::Op::X86)
        return false;
    bool found = false;
    for (uint32_t w = 0; w < LANE_GREATER.size() && !found; w++) {
        if (x64_x86_operator_is(compare.c, LANE_GREATER[w])) {
            *order = {.a = compare.a, .b = compare.b, .log2 = w};
            found = true;
        }
        if (!x64_x86_operator_is(compare.c, LANE_EQUAL[w]))
            continue;
        /* max(a, b) == a where a >= b, min(a, b) == a where b >= a */
        for (const auto &[extreme, a] : {std::array{compare.a, compare.b},
                                         std::array{compare.b, compare.a}}) {
            const vir::Insn &in = f->insns[lanes_of(f, extreme)];
            if (in.op != vir::Op::X86 || found)
                continue;
            uint32_t b = in.b;
            if (same_lanes(f, in.b, a, 0))
                b = in.a;
            else if (!same_lanes(f, in.a, a, 0))
                continue;
            for (uint32_t u = 0; u < LANE_MAX.size(); u++) {
                if (x64_x86_operator_is(in.c, LANE_MAX[u][w]))
                    *order = {.a = a, .b = b, .log2 = w, .is_unsigned = u != 0};
                else if (x64_x86_operator_is(in.c, LANE_MIN[u][w]))
                    *order = {.a = b, .b = a, .log2 = w, .is_unsigned = u != 0};
                else
                    continue;
                found = true;
            }
        }
    }
    if (found && negated)
        std::swap(order->a, order->b);
    return found;
}

/* integer lanes chosen by which of the two is the greater: pmin or pmax.  An unsigned compare is
   one with the signs turned over or with the maximum (the front end's, by what the CPU has).
   The choice is one or its pieces, y ^ ((x ^ y) & mask) */
bool lane_minmax_combine(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn in = f->insns[q];
    LaneOrder order;
    uint32_t mask = in.a, chosen = in.b, other = in.c;

    if (lanes_bitwise(f, q, vir::Op::Xor, "pxor")) {
        const vir::Insn *masked = lanes_bitwise(f, in.b, vir::Op::And, "pand");
        if (!masked)
            return false;
        const vir::Insn *differ =
            lanes_bitwise(f, masked->a, vir::Op::Xor, "pxor");
        if (!differ)
            return false;
        mask = masked->b;
        other = in.a;
        chosen = differ->a;
        if (chosen == other)
            chosen = differ->b;
        else if (differ->b != other)
            return false;
    } else if (in.op != vir::Op::Vbitsel) {
        return false;
    }
    if (!lane_order(f, mask, &order))
        return false;
    const char *mnemonic = nullptr;
    for (const uint64_t flip : {uint64_t{0}, LANE_SIGNS[order.log2]}) {
        const bool is_unsigned = order.is_unsigned || flip;

        if (mnemonic || (order.is_unsigned && flip))
            continue;
        if (same_lanes(f, order.a, chosen, flip) &&
            same_lanes(f, order.b, other, flip))
            mnemonic = LANE_MAX[size_t{is_unsigned}][order.log2];
        else if (same_lanes(f, order.a, other, flip) &&
                 same_lanes(f, order.b, chosen, flip))
            mnemonic = LANE_MIN[size_t{is_unsigned}][order.log2];
        /* (SSE2 has those of unsigned bytes and signed words) */
        if (mnemonic && !operators.sse41 &&
            order.log2 != static_cast<uint32_t>(!is_unsigned))
            return false;
    }
    if (!mnemonic)
        return false;
    if (in.op == vir::Op::Vbitsel) {
        operators.uses[in.a]--;
    } else {
        use_moved(operators, in.a, chosen);
        use_moved(operators, in.b, other);
    }
    f->insns[q] = {.op = vir::Op::X86,
                   .type = in.type,
                   .a = chosen,
                   .b = other,
                   .c = x64_x86_operator_code(mnemonic)};
    return true;
}

bool add_reassociate(Operators &operators, uint32_t q)
{
    static constexpr auto adds =
        std::to_array<const char *>({"paddb", "paddw", "paddd", "paddq"});
    static constexpr auto subs =
        std::to_array<const char *>({"psubb", "psubw", "psubd", "psubq"});
    vir::Function *f = operators.f;
    vir::Insn in = f->insns[q];
    int width = -1;

    for (int w = 0; w < 4; w++)
        if (x64_x86_operator_is(in.c, adds[static_cast<size_t>(w)]))
            width = w;
    if (width < 0)
        return false;
    for (int side = 0; side < 2; side++) {
        uint32_t d = in.b, x = in.a;

        if (side)
            d = in.a, x = in.b;
        vir::Insn *difference = &f->insns[d];
        uint32_t block = block_of(operators.f, d);

        if (difference->op != vir::Op::X86 ||
            !x64_x86_operator_is(difference->c,
                                 subs[static_cast<size_t>(width)]) ||
            difference->type != in.type || d == x || d < f->constant_count ||
            block != block_of(operators.f, q) || operators.uses[d] != 1)
            continue;
        /* x before the difference: a constant, from another block (which then dominates it), a
           parameter or earlier in its block */
        bool before = block_of(operators.f, x) != block ||
                      f->insns[x].op == vir::Op::Bparam || x < d;
        if (!before)
            continue;
        uint32_t y = difference->a, z = difference->b;

        difference->c = x64_x86_operator_code(adds[static_cast<size_t>(width)]);
        difference->a = x;
        difference->b = y;
        f->insns[q].c = x64_x86_operator_code(subs[static_cast<size_t>(width)]);
        f->insns[q].a = d;
        f->insns[q].b = z;
        /* load y, load z, sum, difference: z's load goes behind the sum, so that each load is
           next to its only user, which takes it as a memory operand */
        if (f->insns[z].op == vir::Op::Load &&
            !(f->insns[z].flags & vir::VirInsnFlagVol) &&
            operators.uses[z] == 1 && z + 1 == d && d + 1 == q &&
            block_of(operators.f, z) == block && operators.moved_count < 64)
            operators.moved[operators.moved_count++] = z;
        return true;
    }
    return false;
}

/* the same of VIR's own sums and differences of integer lanes, which the intrinsics' definitions in C and C++ are made
   of */
bool lanes_reassociate(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn in = f->insns[q];
    if (in.op != vir::Op::Add || !vir::type_is_vector(in.type))
        return false;
    const uint32_t block = block_of(f, q);
    for (const auto &[d, x] :
         {std::array{in.b, in.a}, std::array{in.a, in.b}}) {
        const vir::Insn difference = f->insns[d];
        if (difference.op != vir::Op::Sub || d == x || operators.uses[d] != 1 ||
            block_of(f, d) != block)
            continue;
        const vir::Insn sum = {
            .op = vir::Op::Add, .type = in.type, .a = x, .b = difference.a};
        const vir::Insn left = {
            .op = vir::Op::Sub, .type = in.type, .a = d, .b = difference.b};
        if (block_of(f, x) != block || f->insns[x].op == vir::Op::Bparam ||
            x < d) {
            f->insns[d] = sum;
            f->insns[q] = left;
            return true;
        }
        /* x is another type's view of a value from before the difference: the view is made first */
        const vir::Insn view = f->insns[x];
        if (view.op != vir::Op::Bitcast || operators.uses[x] != 1 ||
            (block_of(f, view.a) == block &&
             f->insns[view.a].op != vir::Op::Bparam && view.a > d))
            continue;
        f->insns[d] = view;
        f->insns[x] = sum;
        f->insns[x].a = d;
        f->insns[q] = left;
        f->insns[q].a = x;
        return true;
    }
    return false;
}

/* v is a splat of a constant integer, of any width: what each 8 bytes of it hold */
bool splat_bits(const vir::Function *f, uint32_t v, uint64_t *bits)
{
    const vir::Insn &splat = f->insns[bits_of(f, v)];
    int64_t k = 0;

    if (splat.op != vir::Op::Vsplat || !integer_constant(f, splat.a, &k))
        return false;
    *bits = static_cast<uint64_t>(k);
    for (uint32_t width = 8 * vir::type_lane_size(splat.type); width < 64;
         width *= 2) {
        *bits &= (uint64_t{1} << width) - 1;
        *bits |= *bits << width;
    }
    return true;
}

/* v's lanes are shifted down by a constant, zeros above: no bit out of `mask`, which every 8
   bytes of a vector hold, is set */
bool within_mask(const vir::Function *f, uint32_t v, uint64_t mask)
{
    const vir::Insn &in = f->insns[bits_of(f, v)];
    const uint32_t count = in.c >> 16 & 0xff;
    uint64_t left = 0;

    if (in.op != vir::Op::X86 || !(in.c & X64X86Shift))
        return false;
    const uint32_t name = in.c & 0xfffu;
    if (x64_x86_operator_is(name, "psrlw") && count < 16)
        left = (uint64_t{0xffff} >> count) * 0x0001000100010001;
    else if (x64_x86_operator_is(name, "psrld") && count < 32)
        left = (uint64_t{0xffffffff} >> count) * 0x0000000100000001;
    else if (x64_x86_operator_is(name, "psrlq") && count < 64)
        left = ~uint64_t{0} >> count;
    else
        return false;
    return !(left & ~mask);
}

/* pand or a vector's `and` with all ones, or with all that a shift leaves: the other operand (a shift by a constant
   ANDs its mask of the counts in range) */
bool all_ones_and(Operators &operators, uint32_t q)
{
    const vir::Function *f = operators.f;
    const vir::Insn &in = f->insns[q];
    uint64_t bits = 0;

    if (in.op == vir::Op::X86 && !x64_x86_operator_is(in.c, "pand"))
        return false;
    for (int side = 0; side < 2; side++) {
        uint32_t mask = in.b, kept = in.a;

        if (side)
            mask = in.a, kept = in.b;
        if (f->insns[kept].type == in.type && splat_bits(f, mask, &bits) &&
            (bits == UINT64_MAX || within_mask(f, kept, bits))) {
            return replace(operators, q, kept);
        }
    }
    return false;
}

/* a sum, a difference or bits joined with zeros: the other operand (above) */
bool zeros_joined(Operators &operators, uint32_t q)
{
    const uint32_t kept = joined_with_zeros(operators.f, operators.f->insns[q]);
    return kept && replace(operators, q, kept);
}

/* a shift of a vector's lanes by an immediate of 0, or lanes picked in their
   own order: what it shifts.  A shift that leaves no bit: x ^ x */
bool immediate_decides(Operators &operators, uint32_t q)
{
    struct LogicalShift {
        const char *mnemonic;
        uint32_t limit; /* the count that leaves nothing */
    };
    static constexpr auto shifts = std::to_array<LogicalShift>({
        {.mnemonic = "psllw", .limit = 16},
        {.mnemonic = "pslld", .limit = 32},
        {.mnemonic = "psllq", .limit = 64},
        {.mnemonic = "psrlw", .limit = 16},
        {.mnemonic = "psrld", .limit = 32},
        {.mnemonic = "psrlq", .limit = 64},
        {.mnemonic = "pslldq", .limit = 16},
        {.mnemonic = "psrldq", .limit = 16},
    });
    vir::Insn &in = operators.f->insns[q];
    const uint32_t name = in.c & 0xfffU;
    const uint32_t immediate = in.c >> 16 & 0xff;

    if (in.c & X64X86Table || operators.f->insns[in.a].type != in.type)
        return false;
    if (!(in.c & X64X86Shift)) {
        const bool picks = x64_x86_operator_is(name, "pshufd") ||
                           x64_x86_operator_is(name, "pshuflw") ||
                           x64_x86_operator_is(name, "pshufhw");
        return picks && in.c & X64X86Immediate && immediate == 0xe4 &&
               replace(operators, q, in.a);
    }
    if (!immediate)
        return replace(operators, q, in.a);
    for (const LogicalShift &shift : shifts)
        if (immediate >= shift.limit &&
            x64_x86_operator_is(name, shift.mnemonic)) {
            in.c = x64_x86_operator_code("pxor");
            in.b = in.a;
            return true;
        }
    return false;
}

/* a shift by a constant in a vector: by an immediate */
bool shift_immediate(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn in = f->insns[q];
    const vir::Insn &count = f->insns[bits_of(f, in.b)];
    int64_t k = 0, k2 = 0;
    uint32_t code = 0;

    vir::Insn rest = {};
    if (count.op == vir::Op::Vconst) {
        /* (vector-constants made one of it) */
        const uint32_t *words = &f->extra[count.a];
        k = static_cast<int64_t>(words[0] | uint64_t{words[1]} << 32);
    } else if (count.op == vir::Op::Vinsert && !count.c &&
               integer_constant(f, count.b, &k))
        rest = f->insns[count.a];
    else if (count.op != vir::Op::Vsplat || !integer_constant(f, count.a, &k) ||
             k)
        return false; /* (a splat of 0 is a count of 0) */
    /* (a count past every lane's width is 255 for the immediate: 0x100000001 is no shift by 1) */
    uint32_t immediate = 255;
    if (k >= 0 && k <= 255)
        immediate = static_cast<uint32_t>(k);
    if ((count.op == vir::Op::Vinsert &&
         (rest.op != vir::Op::Vsplat || !integer_constant(f, rest.a, &k2) ||
          k2)) ||
        !x64_x86_shift_immediate_code(in.c, immediate, &code))
        return false;
    use_moved(operators, in.b, in.a);
    f->insns[q].b = in.a;
    f->insns[q].c = code;
    immediate_decides(operators, q);
    return true;
}

/* a broadcast of a float's bits as an integer (_mm512_set1_ps): of the float, which is in a
   vector register or in memory already */
bool float_broadcast(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn &in = f->insns[q];
    const vir::Insn &bits = f->insns[in.a];
    const char *mnemonic = nullptr;

    if (bits.op != vir::Op::Bitcast || in.a != in.b)
        return false;
    const vir::Type from = f->insns[bits.a].type;
    if (from == vir::Type::F32 && x64_x86_operator_is(in.c, "pbroadcastd"))
        mnemonic = "broadcastss";
    else if (from == vir::Type::F64 && x64_x86_operator_is(in.c, "pbroadcastq"))
        mnemonic = "broadcastsd";
    if (!mnemonic)
        return false;
    const uint32_t value = bits.a;
    use_moved(operators, in.a, value);
    use_moved(operators, in.b, value);
    in.a = in.b = value;
    in.c = x64_x86_operator_code(mnemonic);
    return true;
}

/* a broadcast of the low bits of a wider integer: of the integer, whose load may then be its memory operand */
bool truncated_broadcast(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn &in = f->insns[q];
    const vir::Insn &low = f->insns[in.a];

    if (low.op != vir::Op::Trunc || in.a != in.b ||
        (!x64_x86_operator_is(in.c, "pbroadcastd") &&
         !x64_x86_operator_is(in.c, "pbroadcastw") &&
         !x64_x86_operator_is(in.c, "pbroadcastb")))
        return false;
    const uint32_t value = low.a;
    use_moved(operators, in.a, value);
    use_moved(operators, in.b, value);
    in.a = in.b = value;
    return true;
}

/* movq of a vextract of lane 0, through bitcasts: the vector itself */
bool low_lane_reenter(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn in = f->insns[q];

    if (!x64_x86_operator_is(in.c, "movq"))
        return false;
    uint32_t v = in.a;
    while (f->insns[v].op == vir::Op::Bitcast &&
           !vir::type_is_vector(f->insns[v].type) &&
           !vir::type_is_vector(f->insns[f->insns[v].a].type))
        v = f->insns[v].a;
    if (f->insns[v].op != vir::Op::Vextract || f->insns[v].b ||
        vir::type_size(f->insns[v].type) != 8)
        return false;
    v = f->insns[v].a;
    while (f->insns[v].op == vir::Op::Bitcast && f->insns[v].type != in.type)
        v = f->insns[v].a;
    if (f->insns[v].type != in.type)
        return false;
    return replace(operators, q, v);
}

/* q reads lane 0, 8 bytes, of vinsert (vsplat x), y, 1: the insert is unpcklps of the two */
bool floats_join(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn &in = f->insns[q];

    if (in.op != vir::Op::Vextract || in.b || vir::type_size(in.type) != 8)
        return false;
    uint32_t v = in.a;
    while (f->insns[v].op == vir::Op::Bitcast && operators.uses[v] == 1)
        v = f->insns[v].a;
    vir::Insn &insert = f->insns[v];
    if (insert.op != vir::Op::Vinsert || insert.type != vir::Type::F32x4 ||
        insert.c != 1 || operators.uses[v] != 1)
        return false;
    const vir::Insn &splat = f->insns[insert.a];
    /* (two constants are one, which is loaded) */
    if (splat.op != vir::Op::Vsplat ||
        (splat.a < f->constant_count && insert.b < f->constant_count))
        return false;
    operators.uses[splat.a]++;
    operators.uses[insert.a]--;
    insert = {.op = vir::Op::X86,
              .type = insert.type,
              .a = splat.a,
              .b = insert.b,
              .c = x64_x86_operator_code("unpcklps")};
    return true;
}

/* an operation of one or two vectors whose upper lanes come from their upper lanes alone, and which
   no number there can stop */
bool is_lanewise(vir::Op op)
{
    return op == vir::Op::Fadd || op == vir::Op::Fsub || op == vir::Op::Fmul ||
           op == vir::Op::Fmin || op == vir::Op::Fmax;
}

/* 8 bytes copied to both halves of a vector of which only the low half is read (a lane of two
   floats that travel as one f64): there they are already.  high: per value, whether its high half
   may be read */
uint32_t splats_low(vir::Function *f, uint32_t *high)
{
    uint32_t changed = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        high[v] = 0;
    /* (backwards, so a conversion's readers are seen first; the operand of a branch, and of
       anything that is no lane, is read whole) */
    for (uint32_t b = f->block_count; b-- > 0;)
        for (uint32_t i = f->blocks[b].first + f->blocks[b].insn_count;
             i-- > f->blocks[b].first;) {
            const vir::Insn &in = f->insns[i];
            if (in.op == vir::Op::Vextract &&
                (in.b + 1) * vir::type_size(in.type) <= 8)
                continue;
            if (in.op == vir::Op::Vinsert && in.c &&
                vir::type_size(in.type) == 16 &&
                vir::type_size(vir::type_element(in.type)) == 8)
                continue; /* (the high half is the one replaced) */
            if (in.op == vir::Op::Bitcast && vir::type_is_vector(in.type)) {
                high[in.a] |= high[i];
                continue;
            }
            if (is_lanewise(in.op) && vir::type_size(in.type) == 16 &&
                !(f->flags & vir::VirFunctionFlagFenv)) {
                high[in.a] |= high[i];
                high[in.b] |= high[i];
                continue;
            }
            vir::Insn copy = in;
            vir::OperandIterator it = vir::operand_iterator(f, &copy, false);
            for (const uint32_t *p = nullptr;
                 (p = vir::operand_iterator_next(&it));)
                high[*p] = 1;
        }
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t i = f->blocks[b].first;
             i < f->blocks[b].first + f->blocks[b].insn_count; i++) {
            vir::Insn &in = f->insns[i];
            if (in.op != vir::Op::Vsplat || in.type != vir::Type::F64x2 ||
                high[i] || in.a < f->constant_count)
                continue;
            in = {.op = vir::Op::X86,
                  .type = in.type,
                  .a = in.a,
                  .b = in.a,
                  .c = x64_x86_operator_code("movq")};
            changed++;
        }
    return changed;
}

/* x86 instruction `in` is mnemonic `is`, its immediate (a compare's predicate) aside */
bool is_compare(const vir::Insn &in, const char *is)
{
    return x64_x86_operator_is(in.c & 0xffffU & ~uint32_t{X64X86Immediate}, is);
}

/* the dword lanes of v are all ones or all zero, each: a compare's result, or such ones joined */
bool lanes_whole(const vir::Function *f, uint32_t v, uint32_t depth)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (!depth)
        return false;
    switch (in.op) {
    case vir::Op::Bitcast:
        return vir::type_is_vector(f->insns[in.a].type) &&
               lanes_whole(f, in.a, depth - 1);
    case vir::Op::Vsplat:
        return integer_constant(f, in.a, &k) &&
               (!k || k == -1 ||
                (k == UINT32_MAX && vir::type_size(f->insns[in.a].type) == 4));
    case vir::Op::And:
    case vir::Op::Or:
    case vir::Op::Xor:
        return lanes_whole(f, in.a, depth - 1) &&
               lanes_whole(f, in.b, depth - 1);
    case vir::Op::X86:
        break;
    default:
        return false;
    }
    if (!vir::type_is_vector(in.type) ||
        vir::type_size(f->insns[in.a].type) != vir::type_size(in.type))
        return false;
    for (const char *compare :
         {"cmpps", "pcmpd", "pcmpud", "pcmpeqd", "pcmpgtd"})
        if (is_compare(in, compare))
            return true;
    for (const char *join : {"pand", "por", "pxor"})
        if (x64_x86_operator_is(in.c, join))
            return lanes_whole(f, in.a, depth - 1) &&
                   lanes_whole(f, in.b, depth - 1);
    return false;
}

/* a vector of whole lanes whose lanes are set where those of v are not zero, or 0: v itself, or
   what v has some bits of (the sign alone, vpmovd2m's) */
uint32_t lanes_set(const vir::Function *f, uint32_t v, vir::Type type)
{
    uint64_t bits_kept = UINT64_MAX; /* of each 8 bytes, by all masks so far */
    for (uint32_t depth = 0; depth < 8; depth++) {
        const vir::Insn &in = f->insns[v];
        if (in.type == type && lanes_whole(f, v, 8))
            return v;
        const bool joined =
            in.op == vir::Op::And ||
            (in.op == vir::Op::X86 && x64_x86_operator_is(in.c, "pand"));
        if (!joined)
            return 0;
        uint32_t kept = 0;
        if (in.a == in.b)
            kept = in.a;
        for (const auto &[mask, other] :
             {std::array{in.a, in.b}, std::array{in.b, in.a}}) {
            uint64_t bits = 0;
            if (splat_bits(f, mask, &bits)) {
                kept = other;
                bits_kept &= bits;
                break;
            }
        }
        if (!kept || !(bits_kept & UINT32_MAX) || !(bits_kept >> 32))
            return 0;
        v = kept;
    }
    return 0;
}

/* compare is one of dwords with zero, equal or not, of what lanes_set knows: that vector */
uint32_t lanes_compared(const vir::Function *f, const vir::Insn &compare,
                        bool *equal)
{
    int64_t k = 0;

    if (compare.op != vir::Op::X86 ||
        (!is_compare(compare, "pcmpd") && !is_compare(compare, "pcmpud")))
        return 0;
    const uint32_t predicate = compare.c >> 16 & 0xff;
    const vir::Insn &zero = f->insns[compare.b];
    if ((predicate != 0 && predicate != 4) || zero.op != vir::Op::Vsplat ||
        !integer_constant(f, zero.a, &k) || k)
        return 0;
    *equal = !predicate;
    return lanes_set(f, compare.a, f->insns[compare.a].type);
}

/* lanes that are not zero, as lanes, of whole lanes: themselves */
bool lanes_again(Operators &operators, uint32_t q)
{
    const vir::Insn &in = operators.f->insns[q];
    bool equal = false;

    if (!vir::type_is_vector(in.type))
        return false;
    const uint32_t lanes = lanes_compared(operators.f, in, &equal);
    if (!lanes || equal || operators.f->insns[lanes].type != in.type)
        return false;
    return replace(operators, q, lanes);
}

/* v is a vector of zeros */
bool is_zero_vector(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    const vir::Insn &lane = f->insns[in.a];

    return in.op == vir::Op::Vsplat &&
           (lane.op == vir::Op::Iconst || lane.op == vir::Op::Fconst) &&
           !lane.b && !lane.c;
}

/* one half of x and one of zeros (shufps $78): x shifted by 8 bytes */
bool half_shift(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn &in = f->insns[q];
    constexpr uint32_t swapped =
        0x4e; /* the high half of a, the low one of b */
    uint32_t code = 0;

    if (!(in.c & X64X86Immediate) || (in.c >> 16 & 0xff) != swapped ||
        vir::type_size(in.type) != 16 ||
        !x64_x86_operator_is(in.c & (X64X86Immediate - 1), "shufps"))
        return false;
    uint32_t kept = in.a;
    const char *shift = "psrldq";
    if (is_zero_vector(f, in.a)) {
        kept = in.b;
        shift = "pslldq";
    } else if (!is_zero_vector(f, in.b)) {
        return false;
    }
    x64_operator_by_count(shift, 8, &code);
    in.a = in.b = kept;
    in.c = code;
    return true;
}

/* every bit of vector v is set: a constant, or zeros compared for being equal */
bool is_all_ones(const vir::Function *f, uint32_t v)
{
    while (f->insns[v].op == vir::Op::Bitcast)
        v = f->insns[v].a;
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if (in.op == vir::Op::Vsplat)
        return integer_constant(f, in.a, &k) && k == -1;
    return in.op == vir::Op::X86 && (in.c & X64X86Immediate) &&
           (in.c >> 16 & 0xff) == 0 &&
           (is_compare(in, "cmpps") || is_compare(in, "cmppd")) &&
           is_zero_vector(f, in.a) && is_zero_vector(f, in.b);
}

/* a gather by a mask of all ones loads every lane, and a blend by one takes them all */
bool all_ones_masked(Operators &operators, uint32_t q)
{
    vir::Insn &in = operators.f->insns[q];

    if (in.op == vir::Op::X86GatherMask) {
        if (!is_all_ones(operators.f, in.c))
            return false;
        operators.uses[in.c]--;
        in.op = vir::Op::X86Gather;
        in.c = 0;
        return true;
    }
    return in.op == vir::Op::X86Dot &&
           (in.flags &
            (vir::VirInsnFlagDotBlend | vir::VirInsnFlagDotBlendPd)) &&
           is_all_ones(operators.f, in.c) && replace(operators, q, in.b);
}

/* v is the one-operand x86 operator `named` with that immediate, read `uses` times: its operand,
   else 0 */
uint32_t unary_operand(const Operators &operators, uint32_t v,
                       const char *named, uint32_t immediate, uint32_t uses)
{
    const vir::Insn &in = operators.f->insns[v];
    uint32_t code = 0;

    if (in.op != vir::Op::X86 || !(in.c & X64X86Unary) ||
        operators.uses[v] != uses ||
        !x64_unary_operator_with_immediate(named, immediate, &code) ||
        in.c != code)
        return 0;
    return in.a;
}

/* v is the low half of a pack of x with itself, as vpermq gathers it: the pack, else 0.  All three
   are read here alone (by both operands of what has one) */
uint32_t packed_half(const Operators &operators, uint32_t v)
{
    uint32_t pack = unary_operand(operators, v, "extractf128", 0, 1);

    if (pack)
        pack = unary_operand(operators, pack, "permq", 0x08, 2);
    if (!pack || operators.uses[pack] != 2)
        return 0;
    const vir::Insn &in = operators.f->insns[pack];
    if (in.a == in.b)
        for (const char *named :
             {"packusdw", "packssdw", "packuswb", "packsswb"})
            if (x86_operator(operators, pack, named))
                return pack;
    return 0;
}

/* two halves packed apart and joined: one pack of both, its qwords put in order */
bool packs_join(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn *insert = &f->insns[q];
    uint32_t code = 0;

    if (insert->op != vir::Op::X86 || !(insert->c & X64X86Immediate) ||
        vir::type_size(insert->type) != 32 ||
        !x64_operator_with_immediate("insertf128", 1, &code) ||
        insert->c != code)
        return false;
    const uint32_t low = packed_half(operators, insert->a),
                   high = packed_half(operators, insert->b);
    if (!low || !high || low == high || f->insns[low].c != f->insns[high].c ||
        f->insns[low].type != f->insns[high].type ||
        block_of(f, low) != block_of(f, high) ||
        !x64_unary_operator_with_immediate("permq", 0xd8, &code))
        return false;
    /* (the later one is behind what both read; the counts of what is unused now stay) */
    const uint32_t both = std::max(low, high);
    const uint32_t x = f->insns[low].a, y = f->insns[high].a;
    f->insns[both].a = x;
    f->insns[both].b = y;
    operators.uses[x]++;
    operators.uses[y]++;
    operators.uses[both] += 2;
    f->insns[q].a = f->insns[q].b = both;
    f->insns[q].c = code;
    return true;
}

/* a blend by a mask register's bits (above) */
bool blend_by_lanes(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn &in = f->insns[q];
    int64_t k = 0;

    if (in.op != vir::Op::X86Dot ||
        !(in.flags &
          (vir::VirInsnFlagDotMaskBlendPs | vir::VirInsnFlagDotMaskBlendD)) ||
        (in.flags & vir::VirInsnFlagDotLanes))
        return false;
    uint32_t mask = in.c;
    while (true) {
        /* (the 16 bits through the types of the source) */
        const vir::Insn &from = f->insns[mask];
        const bool low_bits = from.op == vir::Op::And &&
                              integer_constant(f, from.b, &k) &&
                              (k & 0xffff) == 0xffff;
        /* (an ext of 8 bits clears lanes 8 to 15) */
        const bool widened =
            from.op == vir::Op::Ext && vir::insn_width_log2(from.flags) >= 1;
        if (!low_bits && from.op != vir::Op::Trunc && !widened)
            break;
        mask = from.a;
    }
    const vir::Insn &compare = f->insns[mask];
    bool equal = false;
    const uint32_t lanes = lanes_compared(f, compare, &equal);
    if (!lanes || compare.type != vir::Type::I32 ||
        f->insns[lanes].type != in.type)
        return false;
    uint32_t set = in.b, clear = in.a;
    if (equal)
        std::swap(set, clear);
    use_moved(operators, in.c, lanes);
    in = {.op = vir::Op::Vbitsel,
          .type = in.type,
          .a = lanes,
          .b = set,
          .c = clear};
    return true;
}

/* load z's address is the ptradd right before it, used by it alone: it moves along (the
   lowering folds a ptradd into the access right after it) */
bool address_goes_along(const Operators &operators, uint32_t z)
{
    const vir::Function *f = operators.f;
    uint32_t a = f->insns[z].a;

    return a + 1 == z && a >= f->constant_count &&
           f->insns[a].op == vir::Op::Ptradd && operators.uses[a] == 1 &&
           block_of(f, a) == block_of(f, z);
}

/* operand t of instruction q is a sum (or product) that a loop carries and q is its next value:
   `t = x * y + t`, t not read again in q's block */
bool operand_is_carried(const Operators &operators, uint32_t q, uint32_t t)
{
    vir::Function *f = operators.f;

    if (f->insns[t].op != vir::Op::Bparam)
        return false;
    const vir::Block &header = f->blocks[block_of(f, t)],
                     &here = f->blocks[block_of(f, q)];
    const uint32_t place = t - header.first;
    bool carried = false;

    for (uint32_t i = 0; i < header.predecessor_count && !carried; i++) {
        const uint32_t p = f->extra[header.predecessor_first + i];
        const vir::Insn &jump =
            f->insns[f->blocks[p].first + f->blocks[p].insn_count - 1];

        carried = jump.op == vir::Op::Br && f->extra[jump.c + place] == q;
    }
    if (!carried)
        return false;
    for (uint32_t v = q + 1; v < here.first + here.insn_count; v++) {

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            if (*o == t)
                return false;
    }
    return true;
}

/* what q computes is stored where load came from: a sum in memory, which hoist-loop-loads may make
   one that the loop carries */
bool goes_back_to(const vir::Function *f, uint32_t q, uint32_t load)
{
    const vir::Block &here = f->blocks[block_of(f, q)];

    for (uint32_t v = q + 1; v < here.first + here.insn_count; v++)
        if (f->insns[v].op == vir::Op::Store && f->insns[v].b == q)
            return f->insns[v].a == f->insns[load].a;
    return false;
}

} // namespace

/* a scalar floating-point add or multiply whose second operand dies here and whose first lives
   on (a hoisted constant): the operands trade places, so the tied first operand is the one that
   dies and no copy is needed (x86's two-address form overwrites it).  A load stays second: it
   folds into the instruction as its memory operand, and one that is first goes second: the
   result would else have the load's register, and the other operand a copy there.  A sum that a
   loop carries is first, also when the loop's exit reads it too: the new one is then in the
   register the next round reads. */
bool commutative_swap(Operators &operators, uint32_t q)
{
    vir::Insn &in = operators.f->insns[q];

    if ((in.op != vir::Op::Fadd && in.op != vir::Op::Fmul) ||
        vir::type_is_vector(in.type) || in.b < operators.f->constant_count)
        return false;
    if (operand_is_carried(operators, q, in.a))
        return false;
    if (operand_is_carried(operators, q, in.b)) {
        std::swap(in.a, in.b);
        return true;
    }
    const vir::Function *f = operators.f;
    if (f->insns[in.a].op == vir::Op::Load && operators.uses[in.a] == 1 &&
        f->insns[in.b].op != vir::Op::Load &&
        block_of(f, in.a) == block_of(f, q) && !goes_back_to(f, q, in.a)) {
        std::swap(in.a, in.b);
        return true;
    }
    if (operators.uses[in.b] != 1 ||
        operators.f->insns[in.b].op == vir::Op::Load ||
        (in.a >= operators.f->constant_count && operators.uses[in.a] < 2))
        return false;
    std::swap(in.a, in.b);
    return true;
}

/* lane 0 of a vector right in front of its lane 1 */
static bool low_lane_first(const vir::Function *f, const vir::Block &b,
                           uint32_t q)
{
    if (q + 1 >= b.first + b.insn_count)
        return false;
    const vir::Insn &low = f->insns[q], &high = f->insns[q + 1];
    return low.op == vir::Op::Vextract && high.op == vir::Op::Vextract &&
           !low.b && high.b && low.a == high.a && low.type == high.type;
}

/* ... the other way round, so that the vector can end at lane 0, which then is its register
   and no copy; how many pairs */
static uint32_t low_lanes_last(vir::Function *f)
{
    uint32_t pairs = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            here = here || low_lane_first(f, old, q);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            if (low_lane_first(f, old, q)) {
                ed.copy(q + 1);
                ed.copy(q);
                q++;
                pairs++;
            } else {
                ed.copy(q);
            }
        }
    }
    if (pairs)
        ed.finish();
    return pairs;
}

/* in is zeros whatever it reads: x ^ x, or that shifted */
static bool zeros_made(const vir::Function *f, const vir::Insn &in)
{
    const vir::Insn *made = &in;
    while ((made->op == vir::Op::X86 && (made->c & X64X86Shift)) ||
           (made->op == vir::Op::Bitcast && made != &in))
        made = &f->insns[made->a];
    if (made->op == vir::Op::Vsplat)
        return made != &in && !f->insns[made->a].b && !f->insns[made->a].c &&
               (f->insns[made->a].op == vir::Op::Iconst ||
                f->insns[made->a].op == vir::Op::Fconst);
    return made->op == vir::Op::X86 && made->a == made->b &&
           x64_x86_operator_is(made->c, "pxor");
}

/* a broadcast's result when what it copies is a constant, or zeros: 8 bytes of it */
static bool broadcast_known(const vir::Function *f, const vir::Insn &in,
                            uint64_t *lanes)
{
    const vir::Insn &from = f->insns[in.a];

    if (vir::type_size(in.type) == 16 && zeros_made(f, in)) {
        *lanes = 0;
        return true;
    }
    if (in.op != vir::Op::X86 ||
        (from.op != vir::Op::Iconst && from.op != vir::Op::Fconst) ||
        vir::type_size(from.type) > 8)
        return false;
    uint32_t bytes = 0;
    if (x64_x86_operator_is(in.c, "broadcastss") ||
        x64_x86_operator_is(in.c, "pbroadcastd"))
        bytes = 4;
    else if (x64_x86_operator_is(in.c, "broadcastsd"))
        bytes = 8;
    else if (x64_x86_operator_is(in.c, "pbroadcastw"))
        bytes = 2;
    else if (x64_x86_operator_is(in.c, "pbroadcastb"))
        bytes = 1;
    if (!bytes || bytes > vir::type_size(from.type))
        return false;
    *lanes = uint64_t{from.b} | uint64_t{from.c} << 32;
    for (uint32_t bits = 8 * bytes; bits < 64; bits *= 2) {
        *lanes &= (uint64_t{1} << bits) - 1;
        *lanes |= *lanes << bits;
    }
    return true;
}

/* the broadcasts of constants as constant vectors; how many */
static uint32_t constants_broadcast(vir::Function *f)
{
    uint32_t made = 0;
    uint64_t lanes = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            here = here || broadcast_known(f, f->insns[q], &lanes);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            const vir::Insn in = f->insns[q];
            if (!broadcast_known(f, in, &lanes)) {
                ed.copy(q);
                continue;
            }
            const uint32_t k =
                ed.insert({.op = vir::Op::Iconst,
                           .type = vir::Type::I64,
                           .b = static_cast<uint32_t>(lanes),
                           .c = static_cast<uint32_t>(lanes >> 32)},
                          q);
            ed.replace(
                q,
                ed.insert({.op = vir::Op::Vsplat, .type = in.type, .a = k}, q));
            made++;
        }
    }
    if (made)
        ed.finish();
    return made;
}

/* x + 2^31 or x - 2^31 in 64 bits: the one constant that is an immediate only once negated */
static bool adds_half(const vir::Function *f, const vir::Insn &in)
{
    int64_t k = 0;
    return (in.op == vir::Op::Add || in.op == vir::Op::Sub) &&
           in.type == vir::Type::I64 && integer_constant(f, in.b, &k) &&
           k == int64_t{1} << 31;
}

/* the sums of 2^31 as differences of -2^31, and the reverse; how many */
static uint32_t halves_subtract(vir::Function *f)
{
    uint32_t made = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            here = here || adds_half(f, f->insns[q]);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            const vir::Insn in = f->insns[q];
            if (!adds_half(f, in)) {
                ed.copy(q);
                continue;
            }
            const uint32_t k = ed.insert({.op = vir::Op::Iconst,
                                          .type = vir::Type::I64,
                                          .b = uint32_t{1} << 31,
                                          .c = UINT32_MAX},
                                         q);
            vir::Op op = vir::Op::Sub;
            if (in.op == vir::Op::Sub)
                op = vir::Op::Add;
            /* (no nsw: it says nothing of the other operation) */
            ed.replace(
                q,
                ed.insert({.op = op, .type = vir::Type::I64, .a = in.a, .b = k},
                          q));
            made++;
        }
    }
    if (made)
        ed.finish();
    return made;
}

/* v, an integer read once, joins bits (and, or, xor) of which some are a float's */
static bool joins_float_bits(const vir::Function *f, const uint32_t *uses,
                             uint32_t v, uint32_t depth)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::And && in.op != vir::Op::Or &&
         in.op != vir::Op::Xor) ||
        vir::type_is_vector(in.type) || uses[v] != 1 || !depth)
        return false;
    for (const uint32_t o : {in.a, in.b})
        if ((f->insns[o].op == vir::Op::Bitcast && o >= f->constant_count) ||
            joins_float_bits(f, uses, o, depth - 1))
            return true;
    return false;
}

static constexpr uint32_t FLOAT_BITS_DEPTH = 3; /* (copysign's is two) */

/* the bits v in the low lane of a vector, for the reader q */
static uint32_t float_bits_make(vir::Function *f, vir::Editor &ed,
                                const uint32_t *uses, uint32_t v,
                                uint32_t depth, uint32_t q)
{
    const vir::Insn in = f->insns[v];
    vir::Type lanes = vir::Type::F64x2, scalar = vir::Type::F64;

    if (in.type == vir::Type::I32) {
        lanes = vir::Type::F32x4;
        scalar = vir::Type::F32;
    }
    if (joins_float_bits(f, uses, v, depth)) {
        const uint32_t a = float_bits_make(f, ed, uses, in.a, depth - 1, q),
                       b = float_bits_make(f, ed, uses, in.b, depth - 1, q);
        const char *name = "pxor";

        if (in.op == vir::Op::And)
            name = "pand";
        else if (in.op == vir::Op::Or)
            name = "por";
        return ed.insert({.op = vir::Op::X86,
                          .type = lanes,
                          .a = a,
                          .b = b,
                          .c = x64_x86_operator_code(name)},
                         q);
    }
    if (in.op == vir::Op::Iconst) {
        vir::Type integers = vir::Type::I64x2;

        if (in.type == vir::Type::I32)
            integers = vir::Type::I32x4;
        const uint32_t splat =
            ed.insert({.op = vir::Op::Vsplat, .type = integers, .a = v}, q);
        return ed.insert({.op = vir::Op::Bitcast, .type = lanes, .a = splat},
                         q);
    }
    uint32_t from = in.a;
    if (in.op != vir::Op::Bitcast)
        from = ed.insert({.op = vir::Op::Bitcast, .type = scalar, .a = v}, q);
    return ed.insert({.op = vir::Op::X86,
                      .type = lanes,
                      .a = from,
                      .b = from,
                      .c = x64_x86_operator_code("movq")},
                     q);
}

/* a float made of bits joined with a float's (copysign, a sign flipped by a bit) is joined in the
   vector registers it goes from and to: a move between the two kinds of register is 3 cycles or
   more, each way.  How many */
static uint32_t float_bits_join(vir::Function *f, uint32_t *uses)
{
    uint32_t made = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);

    for (uint32_t v = 0; v < f->insn_count; v++)
        uses[v] = 0;
    for (uint32_t b = 0; b < block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++) {
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                uses[*o]++;
        }
    const auto is_joined = [&](const vir::Insn &in) {
        return in.op == vir::Op::Bitcast &&
               (in.type == vir::Type::F64 || in.type == vir::Type::F32) &&
               joins_float_bits(f, uses, in.a, FLOAT_BITS_DEPTH);
    };
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            here = here || is_joined(f->insns[q]);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            const vir::Insn in = f->insns[q];
            if (!is_joined(in)) {
                ed.copy(q);
                continue;
            }
            const uint32_t lanes =
                float_bits_make(f, ed, uses, in.a, FLOAT_BITS_DEPTH, q);
            ed.replace(q, ed.insert({.op = vir::Op::Vextract,
                                     .type = in.type,
                                     .a = lanes,
                                     .b = 0},
                                    q));
            made++;
        }
    }
    if (made && ed.finish())
        vir::dead_values_remove(f);
    return made;
}

/* a constant offset from a symbol that the code reaches without the GOT: symbol+offset(%rip) is
   one address, as %fs:symbol@TPOFF+offset.  Through the GOT each offset would load the symbol's address again.  (16 MB: how
   far from a symbol the small code model may reach, clang's limit too) */
static bool symbol_offset(cc::Unit *c, const vir::Function *f,
                          const vir::Insn &in, int64_t *offset)
{
    constexpr int64_t OFFSET_END = int64_t{16} << 20;
    int64_t k = 0;

    /* (@symbol + 0 is an address made in front of a loop on purpose: address-clone.cpp) */
    if (in.op != vir::Op::Ptradd || !integer_constant(f, in.b, &k) || !k)
        return false;
    const vir::Insn &symbol = f->insns[in.a];
    if (symbol.op != vir::Op::Symaddr)
        return false;
    /* (a thread-local's is an operand in %fs, vir_is_direct_operand) */
    const bool is_thread = reference_kind(symbol.a) == CodegenReferenceTlsLe &&
                           !target_is_windows(c);
    if (!is_thread && (reference_kind(symbol.a) >= CodegenReferenceTlsLe ||
                       codegen_symbol_needs_got(c, symbol.a)))
        return false;
    const int64_t from = x64_vir_constant_bits(&symbol);
    if (from < 0 || from >= OFFSET_END || k < -OFFSET_END || k >= OFFSET_END)
        return false;
    *offset = from + k;
    return *offset >= 0 && *offset < OFFSET_END;
}

/* those sums as the symbol's address with an addend; how many */
static uint32_t symbols_offset(cc::Unit *c, vir::Function *f)
{
    uint32_t made = 0;
    int64_t offset = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        bool here = false;

        for (uint32_t q = old.first; q < old.first + old.insn_count; q++)
            here = here || symbol_offset(c, f, f->insns[q], &offset);
        if (!here)
            continue;
        ed.block_restart(b);
        for (uint32_t q = old.first; q < old.first + old.insn_count; q++) {
            const vir::Insn in = f->insns[q];
            if (!symbol_offset(c, f, in, &offset)) {
                ed.copy(q);
                continue;
            }
            ed.replace(q, ed.insert({.op = vir::Op::Symaddr,
                                     .type = vir::Type::Ptr,
                                     .a = f->insns[in.a].a,
                                     .b = static_cast<uint32_t>(offset),
                                     .c = 0},
                                    q));
            made++;
        }
    }
    if (made)
        ed.finish();
    return made;
}

/* one instruction for what several compute (above) */
static bool operators_combine(vir::Function *f, bool sse41, uint64_t *changes)
{
    Operators operators{.f = f, .uses = f->scratch, .sse41 = sse41};
    uint32_t changed = splats_low(f, f->scratch);

    for (uint32_t v = 0; v < f->insn_count; v++)
        operators.uses[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++) {

            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                operators.uses[*o]++;
        }
    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (floats_join(operators, q) || packs_join(operators, q) ||
            blend_by_lanes(operators, q) || all_ones_masked(operators, q) ||
            float_minmax_combine(operators, q) ||
            lane_minmax_combine(operators, q))
            changed++;
    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (f->insns[q].op == vir::Op::And &&
            vir::type_is_vector(f->insns[q].type)) {
            if (all_ones_and(operators, q))
                changed++;
        } else if (f->insns[q].op == vir::Op::Add) {
            if (lanes_reassociate(operators, q))
                changed++;
        } else if (f->insns[q].op == vir::Op::X86 &&
                   (add_reassociate(operators, q) ||
                    all_ones_and(operators, q) || zeros_joined(operators, q) ||
                    shift_immediate(operators, q) || half_shift(operators, q) ||
                    immediate_decides(operators, q) ||
                    low_lane_reenter(operators, q) ||
                    lanes_again(operators, q) ||
                    float_broadcast(operators, q) ||
                    truncated_broadcast(operators, q)))
            changed++;
    if (!vir::cfg_build(
            f)) /* (commutative_swap asks who goes to a loop's header) */
        return changed;
    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (commutative_swap(operators, q))
            changed++;
    if (!changed)
        return false;
    *changes += changed;
    if (operators.replaced_count || operators.moved_count) {
        vir::Editor ed(f);
        /* each moved load's block and whether its address goes along, taken before a
           block_restart moves a block's start (block_of reads the starts) */
        std::array<uint32_t, 64> moved_block;
        std::array<bool, 64> moved_along;

        for (uint32_t i = 0; i < operators.moved_count; i++) {
            moved_block[i] = block_of(operators.f, operators.moved[i]);
            moved_along[i] = address_goes_along(operators, operators.moved[i]);
        }
        for (uint32_t i = 0; i < operators.moved_count; i++) {
            uint32_t b = moved_block[i];
            bool again =
                false; /* (a block with two moved loads is rebuilt once) */

            for (uint32_t j = 0; j < i; j++)
                again = again || moved_block[j] == b;
            if (again)
                continue;
            const vir::Block old = f->blocks[b];

            ed.block_restart(b);
            for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
                bool load_moved = false, behind = false, along = false;

                for (uint32_t j = i; j < operators.moved_count; j++) {
                    uint32_t load = operators.moved[j];

                    load_moved = load_moved || load == v ||
                                 (moved_along[j] && load - 1 == v);
                    if (load + 1 == v) {
                        behind = true;
                        along = moved_along[j];
                    }
                }
                if (load_moved)
                    continue;
                ed.copy(v);
                if (along)
                    ed.copy(v - 2);
                if (behind)
                    ed.copy(v - 1);
            }
        }
        /* (after the copies: a copy maps its value to the copy, which would hide the
           replacement; a replaced value now resolves through its replacement's copy) */
        for (uint32_t i = 0; i < operators.replaced_count; i++)
            ed.replace(operators.replaced[i][0], operators.replaced[i][1]);
        if (!ed.finish())
            return true;
    }
    vir::dead_values_remove(f);
    return true;
}

/* the pass (pass-table.cpp's x86-operators row); whether it changed f */
bool x64_vir_operators_combine(cc::Unit *c, vir::Function *f, bool sse41,
                               uint64_t *changes)
{
    const uint32_t constants = constants_broadcast(f);
    const uint32_t floats = float_bits_join(f, f->scratch);
    const bool combined = operators_combine(f, sse41, changes);
    const uint32_t lanes = low_lanes_last(f);
    const uint32_t halves = halves_subtract(f);
    const uint32_t symbols = symbols_offset(c, f);

    *changes += constants + floats + lanes + halves + symbols;
    return combined || constants || floats || lanes || halves || symbols;
}
} // namespace codegen

} // extern "C++"
