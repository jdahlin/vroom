/*
 * copied-fields (from -O2, in front of the vectorizer): a record of two 4-byte fields that a loop
 * copies in one go is read, and written, field by field.
 *
 *     v1:i64 = load.8 p                       v1:f32 = load.4 p
 *     v2:f32 = bitcast (trunc v1)       =>    v2:f32 = load.4 p+4
 *     v3:f32 = bitcast (trunc (lshr v1, 32))
 *
 * and a store of 8 bytes put together from two such values (two lanes, or an or) is two stores.
 *
 * `const Point p = from[i]` is a copy of 8 bytes to the front end, and the fields are what is
 * computed with: the vectorizer has lanes for them, and none for the halves of an integer.
 *
 * An innermost loop without calls, and only where every access of 8 bytes in it can be one of
 * fields: a load of 8 bytes behind two stores of 4 would wait for both of them.
 *
 * As LLVM's SROA, which splits such a copy into its fields everywhere.
 */
#include <algorithm>
#include <array>

#include "../vir-internal.h"
#include "common/scoped-cleanup.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/loops.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* how far behind a load its halves are looked for */
constexpr uint32_t READERS_WITHIN = 64;

/* the value of type `type` whose bits v is, 0: none */
uint32_t bits_of(const vir::Function *f, uint32_t v, vir::Type type)
{
    while (f->insns[v].type != type) {
        if (f->insns[v].op != vir::Op::Bitcast)
            return 0;
        v = f->insns[v].a;
    }
    return v;
}

bool is_constant_of(const vir::Function *f, uint32_t v, int64_t value)
{
    int64_t k = 0;

    return vir::alias::integer_constant(f, v, &k) && k == value;
}

/* the i32 or f32 that is the low half of the i64 v, whose other bits are 0; 0: none */
uint32_t extended_half(const vir::Function *f, uint32_t v)
{
    const vir::Insn &in = f->insns[v];

    if (in.op != vir::Op::Ext || in.type != vir::Type::I64 ||
        (in.flags & vir::VirInsnFlagMs) ||
        VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != 2 ||
        f->insns[in.a].type != vir::Type::I32)
        return 0;
    if (const uint32_t number = bits_of(f, in.a, vir::Type::F32))
        return number;
    return in.a;
}

/* the two values of 4 bytes that v is made of, the lower first */
bool halves_joined(const vir::Function *f, uint32_t v,
                   std::array<uint32_t, 2> *halves)
{
    const vir::Insn &joined = f->insns[v];
    if (joined.op == vir::Op::Or && joined.type == vir::Type::I64) {
        for (const auto [low, high] :
             {std::array{joined.a, joined.b}, std::array{joined.b, joined.a}}) {
            const vir::Insn &up = f->insns[high];
            if (up.op != vir::Op::Shl || !is_constant_of(f, up.b, 32))
                continue;
            *halves = {extended_half(f, low), extended_half(f, up.a)};
            if ((*halves)[0] && (*halves)[1])
                return true;
        }
        return false;
    }
    const uint32_t number = bits_of(f, v, vir::Type::F64);
    if (!number || f->insns[number].op != vir::Op::Vextract ||
        f->insns[number].b)
        return false;
    const uint32_t lanes = bits_of(f, f->insns[number].a, vir::Type::F32x4);
    if (!lanes)
        return false;
    const vir::Insn &second = f->insns[lanes];
    if (second.op != vir::Op::Vinsert || second.c != 1 ||
        f->insns[second.a].op != vir::Op::Vsplat)
        return false;
    *halves = {f->insns[second.a].a, second.b};
    return true;
}

/* the half of the i64 v that instruction i truncates to: 0 or 1; 2: none */
uint32_t half_read(const vir::Function *f, uint32_t v, uint32_t i)
{
    const vir::Insn &in = f->insns[i];

    if (in.op != vir::Op::Trunc || in.type != vir::Type::I32)
        return 2;
    if (in.a == v)
        return 0;
    const vir::Insn &up = f->insns[in.a];
    if (up.op == vir::Op::Lshr && up.a == v && is_constant_of(f, up.b, 32))
        return 1;
    return 2;
}

struct Fields {
    vir::Function *f = nullptr; /* scratch: how often each value is read */

    /* load v's halves are all that is read of it, in its block */
    bool load_splits(uint32_t v, uint32_t end) const
    {
        const uint32_t last = std::min(end, v + READERS_WITHIN);
        uint32_t readers = 0;

        for (uint32_t i = v + 1; i < last; i++) {
            const vir::Insn &in = f->insns[i];
            if (in.op == vir::Op::Lshr && in.a == v) {
                uint32_t halves = 0;
                for (uint32_t k = i + 1; k < last; k++)
                    halves += f->insns[k].a == i && half_read(f, v, k) == 1;
                if (halves != f->scratch[i])
                    return false;
                readers++;
            }
            readers += half_read(f, v, i) == 0;
        }
        return readers && readers == f->scratch[v];
    }

    /* a half of load v is read, and only as an f32 */
    bool is_number(uint32_t v, uint32_t half, uint32_t end) const
    {
        const uint32_t last = std::min(end, v + READERS_WITHIN);

        for (uint32_t i = v + 1; i < last; i++) {
            if (half_read(f, v, i) != half)
                continue;
            uint32_t numbers = 0;
            for (uint32_t k = i + 1; k < end; k++)
                numbers += f->insns[k].op == vir::Op::Bitcast &&
                           f->insns[k].type == vir::Type::F32 &&
                           f->insns[k].a == i;
            if (numbers != f->scratch[i])
                return false;
        }
        return true;
    }

