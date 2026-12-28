/*
 * null-checks (from -O1, -fdelete-null-pointer-checks): a pointer that was read or written through
 * is not null, so a compare of it with null behind that access is known.
 *
 *     v2:i32 = load.4u v1                    v2:i32 = load.4u v1
 *     v3:i32 = icmp.ne v1, 0          =>     brif 1, b2, b3
 *     brif v3, b2, b3
 *
 * What `delete p` after a read of *p is, a function that checks its argument inlined where the
 * caller used it, a cast to a base class, a smart pointer's destructor.  A check on the way is
 * known from its branch already (condition-merge, simplify); this is what the access itself says.
 *
 * The access traps when the pointer is null: nothing is mapped at the first and last pages.  So
 * it proves the check in every language, for an access up to NULL_PAGE bytes from the pointer
 * checked, and the pointer checked may itself be that far from the one accessed (a member's
 * address).  Farther away the access may meet something mapped.  Where address 0 is memory (the
 * Linux kernel) the option is off.
 *
 * One walk over the blocks in the dominator tree's preorder: for each pointer, less its constant
 * offset, the last block that accessed it.
 */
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

constexpr int64_t NULL_PAGE = 4096;

/* pointer v without the constants added to it; 0 when they lead farther than a page away */
uint32_t pointer_root(const vir::Function *f, uint32_t v)
{
    int64_t offset = 0;
    int64_t k = 0;

    while (v < f->insn_count) {
        const vir::Insn &in = f->insns[v];
        if (in.op == vir::Op::Ptradd &&
            vir::alias::integer_constant(f, in.b, &k)) {
            if (k <= -NULL_PAGE || k >= NULL_PAGE)
                return 0;
            offset += k;
            v = in.a;
        } else if (in.op == vir::Op::I2p || in.op == vir::Op::P2i) {
            v = in.a;
        } else {
            break;
        }
    }
    if (v < f->constant_count || v >= f->insn_count || offset <= -NULL_PAGE ||
        offset >= NULL_PAGE)
        return 0;
    return v;
}

/* q compares a pointer with null for being equal or not */
bool is_null_check(const vir::Function *f, uint32_t q)
{
    const vir::Insn &in = f->insns[q];
    int64_t k = 0;

    return in.op == vir::Op::Icmp &&
           vir::int_condition(&in) <= vir::IntCondition::Ne &&
           (f->insns[in.a].type == vir::Type::Ptr ||
            f->insns[in.a].op == vir::Op::P2i) &&
           vir::alias::integer_constant(f, in.b, &k) && !k;
}

/* the pointers that instruction in accesses for certain, into to; how many */
uint32_t accessed_pointers(const vir::Function *f, const vir::Insn &in,
                           std::array<uint32_t, 2> *to)
{
    int64_t length = 0;

    if ((in.op == vir::Op::Load || in.op == vir::Op::Store) &&
        !(in.flags & vir::VirInsnFlagVol)) {
        (*to)[0] = in.a;
        return 1;
    }
    if (vir::alias::memcpy_length(f, &in, &length) && length > 0) {
        *to = {in.a, in.b};
        return 2;
    }
    return 0;
}

} // namespace

bool null_checks_run(vir::Function *f, vir::PassContext *ctx)
{
    bool any = false;

    for (uint32_t q = f->constant_count; q < f->insn_count && !any; q++)
        any = is_null_check(f, q);
    if (!any || !vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    /* per value: the last block that accessed it, + 1; per preorder number: the block */
    common::AutoFree accessed =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    common::AutoFree order =
        static_cast<uint32_t *>(calloc(f->block_count, sizeof(uint32_t)));
    if (!accessed || !order)
        return false;
    for (uint32_t b = 0; b < f->block_count; b++)
        order.get()[b] = vir::BLOCK_NONE;
    for (uint32_t b = 0; b < f->block_count; b++)
        if (f->blocks[b].immediate_dominator != vir::BLOCK_NONE)
            order.get()[f->blocks[b].preorder] = b;
    uint32_t known = 0;
    for (uint32_t o = 0; o < f->block_count; o++) {
        const uint32_t b = order.get()[o];
        if (b == vir::BLOCK_NONE)
            continue;
        const vir::Block &k = f->blocks[b];
        for (uint32_t q = k.first + k.parameter_count;
             q < k.first + k.insn_count; q++) {
            vir::Insn &in = f->insns[q];
            if (is_null_check(f, q)) {
                const uint32_t root = pointer_root(f, in.a);
                const uint32_t by = accessed.get()[root];
                if (!root || !by || !vir::block_dominates(f, by - 1, b))
                    continue;
                /* (vir::canon moves the constant to the others) */
                in = {.op = vir::Op::Iconst,
                      .type = in.type,
                      .b = vir::int_condition(&in) == vir::IntCondition::Ne};
                known++;
                continue;
            }
            std::array<uint32_t, 2> pointers = {};
            const uint32_t n = accessed_pointers(f, in, &pointers);
            for (uint32_t i = 0; i < n; i++)
                accessed.get()[pointer_root(f, pointers[i])] = b + 1;
        }
    }
    if (!known)
        return false;
    ctx->changes += known;
    vir::Editor ed(f);
    return ed.finish();
}

} // namespace vir
