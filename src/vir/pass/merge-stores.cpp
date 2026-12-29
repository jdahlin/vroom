/*
 * merge-stores: stores next to each other of constants, or of one value again and again, are one
 * store.
 *
 *     store.1 p, 0                      store.8 p, 0
 *     store.1 p+1, 0            =>
 *     ...
 *     store.1 p+7, 0
 *
 *     store.1 p, x                      v0:i32 = and x, 255
 *     ...                       =>      v1:i32 = mul v0, 0x01010101
 *     store.1 p+15, x                   v2:i32x4 = vsplat v1
 *                                       store.4 p, v2
 *
 * What the constructors of a class of single fields leave, once inlined: Skia's skvx::Vec is made of
 * its halves, down to one number each, so a vector of sixteen bytes is sixteen stores.  A load of
 * the whole then waits until each has reached the cache.
 *
 * The merged store stands where the last of them was: nothing between them may read or write their
 * bytes (accessed-bytes.h), and an instruction that touches memory in another way ends the run.
 * Constants of 8 bytes that x86-64 has no immediate for take a register, so outside a loop two stores are not
 * worth it, three are, and two into a private slot; sixteen bytes of constants are a vector on x86-64 alone (`vconst`), two of
 * eight when one of them needs a register anyway.
 *
 * Without vector registers (-mno-sse) none is of 16 bytes; where every access must be aligned
 * (-mstrict-align) none is wider than the alignment that the lowest store claims.
 *
 * A private slot's stores are merged only when every load of the slot is at least as wide as what
 * they become: a slot of one width is promoted, one with a field read by itself is not.
 *
 * `merge-slot-stores` is the same for the private slots alone, before the passes that follow what a
 * slot holds; the other stores wait until the loads between them have been forwarded.  A copy of
 * 8 or 16 bytes into or out of such a slot is a load and a store there, also when no load is
 * narrower: the slot is promoted then.
 *
 * As LLVM's MergeConsecutiveStores in the DAG combiner.
 */
#include <array>
#include <bit>

#include "common/bytes.h"
#include "../vir-internal.h"
#include "port/reserve.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"
#include "accessed-bytes.h"

namespace vir
{

namespace
{

constexpr uint32_t PENDING_MAX = 64;

struct Pending {
    uint32_t insn = 0;
    uint32_t value = 0;
    Bytes bytes;
    bool is_constant = false;
};

/* stores in a row that become one */
struct Merge {
    std::array<uint8_t, 16> bytes = {}; /* of constants */
    uint32_t value = 0;                 /* else the value repeated */
    uint32_t width = 0;                 /* ... and the bytes of each store */
    uint32_t size = 0;
    uint32_t first = 0; /* the store of the lowest address */
    uint32_t made = 0;  /* the value repeated, once it is computed */
};

struct Merger {
    vir::Function *f = nullptr;
    const uint8_t *escaped = nullptr;
    /* per slot: the bytes of its narrowest load */
    const uint8_t *narrowest = nullptr;
    /* per instruction: GONE, COPY, or a merge's number + MERGED at the last of its stores */
    uint32_t *mark = nullptr;
    bool only_private = false;
    bool no_vectors = false;
    bool aligned_accesses = false;
    std::array<Pending, PENDING_MAX> pending = {};
    uint32_t count = 0;
    std::array<Merge, 256> merges = {};
    uint32_t merge_count = 0;

    static constexpr uint32_t GONE = 1, COPY = 2, MERGED = 3;
    bool changes = false; /* the block at hand */

    uint32_t at_block = 0;
    /* per block: the first value of the innermost loop around it, 0: none */
    uint32_t *loop_first = nullptr;

