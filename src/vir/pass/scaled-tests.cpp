/*
 * scaled-tests (from -O1): a loop whose test is of a multiple of its counter tests the counter.
 *
 *     b1(k:i32):                               b1(k:i32):
 *       s = shl k, 2                             s = shl k, 2
 *       c = icmp.uge s, 128              =>      c = icmp.uge k, 32
 *       brif c, out, body                        brif c, out, body
 *     body: ...
 *       br b1(add k, 1)
 *
 * `for (k = 1; 4 * k < 128; ++k)`, as simdcomp walks its blocks of vectors.  The passes behind read
 * a loop's length and its counter's range off a compare of the counter alone: without them the
 * index was extended and scaled again in each round, and so was the test.
 *
 * The product might wrap around where the counter does not (4 * 0x40000001 is 4), so the counter has
 * to start at a constant, not below zero, and to step by a constant c > 0 on every way back, and no
 * way back goes past the test: its edge into the loop leads to a block that nothing else goes to
 * and that every latch is behind.  The counter is then at most c above the last value that the
 * test lets through, and that value's product fits.
 */
#include <algorithm>
#include <utility>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* icmp `compare` is `counter CONDITION constant` */
struct ScaledTest {
    uint32_t compare = 0, counter = 0;
    vir::IntCondition condition = vir::IntCondition::Eq;
    int64_t constant = 0;
};

bool is_signed(vir::IntCondition condition)
{
    return condition < vir::IntCondition::Ult;
}

/* v is a parameter of `header` times *scale */
bool product_read(const vir::Function *f, const vir::Block &header, uint32_t v,
                  uint32_t *parameter, int64_t *scale)
{
    const vir::Insn &in = f->insns[v];

    if ((in.op != vir::Op::Shl && in.op != vir::Op::Mul) ||
        in.a < header.first || in.a >= header.first + header.parameter_count ||
        !vir::alias::integer_constant(f, in.b, scale))
        return false;
    if (in.op == vir::Op::Shl) {
        if (*scale < 1 || *scale > 30)
            return false;
        *scale = int64_t{1} << *scale;
    }
    *parameter = in.a;
    return *scale > 1 && *scale <= INT32_MAX;
}

/* what the counter p of block h starts at at most, and steps by at most; false: it is none, or a
   way back to h does not pass block `inside` */
bool counter_read(const vir::Function *f, uint32_t h, uint32_t p,
                  uint32_t inside, int64_t *start, int64_t *step)
{
    const vir::Block &header = f->blocks[h];

    *start = *step = 0;
    for (uint32_t i = 0; i < header.predecessor_count; i++) {
        const uint32_t from = f->extra[header.predecessor_first + i];
        const vir::Insn &br = f->insns[vir::block_terminator(f, from)];
        int64_t constant = 0;

        if (br.op != vir::Op::Br)
            return false;
        const uint32_t v = f->extra[br.c + (p - header.first)];
        const vir::Insn &next = f->insns[v];
        int64_t *most = start;
        if (next.op == vir::Op::Add && next.a == p) {
            if (!vir::alias::integer_constant(f, next.b, &constant) ||
                constant < 1 || !vir::block_dominates(f, inside, from))
                return false;
            most = step;
        } else if (!vir::alias::integer_constant(f, v, &constant) ||
                   constant < 0) {
            return false;
        }
        if (constant > INT32_MAX)
            return false;
        *most = std::max(*most, constant);
    }
    return *step != 0;
}

/* the test that ends block h, a loop's header */
bool test_find(const vir::Function *f, uint32_t h, ScaledTest *out)
{
    const vir::Block &header = f->blocks[h];
    const vir::Insn &branch = f->insns[vir::block_terminator(f, h)];
    if (branch.op != vir::Op::Brif || branch.b == branch.c)
        return false;
    const vir::Insn &compare = f->insns[branch.a];
    int64_t scale = 0, limit = 0, start = 0, step = 0;
    uint32_t p = 0;
    if (compare.op != vir::Op::Icmp || branch.a < header.first ||
        branch.a >= header.first + header.insn_count ||
        !product_read(f, header, compare.a, &p, &scale) ||
        !vir::alias::integer_constant(f, compare.b, &limit))
        return false;
    const bool narrow = f->insns[p].type == vir::Type::I32;
    if (narrow && !is_signed(vir::int_condition(&compare)))
        limit = static_cast<uint32_t>(limit);
    if (limit < 1)
        return false;

    /* the counters up to `last` stay in the loop */
    uint32_t inside = branch.b;
    int64_t last = limit / scale, constant = last;
    out->condition = vir::int_condition(&compare);
    switch (out->condition) {
    case vir::IntCondition::Slt:
    case vir::IntCondition::Ult:
        last = (limit - 1) / scale;
        constant = last + 1;
        break;
    case vir::IntCondition::Sle:
    case vir::IntCondition::Ule:
        break;
    case vir::IntCondition::Sge:
    case vir::IntCondition::Uge:
        last = (limit - 1) / scale;
        constant = last + 1;
        inside = branch.c;
        break;
    case vir::IntCondition::Sgt:
    case vir::IntCondition::Ugt:
        inside = branch.c;
        break;
    default:
        return false;
    }
    if (f->blocks[inside].predecessor_count != 1 ||
        !counter_read(f, h, p, inside, &start, &step))
        return false;
    int64_t most = INT64_MAX;
    if (narrow && is_signed(out->condition))
        most = INT32_MAX;
    else if (narrow)
        most = UINT32_MAX;
    /* (step, start and scale are below 2^31) */
    if (last > INT64_MAX - step || last + step > most / scale ||
        start > most / scale)
        return false;
    out->compare = branch.a;
    out->counter = p;
    out->constant = constant;
    return true;
}

} // namespace

bool scaled_tests_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    const uint32_t block_count = f->block_count;
    uint32_t changed = 0;
    vir::Editor ed(f);

    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        ScaledTest test;

        if (!test_find(f, b, &test))
            continue;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
            if (v != test.compare) {
                ed.copy(v);
                continue;
            }
            const auto bits = static_cast<uint64_t>(test.constant);
            const vir::Type type = f->insns[test.counter].type;
            uint32_t high = 0;
            if (type == vir::Type::I64)
                high = static_cast<uint32_t>(bits >> 32);
            const uint32_t constant =
                ed.insert({.op = vir::Op::Iconst,
                           .type = type,
                           .b = static_cast<uint32_t>(bits),
                           .c = high},
                          v);
            ed.replace(v, ed.insert({.op = vir::Op::Icmp,
                                     .type = vir::Type::I32,
                                     .flags = static_cast<uint16_t>(
                                         std::to_underlying(test.condition)),
                                     .a = ed.resolve(test.counter),
                                     .b = constant},
                                    v));
        }
        changed++;
    }
    if (!changed)
        return false;
    ctx->changes += changed;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
