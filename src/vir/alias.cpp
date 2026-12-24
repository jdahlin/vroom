/* Which accesses touch which bytes: include/vir/alias.h. */
#include "vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"

namespace vir::alias
{

bool slot_address(const vir::Function *f, uint32_t v, uint32_t *slot,
                  int64_t *offset)
{
    if (v >= f->insn_count || f->insns[v].op != vir::Op::Slotaddr)
        return false;
    *slot = f->insns[v].a;
    *offset = static_cast<int64_t>(static_cast<uint64_t>(f->insns[v].b) |
                                   static_cast<uint64_t>(f->insns[v].c) << 32);
    return true;
}

uint32_t access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type type = in->type;

    if (in->op == vir::Op::Store && in->b < f->insn_count)
        type = f->insns[in->b].type;
    if (vir::type_is_vector(type))
        return vir::type_size(type);
    return 1u << VIR_INSN_FLAG_WIDTH_LOG2(in->flags);
}

bool integer_constant(const vir::Function *f, uint32_t v, int64_t *value)
{
    if (v >= f->insn_count || f->insns[v].op != vir::Op::Iconst)
        return false;
    *value = static_cast<int64_t>(static_cast<uint64_t>(f->insns[v].b) |
                                  static_cast<uint64_t>(f->insns[v].c) << 32);
    return true;
}

uint32_t without_constants(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    int64_t k = 0;

    while (
        (f->insns[v].op == vir::Op::Add || f->insns[v].op == vir::Op::Ptradd) &&
        integer_constant(f, f->insns[v].b, &k)) {
        *offset += static_cast<uint64_t>(k);
        v = f->insns[v].a;
    }
    return v;
}

bool memset_zero_length(const vir::Function *f, const vir::Insn *in,
                        int64_t *length)
{
    int64_t byte = 0;

    return in->op == vir::Op::Memset &&
           vir::alias::integer_constant(f, in->b, &byte) && !byte &&
           vir::alias::integer_constant(f, in->c, length) && *length > 0;
}

bool slot_access(const vir::Function *f, const vir::Insn *in,
                 vir::alias::SlotRange *range)
{
    int64_t length = 0;

    if (!vir::alias::slot_address(f, in->a, &range->slot, &range->offset))
        return false;
    if (in->op == vir::Op::Load || in->op == vir::Op::Store) {
        range->size = vir::alias::access_bytes(f, in);
        return true;
    }
    if (vir::alias::memset_zero_length(f, in, &length)) {
        range->size = static_cast<uint64_t>(length);
        return true;
    }
    return false;
}

bool memcpy_length(const vir::Function *f, const vir::Insn *in, int64_t *length)
{
    return in->op == vir::Op::Memcpy && !(in->flags & vir::VirInsnFlagVol) &&
           vir::alias::integer_constant(f, in->c, length) && *length > 0;
}

void slots_escaping(const vir::Function *f, uint8_t *escaped,
                    bool copies_followed)
{
    auto *g = const_cast<vir::Function *>(
        f); /* const_cast: the iterator only reads */
    int64_t length = 0;

    memset(escaped, 0, f->slot_count);
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn *in = &g->insns[i];
        bool address_only = in->op == vir::Op::Load ||
                            in->op == vir::Op::Store ||
                            vir::alias::memset_zero_length(f, in, &length);
        const bool copy =
            copies_followed && vir::alias::memcpy_length(f, in, &length);
        vir::OperandIterator it;
        uint32_t slot = 0;
        int64_t offset = 0;

        vir::operand_iterator_init(&it, g, in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            if ((address_only && it.pos == 0) || (copy && it.pos <= 1))
                continue;
            if (vir::alias::slot_address(f, *p, &slot, &offset) &&
                slot < f->slot_count)
                escaped[slot] = 1;
        }
    }
}

const uint8_t *slots_escaping(const vir::Function *f)
{
    thread_local uint8_t *escaped;

    if (!escaped)
        escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, "vir: escaping slots"));
    slots_escaping(f, escaped);
    return escaped;
}

bool may_write(vir::Op op)
{
    return (vir::opcode_info(op).effects &
            (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) ||
           op == vir::Op::Barrier || op == vir::Op::VaArg ||
           op == vir::Op::VaStart;
}

bool slot_may_be_written(const vir::Function *f, const uint8_t *escaped,
                         const vir::Insn *w, const vir::alias::SlotRange &r)
{
    vir::alias::SlotRange wr;

    if (!may_write(w->op))
        return false;
    if (vir::alias::slot_access(f, w, &wr))
        return vir::alias::overlap(wr, r);
    return escaped[r.slot] != 0;
}

} // namespace vir::alias