    void flush(bool all, uint32_t root, bool is_private);
    void block(uint32_t b);
    uint32_t taken(const Pending *run, uint32_t n) const;
    bool pays(const Pending *run, uint32_t n, uint32_t size) const;
    void merge(const Pending *run, uint32_t n, uint32_t size);
    bool is_whole_side(uint32_t address, int64_t length) const;
    bool is_whole_copy(const vir::Insn &in) const;
};

uint64_t constant_bits(const vir::Insn &in)
{
    return in.b | static_cast<uint64_t>(in.c) << 32;
}

/* x86-64 stores a sign-extended number of 32 bits without a register */
bool fits_immediate(int64_t number)
{
    return number >= INT32_MIN && number <= INT32_MAX;
}

bool is_immediate(const vir::Insn &constant)
{
    return vir::type_size(constant.type) < 8 ||
           fits_immediate(static_cast<int64_t>(constant_bits(constant)));
}

/* whether the n stores in a row, `size` bytes, are better as one */
bool Merger::pays(const Pending *run, uint32_t n, uint32_t size) const
{
    const Bytes &low = run[0].bytes;
    if (low.is_private && narrowest[low.root] < size)
        return false;
    if (size == 16 && no_vectors)
        return false;
    if (aligned_accesses &&
        uint32_t{1} << VIR_INSN_FLAG_ALIGN_LOG2(f->insns[run[0].insn].flags) <
            size)
        return false;
    if (!run[0].is_constant) {
        /* (one that a loop stores each round is a vector in front of it: hoist-loop-values) */
        if (low.size == 8)
            return n == 2 && run[0].value < loop_first[at_block];
        /* (a dword to four is a shuffle; bytes and words take a multiplication first) */
        return n >= 4 && (size == 16 || low.size < 4);
    }
    if (size <= 4)
        return true;
    if (size == 16)
        return vir::target_traits(f).joins_doubles &&
               (n >= 3 || !is_immediate(f->insns[run[0].value]) ||
                !is_immediate(f->insns[run[1].value]));
    uint64_t whole = 0;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t bits = constant_bits(f->insns[run[i].value]);
        if (run[i].bytes.size < 8)
            bits &= (uint64_t{1} << (run[i].bytes.size * 8)) - 1;
        whole |= bits << ((run[i].bytes.offset - low.offset) * 8);
    }
    /* (what reads a private slot reads all of it, and would wait for both; in a loop the number is
       made once in front of it: hoist-loop-constants) */
    return n >= 3 || low.is_private || loop_first[at_block] ||
           fits_immediate(static_cast<int64_t>(whole));
}

/* how many of the n stores, by address, begin the widest merge: 0 if none does */
uint32_t Merger::taken(const Pending *run, uint32_t n) const
{
    uint32_t most = 0, size = 0;
    for (uint32_t i = 0; i < n && size < 16; i++) {
        const Pending &p = run[i];
        if (p.bytes.offset - run[0].bytes.offset != size ||
            p.is_constant != run[0].is_constant ||
            (!p.is_constant &&
             (p.value != run[0].value || p.bytes.size != run[0].bytes.size)))
            break;
        size += static_cast<uint32_t>(p.bytes.size);
        if (i && size <= 16 && std::has_single_bit(size) &&
            pays(run, i + 1, size))
            most = i + 1;
    }
    return most;
}

void Merger::merge(const Pending *run, uint32_t n, uint32_t size)
{
    Merge &m = merges[merge_count];
    uint32_t last = 0;
    m = {.bytes = {},
         .value = 0,
         .width = static_cast<uint32_t>(run[0].bytes.size),
         .size = size,
         .first = run[0].insn};
    if (!run[0].is_constant)
        m.value = run[0].value;
    for (uint32_t i = 0; i < n; i++) {
        const uint64_t bits = constant_bits(f->insns[run[i].value]);
        const auto at =
            static_cast<uint32_t>(run[i].bytes.offset - run[0].bytes.offset);
        if (run[0].is_constant)
            common::bytes_store(&m.bytes[at], bits,
                                static_cast<int>(run[i].bytes.size));
        mark[run[i].insn] = GONE;
        last = std::max(last, run[i].insn);
    }
    mark[last] = MERGED + merge_count++;
    changes = true;
}

/* a private slot whose loads have at least `length` bytes is at this address */
bool Merger::is_whole_side(uint32_t address, int64_t length) const
{
    uint32_t slot = 0;
    int64_t offset = 0;
    return vir::alias::slot_address(f, address, &slot, &offset) &&
           slot < f->slot_count && !escaped[slot] &&
           !(f->slot[slot].flags & vir::VirSlotFlagPinned) &&
           narrowest[slot] >= length;
}

/* a copy that is one load and one store */
bool Merger::is_whole_copy(const vir::Insn &in) const
{
    int64_t length = 0;
    return only_private && vir::alias::memcpy_length(f, &in, &length) &&
           (length == 8 || (length == 16 && !no_vectors)) &&
           !aligned_accesses &&
           (is_whole_side(in.a, length) || is_whole_side(in.b, length));
}

/* the pending stores past root, or all, are merged as far as they can be, and wait no more */
void Merger::flush(bool all, uint32_t root, bool is_private)
{
    while (count) {
        std::array<Pending, PENDING_MAX> run = {};
        uint32_t n = 0, kept = 0;
        if (all) {
            root = pending[0].bytes.root;
            is_private = pending[0].bytes.is_private;
        }
        for (uint32_t i = 0; i < count; i++) {
            if (pending[i].bytes.root != root ||
                pending[i].bytes.is_private != is_private) {
                pending[kept++] = pending[i];
                continue;
            }
            uint32_t at = n++;
            for (; at && run[at - 1].bytes.offset > pending[i].bytes.offset;
                 at--)
                run[at] = run[at - 1];
            run[at] = pending[i];
        }
        count = kept;
        for (uint32_t i = 0; i < n;) {
            const uint32_t t = taken(&run[i], n - i);
            if (!t || merge_count == merges.size()) {
                i++;
                continue;
            }
            const Bytes &end = run[i + t - 1].bytes;
            merge(&run[i], t,
                  static_cast<uint32_t>(end.offset - run[i].bytes.offset) +
                      static_cast<uint32_t>(end.size));
            i += t;
        }
        if (!all)
            return;
    }
}

void Merger::block(uint32_t b)
{
    const vir::Block k = f->blocks[b];
    at_block = b;
    merge_count = count = 0;
    changes = false;
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];