    /* the accesses of 8 bytes in blocks [first, last] can all be of fields, and there is one */
    bool loop_splits(uint32_t first, uint32_t last) const
    {
        bool any = false;

        for (uint32_t b = first; b <= last; b++) {
            const uint32_t end = f->blocks[b].first + f->blocks[b].insn_count;
            for (uint32_t v = f->blocks[b].first; v < end; v++) {
                const vir::Insn &in = f->insns[v];
                std::array<uint32_t, 2> halves = {};
                if (vir::op_is_call(in.op))
                    return false;
                if (in.op == vir::Op::Load) {
                    if (vir::type_size(in.type) != 8 ||
                        VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != 3)
                        continue;
                    if (in.type != vir::Type::I64 ||
                        (in.flags & vir::VirInsnFlagVol) ||
                        !load_splits(v, end))
                        return false;
                    any = true;
                } else if (in.op == vir::Op::Store) {
                    const vir::Type type = f->insns[in.b].type;
                    if (vir::type_size(type) != 8)
                        continue;
                    if (VIR_INSN_FLAG_WIDTH_LOG2(in.flags) != 3)
                        continue;
                    if ((in.flags & vir::VirInsnFlagVol) ||
                        !halves_joined(f, in.b, &halves))
                        return false;
                    any = true;
                }
            }
        }
        return any;
    }
};

/* the flags of an access of 4 bytes in place of one of 8 with `flags` */
uint16_t field_flags(uint16_t flags)
{
    const uint32_t alignment =
        std::min<uint32_t>(VIR_INSN_FLAG_ALIGN_LOG2(flags), 2);

    return static_cast<uint16_t>(2u | alignment << 4);
}

/* the two loads in place of load v: as numbers where each half is read as one */
void load_split(vir::Editor &ed, const Fields &fields, uint32_t v, uint32_t end)
{
    vir::Function *f = ed.f;
    const vir::Insn in = f->insns[v];
    const uint32_t base = ed.resolve(in.a);

    for (uint32_t half = 0; half < 2; half++) {
        const bool is_number = fields.is_number(v, half, end);
        vir::Type type = vir::Type::I32;
        if (is_number)
            type = vir::Type::F32;
        const uint32_t made =
            ed.insert(vir::Insn{.op = vir::Op::Load,
                                .type = type,
                                .flags = field_flags(in.flags),
                                .a = vir::address_past(ed, base, 4 * half, v)},
                      v);
        for (uint32_t i = v + 1; i < end; i++) {
            /* (a number's readers are the bitcasts of the half) */
            const vir::Insn reader = f->insns[i];
            uint32_t read = i;
            if (is_number) {
                if (reader.op != vir::Op::Bitcast)
                    continue;
                read = reader.a;
            }
            if (half_read(f, v, read) == half)
                ed.replace(i, made);
        }
    }
}

void store_split(vir::Editor &ed, uint32_t v)
{
    const vir::Insn in = ed.f->insns[v];
    std::array<uint32_t, 2> halves = {};

    if (!halves_joined(ed.f, in.b, &halves))
        return;
    const uint32_t base = ed.resolve(in.a);
    for (uint32_t half = 0; half < 2; half++)
        ed.insert(vir::Insn{.op = vir::Op::Store,
                            .type = vir::Type::Void,
                            .flags = field_flags(in.flags),
                            .a = vir::address_past(ed, base, 4 * half, v),
                            .b = ed.resolve(halves[half])},
                  v);
}

} // namespace

bool copied_fields_run(vir::Function *f, vir::PassContext *ctx)
{
    vir::Loops loops = {};
    const Fields fields = {.f = f};

    if (!vir::loops_build(f, &loops) || !loops.count)
        return false;
    const uint32_t blocks = f->block_count;
    common::AutoFree splits = static_cast<uint8_t *>(calloc(blocks, 1));
    if (!splits)
        common::out_of_memory();
    for (uint32_t v = 0; v < f->insn_count; v++)
        f->scratch[v] = 0;
    for (uint32_t v = f->constant_count; v < f->insn_count; v++) {
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[v], false);
        while (const uint32_t *o = vir::operand_iterator_next(&it))
            f->scratch[*o]++;
    }
    bool any = false;
    for (uint32_t l = 0; l < loops.count; l++) {
        const vir::Loop &loop = loops.loops[l];
        /* (the loops inside come next) */
        if ((l + 1 < loops.count && loops.loops[l + 1].head <= loop.end) ||
            !fields.loop_splits(loop.head, loop.end))
            continue;
        any = true;
        for (uint32_t b = loop.head; b <= loop.end; b++)
            splits[b] = 1;
    }
    if (!any)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = 0; b < blocks; b++) {
        if (!splits[b])
            continue;
        const vir::Block block = f->blocks[b];
        const uint32_t end = block.first + block.insn_count;
        ed.block_restart(b);
        for (uint32_t v = block.first; v < end; v++) {
            const vir::Insn in = f->insns[v];
            const bool wide = VIR_INSN_FLAG_WIDTH_LOG2(in.flags) == 3;
            if (wide && in.op == vir::Op::Load && vir::type_size(in.type) == 8)
                load_split(ed, fields, v, end);
            else if (wide && in.op == vir::Op::Store &&
                     vir::type_size(f->insns[in.b].type) == 8)
                store_split(ed, v);
            else if (ed.resolve(v) == v)
                ed.copy(v);
        }
    }
    ctx->changes += ed.changes;
    if (!ed.finish())
        return false;
    vir::dead_values_remove(f);
    return true;
}

} // namespace vir
