/*
 * x86-population: a count of one bits in a function that may not use POPCNT is the sums of
 * neighbouring bit fields, of 2, 4 and 8 bits, and a product that adds up the bytes.
 *
 * A pass, not the front ends' choice: _mm_popcnt_u64 and its kin are functions of a header, and
 * whether there is the instruction is asked of the function that a call is inlined into (simdjson's
 * _popcnt64, in a function for Haswell).  In front of the simplifier, so that a masked or
 * constant operand folds, and at every level: the lowering has no other way.
 */
#include "../../../codegen/walk/walk.h"
#include "../../../codegen/vir/builder.h"
#include "../../../codegen/vir/pass-table.h"
#include "vir/edit.h"

namespace codegen
{
namespace
{

/* the instructions that count the bits of v's operand, at the end of ed's open block */
uint32_t sums(vir::Editor &ed, uint32_t v)
{
    const vir::Insn counted = ed.f->insns[v];
    const vir::Type type = counted.type;
    auto of = [&](vir::Op op, uint32_t a, uint64_t constant) {
        uint32_t high = 0;
        if (type == vir::Type::I64)
            high = static_cast<uint32_t>(constant >> 32);
        const uint32_t k =
            ed.insert(vir::Insn{.op = vir::Op::Iconst,
                                .type = type,
                                .b = static_cast<uint32_t>(constant),
                                .c = high},
                      v);
        return ed.insert(vir::Insn{.op = op, .type = type, .a = a, .b = k}, v);
    };
    auto both = [&](vir::Op op, uint32_t a, uint32_t b) {
        return ed.insert(vir::Insn{.op = op, .type = type, .a = a, .b = b}, v);
    };
    constexpr uint64_t pairs = 0x3333333333333333;
    uint32_t top = 24;
    if (type == vir::Type::I64)
        top = 56;
    uint32_t x = counted.a;
    const uint32_t odd =
        of(vir::Op::And, of(vir::Op::Lshr, x, 1), 0x5555555555555555);
    x = both(vir::Op::Sub, x, odd);
    const uint32_t high = of(vir::Op::And, of(vir::Op::Lshr, x, 2), pairs);
    x = both(vir::Op::Add, of(vir::Op::And, x, pairs), high);
    x = both(vir::Op::Add, x, of(vir::Op::Lshr, x, 4));
    x = of(vir::Op::And, x, 0x0f0f0f0f0f0f0f0f);
    return of(vir::Op::Lshr, of(vir::Op::Mul, x, 0x0101010101010101), top);
}

} // namespace

/* the x86-population row; whether it changed f */
VPRIV bool x64_vir_population_expand(vir::Function *f)
{
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block block = f->blocks[b];
        bool counts = false;

        for (uint32_t v = block.first; v < block.first + block.insn_count; v++)
            counts = counts || f->insns[v].op == vir::Op::Popcnt;
        if (!counts)
            continue;
        ed.block_restart(b);
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            if (f->insns[v].op == vir::Op::Popcnt) {
                ed.replace(v, sums(ed, v));
            } else {
                ed.copy(v);
            }
        }
    }
    return ed.changes && ed.finish();
}
} // namespace codegen
