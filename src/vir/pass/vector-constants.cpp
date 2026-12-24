/*
 * vector-constants: a vector whose bytes are all constants is one instruction, x86-64's `vconst`,
 * which the lowering loads whole from read-only data.
 *
 *     store.8 $s, 1                     v0:i64x4 = vconst 0x1, 0x0, 0x2, 0x0, ...
 *     store.8 $s+8, 2            =>
 *     ...
 *     v0:i64x4 = load $s
 *
 * and the same for constants put into the lanes of a constant vector one by one (vinsert).
 *
 * What a table for a byte shuffle (_mm256_setr_epi8) or a literal {1, 1, -1, -1} is built as.
 * Stored in pieces, the load waits for every store to reach the cache.  Equal words of 8 bytes
 * are a `vsplat` of the constant, which zero and all ones need no memory for.
 *
 * Only a slot of at most 64 bytes whose address goes nowhere (vir/alias.h: slots_escaping) is
 * followed, inside one block.  It runs in front of `vector-elements`, which would build the
 * vector out of the constants in registers.
 */
#include <array>

#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir
{

namespace
{

/* bytes of a value or a slot, and which of them are known */
struct KnownBytes {
    std::array<uint8_t, 64> bytes = {};
    uint64_t known = 0;
};

uint64_t bytes_mask(uint64_t offset, uint64_t size)
{
    if (size >= 64)
        return ~uint64_t{0};
    return ((uint64_t{1} << size) - 1) << offset;
}

/* the bytes of v when it is a constant, or made of constants by at most `depth` instructions */
bool constant_bytes(const vir::Function *f, uint32_t v, KnownBytes *out,
                    uint32_t depth = 16)
{
    if (!depth)
        return false;
    const vir::Insn &in = f->insns[v];
    const uint32_t size = vir::type_size(in.type);

    switch (in.op) {
    case vir::Op::Iconst:
    case vir::Op::Fconst:
        if (size > 8)
            return false;
        for (uint32_t i = 0; i < size; i++)
            out->bytes[i] = static_cast<uint8_t>(
                (in.b | static_cast<uint64_t>(in.c) << 32) >> (8 * i));
        return true;
    case vir::Op::Vconst:
        for (uint32_t i = 0; i < size; i++)
            out->bytes[i] =
                static_cast<uint8_t>(f->extra[in.a + i / 4] >> (i % 4 * 8));
        return true;
    case vir::Op::Vsplat: {
        const vir::Op from = f->insns[in.a].op;
        if ((from != vir::Op::Iconst && from != vir::Op::Fconst) ||
            !constant_bytes(f, in.a, out))
            return false;
        uint32_t lane = vir::type_size(vir::type_element(in.type));
        if (in.type == vir::Type::I16x8)
            lane = 2;
        for (uint32_t i = lane; i < size; i++)
            out->bytes[i] = out->bytes[i - lane];
        return true;
    }
    case vir::Op::Bitcast:
        return constant_bytes(f, in.a, out, depth - 1);
    case vir::Op::Vinsert: {
        KnownBytes lane = {};
        const uint32_t lane_size = vir::type_size(vir::type_element(in.type));
        if (in.type == vir::Type::I16x8 ||
            !constant_bytes(f, in.b, &lane, depth - 1) ||
            !constant_bytes(f, in.a, out, depth - 1))
            return false;
        for (uint32_t i = 0; i < lane_size; i++)
            out->bytes[in.c * lane_size + i] = lane.bytes[i];
        return true;
    }
    default:
        return false;
    }
}

/* i puts a constant into a constant vector, and the next instruction does not put another one
   into that */
bool constant_insert(const vir::Function *f, uint32_t i, uint32_t end,
                     KnownBytes *value)
{
    KnownBytes after = {};
    if (f->insns[i].op != vir::Op::Vinsert || !constant_bytes(f, i, value))
        return false;
    if (i + 1 == end || f->insns[i + 1].op != vir::Op::Vinsert)
        return true;
    return f->insns[i + 1].a != i || !constant_bytes(f, i + 1, &after);
}

/* the slots of one block whose bytes are followed */
struct Slots {
    struct Entry {
        KnownBytes content = {};
        uint32_t slot = 0;
    };
    std::array<Entry, 16> entries = {};
    uint32_t count = 0, next = 0;

    Entry *find(uint32_t slot)
    {
        for (uint32_t i = 0; i < count; i++)
            if (entries[i].slot == slot)
                return &entries[i];
        return nullptr;
    }
    Entry *add(uint32_t slot)
    {
        Entry *entry = find(slot);
        if (entry)
            return entry;
        uint32_t at = count;
        if (count == entries.size()) /* (full: an older one is forgotten) */
            at = next++ % entries.size();
        else
            count++;
        entries[at] = {.content = {}, .slot = slot};
        return &entries[at];
    }
};

struct Builder {
    static constexpr uint32_t CONSTANTS = 48; /* the lowering's pool holds 64 */
    vir::Editor *ed = nullptr;
    std::array<uint32_t, CONSTANTS> lists =
        {}; /* the words made so far, in extra */
    std::array<uint32_t, CONSTANTS> lengths = {};
    uint32_t list_count = 0;

    /* the words' place in extra, the same for the same words; 0: too many */
    uint32_t words_place(const std::array<uint32_t, 16> &words, uint32_t n)
    {
        for (uint32_t k = 0; k < list_count; k++)
            if (lengths[k] == n &&
                !memcmp(&ed->f->extra[lists[k]], words.data(), size_t{n} * 4))
                return lists[k];
        if (list_count == CONSTANTS)
            return 0;
        lengths[list_count] = n;
        lists[list_count] = vir::extra_add(ed->f, words.data(), n);
        return lists[list_count++];
    }
    /* the constant in place of instruction `at`; 0: not made */
    uint32_t constant(const KnownBytes &value, vir::Type type, uint32_t at)
    {
        const uint32_t size = vir::type_size(type);
        std::array<uint32_t, 16> words = {};
        bool equal = true;
        for (uint32_t i = 0; i < size; i++) {
            words[i / 4] |= uint32_t{value.bytes[i]} << (i % 4 * 8);
            equal &= value.bytes[i] == value.bytes[i % 8];
        }
        vir::Type made = type;
        if (size == 16)
            made = vir::Type::I64x2;
        vir::Insn in = {.op = vir::Op::Vconst, .type = made};
        if (equal) {
            in.op = vir::Op::Vsplat;
            in.a = ed->insert(vir::Insn{.op = vir::Op::Iconst,
                                        .type = vir::Type::I64,
                                        .b = words[0],
                                        .c = words[1]},
                              at);
        } else {
            in.a = words_place(words, size / 4);
            if (!in.a)
                return 0;
        }
        const uint32_t v = ed->insert(in, at);
        if (made == type)
            return v;
        return ed->insert(
            vir::Insn{.op = vir::Op::Bitcast, .type = type, .a = v}, at);
    }
};

/* follows block b's instructions; with a builder, writes the block again with its constant
   vectors made; how many there are */
uint32_t block_constants(const vir::Function *f, const vir::Block &b,
                         const uint8_t *escaped, Builder *builder)
{
    Slots slots;
    uint32_t found = 0;

    for (uint32_t i = b.first; i < b.first + b.insn_count; i++) {
        const vir::Insn in = f->insns[i];
        vir::alias::SlotRange range = {};
        KnownBytes value = {};
        bool whole = constant_insert(f, i, b.first + b.insn_count, &value);

        if (vir::alias::slot_access(f, &in, &range) &&
            range.slot < f->slot_count && !escaped[range.slot] &&
            f->slot[range.slot].size <= 64 &&
            !(f->slot[range.slot].flags & vir::VirSlotFlagPinned) &&
            range.offset >= 0 &&
            static_cast<uint64_t>(range.offset) + range.size <= 64) {
            const auto offset = static_cast<uint32_t>(range.offset);
            const uint64_t mask = bytes_mask(offset, range.size);

            if (in.op == vir::Op::Load) {
                const Slots::Entry *entry = slots.find(range.slot);
                whole = entry && vir::type_is_vector(in.type) &&
                        !(in.flags & vir::VirInsnFlagVol) &&
                        (entry->content.known & mask) == mask;
                for (uint32_t k = 0; whole && k < range.size; k++)
                    value.bytes[k] = entry->content.bytes[offset + k];
            } else {
                KnownBytes *content = &slots.add(range.slot)->content;
                content->known &= ~mask;
                /* (a memset that slot_access answers for is of zeros) */
                if (!(in.flags & vir::VirInsnFlagVol) &&
                    (in.op == vir::Op::Memset ||
                     constant_bytes(f, in.b, &value))) {
                    content->known |= mask;
                    for (uint32_t k = 0; k < range.size; k++)
                        content->bytes[offset + k] = value.bytes[k];
                }
            }
        }
        if (whole) {
            uint32_t v = 0;
            if (builder)
                v = builder->constant(value, in.type, i);
            if (v || !builder) {
                found++;
                if (v)
                    builder->ed->replace(i, v);
                continue;
            }
        }
        if (builder)
            builder->ed->copy(i);
    }
    return found;
}

} // namespace

bool vector_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    const uint8_t *escaped = vir::alias::slots_escaping(f);
    const uint32_t block_count = f->block_count;
    uint32_t first = 0;
    while (first < block_count &&
           !block_constants(f, f->blocks[first], escaped, nullptr))
        first++;
    if (first == block_count)
        return false;
    vir::Editor ed(f);
    Builder builder = {.ed = &ed};
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        if (!block_constants(f, old, escaped, nullptr))
            continue;
        ed.block_restart(b);
        ctx->changes += block_constants(f, old, escaped, &builder);
    }
    return ed.finish();
}

} // namespace vir