        mark[i] = 0;
        if (in.op != vir::Op::Store && in.op != vir::Op::Load) {
            const uint32_t effects = vir::opcode_info(in.op).effects &
                                     static_cast<uint32_t>(~vir::VirEffectUf);
            if (effects != vir::VirEffectP || in.op == vir::Op::X86)
                flush(true, 0, false);
            if (is_whole_copy(in)) {
                mark[i] = COPY;
                changes = true;
            }
            continue;
        }
        if (in.flags & vir::VirInsnFlagVol) {
            flush(true, 0, false);
            continue;
        }
        const Bytes bytes = accessed_bytes(f, in, escaped);
        for (uint32_t j = 0; j < count; j++)
            if (may_overlap(pending[j].bytes, bytes)) {
                flush(false, pending[j].bytes.root,
                      pending[j].bytes.is_private);
                j = UINT32_MAX; /* (from the start: others went too) */
            }
        if (in.op != vir::Op::Store || bytes.size > 8 ||
            (only_private && !bytes.is_private))
            continue;
        if (count == PENDING_MAX)
            flush(true, 0, false);
        const vir::Op made = f->insns[in.b].op;
        pending[count++] = {.insn = i,
                            .value = in.b,
                            .bytes = bytes,
                            .is_constant = made == vir::Op::Iconst ||
                                           made == vir::Op::Fconst};
    }
    flush(true, 0, false);
}

uint32_t integer(vir::Editor &ed, vir::Type type, uint64_t bits, uint32_t at)
{
    return ed.insert({.op = vir::Op::Iconst,
                      .type = type,
                      .b = static_cast<uint32_t>(bits),
                      .c = static_cast<uint32_t>(bits >> 32)},
                     at);
}

/* the 16 bytes of constants as a vector */
uint32_t constant_vector(vir::Editor &ed, const Merge &m, uint32_t at)
{
    std::array<uint32_t, 4> words = {};
    for (uint32_t i = 0; i < m.bytes.size(); i++)
        words[i / 4] |= uint32_t{m.bytes[i]} << (i % 4 * 8);
    if (words[0] == words[2] && words[1] == words[3])
        return ed.insert(
            {.op = vir::Op::Vsplat,
             .type = vir::Type::I64x2,
             .a =
                 integer(ed, vir::Type::I64,
                         words[0] | static_cast<uint64_t>(words[1]) << 32, at)},
            at);
    return ed.insert({.op = vir::Op::Vconst,
                      .type = vir::Type::I64x2,
                      .a = vir::extra_add(ed.f, words.data(), words.size())},
                     at);
}

