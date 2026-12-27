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
 * or given to a call, may be read at any time until a `memset` of no bytes says
 * that it is over.  Two slots that are never in use together may have the same
 * place: at the start of the later of two that are, the earlier one may be in
 * use.  A call is no start where its slot is in use on every way there, those
 * on which a flag has the value it was tested for.  A slot that is only written
 * constants, a flag, is not read where it is known which one it has, and what
 * is behind a branch that such a flag never takes needs nothing.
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
#include "common/vector.h"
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
        free(placed);
        certain.release();
        questions.release();
        by_slot.release();
        by_answer.release();
        placed_index.release();
        is_due.release();
        looked_at.release();
        changed_at.release();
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
    static void remove(uint64_t *set, uint32_t i)
    {
        set[i / bits_per_word] &= ~(uint64_t{1} << (i % bits_per_word));
    }
    bool allocate();
    void number_blocks();
    void find_bases();
    uint32_t written_whole(const vir::Insn &in) const;
    uint32_t flag_of(const vir::Insn &in, uint32_t size) const;
    void find_flags();
    void follow_flags(uint32_t b, uint32_t *state);
    bool may_go(uint32_t b, uint32_t to) const;
    static bool meet(uint32_t *to, const uint32_t *from, uint32_t n);
    void find_kept();
    /* a branch on a flag asks whether a slot is in use for certain where the
       flag has a value: which is `answer`, twice the flag's number and one more
       where it is not 0 */
    struct Question {
        uint32_t slot, answer; /* the slot by its number in `placed` */
        uint32_t next_of_slot, next_of_answer;
    };
    static constexpr uint32_t no_more = UINT32_MAX;
    uint64_t *certain_at(uint32_t b)
    {
        return certain.data() + static_cast<size_t>(b) * certain_words;
    }
    void ask(uint32_t slot, uint32_t answer);
    void ask_behind(uint32_t b, uint32_t answer, uint32_t depth);
    void find_questions();
    void find_certain();
    void begin_certain(uint32_t slot, uint64_t *now) const;
    bool pass_certain(uint32_t b, uint32_t to);
    void follow_certain(const vir::Insn &in, uint64_t *now) const;
    uint32_t flag_tested(uint32_t b) const;
    void find_together();
    void note_together(const uint64_t *used, const uint64_t *now, bool is_call);
    uint32_t ended_by(const vir::Insn &in) const;
    void follow_reached(uint32_t b, uint64_t *now, bool notes);
    void pass_reached();
    uint64_t place(uint32_t s, uint64_t from) const;
    void find_accesses();
    bool pass_back(uint64_t *sets, const uint64_t *without, uint32_t width,
                   uint32_t b, bool asks_flags);
    void follow_back(uint64_t *sets, const uint64_t *without, uint32_t width,
                     bool asks_flags);
    void place_slots();
    void number_values();
    void find_live();
    bool is_place(uint32_t v) const;
    uint32_t bytes_of(uint32_t v, uint32_t size) const;
    uint32_t load_cell(uint32_t v);
    void require(uint32_t v);
    uint64_t take(uint64_t size, uint64_t align);
    uint32_t insert(vir::Insn y);
    uint32_t constant(vir::Type t, uint64_t v);
    uint32_t in_frame(uint64_t offset);
    static uint16_t access_flags(uint32_t size);
    [[nodiscard]] uint16_t access_flags(vir::Type type) const;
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
    /* per value: the slots it is an address in; per block: those in use at its
       start, and those read from there on */
    uint64_t *base = nullptr, *reached = nullptr, *needed = nullptr;
    /* ... and those the block writes whole: what was in them is not needed */
    uint64_t *kills = nullptr;
    uint64_t *escaped = nullptr;
    uint64_t *now_reached = nullptr; /* where a block is followed */
    /* per slot: where it is in the frame; per value: where its cell is */
    uint64_t *slot_at = nullptr, *cell = nullptr;
    /* the slots that are placed so far */
    uint32_t *placed = nullptr;
    uint32_t placed_count = 0;
    /* per block, at its start, a set: of the slots in `placed`, those in use on
       every way there; behind them, of the questions, those whose slot is so on
       every way on which the flag has the value; and of the answers, those
       that the flag has on no way there, whose questions are all in the set
       whatever happens.  Then the same for the block at hand, and for a way out
       of it */
    common::vector<uint64_t> certain;
    uint32_t certain_words = 0;
    common::vector<Question> questions;
    /* the first question of each */
    common::vector<uint32_t> by_slot, by_answer;
    common::vector<uint32_t> placed_index; /* per slot, or no_more */
    common::vector<uint8_t> is_due;        /* per block: to be followed again */
    /* per block, by a count of steps: when it was looked at, and when its set
       last changed */
    common::vector<uint32_t> looked_at, changed_at;
    /* per slot: those that have something at a time when it has */
    uint64_t *conflicts = nullptr;
    /* per slot: its number as a flag; per value: the constant that a load of
       one has, or 0 */
    uint32_t *flag = nullptr, *known = nullptr;
    uint32_t *cell_size = nullptr; /* per value */
    uint32_t flags = 0;
    /* per block: it may run */
    uint64_t *is_live = nullptr;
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
    const size_t values = count,
                 sets = (size_t{blocks} * 3 + values + slots + 2);
    const size_t all =
        sets * words + values * 5 + size_t{blocks} * 4 + size_t{slots} + 8;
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
    now_reached = next;
    next += words;
    conflicts = next;
    next += size_t{slots} * words;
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
    is_live = next;
    next += blocks;
    resumes = next;
    placed = static_cast<uint32_t *>(
        calloc(size_t{slots} * 2 + values * 2, sizeof(uint32_t)));
    if (!placed)
        common::out_of_memory();
    flag = placed + slots;
    known = flag + slots;
    cell_size = known + values;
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
        vir::OperandIterator it =
            vir::operand_iterator(f, &f->insns[last], true);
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
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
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

