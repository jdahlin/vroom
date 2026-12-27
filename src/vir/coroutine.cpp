/*
 * coroutine_split: the `suspend`s of a function made returns, and a switch at
 * its start that goes on behind the one it stopped at (SPEC-vir.md 8.9).
 *
 *     b0: ...; v = ...; suspend b1        b0: switch state, b2 (b0's own code)
 *     b1: use v                                     [1: b3]
 *                                 =>      b2: ...; v = ...; frame[c] = v
 *                                             state = 1; ret
 *                                         b3: state = running; br b1
 *                                         b1: v' = frame[c]; use v'
 *
 * A value that is live over a suspend has a cell in the frame: it is stored
 * where it is made, and each other block that uses it loads it.  An address
 * in the frame is computed again instead: the frame may move between two
 * calls.  A slot moves into the frame when what is in it may be read behind a
 * suspend that it was written before; one whose address is stored somewhere,
 * or given to a call, may be read at any time.
 *
 * It runs before every pass, so what it makes is simple: the passes forward
 * what is stored and loaded in one run.
 */
#include "vir/coroutine.h"

#include <algorithm>
#include <array>
#include <bit>
#include <stdlib.h>

#include "common/fail.h"
#include "vir-internal.h"
#include "vir/edit.h"

namespace vir
{

namespace
{

constexpr uint64_t none = UINT64_MAX;
constexpr uint32_t bits_per_word = 64;

class CoroutineSplit
{
  public:
    CoroutineSplit(vir::Function *function, vir::CoroutineFrame &out)
        : f(function), frame(out), count(function->insn_count),
          blocks(function->block_count), slots(function->slot_count),
          words((function->slot_count + bits_per_word - 1) / bits_per_word)
    {
    }
    ~CoroutineSplit()
    {
        free(memory);
    }
    CoroutineSplit(const CoroutineSplit &) = delete;
    CoroutineSplit &operator=(const CoroutineSplit &) = delete;

    bool run();

  private:
    /* a set per value, block or slot */
    uint64_t *row(uint64_t *of, uint32_t i, uint32_t width) const
    {
        return of + static_cast<size_t>(i) * width;
    }
    static bool merge(uint64_t *to, const uint64_t *from, uint32_t width);
    static bool has(const uint64_t *set, uint32_t i)
    {
        return (set[i / bits_per_word] >> (i % bits_per_word)) & 1u;
    }
    static void add(uint64_t *set, uint32_t i)
    {
        set[i / bits_per_word] |= uint64_t{1} << (i % bits_per_word);
    }
    bool allocate();
    void number_blocks();
    void find_bases();
    uint32_t written_whole(const vir::Insn &in) const;
    void find_accesses();
    void place_slots();
    void number_values();
    void find_live();
    bool is_place(uint32_t v) const;
    void require(uint32_t v);
    uint64_t take(uint64_t size, uint64_t align);
    uint32_t insert(vir::Insn y);
    uint32_t constant(vir::Type t, uint64_t v);
    uint32_t in_frame(uint64_t offset);
    static uint16_t access_flags(uint32_t size);
    void store_cell(uint32_t v);
    uint32_t value_of(uint32_t v);
    void copy(uint32_t i);
    void copy_block(uint32_t b);
    void suspend(uint32_t next);
    void store_state(uint32_t to);
    uint32_t load_state();
    void enter();