/* m.value, of m.width bytes, in each of m.size bytes */
uint32_t repeated(vir::Editor &ed, const Merge &m, uint32_t at)
{
    uint32_t v = ed.resolve(m.value);
    if (m.width < 4) {
        uint64_t kept = 0xffff, factor = 0x10001;
        if (m.width == 1)
            kept = 0xff, factor = 0x01010101;
        if (ed.f->insns[v].type != vir::Type::I32)
            v = ed.insert(
                {.op = vir::Op::Trunc, .type = vir::Type::I32, .a = v}, at);
        v = ed.insert({.op = vir::Op::And,
                       .type = vir::Type::I32,
                       .a = v,
                       .b = integer(ed, vir::Type::I32, kept, at)},
                      at);
        if (m.size == 8) {
            v = ed.insert({.op = vir::Op::Ext,
                           .type = vir::Type::I64,
                           .flags = 2, /* (from 4 bytes, zeros above) */
                           .a = v},
                          at);
            return ed.insert(
                {.op = vir::Op::Mul,
                 .type = vir::Type::I64,
                 .a = v,
                 .b = integer(ed, vir::Type::I64, factor | factor << 32, at)},
                at);
        }
        v = ed.insert({.op = vir::Op::Mul,
                       .type = vir::Type::I32,
                       .a = v,
                       .b = integer(ed, vir::Type::I32, factor, at)},
                      at);
    } else if (m.width == 8) {
        vir::Type type = vir::Type::I64x2;
        if (ed.f->insns[v].type == vir::Type::F64)
            type = vir::Type::F64x2;
        /* (there is no vector of pointers) */
        if (ed.f->insns[v].type == vir::Type::Ptr)
            v = ed.insert({.op = vir::Op::P2i, .type = vir::Type::I64, .a = v},
                          at);
        return ed.insert({.op = vir::Op::Vsplat, .type = type, .a = v}, at);
    } else if (ed.f->insns[v].type == vir::Type::I64) {
        v = ed.insert({.op = vir::Op::Trunc, .type = vir::Type::I32, .a = v},
                      at);
    }
    if (m.size < 16)
        return v;
    vir::Type type = vir::Type::I32x4;
    if (ed.f->insns[v].type == vir::Type::F32)
        type = vir::Type::F32x4;
    return ed.insert({.op = vir::Op::Vsplat, .type = type, .a = v}, at);
}

/* the store that merges[k] becomes, in place of instruction `at`; the same value repeated by an
   earlier one of the block is not computed again */
void merged_store(vir::Editor &ed, Merge *merges, uint32_t k, uint32_t at)
{
    Merge &m = merges[k];
    const vir::Insn low = ed.f->insns[m.first];
    uint32_t v = 0, lane = m.size;
    if (m.value) {
        for (uint32_t i = 0; i < k; i++)
            if (merges[i].value == m.value && merges[i].width == m.width &&
                merges[i].size == m.size)
                m.made = merges[i].made;
        if (!m.made)
            m.made = repeated(ed, m, at);
        v = m.made;
        if (m.size == 16)
            lane = std::max(m.width, 4U);
    } else if (m.size == 16) {
        v = constant_vector(ed, m, at);
        lane = 8;
    } else {
        uint64_t bits = 0;
        for (uint32_t i = 0; i < m.size; i++)
            bits |= uint64_t{m.bytes[i]} << (8 * i);
        vir::Type type = vir::Type::I32;
        if (m.size == 8)
            type = vir::Type::I64;
        v = integer(ed, type, bits, at);
    }
    ed.insert({.op = vir::Op::Store,
               .type = vir::Type::Void,
               .flags = static_cast<uint16_t>(
                   static_cast<uint32_t>(std::countr_zero(lane)) |
                   (low.flags & 15u << 4)),
               .a = ed.resolve(low.a),
               .b = v},
              at);
}

