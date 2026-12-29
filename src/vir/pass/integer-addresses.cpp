/*
 * integer-addresses (x86-64, arm64): an address computed as an integer is a pointer and what is added to it.
 *
 *     i = sub x, 1;  j = add i, 48;  p = i2p j        b = i2p x exposed;  p = ptradd b, 47
 *     load p                                    =>    load p
 *     i = mul n, 4;  j = add x, i;  p = i2p j         b = i2p x exposed;  p = ptradd b, i
 *
 * V8's tagged pointers, compressed pointers and handles are such integers, and a kernel's addresses.  An
 * address's constant and index are folded into the access by the lowerings and by every pass that looks at
 * addresses (address-clone, address-offsets, the simplifier's own ptradd for each access), all of which read
 * ptradd: V8's elements.cc had 7,057 `subq $1`, clang none.
 *
 * `exposed` (SPEC-vir.md 6.7): the pointer is based on the exposed set whatever x turns out to be.  Without it
 * the i2p of an x that is `p2i q` would be q, and p based on q, which it is not.
 *
 * Not for WebAssembly, whose addresses do not wrap around.
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* an address: base + index (0: none) + offset */
struct IntegerAddress {
    uint32_t base = 0, index = 0;
    uint64_t offset = 0;
};

/* v without the constants added to it and taken from it, which go to *offset */
uint32_t without_offset(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    int64_t k = 0;

    for (;;) {
        const vir::Insn &in = f->insns[v];

        if (v < f->constant_count ||
            (in.op != vir::Op::Add && in.op != vir::Op::Sub) ||
            in.type != vir::Type::I64 ||
            !vir::alias::integer_constant(f, in.b, &k))
            return v;
        if (in.op == vir::Op::Add)
            *offset += static_cast<uint64_t>(k);
        else
            *offset -= static_cast<uint64_t>(k);
        v = in.a;
    }
}

/* v is a number times 2, 4 or 8, which is an index and no address */
bool is_scaled(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];
    int64_t k = 0;

    if ((in.op != vir::Op::Mul && in.op != vir::Op::Shl) ||
        !vir::alias::integer_constant(f, in.b, &k))
        return false;
    if (in.op == vir::Op::Shl)
        return k >= 1 && k <= 3;
    return k == 2 || k == 4 || k == 8;
}

/* what i2p v is made of; false: v alone, or a constant */
bool integer_address_get(const vir::Function *f, const uint32_t *uses,
                         uint32_t v, IntegerAddress *address)
{
    address->base = without_offset(f, v, &address->offset);
    const vir::Insn &sum = f->insns[address->base];

    /* (a sum that something else reads is in a register anyway) */
    if (address->base >= f->constant_count && sum.op == vir::Op::Add &&
        sum.type == vir::Type::I64 && uses[address->base] == 1) {
        uint64_t inside = 0;
        const uint32_t a = without_offset(f, sum.a, &inside);
        const uint32_t b = without_offset(f, sum.b, &inside);

        if (a >= f->constant_count && b >= f->constant_count &&
            (inside || is_scaled(f, a) || is_scaled(f, b))) {
            address->base = a;
            address->index = b;
            if (is_scaled(f, a) && !is_scaled(f, b)) {
                address->base = b;
                address->index = a;
            }
            address->offset += inside;
        }
    }
    return address->base >= f->constant_count &&
           (address->index || address->offset);
}

} // namespace

bool integer_addresses_run(vir::Function *f, vir::PassContext *ctx)
{
    if (f->target == vir::Target::Wasm32 || f->target == vir::Target::Wasm64)
        return false;
    uint32_t *uses = f->scratch;
    IntegerAddress address;
    bool found = false;

    memset(uses, 0, f->insn_count * sizeof *uses);
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
            uses[*o]++;
    }
    for (uint32_t v = f->constant_count; v < f->insn_count && !found; v++) {
        address = {};
        found = f->insns[v].op == vir::Op::I2p &&
                integer_address_get(f, uses, f->insns[v].a, &address);
    }
    if (!found)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block block = f->blocks[b];

        ed.block_restart(b);
        for (uint32_t v = block.first; v < block.first + block.insn_count;
             v++) {
            const vir::Insn in = f->insns[v];

            address = {};
            if (in.op != vir::Op::I2p ||
                !integer_address_get(f, uses, in.a, &address)) {
                ed.copy(v);
                continue;
            }
            uint32_t p = ed.insert(vir::Insn{.op = vir::Op::I2p,
                                             .type = vir::Type::Ptr,
                                             .flags = vir::VirInsnFlagExposed,
                                             .a = address.base},
                                   v);
            if (address.index)
                p = ed.insert(vir::Insn{.op = vir::Op::Ptradd,
                                        .type = vir::Type::Ptr,
                                        .a = p,
                                        .b = address.index},
                              v);
            if (address.offset)
                p = vir::address_past(ed, p,
                                      static_cast<int64_t>(address.offset), v);
            ed.replace(v, p);
        }
    }
    ctx->changes += ed.changes;
    if (ed.finish())
        vir::dead_values_remove(f);
    return true;
}

} // namespace vir