    vir::Function *f;
    vir::CoroutineFrame &frame;
    uint32_t count, blocks, slots, words;
    uint64_t *memory = nullptr;
    /* per value: the slots it is an address in; per block: those used up to
       its end, and from its start on */
    uint64_t *base = nullptr, *reached = nullptr, *needed = nullptr;
    /* ... and those the block writes whole: what was in them is not needed */
    uint64_t *kills = nullptr;
    uint64_t *escaped = nullptr;
    /* per slot: where it is in the frame; per value: where its cell is */
    uint64_t *slot_at = nullptr, *cell = nullptr;
    /* per value: the block it is made in, whether it is kept */
    uint64_t *home = nullptr, *is_kept = nullptr;
    /* the values used outside their blocks, numbered, and sets of those */
    uint64_t *number = nullptr, *numbered = nullptr;
    uint64_t *live = nullptr;
    uint32_t live_count = 0, live_words = 0;
    /* per block: the value of the invoke it is behind; whether it suspends */
    uint64_t *result = nullptr, *suspends = nullptr;
    vir::Editor *ed = nullptr;
    vir::Block start{}; /* b0 as it was */
    uint32_t own = 0;   /* the frame's address */
    uint32_t block = 0; /* the one being copied, by its old number */
    uint32_t at = 0;    /* the instruction being copied: its source location */
    uint32_t suspend_count = 0;
    /* where each suspend goes on */
    uint64_t *resumes = nullptr;
};

bool CoroutineSplit::merge(uint64_t *to, const uint64_t *from, uint32_t width)
{
    bool changed = false;
    for (uint32_t i = 0; i < width; i++) {
        const uint64_t all = to[i] | from[i];
        changed = changed || all != to[i];
        to[i] = all;
    }
    return changed;
}

bool CoroutineSplit::allocate()
{
    const size_t values = count, sets = (size_t{blocks} * 3 + values + 1);
    const size_t all =
        sets * words + values * 5 + size_t{blocks} * 3 + size_t{slots} + 8;
    memory = static_cast<uint64_t *>(calloc(all, sizeof(uint64_t)));
    if (!memory)
        common::out_of_memory();
    uint64_t *next = memory;
    base = next;
    next += values * words;
    reached = next;
    next += size_t{blocks} * words;
    needed = next;
    next += size_t{blocks} * words;
    kills = next;
    next += size_t{blocks} * words;
    escaped = next;
    next += words;
    slot_at = next;
    next += slots;
    cell = next;
    next += values;
    home = next;
    next += values;
    is_kept = next;
    next += values;
    number = next;
    next += values;
    numbered = next;
    next += values;
    result = next;
    next += blocks;
    suspends = next;
    next += blocks;
    resumes = next;
    std::fill_n(slot_at, slots, none);
    std::fill_n(cell, count, none);
    std::fill_n(number, count, none);
    return true;
}

/* which block each value is made in, and which blocks suspend */
void CoroutineSplit::number_blocks()
{
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
            home[i] = b;
        const uint32_t last = vir::block_terminator(f, b);
        const vir::Insn &in = f->insns[last];
        suspends[b] = in.op == vir::Op::Suspend;
        if (in.op != vir::Op::Invoke || in.type == vir::Type::Void)
            continue;
        vir::OperandIterator it{};
        vir::operand_iterator_init(&it, f, &f->insns[last], true);
        if (const uint32_t *normal = vir::operand_iterator_next(&it)) {
            if (result[*normal]) /* (rule E2) */
                VBUG("two invokes go on in one block");
            result[*normal] = last;
        }
    }
}

static uint32_t position_of(const vir::Function *f, const vir::Insn &x,
                            const vir::OperandIterator &it, const uint32_t *p)
{
    if (x.op == vir::Op::Br)
        return static_cast<uint32_t>(p - &f->extra[x.c]);
    return it.pos;
}

/* SPEC-vir.md 6.3: what each value is an address in */
void CoroutineSplit::find_bases()
{
    for (uint32_t i = 1; i < f->constant_count; i++)
        if (f->insns[i].op == vir::Op::Slotaddr)
            add(row(base, i, words), f->insns[i].a);
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t i = f->constant_count; i < count; i++) {
            vir::Insn in = f->insns[i];
            if (vir::opcode_is_constant(in.op))
                continue;
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &in, false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                uint32_t out = 0;
                if (vir::verify_exposure_use(f, &in, i,
                                             position_of(f, in, it, p), &out) ==
                    vir::VirVerifyExposureFlow)
                    changed = merge(row(base, out, words), row(base, *p, words),
                                    words) ||
                              changed;
            }
        }
    }
}

/* the slot that in writes all of, or none: its first operand's */
uint32_t CoroutineSplit::written_whole(const vir::Insn &in) const
{
    const vir::Insn &to = f->insns[in.a];
    uint64_t size = 0;
    if (in.op == vir::Op::Store)
        size = uint64_t{1} << (in.flags & 3u);
    else if (in.op == vir::Op::Memcpy || in.op == vir::Op::Memset)
        size = static_cast<uint64_t>(f->insns[in.c].c) << 32 | f->insns[in.c].b;
    if (!size || to.op != vir::Op::Slotaddr || to.b || to.c ||
        f->slot[to.a].size > size)
        return UINT32_MAX;
    return to.a;
}