/* copy `at`, of 8 or 16 bytes, as a load and a store */
void copied_whole(vir::Editor &ed, uint32_t at)
{
    const vir::Insn in = ed.f->insns[at];
    int64_t length = 0;
    vir::alias::memcpy_length(ed.f, &in, &length);
    vir::Type type = vir::Type::I64;
    if (length == 16)
        type = vir::Type::I64x2;
    const uint32_t v = ed.insert(
        {.op = vir::Op::Load,
         .type = type,
         .flags = static_cast<uint16_t>(
             3u |
             static_cast<uint32_t>(VIR_INSN_FLAG_SOURCE_ALIGN_LOG2(in.flags))
                 << 4),
         .a = ed.resolve(in.b)},
        at);
    ed.insert({.op = vir::Op::Store,
               .type = vir::Type::Void,
               .flags = static_cast<uint16_t>(3u | (in.flags & 15u << 4)),
               .a = ed.resolve(in.a),
               .b = v},
              at);
}

/* per slot the bytes of its narrowest load or copy out */
const uint8_t *narrowest_loads(const vir::Function *f)
{
    thread_local uint8_t *narrowest;
    if (!narrowest)
        narrowest = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, "vir: merge-stores' loads"));
    for (uint32_t s = 0; s < f->slot_count; s++)
        narrowest[s] = UINT8_MAX;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            const vir::Insn &in = f->insns[i];
            uint32_t slot = 0;
            int64_t offset = 0, length = 0;
            uint32_t address = in.a;
            if (vir::alias::memcpy_length(f, &in, &length))
                address = in.b;
            else if (in.op == vir::Op::Load)
                length = static_cast<int64_t>(vir::alias::access_bytes(f, &in));
            else
                continue;
            if (vir::alias::slot_address(f, address, &slot, &offset) &&
                slot < f->slot_count && length < narrowest[slot])
                narrowest[slot] = static_cast<uint8_t>(length);
        }
    }
    return narrowest;
}

bool stores_merge(vir::Function *f, vir::PassContext *ctx, bool only_private)
{
    thread_local Merger *merger;
    thread_local uint8_t *escaped;
    if (!merger) {
        merger = static_cast<Merger *>(
            port::vreserve(sizeof(Merger), "vir: merge-stores"));
        escaped = static_cast<uint8_t *>(
            port::vreserve(VIR_MAX_SLOT, "vir: merge-stores' slots"));
    }
    if (!vir::cfg_build(f))
        return false;
    vir::alias::slots_escaping(f, escaped, true);
    merger->f = f;
    merger->escaped = escaped;
    merger->narrowest = narrowest_loads(f);
    merger->mark = f->scratch;
    merger->loop_first = vir::context_get()->bs[6];
    loops_note(f, merger->loop_first);
    merger->only_private = only_private;
    merger->no_vectors = ctx->no_vectors;
    merger->aligned_accesses = ctx->aligned_accesses;

    const uint32_t block_count = f->block_count;
    uint32_t first = 0;
    for (; first < block_count; first++) {
        merger->block(first);
        if (merger->changes)
            break;
    }
    if (first == block_count)
        return false;
    vir::Editor ed(f);
    for (uint32_t b = first; b < block_count; b++) {
        const vir::Block old = f->blocks[b];
        merger->block(b);
        if (!merger->changes)
            continue;
        ed.block_restart(b);
        for (uint32_t i = old.first; i < old.first + old.insn_count; i++) {
            const uint32_t mark = merger->mark[i];
            if (!mark)
                ed.copy(i);
            else if (mark == Merger::COPY)
                copied_whole(ed, i);
            else if (mark >= Merger::MERGED)
                merged_store(ed, merger->merges.data(), mark - Merger::MERGED,
                             i);
        }
        ctx->changes++;
    }
    return ed.finish();
}

} // namespace

bool merge_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    return stores_merge(f, ctx, false);
}

bool merge_slot_stores_run(vir::Function *f, vir::PassContext *ctx)
{
    return stores_merge(f, ctx, true);
}

} // namespace vir