/* into b's set what is in those of the blocks it goes on in, but for what it
   has in `without` */
bool CoroutineSplit::pass_back(uint64_t *sets, const uint64_t *without,
                               uint32_t width, uint32_t b, bool asks_flags)
{
    uint64_t *here = row(sets, b, width);
    const uint64_t *own_values = without + static_cast<size_t>(b) * width;
    bool changed = false;
    vir::OperandIterator it =
        vir::operand_iterator(f, &f->insns[vir::block_terminator(f, b)], true);
    while (const uint32_t *to = vir::operand_iterator_next(&it)) {
        if (changed_at[*to] < looked_at[b] || (asks_flags && !may_go(b, *to)))
            continue;
        const uint64_t *there = row(sets, *to, width);
        for (uint32_t i = 0; i < width; i++) {
            const uint64_t all = here[i] | (there[i] & ~own_values[i]);
            changed = changed || all != here[i];
            here[i] = all;
        }
    }
    return changed;
}

/* ... until nothing changes */
void CoroutineSplit::follow_back(uint64_t *sets, const uint64_t *without,
                                 uint32_t width, bool asks_flags)
{
    looked_at.assign(blocks, 0);
    changed_at.assign(blocks, 0);
    uint32_t step = 0;
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = blocks; b-- > 0;) {
            const bool is_more = pass_back(sets, without, width, b, asks_flags);
            looked_at[b] = ++step;
            if (is_more)
                changed_at[b] = step;
            changed = changed || is_more;
        }
    }
}

