/*
 * x86-operators: rules on VIR's x86 operators (Op::X86, the SSE/AVX intrinsics), a target-only
 * VIR pass (doc/PLAN-vir-passes.md: a target's passes live in arch/<cpu>/vir/, as rows of their
 * own; the shared passes never see a target's opcodes).  On a canonical function, after the
 * first simplify row, which folded the constants they read:
 *
 *   - y ^ ((x ^ y) & (a > b)), words, {a, b} = {x, y}: pmaxsw or pminsw (the front end's
 *     elementwise max and min, _mm_max_epi16);
 *   - x + (y - z) as (x + y) - z, integer lanes: the sum takes y from memory and the
 *     difference z, with no register for y - z (Stockfish's accumulator updates fit the 16
 *     vector registers); z's load moves behind the sum when it is right before it;
 *   - pand with all ones: the other operand;
 *   - a shift by a constant count in a vector: by an immediate;
 *   - movq (64 bits to a vector's low lane, the high one unspecified) of a vector's low lane:
 *     that vector (an operator on 8-byte vectors reading another's result);
 *   - the low 64 bits of (x, y, x, x), two floats joined (vir/pass/pair-loads.cpp): of
 *     unpcklps x, y.
 *
 * What the rewrites leave unused goes through vir::dead_values_remove.
 */
#include <array>
#include "lowering-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "../../../codegen/vir/pass-table.h"
namespace codegen
{

namespace
{

struct Operators {
    vir::Function *f;
    uint32_t *uses; /* f->scratch: uses per value */
    uint32_t replaced_count = 0;
    std::array<std::array<uint32_t, 2>, 256>
        replaced; /* (value, its replacement) */
    uint32_t moved_count = 0;
    std::array<uint32_t, 64>
        moved; /* loads that go behind the instruction after them */
};

/* v's block, VIR_BLOCK_NONE for a constant (a canonical function's blocks hold consecutive
   ranges in block order) */
uint32_t block_of(const vir::Function *f, uint32_t v)
{
    uint32_t low = 0, high = f->block_count;

    if (v < f->constant_count)
        return VIR_BLOCK_NONE;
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

void use_moved(Operators &operators, uint32_t from, uint32_t to)
{
    operators.uses[from]--;
    operators.uses[to]++;
}

bool minmax_combine(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn in = f->insns[q];

    if (!x64_x86_operator_is(in.c, "pxor"))
        return false;
    uint32_t y = in.a;
    const vir::Insn *chosen = x86_operator(operators, in.b, "pand");

    if (!chosen)
        return false;
    const vir::Insn *differ = x86_operator(operators, chosen->a, "pxor");
    const vir::Insn *greater = x86_operator(operators, chosen->b, "pcmpgtw");

    if (!differ || !greater)
        return false;
    uint32_t x = differ->a, other = differ->b;

    if (x == y)
        x = other;
    else if (other != y)
        return false;
    const char *mnemonic = nullptr;

    if (greater->a == x && greater->b == y)
        mnemonic = "pmaxsw";
    else if (greater->a == y && greater->b == x)
        mnemonic = "pminsw";
    else
        return false;
    use_moved(operators, in.a, x), use_moved(operators, in.b, y);
    f->insns[q].a = x;
    f->insns[q].b = y;
    f->insns[q].c = x64_x86_operator_code(mnemonic);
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

/* pand with all ones: the other operand (a shift by a constant ANDs its mask of the counts in
   range) */
bool all_ones_and(Operators &operators, uint32_t q)
{
    const vir::Function *f = operators.f;
    const vir::Insn &in = f->insns[q];
    int64_t k = 0;

    if (!x64_x86_operator_is(in.c, "pand") || operators.replaced_count == 64)
        return false;
    for (int side = 0; side < 2; side++) {
        uint32_t mask = in.b, kept = in.a;

        if (side)
            mask = in.a, kept = in.b;
        const vir::Insn &ones = f->insns[mask];

        if (ones.op == vir::Op::Vsplat && integer_constant(f, ones.a, &k) &&
            k == -1 && f->insns[kept].type == in.type) {
            operators.replaced[operators.replaced_count++] = {q, kept};
            return true;
        }
    }
    return false;
}

/* a shift by a constant in a vector: by an immediate */
bool shift_immediate(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    vir::Insn in = f->insns[q];
    const vir::Insn &count = f->insns[in.b];
    int64_t k = 0, k2 = 0;
    uint32_t code = 0;

    if (count.op != vir::Op::Vinsert || count.c ||
        !integer_constant(f, count.b, &k))
        return false;
    const vir::Insn &rest = f->insns[count.a];
    /* (a count past every lane's width is 255 for the immediate: 0x100000001 is no shift by 1) */
    uint32_t immediate = 255;
    if (k >= 0 && k <= 255)
        immediate = static_cast<uint32_t>(k);
    if (rest.op != vir::Op::Vsplat || !integer_constant(f, rest.a, &k2) || k2 ||
        !x64_x86_shift_immediate_code(in.c, immediate, &code))
        return false;
    use_moved(operators, in.b, in.a);
    f->insns[q].b = in.a;
    f->insns[q].c = code;
    return true;
}

/* movq of a vextract of lane 0, through bitcasts: the vector itself */
bool low_lane_reenter(Operators &operators, uint32_t q)
{
    vir::Function *f = operators.f;
    const vir::Insn in = f->insns[q];

    if (!x64_x86_operator_is(in.c, "movq") ||
        operators.replaced_count == operators.replaced.size())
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
    operators.replaced[operators.replaced_count++] = {q, v};
    return true;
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
    if (splat.op != vir::Op::Vsplat || splat.a < f->constant_count ||
        insert.b < f->constant_count)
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

} // namespace

/* a scalar floating-point add or multiply whose second operand dies here and whose first lives
   on (a hoisted constant): the operands trade places, so the tied first operand is the one that
   dies and no copy is needed (x86's two-address form overwrites it).  A load stays second: it
   folds into the instruction as its memory operand. */
bool commutative_swap(Operators &operators, uint32_t q)
{
    vir::Insn &in = operators.f->insns[q];

    if ((in.op != vir::Op::Fadd && in.op != vir::Op::Fmul) ||
        vir::type_is_vector(in.type) || in.b < operators.f->constant_count ||
        operators.uses[in.b] != 1 ||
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

/* one instruction for what several compute (above) */
static bool operators_combine(vir::Function *f, uint64_t *changes)
{
    Operators operators{.f = f, .uses = f->scratch};
    uint32_t changed = 0;

    for (uint32_t v = 0; v < f->insn_count; v++)
        operators.uses[v] = 0;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++) {
            vir::OperandIterator it;

            vir::operand_iterator_init(&it, f, &f->insns[v], false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                operators.uses[*o]++;
        }
    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (floats_join(operators, q))
            changed++;
    for (uint32_t q = f->constant_count; q < f->insn_count; q++)
        if (f->insns[q].op == vir::Op::X86 &&
            (minmax_combine(operators, q) || add_reassociate(operators, q) ||
             all_ones_and(operators, q) || shift_immediate(operators, q) ||
             low_lane_reenter(operators, q)))
            changed++;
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
VPRIV bool x64_vir_operators_combine(vir::Function *f, uint64_t *changes)
{
    const bool combined = operators_combine(f, changes);
    const uint32_t lanes = low_lanes_last(f);

    *changes += lanes;
    return combined || lanes;
}
} // namespace codegen
