/*
 * default-cases (from -O1): a case that does what the default would do for its value is the default's.
 *
 *     switch v2, b3 [1: b1, 2: b2, 7: b4]          switch v2, b3 [7: b4]
 *     b1:  call @memcpy (v0, v1, 1);  br b5    =>
 *     b2:  call @memcpy (v0, v1, 2);  br b5
 *     b3:  call @memcpy (v0, v1, v2); br b5        b3:  call @memcpy (v0, v1, v2);  br b5
 *
 * What a program writes to have the small sizes in place where the size is a constant (V8's MemCopy, which
 * each copy of its heap goes through): where it is none, a table of 17 ways with one call in each.
 * clang has the one call as well (SimplifyCFG sinks what the ways have in common).
 *
 * The two are walked side by side, through the jumps that inlining leaves.  Each instruction does the
 * same, and an operand is the same value, the result of the instruction at the same place, or the
 * case's constant where the default reads the value switched on.  A copy of a constant size may be the
 * instruction already (the front end makes it one), and the default's is the call.
 *
 * In front of memory-calls, which makes the calls different.
 */
#include "insn-shape.h"
#include "library-calls.h"
#include "vir/alias.h"
#include "vir/pass.h"
#include <array>

namespace vir
{

namespace
{

/* a longer case is not looked at to its end */
constexpr uint32_t INSNS_MAX = 16;

/* the instructions from a block on, through jumps to blocks with no other way in */
struct Walk {
    const vir::Function *f = nullptr;
    uint32_t v = 0;

    void enter(uint32_t block)
    {
        v = f->blocks[block].first;
        follow();
    }
    void follow()
    {
        for (uint32_t jumps = 0; jumps < INSNS_MAX; jumps++) {
            const vir::Insn &in = f->insns[v];
            if (in.op != vir::Op::Br ||
                f->blocks[in.a].predecessor_count != 1 ||
                f->blocks[in.a].parameter_count)
                return;
            v = f->blocks[in.a].first;
        }
    }
    void step()
    {
        v++;
        follow();
    }
};

struct CaseComparison {
    vir::Function *f = nullptr;
    const vir::PassContext *ctx = nullptr;
    uint32_t selector = 0;
    /* the results so far: of the case, and of the default */
    std::array<uint32_t, INSNS_MAX> one = {}, other = {};
    uint32_t count = 0;

    /* v of the case is w of the default, when the value switched on is k (none: is_single is not set) */
    bool operands_agree(uint32_t v, uint32_t w, bool is_single,
                        uint64_t k) const
    {
        int64_t constant = 0;

        for (uint32_t i = 0; i < count; i++)
            if (v == one[i] || w == other[i])
                return v == one[i] && w == other[i];
        if (v == w)
            return true;
        return is_single && w == selector &&
               f->insns[v].type == f->insns[w].type &&
               vir::alias::signed_constant(f, v, &constant) &&
               (static_cast<uint64_t>(constant) == k ||
                (f->insns[v].type == vir::Type::I32 &&
                 static_cast<uint32_t>(constant) == k));
    }
    bool jumps_agree(const vir::Insn &x, const vir::Insn &y, bool is_single,
                     uint64_t k) const
    {
        if (y.op != vir::Op::Br || x.a != y.a)
            return false;
        for (uint32_t i = 0; i < f->blocks[x.a].parameter_count; i++)
            if (!operands_agree(f->extra[x.c + i], f->extra[y.c + i], is_single,
                                k))
                return false;
        return true;
    }
    bool insns_agree(uint32_t v, uint32_t w, bool is_single, uint64_t k) const;
    bool agree(uint32_t block, uint32_t by_default, bool is_single, uint64_t k);
};

bool CaseComparison::insns_agree(uint32_t v, uint32_t w, bool is_single,
                                 uint64_t k) const
{
    const vir::Insn &x = f->insns[v], &y = f->insns[w];
    vir::InsnShape shape, shape2;

    /* (the call's result has no counterpart: nothing the two share reads it) */
    if (x.op == vir::Op::Memcpy && y.op == vir::Op::Call) {
        const uint32_t *list = &f->extra[y.c];
        return !vir::is_volatile(x) && list[0] == 3 &&
               vir::library_function_called(f, ctx, y) ==
                   vir::LibraryFunction::Memcpy &&
               operands_agree(x.a, list[1], is_single, k) &&
               operands_agree(x.b, list[2], is_single, k) &&
               operands_agree(x.c, list[3], is_single, k);
    }
    if (!shape.read(f, v) || !shape2.read(f, w) || !shape.does_as(shape2))
        return false;
    for (uint32_t i = 0; i < shape.count; i++)
        if (!operands_agree(static_cast<uint32_t>(shape.operand[i]),
                            static_cast<uint32_t>(shape2.operand[i]), is_single,
                            k))
            return false;
    return true;
}

bool CaseComparison::agree(uint32_t block, uint32_t by_default, bool is_single,
                           uint64_t k)
{
    Walk x{.f = f}, y{.f = f};

    x.enter(block);
    y.enter(by_default);
    for (count = 0; count < INSNS_MAX;) {
        const vir::Insn &in = f->insns[x.v];
        if (in.op == vir::Op::Br)
            return jumps_agree(in, f->insns[y.v], is_single, k);
        /* (the address of the function that a copy does without) */
        if (in.op == vir::Op::Memcpy && f->insns[y.v].op == vir::Op::Symaddr)
            y.step();
        if (!insns_agree(x.v, y.v, is_single, k))
            return false;
        if (in.op == vir::Op::Ret)
            return true;
        if (vir::opcode_is_terminator(in.op))
            return false;
        one[count] = x.v;
        other[count++] = y.v;
        x.step();
        y.step();
    }
    return false;
}

/* the cases of the switch at t that are the default's leave its list; how many */
uint32_t cases_drop(vir::Function *f, const vir::PassContext *ctx, uint32_t t)
{
    const vir::Insn &in = f->insns[t];
    const uint32_t stride = vir::switch_stride(f->insns[in.a].type),
                   words = (stride - 1) / 2;
    CaseComparison comparison{.f = f, .ctx = ctx, .selector = in.a};
    uint32_t *list = &f->extra[in.c];
    uint32_t kept = 0;

    for (uint32_t i = 0; i < list[0]; i++) {
        const uint32_t *row = &list[1 + i * stride];
        std::array<uint64_t, 2> bound = {row[0], row[words]};

        if (words == 2) {
            bound[0] |= static_cast<uint64_t>(row[1]) << 32;
            bound[1] |= static_cast<uint64_t>(row[words + 1]) << 32;
        }
        if (comparison.agree(row[stride - 1], in.b, bound[0] == bound[1],
                             bound[0]))
            continue;
        if (kept != i)
            std::copy_n(row, stride, &list[1 + kept * stride]);
        kept++;
    }
    const uint32_t dropped = list[0] - kept;
    list[0] = kept;
    return dropped;
}

} // namespace

bool default_cases_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t dropped = 0;
    bool has_switch = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);

        if (!t || f->insns[t].op != vir::Op::Switch)
            continue;
        if (!has_switch && !vir::cfg_build(f))
            return false;
        has_switch = true;
        dropped += cases_drop(f, ctx, t);
    }
    if (!dropped)
        return false;
    ctx->changes += dropped;
    vir::analyses_invalidate(f);
    return vir::canon(f, false); /* the cases have no way in now */
}

} // namespace vir