void CoroutineSplit::find_accesses()
{
    for (uint32_t b = 0; b < blocks; b++) {
        if (!is_live[b])
            continue;
        const vir::Block &k = f->blocks[b];
        for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
            vir::Insn in = f->insns[i];
            if (vir::opcode_is_constant(in.op))
                continue;
            if (const uint32_t s = ended_by(in); s != UINT32_MAX) {
                add(row(kills, b, words), s);
                continue;
            }
            vir::OperandIterator it = vir::operand_iterator(f, &in, false);
            while (const uint32_t *p = vir::operand_iterator_next(&it)) {
                uint32_t out = 0;
                const int how = vir::verify_exposure_use(
                    f, &in, i, position_of(f, in, it, p), &out);
                if (!known[i] && (it.pos || written_whole(in) == UINT32_MAX))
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
    pass_reached();
    follow_back(needed, kills, words, true);
}

/* the slot that in says is over, or none */
uint32_t CoroutineSplit::ended_by(const vir::Insn &in) const
{
    if (in.op != vir::Op::Memset || f->insns[in.c].b || f->insns[in.c].c ||
        f->insns[in.a].op != vir::Op::Slotaddr)
        return UINT32_MAX;
    return f->insns[in.a].a;
}

/* the slots in use at b's end, from those at its start.  notes: which are so at
   the same time, of those that are placed */
void CoroutineSplit::follow_reached(uint32_t b, uint64_t *now, bool notes)
{
    const vir::Block &k = f->blocks[b];
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        vir::Insn in = f->insns[i];
        if (vir::opcode_is_constant(in.op))
            continue;
        if (const uint32_t s = ended_by(in); s != UINT32_MAX) {
            remove(now, s);
            if (notes)
                follow_certain(in, certain_at(blocks));
            continue;
        }
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while (const uint32_t *p = vir::operand_iterator_next(&it)) {
            merge(now, row(base, *p, words), words);
            if (notes)
                note_together(row(base, *p, words), now,
                              in.op == vir::Op::Call ||
                                  in.op == vir::Op::Invoke);
        }
        if (notes)
            follow_certain(in, certain_at(blocks));
    }
}

/* those of `used` are in use together with those that are so now: of two that
   are, one was when the other one began to be.  (that both may be where two ways
   meet says nothing, so a call that is given what certainly is in use already
   says nothing either: a destructor's, behind a flag) */
void CoroutineSplit::note_together(const uint64_t *used, const uint64_t *now,
                                   bool is_call)
{
    const uint64_t *in_use = certain_at(blocks);
    for (uint32_t i = 0; i < placed_count; i++)
        if (has(used, placed[i]) && !(is_call && has(in_use, i)))
            merge(row(conflicts, placed[i], words), now, words);
}

/* the slots in use at each block's start: used on a way there, and not over
   since */
void CoroutineSplit::pass_reached()
{
    is_due.assign(blocks, 1);
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = 0; b < blocks; b++) {
            if (!is_live[b] || !is_due[b])
                continue;
            is_due[b] = 0;
            std::copy_n(row(reached, b, words), words, now_reached);
            follow_reached(b, now_reached, false);
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                if (may_go(b, *to) &&
                    merge(row(reached, *to, words), now_reached, words)) {
                    is_due[*to] = 1;
                    changed = true;
                }
        }
    }
}

/* the slot that in, a Load or Store of size bytes, reads or writes all of, at
   its own address; or none */
uint32_t CoroutineSplit::flag_of(const vir::Insn &in, uint32_t size) const
{
    if (in.op != vir::Op::Load && in.op != vir::Op::Store)
        return UINT32_MAX;
    const vir::Insn &from = f->insns[in.a];
    if (from.op != vir::Op::Slotaddr || from.b || from.c ||
        f->slot[from.a].size != size || size != (1u << (in.flags & 3u)))
        return UINT32_MAX;
    return from.a;
}

/* into one that says more: 0 nothing is known yet, 1 it may be anything, else
   the constant */
bool CoroutineSplit::meet(uint32_t *to, const uint32_t *from, uint32_t n)
{
    bool changed = false;
    for (uint32_t i = 0; i < n; i++) {
        uint32_t made = to[i];
        if (!made)
            made = from[i];
        else if (from[i] && from[i] != made)
            made = 1;
        changed = changed || made != to[i];
        to[i] = made;
    }
    return changed;
}

/* what the flags are at b's end, from state, what they are at its start */
void CoroutineSplit::follow_flags(uint32_t b, uint32_t *state)
{
    const vir::Block &k = f->blocks[b];
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        const vir::Insn &in = f->insns[i];
        const uint32_t s = flag_of(in, 1);
        if (s == UINT32_MAX || !flag[s])
            continue;
        uint32_t &now = state[flag[s] - 1];
        if (in.op == vir::Op::Store) {
            now = 2 + f->insns[in.b].b;
            continue;
        }
        known[i] = 0;
        if (now > 1)
            known[i] = now;
    }
}

/* whether b may go on in `to`, one of its successors, as far as flags say */
bool CoroutineSplit::may_go(uint32_t b, uint32_t to) const
{
    const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
    if (last.op != vir::Op::Brif || last.b == last.c)
        return true;
    uint32_t condition = last.a;
    while (f->insns[condition].op == vir::Op::Trunc)
        condition = f->insns[condition].a;
    if (!known[condition])
        return true;
    if (known[condition] != 2)
        return to == last.b;
    return to == last.c;
}

