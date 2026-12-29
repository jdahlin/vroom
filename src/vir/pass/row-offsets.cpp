/*
 * row-offsets (x86-64): the constant in front of an index is the address's displacement.
 *
 *     r = ptradd b, 40                         p = ptradd b, x
 *     p = ptradd r, x                   =>     q = ptradd p, 48
 *     q = ptradd p, 8;  load q                 load q
 *
 * An array inside an object, `this->rects[i].right`: what the lowering makes one operand,
 * 48(b,x), is base, index and then the constant (arch/x64/vir/folds.cpp).  In the other order the
 * row is an lea and a register, each round of a loop.  Also when the load reads p itself (a row of
 * a table: zlib's crc_braid_table[k][byte]); its displacement is an addition of its own then.
 *
 * p has one use, which is what address-clone leaves in front of each load and store: this row runs
 * behind it.  Not a base that is a frame slot, whose addresses are constants, nor `ptradd b, 0`,
 * an address made once in front of a loop.  The row goes when nothing else reads it.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir
{

namespace
{

/* p, read once, is ptradd(ptradd(base, *offset), x), x no constant: the base, else 0 */
uint32_t row_base(const vir::Function *f, const uint32_t *uses, uint32_t p,
                  int64_t *offset)
{
    const vir::Insn &address = f->insns[p];
    int64_t k = 0;

    if (address.op != vir::Op::Ptradd || uses[p] != 1 ||
        vir::alias::integer_constant(f, address.b, &k))
        return 0;
    const vir::Insn &row = f->insns[address.a];
    if (row.op != vir::Op::Ptradd ||
        !vir::alias::integer_constant(f, row.b, offset))
        return 0;
    const vir::Op base = f->insns[row.a].op;
    if (base == vir::Op::Slotaddr || !*offset)
        return 0;
    return row.a;
}

/* what instruction i becomes the reader of: p on the base, and i's displacement from it */
struct Row {
    uint32_t p, base;
    int64_t displacement;
    bool is_access; /* i reads p itself */
};

bool row_of(const vir::Function *f, const uint32_t *uses, uint32_t i, Row *row)
{
    const vir::Insn &in = f->insns[i];
    int64_t own = 0;

    row->is_access = in.op == vir::Op::Load || in.op == vir::Op::Store;
    if (!row->is_access && (in.op != vir::Op::Ptradd ||
                            !vir::alias::integer_constant(f, in.b, &own)))
        return false;
    row->p = in.a;
    row->base = row_base(f, uses, in.a, &row->displacement);
    if (!row->base ||
        row->displacement != static_cast<int32_t>(row->displacement) ||
        own != static_cast<int32_t>(own))
        return false;
    row->displacement += own;
    return row->displacement == static_cast<int32_t>(row->displacement);
}

} // namespace

bool row_offsets_run(vir::Function *f, vir::PassContext *ctx)
{
    if (!vir::target_traits(f).scaled_addresses)
        return false;
    uint32_t *uses = f->scratch;
    const uint32_t blocks = f->block_count;
    uint32_t first = blocks;
    Row row = {};

    for (uint32_t v = 0; v < f->insn_count; v++)
        uses[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            uses[*o]++;
    }
    for (uint32_t b = 0; b < blocks && first == blocks; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
            if (row_of(f, uses, i, &row))
                first = b;
    }
    if (first == blocks)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = first; b < blocks; b++) {
        const vir::Block old = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            if (!row_of(f, uses, i, &row)) {
                ed.copy(i);
                continue;
            }
            vir::Insn indexed = f->insns[row.p];
            indexed.a = ed.resolve(row.base);
            indexed.b = ed.resolve(indexed.b);
            vir::Insn displaced = f->insns[row.p];
            displaced.a = ed.insert(indexed, i);
            const auto k = static_cast<uint64_t>(row.displacement);
            displaced.b = ed.insert({.op = vir::Op::Iconst,
                                     .type = vir::Type::I64,
                                     .b = static_cast<uint32_t>(k),
                                     .c = static_cast<uint32_t>(k >> 32)},
                                    i);
            const uint32_t address = ed.insert(displaced, i);
            if (row.is_access) {
                const uint32_t access = ed.copy(i);
                f->insns[access].a = address;
            } else {
                ed.replace(i, address);
            }
            ctx->changes++;
        }
    }
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
