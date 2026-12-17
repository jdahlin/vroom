/*
 * vector-elements (doc/PLAN-vir-passes.md P7, the port of codegen/vir/vector-from-elements.cpp):
 * a vector read from a slot that stores of its elements have just filled, in the same block
 * (_mm_set1_epi16 and the other set intrinsics: a vector initializer), is built from the values
 * instead: vsplat when its 32-bit words are one value, else vsplat and vinsert.  The element stores are then of a slot nothing reads,
 * which promote-again removes.
 *
 * A block with a vector load of a slot whose every byte it stored is rebuilt on the editing layer
 * (vir/edit.h), the built values put before their loads.  This pass builds the 128-bit vectors; the
 * scan is shared (include/vir/vector-elements.h) with x86-64's own pass, which builds the wider
 * ones (arch/x64/vir/vector-elements.cpp).
 */
#include <array>
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/vector-elements.h"

namespace vir::vector_elements
{

/* v as an i32: a float's bits, a wider integer's low half */
uint32_t as_i32(const Builder &builder, uint32_t v)
{
    vir::Type type = builder.type(v);

    if (type == vir::Type::I32)
        return v;
    if (type == vir::Type::F32)
        return builder.insn(vir::Op::Bitcast, vir::Type::I32, v, 0, 0);
    return builder.insn(vir::Op::Trunc, vir::Type::I32, v, 0, 0);
}

/* whether two values are the same one: the same instruction, or a pure conversion or constant
   made twice from the same operands */
bool same(const vir::Function *f, uint32_t x, uint32_t y)
{
    if (x == y)
        return true;
    const vir::Insn &p = f->insns[x], &q = f->insns[y];

    if (p.op != q.op || p.type != q.type || p.flags != q.flags || p.a != q.a ||
        p.b != q.b || p.c != q.c)
        return false;
    return p.op == vir::Op::Bitcast || p.op == vir::Op::Ext ||
           p.op == vir::Op::Trunc || p.op == vir::Op::Iconst ||
           p.op == vir::Op::Fconst;
}

namespace
{

/* a slot a memset has zeroed: the 8-byte half no store has touched holds 0 */
void zero_half(const Builder &builder, Elements *elements)
{
    for (uint32_t at = 0; at < 16; at += 8)
        if (!(elements->covered & 0xffu << at)) {
            elements->value[at] = builder.constant(vir::Type::I64, 0);
            elements->width[at] = 8;
            elements->covered |= 0xffu << at;
        }
}

/* the 32-bit word at byte `at` is made of the same values as the one at 0 */
bool word_repeats(const Elements *elements, uint32_t at)
{
    for (uint32_t i = 0; i < 4; i++)
        if (elements->width[at + i] != elements->width[i] ||
            (elements->width[i] &&
             elements->value[at + i] != elements->value[i]))
            return false;
    return true;
}

/* one value stored at every element */
bool one_value(const Elements *elements, uint32_t width)
{
    for (uint32_t i = 0; i < 16; i += width)
        if (elements->width[i] != width ||
            elements->value[i] != elements->value[0])
            return false;
    return true;
}

/* the 32-bit word at byte `at`, made of its 1-, 2- or 4-byte stores */
uint32_t word_at(const Builder &builder, const Elements *elements, uint32_t at)
{
    uint32_t width = elements->width[at];

    if (width == 4)
        return as_i32(builder, elements->value[at]);
    uint32_t word = 0;
    uint32_t mask = 0xffff;

    if (width == 1)
        mask = 0xff;
    for (uint32_t i = 0; i < 4; i += width) {
        uint32_t part = builder.insn(vir::Op::And, vir::Type::I32,
                                     as_i32(builder, elements->value[at + i]),
                                     builder.constant(vir::Type::I32, mask), 0);

        if (i)
            part = builder.insn(vir::Op::Shl, vir::Type::I32, part,
                                builder.constant(vir::Type::I32, 8 * i), 0);
        if (word)
            part = builder.insn(vir::Op::Or, vir::Type::I32, word, part, 0);
        word = part;
    }
    return word;
}

/* the vector of type ty that E's stores make; 0 when they do not make one */
uint32_t vector_of(const Builder &builder, const Elements *elements,
                   vir::Type ty)
{
    uint32_t built = 0;
    vir::Type made = vir::Type::Void;

    if (elements->covered != 0xffff)
        return 0;
    if (elements->width[0] == 8) {
        if (elements->width[8] != 8 ||
            builder.type(elements->value[0]) != vir::Type::I64 ||
            builder.type(elements->value[8]) != vir::Type::I64)
            return 0;
        made = vir::Type::I64x2;
        built = builder.insn(vir::Op::Vsplat, made, elements->value[0], 0, 0);
        if (elements->value[8] != elements->value[0])
            built = builder.insn(vir::Op::Vinsert, made, built,
                                 elements->value[8], 1);
    } else if (one_value(elements, 4) &&
               builder.type(elements->value[0]) == vir::Type::F32) {
        made = vir::Type::F32x4;
        built = builder.insn(vir::Op::Vsplat, made, elements->value[0], 0, 0);
    } else if (one_value(elements, 2)) {
        made = vir::Type::I16x8;
        built = builder.insn(vir::Op::Vsplat, made,
                             as_i32(builder, elements->value[0]), 0, 0);
    } else {
        /* four words, each wholly of stores of one width */
        for (uint32_t at = 0; at < 16; at += 4) {
            uint32_t width = elements->width[at];

            if (width != 1 && width != 2 && width != 4)
                return 0;
            for (uint32_t i = 0; i < 4; i += width) {
                if (elements->width[at + i] != width)
                    return 0;
                vir::Type vt = builder.type(elements->value[at + i]);

                if (vt != vir::Type::I32 && vt != vir::Type::I64)
                    return 0;
            }
        }
        made = vir::Type::I32x4;
        built = builder.insn(vir::Op::Vsplat, made,
                             word_at(builder, elements, 0), 0, 0);
        bool one = word_repeats(elements, 4) && word_repeats(elements, 8) &&
                   word_repeats(elements, 12);

        for (uint32_t lane = 1; lane < 4 && !one; lane++)
            built = builder.insn(vir::Op::Vinsert, made, built,
                                 word_at(builder, elements, 4 * lane), lane);
    }
    if (made != ty)
        built = builder.insn(vir::Op::Bitcast, ty, built, 0, 0);
    return built;
}

/* the slot address v names, + 1, and its offset; 0 if it names none */
uint32_t slot_of(const vir::Function *f, uint32_t v, uint64_t *offset)
{
    uint32_t slot = 0;
    int64_t off = 0;

    /* (a negative offset is outside the slot: unknown, as an address of no slot) */
    if (!vir::alias::slot_address(f, v, &slot, &off) || off < 0)
        return 0;
    *offset = static_cast<uint64_t>(off);
    return slot + 1;
}

/* every byte of a vector of `bytes` bytes stored, a memset's zeros filling the halves no store
   touched as zero_half does */
bool covered_all(const Elements *elements, uint32_t bytes, bool zeroed)
{
    uint64_t all = ~0ull, covered = elements->covered;

    if (bytes < 64)
        all = (1ull << bytes) - 1;
    if (zeroed)
        for (uint32_t at = 0; at < 16; at += 8)
            if (!(covered & 0xffull << at))
                covered |= 0xffull << at;
    return covered == all;
}

/*
 * The scan of block b: the element stores of one slot followed, and each vector load of it at
 * offset 0 built from them, the built value put before the load.  ed null: nothing is built;
 * the loads whose bytes are all known are counted (the blocks worth rebuilding).  Else b is
 * rebuilt, and the loads replaced are counted.
 */
uint32_t block_scan(vir::Function *f, vir::Editor *ed, const Target &target,
                    uint32_t b)
{
    const vir::Block k = f->blocks[b];
    Elements elements = {};
    uint32_t zeroed = 0; /* slot + 1 of the last 16-byte memset of 0 */
    uint32_t replaced = 0;

    if (ed)
        ed->block_restart(b);
    for (uint32_t q = k.first; q < k.first + k.insn_count; q++) {
        const vir::Insn in = f->insns[q];
        uint64_t offset = 0;

        if (in.op == vir::Op::Store && !(in.flags & vir::VirInsnFlagVol)) {
            uint32_t slot = slot_of(f, in.a, &offset);
            uint32_t size = vir::alias::access_bytes(f, &in);

            if (!slot || size > 8 || offset + size > 64) {
                /* a vector store, or one that may write any slot */
                elements.slot = 0;
                zeroed = 0;
            } else {
                uint64_t bytes = (1u << size) - 1;

                if (zeroed && zeroed != slot)
                    zeroed = 0;
                /* a byte stored twice: what the slot holds is no longer tracked, its zeros
                   neither */
                if (elements.slot == slot &&
                    (elements.covered & bytes << offset))
                    zeroed = 0;
                if (elements.slot != slot ||
                    (elements.covered & bytes << offset)) {
                    elements = {};
                    elements.slot = slot;
                }
                elements.covered |= bytes << offset;
                elements.value[offset] = in.b;
                elements.width[offset] = static_cast<uint8_t>(size);
            }
        } else if (in.op == vir::Op::Load && vir::type_is_vector(in.type)) {
            /* (a pinned slot is memory as the source wrote it, SPEC 6.4a: its loads stay) */
            uint32_t bytes = vir::type_size(in.type);

            if (bytes >= target.min_bytes && bytes <= target.max_bytes &&
                elements.slot && slot_of(f, in.a, &offset) == elements.slot &&
                !offset && !(in.flags & vir::VirInsnFlagVol) &&
                !(f->slot[elements.slot - 1].flags & vir::VirSlotFlagPinned)) {
                if (!ed) {
                    replaced +=
                        covered_all(&elements, bytes, zeroed == elements.slot);
                    continue;
                }
                Builder builder{.f = f, .ed = ed, .at = q};

                if (zeroed == elements.slot)
                    zero_half(builder, &elements);
                uint32_t value = target.build(builder, &elements, in.type);

                if (value) {
                    replaced++;
                    ed->replace(q, value);
                    continue;
                }
            }
        } else if (vir::opcode_info(in.op).effects &
                   (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA |
                    vir::VirEffectF)) {
            /* a memset before the stores begins again; anything else may write */
            int64_t value = 0, bytes = 0;

            elements.slot = 0;
            zeroed = 0;
            if (in.op == vir::Op::Memset &&
                vir::alias::integer_constant(f, in.b, &value) && !value &&
                vir::alias::integer_constant(f, in.c, &bytes) && bytes >= 16) {
                uint32_t slot = slot_of(f, in.a, &offset);

                if (!offset)
                    zeroed = slot;
            }
        }
        if (ed)
            ed->copy(q);
    }
    return replaced;
}

} // namespace

uint32_t blocks_build(vir::Function *f, const Target &target)
{
    uint32_t nb = f->block_count;
    bool any = false;

    if (!f->slot_count)
        return 0;
    /* f->scratch: whether block b is worth rebuilding */
    for (uint32_t b = 0; b < nb; b++) {
        f->scratch[b] = block_scan(f, nullptr, target, b);
        any = any || f->scratch[b];
    }
    if (!any)
        return 0;
    vir::Editor ed(f);
    uint32_t replaced = 0;

    /* (a candidate where nothing is built is copied as it was) */
    for (uint32_t b = 0; b < nb; b++)
        if (f->scratch[b])
            replaced += block_scan(f, &ed, target, b);
    if (!ed.finish())
        return replaced + !replaced;
    return replaced;
}

} // namespace vir::vector_elements

namespace vir
{

bool vector_elements_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::vector_elements::vector_of;
    uint32_t replaced = blocks_build(
        f, vir::vector_elements::Target{
               .build = vector_of, .min_bytes = 1, .max_bytes = 16});

    ctx->changes += replaced;
    return replaced != 0;
}

} // namespace vir