void CoroutineSplit::find_accesses()
{
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            vir::Insn in = f->insns[i];
            if (vir::opcode_is_constant(in.op))
                continue;
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &in, false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                uint32_t out = 0;
                const int how = vir::verify_exposure_use(
                    f, &in, i, position_of(f, in, it, p), &out);
                merge(row(reached, b, words), row(base, *p, words), words);
                if (it.pos || written_whole(in) == UINT32_MAX)
                    for (uint32_t n = 0; n < words; n++)
                        row(needed, b, words)[n] |=
                            row(base, *p, words)[n] & ~row(kills, b, words)[n];
                if (how == vir::VirVerifyExposureSink)
                    merge(escaped, row(base, *p, words), words);
            }
            if (const uint32_t s = written_whole(in); s != UINT32_MAX)
                add(row(kills, b, words), s);
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = 0; b < blocks; b++) {
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                changed = merge(row(reached, *to, words),
                                row(reached, b, words), words) ||
                          changed;
        }
        for (uint32_t b = blocks; b-- > 0;) {
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                for (uint32_t n = 0; n < words; n++) {
                    uint64_t &here = row(needed, b, words)[n];
                    const uint64_t all = here | (row(needed, *to, words)[n] &
                                                 ~row(kills, b, words)[n]);
                    changed = changed || all != here;
                    here = all;
                }
        }
    }
}

uint64_t CoroutineSplit::take(uint64_t size, uint64_t align)
{
    const uint64_t offset = valign_up(frame.size, align);
    frame.size = offset + size;
    frame.align = std::max(frame.align, static_cast<uint32_t>(align));
    return offset;
}

void CoroutineSplit::place_slots()
{
    if (!slots)
        return;
    find_bases();
    find_accesses();
    for (uint32_t b = 0; b < blocks; b++) {
        if (!suspends[b])
            continue;
        const uint32_t next = f->insns[vir::block_terminator(f, b)].a;
        const uint64_t *before = row(reached, b, words);
        const uint64_t *behind = row(needed, next, words);
        const uint32_t *over =
            &f->extra[f->insns[vir::block_terminator(f, b)].b];
        for (uint32_t s = 0; s < slots; s++) {
            bool is_over = false;
            for (uint32_t i = 1; i <= over[0]; i++)
                is_over = is_over || over[i] == s;
            if (slot_at[s] == none && !is_over && has(before, s) &&
                (has(behind, s) || has(escaped, s)))
                slot_at[s] = take(f->slot[s].size, f->slot[s].align);
        }
    }
}

/* the values that are used in another block than their own */
void CoroutineSplit::number_values()
{
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            if (vir::opcode_is_constant(f->insns[i].op))
                continue;
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                const vir::Insn &made = f->insns[*p];
                if (*p < f->constant_count || home[*p] == b ||
                    number[*p] != none || made.op == vir::Op::Param ||
                    vir::opcode_is_constant(made.op))
                    continue;
                number[*p] = live_count;
                numbered[live_count++] = *p;
            }
        }
    }
}

/* ... and those of them that are used behind a suspend they are made before */
void CoroutineSplit::find_live()
{
    number_values();
    if (!live_count)
        return;
    live_words = (live_count + bits_per_word - 1) / bits_per_word;
    live = static_cast<uint64_t *>(
        calloc(size_t{blocks} * 2 * live_words, sizeof(uint64_t)));
    if (!live)
        common::out_of_memory();
    /* per block: what it makes */
    uint64_t *makes = live + size_t{blocks} * live_words;
    for (uint32_t i = 0; i < live_count; i++)
        add(row(makes, static_cast<uint32_t>(home[numbered[i]]), live_words),
            i);
    for (uint32_t b = 0; b < blocks; b++) {
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            if (vir::opcode_is_constant(f->insns[i].op))
                continue;
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &f->insns[i], false);
            while (const uint32_t *p = vir::operand_iterator_next(&it))
                if (number[*p] != none && home[*p] != b)
                    add(row(live, b, live_words),
                        static_cast<uint32_t>(number[*p]));
        }
    }
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = blocks; b-- > 0;) {
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it{};
            vir::operand_iterator_init(&it, f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it)) {
                uint64_t *here = row(live, b, live_words);
                const uint64_t *there = row(live, *to, live_words);
                const uint64_t *own_values = row(makes, b, live_words);
                for (uint32_t i = 0; i < live_words; i++) {
                    const uint64_t all = here[i] | (there[i] & ~own_values[i]);
                    changed = changed || all != here[i];
                    here[i] = all;
                }
            }
        }
    }
    for (uint32_t b = 0; b < blocks; b++) {
        if (!suspends[b])
            continue;
        const uint32_t next = f->insns[vir::block_terminator(f, b)].a;
        const uint64_t *behind = row(live, next, live_words);
        for (uint32_t i = 0; i < live_count; i++)
            if (has(behind, i))
                require(static_cast<uint32_t>(numbered[i]));
    }
    free(live);
    live = nullptr;
}