/* which value the loads of flags have, where that is known.  A flag is a slot
   of a byte that is only read, and written constants */
void CoroutineSplit::find_flags()
{
    constexpr uint32_t is_no_flag = UINT32_MAX;
    for (uint32_t i = f->constant_count; i < count; i++) {
        const vir::Insn &in = f->insns[i];
        if (vir::opcode_is_constant(in.op) || ended_by(in) != UINT32_MAX)
            continue;
        const uint32_t whole = flag_of(in, 1);
        const bool is_written = in.op == vir::Op::Store;
        const bool is_right =
            whole != UINT32_MAX &&
            (!is_written || (f->insns[in.b].op == vir::Op::Iconst &&
                             f->insns[in.b].b <= UINT8_MAX));
        if (is_right && !flag[whole])
            flag[whole] = 1;
        vir::Insn copied = in;
        vir::OperandIterator it = vir::operand_iterator(f, &copied, false);
        while (const uint32_t *p = vir::operand_iterator_next(&it))
            for (uint32_t n = 0; n < words; n++)
                for (uint64_t left = row(base, *p, words)[n]; left;
                     left &= left - 1) {
                    const uint32_t s =
                        n * bits_per_word +
                        static_cast<uint32_t>(std::countr_zero(left));
                    if (!is_right || s != whole)
                        flag[s] = is_no_flag;
                }
    }
    for (uint32_t s = 0; s < slots; s++) {
        if (flag[s] == is_no_flag)
            flag[s] = 0;
        if (flag[s])
            flag[s] = ++flags;
    }
    if (!flags) {
        std::fill_n(is_live, blocks, uint64_t{1});
        return;
    }
    /* (at each block's start, and then at the end of the one at hand) */
    auto *states = static_cast<uint32_t *>(
        calloc((size_t{blocks} + 1) * flags, sizeof(uint32_t)));
    if (!states)
        common::out_of_memory();
    uint32_t *now = states + size_t{blocks} * flags;
    std::fill_n(states, flags, 1u);
    is_live[0] = 1;
    is_due.assign(blocks, 0);
    is_due[0] = 1;
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = 0; b < blocks; b++) {
            if (!is_due[b])
                continue;
            is_due[b] = 0;
            const uint32_t *before = states + size_t{b} * flags;
            std::copy_n(before, flags, now);
            follow_flags(b, now);
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it)) {
                if (!may_go(b, *to))
                    continue;
                if (meet(states + size_t{*to} * flags, now, flags) ||
                    !is_live[*to]) {
                    is_due[*to] = 1;
                    changed = true;
                }
                is_live[*to] = 1;
            }
        }
    }
    free(states);
}

/* the slots that are in the frame: slot_at is 0 for them */
void CoroutineSplit::find_kept()
{
    for (uint32_t b = 0; b < blocks; b++) {
        if (!suspends[b])
            continue;
        const uint32_t next = f->insns[vir::block_terminator(f, b)].a;
        const uint64_t *before = row(reached, next, words);
        const uint64_t *behind = row(needed, next, words);
        for (uint32_t s = 0; s < slots; s++)
            if (slot_at[s] == none && has(before, s) &&
                (has(behind, s) || has(escaped, s))) {
                slot_at[s] = 0;
                placed[placed_count++] = s;
            }
    }
}

void CoroutineSplit::ask(uint32_t slot, uint32_t answer)
{
    bool is_new = true;
    for (uint32_t q = by_slot[slot]; q != no_more;
         q = questions[q].next_of_slot)
        is_new = is_new && questions[q].answer != answer;
    if (!is_new)
        return;
    questions.push_back({.slot = slot,
                         .answer = answer,
                         .next_of_slot = by_slot[slot],
                         .next_of_answer = by_answer[answer]});
    by_slot[slot] = by_answer[answer] = questions.size() - 1;
}

