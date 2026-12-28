/*
 * multiply-steps: a product by a constant that two shorter operations make, on x86-64, where a
 * multiplication takes three cycles and `lea`, `shl` and `sub` one each.
 *
 *     v1:i64 = mul v0, 24           v2:i64 = mul v0, 3      ; lea (x,x,2)
 *                            =>     v1:i64 = shl v2, 3      ; ... or the scale of an address
 *     v1:i64 = mul v0, 45    =>     v2:i64 = mul v0, 5
 *                                   v1:i64 = mul v2, 9
 *     v1:i64 = mul v0, 31    =>     v2:i64 = shl v0, 5
 *                                   v1:i64 = sub v2, v0
 *
 * A product by 3, 5 or 9 is one lea and stays.  One that needs three steps is no faster than the
 * multiplication, and stays too; so does every one at -Oz, where it is the shorter code.
 * After the passes that look for products (induction-offsets, factor-sums, simplify), which would
 * not know these.
 *
 * As LLVM's combineMul for X86.
 */
#include <array>
#include <bit>

#include "../vir-internal.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

struct Step {
    vir::Op op = vir::Op::Nop;
    uint32_t constant = 0;
};

/* the two steps; the second adds or subtracts the number itself when it is an `add` or `sub` */
struct Steps {
    Step first, second;
};

/* x * (2^k + 1) is one lea for k up to 3 */
bool is_lea_factor(uint64_t k)
{
    return k == 3 || k == 5 || k == 9;
}

bool steps_find(const vir::Function *f, const vir::Insn &in, Steps *steps)
{
    if (in.op != vir::Op::Mul ||
        (in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        f->insns[in.b].op != vir::Op::Iconst || f->insns[in.b].c ||
        f->insns[in.b].b >> 31)
        return false;
    const uint64_t k = f->insns[in.b].b;
    if (k < 3 || is_lea_factor(k))
        return false;
    const auto shift = static_cast<uint32_t>(std::countr_zero(k));
    if (shift) {
        const auto odd = static_cast<uint32_t>(k >> shift);
        *steps = {.first = {.op = vir::Op::Mul, .constant = odd},
                  .second = {.op = vir::Op::Shl, .constant = shift}};
        return is_lea_factor(odd);
    }
    for (const uint32_t factor : std::to_array<uint32_t>({3, 5, 9}))
        if (k % factor == 0 && is_lea_factor(k / factor)) {
            *steps = {
                .first = {.op = vir::Op::Mul, .constant = factor},
                .second = {.op = vir::Op::Mul,
                           .constant = static_cast<uint32_t>(k / factor)}};
            return true;
        }
    uint64_t power = k - 1;
    auto last = vir::Op::Add;
    if (!std::has_single_bit(power))
        power = k + 1, last = vir::Op::Sub;
    *steps = {
        .first = {.op = vir::Op::Shl,
                  .constant = static_cast<uint32_t>(std::countr_zero(power))},
        .second = {.op = last}};
    return std::has_single_bit(power);
}

uint32_t step_insert(vir::Editor &ed, vir::Type type, const Step &step,
                     uint32_t value, uint32_t number, uint32_t at)
{
    uint32_t second = number;
    if (step.constant)
        second = ed.insert(
            {.op = vir::Op::Iconst, .type = type, .b = step.constant}, at);
    return ed.insert({.op = step.op, .type = type, .a = value, .b = second},
                     at);
}

} // namespace

bool multiply_steps_run(vir::Function *f, vir::PassContext *ctx)
{
    if (ctx->minimum_size)
        return false;
    Steps steps;
    uint32_t made = 0;
    const uint32_t block_count = f->block_count;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        const uint32_t end = old.first + old.insn_count;
        uint32_t q = old.first;
        while (q < end && !steps_find(f, f->insns[q], &steps))
            q++;
        if (q == end)
            continue;
        ed.block_restart(b);
        for (q = old.first; q < end; q++) {
            const vir::Insn in = f->insns[q];
            if (!steps_find(f, in, &steps)) {
                ed.copy(q);
                continue;
            }
            const uint32_t x = ed.resolve(in.a);
            const uint32_t half =
                step_insert(ed, in.type, steps.first, x, x, q);
            ed.replace(q, step_insert(ed, in.type, steps.second, half, x, q));
            made++;
        }
    }
    if (!made)
        return false;
    ctx->changes += made;
    return ed.finish();
}

} // namespace vir
