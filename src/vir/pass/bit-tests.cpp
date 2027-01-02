/*
 * bit-tests: whether bit k of x is set, `x & (1 << k)`, is `(x >> k) & 1` where only its being zero is
 * asked for.
 *
 *     if (words[k >> 6] & 1ul << (k & 63))       arm64: mov, lsl, and, cbz; now lsr, tbz
 *
 * The 1 takes no register, and a branch on the lowest bit is one instruction (std::vector<bool>, std::bitset, the
 * candidates of a sudoku).  Compared with zero the bit is the answer itself.  Not where the shifted 1 has another
 * reader (`m |= bit`), which makes it anyway.  x86-64 has `bt` for the first form.
 */
#include <stdint.h>
#include <stdlib.h>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

bool is_zero_test(const vir::Function *f, const vir::Insn &in)
{
    int64_t k = 0;

    return in.op == vir::Op::Icmp && (in.flags & 15) < 2 &&
           !(in.flags & vir::VirInsnFlagLowHalf) &&
           vir::alias::integer_constant(f, in.b, &k) && !k;
}

/* operand `slot` of `in` is only asked whether it is zero */
bool asks_for_zero(const vir::Function *f, const vir::Insn &in,
                   const uint32_t *slot)
{
    return slot == &in.a && (in.op == vir::Op::Brif ||
                             in.op == vir::Op::Select || is_zero_test(f, in));
}

/* v is the 1 shifted by *count, read once */
bool is_shifted_one(const vir::Function *f, const uint8_t *uses, uint32_t v,
                    uint32_t *count)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    *count = in.b;
    return in.op == vir::Op::Shl && uses[v] == 1 &&
           vir::alias::integer_constant(f, in.a, &k) && k == 1;
}

/* v is `x & (1 << count)` */
bool is_bit_of(const vir::Function *f, const uint8_t *uses, uint32_t v,
               uint32_t *x, uint32_t *count)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::And ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64))
        return false;
    *x = in.a;
    if (is_shifted_one(f, uses, in.b, count))
        return true;
    *x = in.b;
    return is_shifted_one(f, uses, in.a, count);
}

} // namespace

bool bit_tests_run(vir::Function *f, vir::PassContext *ctx)
{
    const common::AutoFree uses =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    const common::AutoFree read =
        static_cast<uint8_t *>(calloc(f->insn_count, 1));
    uint32_t x = 0, count = 0, found = 0;

    if (!uses || !read)
        return false;
    vir::uses_count(f, uses.get());
    /* read: the value is wanted, not only whether it is zero */
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::Insn &in = f->insns[v];
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);

        while (const uint32_t *slot = vir::operand_iterator_next(&it))
            if (!asks_for_zero(f, in, slot))
                read.get()[*slot] = 1;
    }
    const auto is_bit_test = [&](uint32_t v) {
        return !read.get()[v] && is_bit_of(f, uses.get(), v, &x, &count);
    };
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        uint32_t here = 0;

        for (uint32_t v = old.first; v < old.first + old.insn_count; v++)
            here += is_bit_test(v) ||
                    (is_zero_test(f, f->insns[v]) &&
                     f->insns[v].a >= old.first && is_bit_test(f->insns[v].a));
        if (!here)
            continue;
        found += here;
        ed.block_restart(b);
        for (uint32_t v = old.first; v < old.first + old.insn_count; v++) {
            const vir::Insn in = f->insns[v];

            if (is_bit_test(v)) {
                const uint32_t one = ed.insert(
                    vir::Insn{.op = vir::Op::Iconst, .type = in.type, .b = 1},
                    v);
                const uint32_t lowest =
                    ed.insert(vir::Insn{.op = vir::Op::Lshr,
                                        .type = in.type,
                                        .a = ed.resolve(x),
                                        .b = ed.resolve(count)},
                              v);
                ed.replace(v, ed.insert(vir::Insn{.op = vir::Op::And,
                                                  .type = in.type,
                                                  .a = lowest,
                                                  .b = one},
                                        v));
            } else if (is_zero_test(f, in) && (in.flags & 15) == 1 &&
                       in.a >= old.first &&
                       f->insns[in.a].type == vir::Type::I32 &&
                       is_bit_test(in.a)) {
                ed.replace(v, ed.resolve(in.a)); /* (`!= 0`: the bit) */
            } else {
                ed.copy(v);
            }
        }
    }
    if (!found)
        return false;
    ctx->changes += found;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