/* of the slots that the calls in b, and a few blocks behind it, are given */
void CoroutineSplit::ask_behind(uint32_t b, uint32_t answer, uint32_t depth)
{
    const vir::Block &k = f->blocks[b];
    for (uint32_t i = k.first; i < k.first + k.insn_count; i++) {
        vir::Insn in = f->insns[i];
        if (in.op != vir::Op::Call && in.op != vir::Op::Invoke)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &in, false);
        while (const uint32_t *p = vir::operand_iterator_next(&it))
            for (uint32_t n = 0; n < words; n++)
                for (uint64_t left = row(base, *p, words)[n]; left;
                     left &= left - 1) {
                    const uint32_t slot =
                        placed_index[n * bits_per_word +
                                     static_cast<uint32_t>(
                                         std::countr_zero(left))];
                    if (slot != no_more)
                        ask(slot, answer);
                }
    }
    if (!depth)
        return;
    vir::OperandIterator it =
        vir::operand_iterator(f, &f->insns[vir::block_terminator(f, b)], true);
    while (const uint32_t *to = vir::operand_iterator_next(&it))
        ask_behind(*to, answer, depth - 1);
}

void CoroutineSplit::find_questions()
{
    constexpr uint32_t depth = 2;
    for (uint32_t b = 0; b < blocks; b++) {
        const uint32_t tested = flag_tested(b);
        if (!is_live[b] || !tested)
            continue;
        const vir::Insn &last = f->insns[vir::block_terminator(f, b)];
        ask_behind(last.b, tested * 2 - 1, depth);
        ask_behind(last.c, tested * 2 - 2, depth);
    }
}

/* the slot is in use from here on, on every way */
void CoroutineSplit::begin_certain(uint32_t slot, uint64_t *now) const
{
    add(now, slot);
    for (uint32_t q = by_slot[slot]; q != no_more;
         q = questions[q].next_of_slot)
        add(now, placed_count + q);
}

/* what is in use for certain behind in, from what is so before it */
void CoroutineSplit::follow_certain(const vir::Insn &in, uint64_t *now) const
{
    const uint32_t answers = placed_count + questions.size();
    if (const uint32_t s = ended_by(in); s != UINT32_MAX) {
        const uint32_t slot = placed_index[s];
        if (slot == no_more)
            return;
        remove(now, slot);
        for (uint32_t q = by_slot[slot]; q != no_more;
             q = questions[q].next_of_slot)
            if (!has(now, answers + questions[q].answer))
                remove(now, placed_count + q);
        return;
    }
    vir::Insn copied = in;
    vir::OperandIterator it = vir::operand_iterator(f, &copied, false);
    while (const uint32_t *p = vir::operand_iterator_next(&it))
        for (uint32_t n = 0; n < words; n++)
            for (uint64_t left = row(base, *p, words)[n]; left;
                 left &= left - 1) {
                const uint32_t s =
                    n * bits_per_word +
                    static_cast<uint32_t>(std::countr_zero(left));
                if (placed_index[s] != no_more)
                    begin_certain(placed_index[s], now);
            }
    if (in.op != vir::Op::Store)
        return;
    const uint32_t written = flag_of(in, 1);
    if (written == UINT32_MAX || !flag[written])
        return;
    /* (it has the one value on every way, and the other one on none) */
    const uint32_t zero = flag[written] * 2 - 2,
                   answer = zero + std::min(f->insns[in.b].b, 1u),
                   other = zero * 2 + 1 - answer;
    remove(now, answers + answer);
    for (uint32_t q = by_answer[answer]; q != no_more;
         q = questions[q].next_of_answer) {
        remove(now, placed_count + q);
        if (has(now, questions[q].slot))
            add(now, placed_count + q);
    }
    add(now, answers + other);
    for (uint32_t q = by_answer[other]; q != no_more;
         q = questions[q].next_of_answer)
        add(now, placed_count + q);
}

/* the flag whose value decides where b, which ends in a Brif, goes on; 0: no
   flag does */
uint32_t CoroutineSplit::flag_tested(uint32_t b) const
{
    const uint32_t end = vir::block_terminator(f, b);
    const vir::Insn &last = f->insns[end];
    if (last.op != vir::Op::Brif || last.b == last.c)
        return 0;
    uint32_t condition = last.a;
    while (f->insns[condition].op == vir::Op::Trunc)
        condition = f->insns[condition].a;
    const uint32_t s = flag_of(f->insns[condition], 1);
    if (s == UINT32_MAX || !flag[s] || condition < f->blocks[b].first ||
        condition >= end)
        return 0;
    for (uint32_t i = condition + 1; i < end; i++)
        if (flag_of(f->insns[i], 1) == s && f->insns[i].op == vir::Op::Store)
            return 0;
    return flag[s];
}