/* an address in the frame */
bool CoroutineSplit::is_place(uint32_t v) const
{
    const vir::Insn *in = &f->insns[v];
    while (in->op == vir::Op::Ptradd)
        in = &f->insns[in->a];
    return (in->op == vir::Op::Param && !in->a) ||
           (in->op == vir::Op::Slotaddr && slot_at[in->a] != none);
}

/* v is to be had behind a suspend */
void CoroutineSplit::require(uint32_t v)
{
    while (true) {
        const vir::Insn &in = f->insns[v];
        if (v < f->constant_count || vir::opcode_is_constant(in.op) ||
            in.op == vir::Op::Param || is_kept[v])
            return;
        is_kept[v] = 1;
        if (!is_place(v)) {
            const uint32_t size = vir::type_size(in.type);
            if (!size)
                VBUG("a value over a suspend is of no one type");
            cell[v] = take(size, size);
            return;
        }
        require(in.b);
        v = in.a;
    }
}

uint32_t CoroutineSplit::insert(vir::Insn y)
{
    return ed->insert(y, at);
}

uint32_t CoroutineSplit::constant(vir::Type t, uint64_t v)
{
    return insert({.op = vir::Op::Iconst,
                   .type = t,
                   .b = static_cast<uint32_t>(v),
                   .c = static_cast<uint32_t>(v >> 32)});
}

uint32_t CoroutineSplit::in_frame(uint64_t offset)
{
    if (!offset)
        return own;
    return insert({.op = vir::Op::Ptradd,
                   .type = vir::Type::Ptr,
                   .a = own,
                   .b = constant(vir::Type::I64, offset)});
}

/* of a naturally aligned access of so many bytes */
uint16_t CoroutineSplit::access_flags(uint32_t size)
{
    const auto align = static_cast<uint32_t>(std::countr_zero(size));
    return static_cast<uint16_t>(std::min(align, 3u) | align << 4);
}

void CoroutineSplit::store_cell(uint32_t v)
{
    if (cell[v] == none)
        return;
    const vir::Type t = f->insns[v].type;
    insert({.op = vir::Op::Store,
            .type = vir::Type::Void,
            .flags = access_flags(vir::type_size(t)),
            .a = in_frame(cell[v]),
            .b = ed->resolve(v)});
}

/* v as the block being copied has it */
uint32_t CoroutineSplit::value_of(uint32_t v)
{
    const vir::Insn in = f->insns[v];
    if (in.op == vir::Op::Slotaddr) {
        if (slot_at[in.a] == none)
            return v;
        return in_frame(slot_at[in.a] +
                        (static_cast<uint64_t>(in.c) << 32 | in.b));
    }
    if (!is_kept[v] || home[v] == block)
        return ed->resolve(v);
    if (cell[v] != none)
        return insert({.op = vir::Op::Load,
                       .type = in.type,
                       .flags = access_flags(vir::type_size(in.type)),
                       .a = in_frame(cell[v])});
    const uint32_t from = value_of(in.a);
    return insert({.op = vir::Op::Ptradd,
                   .type = vir::Type::Ptr,
                   .flags = in.flags,
                   .a = from,
                   .b = value_of(in.b)});
}

void CoroutineSplit::copy(uint32_t i)
{
    at = i;
    const vir::Insn old = f->insns[i];
    if (old.op == vir::Op::Param || old.op == vir::Op::Nop)
        return;
    if (vir::opcode_is_constant(old.op)) {
        ed->copy(i);
        return;
    }
    /* (the operands first: what makes them comes before it) */
    vir::OperandIterator it{};
    vir::operand_iterator_init(&it, f, &f->insns[i], false);
    while (uint32_t *p = vir::operand_iterator_next(&it))
        *p = value_of(*p);
    if (old.op == vir::Op::Suspend) {
        suspend(old.a);
        return;
    }
    ed->copy(i);
    /* (value_of reads it as it was) */
    f->insns[i] = old;
}