/* what is certain at b's end, on the way to `to`.  true: less is there than was
   thought */
bool CoroutineSplit::pass_certain(uint32_t b, uint32_t to)
{
    const uint64_t *now = certain_at(blocks);
    if (const uint32_t tested = flag_tested(b)) {
        const uint32_t answers = placed_count + questions.size();
        uint32_t answer = tested * 2 - 2, other = answer + 1;
        if (to == f->insns[vir::block_terminator(f, b)].b)
            std::swap(answer, other);
        if (has(now, answers + answer))
            return false;
        uint64_t *way = certain_at(blocks + 1);
        std::copy_n(now, certain_words, way);
        for (uint32_t q = by_answer[answer]; q != no_more;
             q = questions[q].next_of_answer)
            if (has(now, placed_count + q))
                begin_certain(questions[q].slot, way);
        add(way, answers + other);
        for (uint32_t q = by_answer[other]; q != no_more;
             q = questions[q].next_of_answer)
            add(way, placed_count + q);
        now = way;
    }
    uint64_t *there = certain_at(to);
    bool changed = false;
    for (uint32_t i = 0; i < certain_words; i++) {
        const uint64_t both = there[i] & now[i];
        changed = changed || both != there[i];
        there[i] = both;
    }
    return changed;
}

/* what is in use at each block's start whichever way it is come to */
void CoroutineSplit::find_certain()
{
    placed_index.assign(slots, no_more);
    for (uint32_t i = 0; i < placed_count; i++)
        placed_index[placed[i]] = i;
    by_slot.assign(placed_count, no_more);
    by_answer.assign(size_t{flags} * 2, no_more);
    find_questions();
    certain_words =
        (placed_count + questions.size() + flags * 2) / bits_per_word + 1;
    certain.assign((size_t{blocks} + 2) * certain_words, UINT64_MAX);
    std::fill_n(certain.data(), certain_words, uint64_t{0});
    is_due.assign(blocks, 0);
    is_due[0] = 1;
    bool changed = true;
    while (changed) {
        changed = false;
        for (uint32_t b = 0; b < blocks; b++) {
            if (!is_due[b])
                continue;
            is_due[b] = 0;
            std::copy_n(certain_at(b), certain_words, certain_at(blocks));
            const vir::Block &k = f->blocks[b];
            for (uint32_t i = k.first; i < k.first + k.insn_count; i++)
                if (!vir::opcode_is_constant(f->insns[i].op))
                    follow_certain(f->insns[i], certain_at(blocks));
            const uint32_t last = vir::block_terminator(f, b);
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[last], true);
            while (const uint32_t *to = vir::operand_iterator_next(&it))
                if (may_go(b, *to) && pass_certain(b, *to)) {
                    is_due[*to] = 1;
                    changed = true;
                }
        }
    }
}

/* which of them have something at the same time */
void CoroutineSplit::find_together()
{
    if (!placed_count)
        return;
    find_certain();
    for (uint32_t b = 0; b < blocks; b++) {
        if (!is_live[b])
            continue;
        std::copy_n(row(reached, b, words), words, now_reached);
        std::copy_n(certain_at(b), certain_words, certain_at(blocks));
        follow_reached(b, now_reached, true);
    }
}

uint64_t CoroutineSplit::take(uint64_t size, uint64_t align)
{
    const uint64_t offset = valign_up(frame.size, align);
    frame.size = offset + size;
    frame.align = std::max(frame.align, static_cast<uint32_t>(align));
    return offset;
}

/* the first place for s where none is that it conflicts with */
uint64_t CoroutineSplit::place(uint32_t s, uint64_t from) const
{
    const uint64_t size = f->slot[s].size, align = f->slot[s].align;
    uint64_t offset = valign_up(from, align);
    bool is_free = false;
    while (!is_free) {
        is_free = true;
        for (uint32_t i = 0; i < placed_count; i++) {
            const uint32_t other = placed[i];
            if (other == s || slot_at[other] == none ||
                (!has(row(conflicts, s, words), other) &&
                 !has(row(conflicts, other, words), s)) ||
                slot_at[other] >= offset + size ||
                offset >= slot_at[other] + f->slot[other].size)
                continue;
            offset = valign_up(slot_at[other] + f->slot[other].size, align);
            is_free = false;
        }
    }
    return offset;
}