void CoroutineSplit::store_state(uint32_t to)
{
    const uint32_t address = in_frame(frame.state);
    insert({.op = vir::Op::Store,
            .type = vir::Type::Void,
            .flags = access_flags(frame.state_size),
            .a = address,
            .b = constant(vir::Type::I32, to)});
}

uint32_t CoroutineSplit::load_state()
{
    const uint32_t address = in_frame(frame.state);
    if (frame.state_size == 4)
        return insert({.op = vir::Op::Load,
                       .type = vir::Type::I32,
                       .flags = access_flags(frame.state_size),
                       .a = address});
    const uint32_t state = insert({.op = vir::Op::Load,
                                   .type = vir::Type::I64,
                                   .flags = access_flags(frame.state_size),
                                   .a = address});
    return insert({.op = vir::Op::Trunc, .type = vir::Type::I32, .a = state});
}

void CoroutineSplit::suspend(uint32_t next)
{
    const uint32_t number_of_it = frame.first_suspended + suspend_count;
    resumes[suspend_count++] = next;
    store_state(number_of_it);
    const uint32_t no_values = 0;
    insert({.op = vir::Op::Ret,
            .type = vir::Type::Void,
            .c = vir::extra_add(f, &no_values, 1)});
}

void CoroutineSplit::copy_block(uint32_t b)
{
    /* (b0's own range is the new start's by now) */
    vir::Block k = f->blocks[b];
    if (!b)
        k = start;
    const bool is_pad = (k.flags & vir::VirBlockFlagLpad) != 0;
    block = b;
    if (b)
        ed->block_restart(b);
    else
        ed->block_add(0);
    const uint32_t end = k.first + k.insn_count;
    uint32_t i = k.first;
    for (; i < k.first + k.parameter_count; i++)
        ed->copy(i);
    for (uint32_t n = k.first; n < i; n++)
        store_cell(n);
    if (result[b])
        store_cell(static_cast<uint32_t>(result[b]));
    if (is_pad)
        ed->copy(i++);
    for (; i < end; i++) {
        /* (an invoke's result is stored behind it) */
        const bool is_last = vir::opcode_is_terminator(f->insns[i].op);
        copy(i);
        if (!is_last)
            store_cell(i);
    }
}

/* the function's new start: b0 is where it began */
void CoroutineSplit::enter()
{
    start = f->blocks[0];
    ed->block_restart(0);
    for (uint32_t i = start.first; i < start.first + start.insn_count; i++)
        if (f->insns[i].op == vir::Op::Param) {
            at = i;
            const uint32_t made = ed->copy(i);
            if (!f->insns[i].a)
                own = made;
        }
}

bool CoroutineSplit::run()
{
    if (!allocate())
        return false;
    number_blocks();
    place_slots();
    find_live();
    vir::Editor editor(f);
    ed = &editor;
    enter();
    if (!own)
        VBUG("a coroutine without the address of its frame");
    const uint32_t state = load_state();
    /* (its cases are the suspends, which are found on the way) */
    uint32_t total = 0;
    for (uint32_t b = 0; b < blocks; b++)
        total += static_cast<uint32_t>(suspends[b]);
    const uint32_t cases = vir::extra_add(f, &total, 1);
    const uint32_t body = f->block_count;
    for (uint32_t i = 0; i < total; i++) {
        const std::array<uint32_t, 3> arm{
            frame.first_suspended + i, frame.first_suspended + i, body + 1 + i};
        vir::extra_add(f, arm.data(), arm.size());
    }
    insert({.op = vir::Op::Switch,
            .type = vir::Type::Void,
            .a = state,
            .b = body,
            .c = cases});
    for (uint32_t b = 0; b < blocks; b++)
        copy_block(b);
    for (uint32_t i = 0; i < suspend_count; i++) {
        ed->block_add(0);
        store_state(frame.running);
        const uint32_t no_values = 0;
        insert({.op = vir::Op::Br,
                .type = vir::Type::Void,
                .a = static_cast<uint32_t>(resumes[i]),
                .c = vir::extra_add(f, &no_values, 1)});
    }
    if (f->block_count != body + 1 + total)
        VBUG("a coroutine's suspends are not where they were counted");
    return ed->finish();
}

} // namespace

bool coroutine_split(vir::Function *f, vir::CoroutineFrame &frame)
{
    CoroutineSplit split(f, frame);
    return split.run();
}

} // namespace vir