void CoroutineSplit::place_slots()
{
    if (!slots)
        return;
    find_bases();
    find_flags();
    find_accesses();
    find_kept();
    find_together();
    /* (the most aligned first, and of those the largest: the others fit into
       what is left between them) */
    const vir::Function *of = f;
    std::sort(placed, placed + placed_count, [of](uint32_t x, uint32_t y) {
        const auto &a = of->slot[x], &b = of->slot[y];
        if (a.align != b.align)
            return a.align > b.align;
        if (a.size != b.size)
            return a.size > b.size;
        return x < y;
    });
    for (uint32_t i = 0; i < placed_count; i++)
        slot_at[placed[i]] = none;
    const uint64_t from = frame.size;
    for (uint32_t i = 0; i < placed_count; i++) {
        const uint32_t s = placed[i];
        slot_at[s] = place(s, from);
        frame.size = std::max(frame.size, slot_at[s] + f->slot[s].size);
        frame.align = std::max(frame.align, f->slot[s].align);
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
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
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
            vir::OperandIterator it =
                vir::operand_iterator(f, &f->insns[i], false);
            while (const uint32_t *p = vir::operand_iterator_next(&it))
                if (number[*p] != none && home[*p] != b)
                    add(row(live, b, live_words),
                        static_cast<uint32_t>(number[*p]));
        }
    }
    follow_back(live, makes, live_words, false);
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

/* in how many bytes v is kept, of a type of `size`: it may be a smaller number
   without a sign */
uint32_t CoroutineSplit::bytes_of(uint32_t v, uint32_t size) const
{
    const vir::Insn *in = &f->insns[v];
    if (in->type != vir::Type::I32 && in->type != vir::Type::I64)
        return size;
    while (in->op == vir::Op::Trunc)
        in = &f->insns[in->a];
    if (in->op == vir::Op::Icmp || in->op == vir::Op::Fcmp)
        return 1;
    if ((in->op != vir::Op::Load && in->op != vir::Op::Ext) ||
        (in->flags & vir::VirInsnFlagMs))
        return size;
    return std::min(size, 1u << (in->flags & 3u));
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
            cell_size[v] = bytes_of(v, size);
            cell[v] = take(cell_size[v], cell_size[v]);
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

/* of a naturally aligned access of a value of `type` */
uint16_t CoroutineSplit::access_flags(vir::Type type) const
{
    /* (wasm32: a pointer in memory is four bytes) */
    if (type == vir::Type::Ptr && f->target == vir::Target::Wasm32)
        return access_flags(4);
    return access_flags(vir::type_size(type));
}

void CoroutineSplit::store_cell(uint32_t v)
{
    if (cell[v] == none)
        return;
    insert({.op = vir::Op::Store,
            .type = vir::Type::Void,
            .flags = access_flags(t),
            .a = in_frame(cell[v]),
            .b = ed->resolve(v)});
}

uint32_t CoroutineSplit::load_cell(uint32_t v)
{
    const vir::Type t = f->insns[v].type;
    const uint32_t from = in_frame(cell[v]);
    const uint16_t flags_of_it = access_flags(cell_size[v]);
    if (t != vir::Type::I32 || cell_size[v] == vir::type_size(t))
        return insert(
            {.op = vir::Op::Load, .type = t, .flags = flags_of_it, .a = from});
    const uint32_t whole = insert({.op = vir::Op::Load,
                                   .type = vir::Type::I64,
                                   .flags = flags_of_it,
                                   .a = from});
    return insert({.op = vir::Op::Trunc, .type = t, .a = whole});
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
                       .flags = access_flags(in.type),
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
    if (old.op == vir::Op::Param || old.op == vir::Op::Nop ||
        ended_by(old) != UINT32_MAX)
        return;
    if (known[i]) {
        ed->replace(i, constant(old.type, known[i] - 2));
        return;
    }
    if (vir::opcode_is_constant(old.op)) {
        ed->copy(i);
        return;
    }
    /* (the operands first: what makes them comes before it) */
    vir::OperandIterator it = vir::operand_iterator(f, &f->insns[i], false);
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
