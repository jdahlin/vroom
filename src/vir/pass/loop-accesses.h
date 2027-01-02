/*
 * What a loop's loads read and its stores write, for the passes that take a load out of a loop:
 * hoist-loop-loads, loop-carried-loads, and rotate-loops, which asks what the other two could do.
 */
#pragma once
#include <array>

#include "../vir-internal.h"
#include "common/checked-arithmetic.h"
#include "natural-loop.h"
#include "vir/integer-fold.h"
#include "vir/alias.h"
#include "vir/pass.h"

namespace vir
{

inline constexpr uint32_t HOIST_MOVED = 0x80000000u,
                          HOIST_NO_HOME = 0x7fffffffu, HOIST_WRITERS_MAX = 64,
                          HOIST_CHAIN_MAX = 8;
inline constexpr int64_t HOIST_OFFSET_MAX = int64_t{1} << 40;

struct LoopAccesses : vir::LoopFinder {
    /* f->scratch: per value its block, HOIST_NO_HOME: a constant */
    uint32_t *home = nullptr;
    /* per block: the stamp of the loop each round of which runs it */
    uint32_t *runs = nullptr;
    /* per block of the loop, for hoist_store_sinks: 0, or it has a store of the bytes asked about,
       or every way to it in the round passes one */
    static constexpr uint32_t STORES = 1, BEHIND_STORES = 2;
    uint32_t *covered = nullptr;
    std::array<uint32_t, HOIST_WRITERS_MAX> writers = {};
    uint32_t writer_count = 0;
    /* the function's pointers, as the pass found it: described for the first question, as most
       loops are left before there is one */
    const alias::Pointers &pointers() const
    {
        if (!described.f)
            described = alias::pointers_describe(f, context);
        return described;
    }
    const vir::PassContext *context = nullptr;
    mutable alias::Pointers described = {};
};

inline uint32_t hoist_home(const LoopAccesses *hoist, uint32_t v)
{
    return hoist->home[v] & ~HOIST_MOVED;
}

inline bool hoist_is_inside(const LoopAccesses *hoist, uint32_t v)
{
    uint32_t b = hoist_home(hoist, v);

    return b != HOIST_NO_HOME && hoist->in_loop[b] == hoist->stamp;
}

/* the bytes an access reads or writes, 0: not known */
inline uint32_t hoist_access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type t = in->type;

    if (in->op == vir::Op::Store)
        t = f->insns[in->b].type;
    if (t == vir::Type::I32 || t == vir::Type::I64)
        return 1u << vir::insn_width_log2(in->flags);
    return vir::type_size(t);
}

/* address v as a root value and constant offsets; false: an offset out of reach */
inline bool hoist_address(const vir::Function *f, uint32_t v, uint32_t *root,
                          int64_t *off)
{
    int64_t k = 0, sum = 0;

    while (f->insns[v].op == vir::Op::Ptradd &&
           vir::alias::integer_constant(f, f->insns[v].b, &k)) {
        if (!common::checked_add(sum, k, &sum))
            return false;
        if (sum <= -HOIST_OFFSET_MAX || sum >= HOIST_OFFSET_MAX)
            return false;
        v = f->insns[v].a;
    }
    *root = v;
    *off = sum;
    return true;
}

/* the same address: one value, or one addition made twice (address-sink makes one for each access) */
inline bool hoist_same_root(const vir::Function *f, uint32_t a, uint32_t b)
{
    const vir::Insn &x = f->insns[a], &y = f->insns[b];

    return a == b ||
           (x.op == vir::Op::Ptradd && y.op == vir::Op::Ptradd && x.a == y.a &&
            x.b == y.b) ||
           ((x.op == vir::Op::Symaddr || x.op == vir::Op::Slotaddr) &&
            x.op == y.op && x.a == y.a);
}

/* where in its symbol or slot root r of hoist_address is: `x` and `x + 8` are two constants and one root */
inline int64_t hoist_root_offset(const vir::Function *f, uint32_t r)
{
    const vir::Insn &in = f->insns[r];

    if (in.op != vir::Op::Symaddr && in.op != vir::Op::Slotaddr)
        return 0;
    return static_cast<int64_t>(in.b | static_cast<uint64_t>(in.c) << 32);
}

/* the w bytes at root + off and the other_w bytes at other_root + other_off have none in common */
inline bool hoist_bytes_apart(const vir::Function *f, uint32_t root,
                              int64_t off, int64_t w, uint32_t other_root,
                              int64_t other_off, int64_t other_w)
{
    int64_t begin = 0, other_begin = 0, end = 0, other_end = 0;

    if (!hoist_same_root(f, root, other_root) ||
        !common::checked_add(off, hoist_root_offset(f, root), &begin) ||
        !common::checked_add(other_off, hoist_root_offset(f, other_root),
                             &other_begin) ||
        !common::checked_add(begin, w, &end) ||
        !common::checked_add(other_begin, other_w, &other_end))
        return false;
    return end <= other_begin || other_end <= begin;
}

/* the loop's stores into H->writers; false: something else may write memory, or too many stores */
inline bool hoist_writers_collect(LoopAccesses *hoist, uint32_t count)
{
    const vir::Function *f = hoist->f;

    hoist->writer_count = 0;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block *k = &f->blocks[hoist->queue[i]];

        for (uint32_t v = k->first; v < k->first + k->insn_count; v++) {
            vir::Op op = f->insns[v].op;

            if (!(vir::opcode_info(op).effects &
                  (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)) &&
                op != vir::Op::Barrier && op != vir::Op::VaArg &&
                op != vir::Op::VaStart)
                continue;
            if (op != vir::Op::Store ||
                hoist->writer_count == HOIST_WRITERS_MAX)
                return false;
            hoist->writers[hoist->writer_count++] = v;
        }
    }
    return true;
}

/* no store of the loop may write the w bytes at root + off that a load reads */
inline bool hoist_bytes_unwritten(const LoopAccesses *hoist, uint32_t root,
                                  int64_t off, int64_t w, uint32_t tag)
{
    const vir::Function *f = hoist->f;

    for (uint32_t i = 0; i < hoist->writer_count; i++) {
        const vir::Insn *in = &f->insns[hoist->writers[i]];
        uint32_t r = 0;
        int64_t o = 0, sw = hoist_access_bytes(f, in);

        /* (a store of another type: SPEC 7.2; to the very bytes, a program that reads them as two
           types: the store is what it asked for, as in LLVM) */
        const bool known = sw && hoist_address(f, in->a, &r, &o);
        if (!vir::may_alias(tag, vir::access_tag(in)) &&
            (!known || r != root || o != off))
            continue;
        if (alias::accesses_distinct(
                hoist->pointers(),
                {.address = in->a, .bytes = static_cast<uint32_t>(sw)},
                {.address = root,
                 .bytes = static_cast<uint32_t>(w),
                 .offset = off}))
            continue;
        if (!known || !hoist_bytes_apart(f, root, off, w, r, o, sw))
            return false;
    }
    return true;
}

/* load v's address as constant offsets from a value outside the loop: the additions inside the
   loop into chain; false: it is not */
inline bool hoist_chain(const LoopAccesses *hoist, uint32_t v,
                        std::array<uint32_t, HOIST_CHAIN_MAX> *chain,
                        uint32_t *n)
{
    const vir::Function *f = hoist->f;
    uint32_t x = f->insns[v].a;
    int64_t k = 0;

    *n = 0;
    while (hoist_is_inside(hoist, x)) {
        const vir::Insn *in = &f->insns[x];

        if (in->op != vir::Op::Ptradd || *n == chain->size() ||
            !vir::alias::integer_constant(f, in->b, &k))
            return false;
        (*chain)[(*n)++] = x;
        x = in->a;
    }
    return true;
}

/* marks the blocks of the loop that every round runs, to its end or out of the loop; the exit of block
   `without` not counted (the header's, of a loop whose test is about to go to its bottom;
   vir::BLOCK_NONE: none).  *inner_cycle: a cycle in the loop that is not its own */
inline bool hoist_runs_mark(LoopAccesses *hoist, uint32_t header,
                            uint32_t count, uint32_t without,
                            bool *inner_cycle_found)
{
    vir::Function *f = hoist->f;
    uint32_t ncd = vir::BLOCK_NONE;
    bool inner_cycle = false;

    /* the blocks that dominate every block with a back edge, an exit edge or no successor: the
       dominator chain from their common dominator up to the header */
    for (uint32_t i = 0; i < count; i++) {
        uint32_t b = hoist->queue[i], t = vir::block_terminator(f, b);
        const uint32_t *o = nullptr;
        bool leaves = false, successors = false;

        if (!t)
            return false;
        if (b == without)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[t], true);
        while ((o = vir::operand_iterator_next(&it))) {
            successors = true;
            leaves =
                leaves || *o == header || hoist->in_loop[*o] != hoist->stamp;
            /* (blocks are numbered so that an edge to a lower or the same number closes a cycle) */
            inner_cycle =
                inner_cycle ||
                (*o != header && hoist->in_loop[*o] == hoist->stamp && *o <= b);
        }
        if (!leaves && successors)
            continue;
        if (ncd == vir::BLOCK_NONE) {
            ncd = b;
            continue;
        }
        for (uint32_t a = b; a != ncd;) {
            if (a > ncd) {
                a = f->blocks[a].immediate_dominator;
            } else {
                ncd = f->blocks[ncd].immediate_dominator;
            }
        }
    }
    if (ncd == vir::BLOCK_NONE)
        return false;
    for (uint32_t x = ncd;; x = f->blocks[x].immediate_dominator) {
        hoist->runs[x] = hoist->stamp;
        if (x == header || x == f->blocks[x].immediate_dominator)
            break;
    }
    *inner_cycle_found = inner_cycle;
    return true;
}

/* every value's block, and no loop marked: before the first loop is looked at */
inline void hoist_values_home(LoopAccesses *hoist, vir::Function *f,
                              const vir::PassContext *ctx)
{
    vir::Context *x = vir::context_get();

    hoist->f = f;
    hoist->context = ctx;
    hoist->described = {};
    hoist->home = f->scratch;
    hoist->in_loop = x->bs[6];
    hoist->queue = x->bs[7];
    hoist->runs = x->bs[9];
    hoist->covered = x->bs[11];
    for (uint32_t b = 0; b < f->block_count; b++)
        hoist->in_loop[b] = hoist->runs[b] = 0;
    for (uint32_t v = 0; v < f->insn_count; v++)
        hoist->home[v] = HOIST_NO_HOME;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t v = f->blocks[b].first;
             v < f->blocks[b].first + f->blocks[b].insn_count; v++)
            hoist->home[v] = b;
}

/* on every way through a round of the loop there is a block marked STORES in covered[], the exit of
   block `without` not counted (hoist_runs_mark) */
inline bool hoist_every_round_stores(LoopAccesses *hoist, uint32_t count,
                                     uint32_t without)
{
    vir::Function *f = hoist->f;
    const uint32_t header = hoist->queue[0];

    if (hoist->covered[header] != LoopAccesses::STORES)
        hoist->covered[header] = 0;
    for (bool changed = true; changed;) {
        changed = false;
        for (uint32_t i = 1; i < count; i++) {
            const uint32_t b = hoist->queue[i];
            const vir::Block &k = f->blocks[b];

            if (hoist->covered[b] != LoopAccesses::BEHIND_STORES)
                continue;
            for (uint32_t j = 0; j < k.predecessor_count; j++)
                if (!hoist->covered[f->extra[k.predecessor_first + j]])
                    hoist->covered[b] = 0;
            changed = changed || !hoist->covered[b];
        }
    }
    for (uint32_t i = 0; i < count; i++) {
        const uint32_t b = hoist->queue[i], t = vir::block_terminator(f, b);

        if (!t)
            return false;
        if (hoist->covered[b] || b == without)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[t], true);
        for (const uint32_t *o = nullptr;
             (o = vir::operand_iterator_next(&it));)
            if (*o == header || hoist->in_loop[*o] != hoist->stamp)
                return false;
    }
    return true;
}

/* store s writes bytes that every round of the loop writes, and that its `count` blocks touch
   only by whole loads and stores of the same type: the loop may keep them as a value and store it
   when it ends.  (A write that every round makes may be made: the bytes can be written, and no
   other thread may look at them meanwhile, [intro.races]/21.)  without: see above */
inline bool hoist_store_sinks(LoopAccesses *hoist, uint32_t s, uint32_t count,
                              uint32_t without)
{
    constexpr uint32_t most = 512;
    const vir::Function *f = hoist->f;
    const vir::Insn &store = f->insns[s];
    const int64_t w = hoist_access_bytes(f, &store);
    const vir::Type type = f->insns[store.b].type;
    uint32_t root = 0, looked_at = 0;
    int64_t off = 0;

    if (!w || (store.flags & vir::VirInsnFlagVol) ||
        !hoist_address(f, store.a, &root, &off) || hoist_is_inside(hoist, root))
        return false;
    for (uint32_t i = 0; i < count; i++) {
        const vir::Block &k = f->blocks[hoist->queue[i]];

        hoist->covered[hoist->queue[i]] = LoopAccesses::BEHIND_STORES;
        for (uint32_t v = k.first; v < k.first + k.insn_count; v++) {
            const vir::Insn &in = f->insns[v];
            uint32_t its_root = 0;
            int64_t its_off = 0;

            if (in.op != vir::Op::Load && in.op != vir::Op::Store)
                continue;
            if (++looked_at > most)
                return false;
            const int64_t its_w = hoist_access_bytes(f, &in);
            const bool known = its_w &&
                               hoist_address(f, in.a, &its_root, &its_off) &&
                               hoist_same_root(f, its_root, root);
            if (known &&
                hoist_bytes_apart(f, root, off, w, its_root, its_off, its_w))
                continue;
            vir::Type moved = in.type;
            if (in.op == vir::Op::Store)
                moved = f->insns[in.b].type;
            if (known && its_w == w && moved == type &&
                !(in.flags & vir::VirInsnFlagVol) &&
                its_off + hoist_root_offset(f, its_root) ==
                    off + hoist_root_offset(f, root)) {
                if (in.op == vir::Op::Store)
                    hoist->covered[hoist->queue[i]] = LoopAccesses::STORES;
                continue;
            }
            /* (a store gives memory a new type: two of different types may write the same bytes, the
               later one last) */
            const bool types_may_alias =
                in.op == vir::Op::Store ||
                vir::may_alias(vir::access_tag(&store), vir::access_tag(&in));
            if (types_may_alias &&
                !alias::accesses_distinct(hoist->pointers(), store, in))
                return false;
        }
    }
    return hoist_every_round_stores(hoist, count, without);
}

/* a runs in front of b in a round, which runs both */
inline bool hoist_is_before(const LoopAccesses *hoist, uint32_t a, uint32_t b)
{
    const uint32_t from = hoist_home(hoist, a), to = hoist_home(hoist, b);

    if (from == to)
        return a < b;
    return hoist->dominates(from, to);
}

/* load v of a block that every round runs reads what a store of the loop wrote that every round runs
   too: the last one in front of it, *same_round, or else the round's last, of the round before
   (`sum[x] += ...`).  That store; 0: no such store, or another may write the bytes.  For a loop
   without a cycle inside */
inline uint32_t hoist_carried_store(const LoopAccesses *hoist, uint32_t v,
                                    bool *same_round)
{
    const vir::Function *f = hoist->f;
    const vir::Insn &load = f->insns[v];
    const int64_t w = hoist_access_bytes(f, &load);
    uint32_t root = 0, last = 0, in_front = 0;
    int64_t off = 0;

    *same_round = false;
    if (w != vir::type_size(load.type) ||
        !hoist_address(f, load.a, &root, &off))
        return 0;
    for (uint32_t i = 0; i < hoist->writer_count; i++) {
        const uint32_t s = hoist->writers[i];
        const vir::Insn &store = f->insns[s];
        const int64_t sw = hoist_access_bytes(f, &store);
        uint32_t r = 0;
        int64_t o = 0;
        const bool known = sw && hoist_address(f, store.a, &r, &o) &&
                           hoist_same_root(f, r, root);

        if (known && hoist_bytes_apart(f, root, off, w, r, o, sw))
            continue;
        o += hoist_root_offset(f, r) - hoist_root_offset(f, root);
        if (known && o == off && sw == w &&
            f->insns[store.b].type == load.type &&
            !(store.flags & vir::VirInsnFlagVol) &&
            hoist->runs[hoist_home(hoist, s)] == hoist->stamp) {
            if (!last || hoist_is_before(hoist, last, s))
                last = s;
            if (hoist_is_before(hoist, s, v) &&
                (!in_front || hoist_is_before(hoist, in_front, s)))
                in_front = s;
            continue;
        }
        if (vir::may_alias(vir::access_tag(&load), vir::access_tag(&store)) &&
            !alias::accesses_distinct(hoist->pointers(), load, store))
            return 0;
    }
    *same_round = in_front != 0;
    if (in_front)
        return in_front;
    return last;
}

/* load v of the loop's header reads what load g read at the end of the only way to `before`, the
   block in front: nothing between the two writes memory */
inline bool hoist_first_load_is(const LoopAccesses *hoist, uint32_t header,
                                uint32_t before, uint32_t v, uint32_t g)
{
    const vir::Function *f = hoist->f;
    const vir::Block &front = f->blocks[before];

    if ((f->insns[v].flags & vir::VirInsnFlagVol) ||
        front.predecessor_count != 1)
        return false;
    const uint32_t above = f->extra[front.predecessor_first];
    if (hoist_home(hoist, g) != above)
        return false;
    const auto writes = [f](uint32_t from, uint32_t to) {
        for (uint32_t i = from; i < to; i++)
            if (alias::may_write(f->insns[i].op))
                return true;
        return false;
    };
    const vir::Block &guard = f->blocks[above];
    return !writes(g + 1, guard.first + guard.insn_count) &&
           !writes(front.first, front.first + front.insn_count) &&
           !writes(f->blocks[header].first, v);
}

/* value v of the loop's header, as the first round has it, is value g from in front: v itself, the
   argument that `before` passes, or the same computation of such */
inline bool hoist_first_value_is(const LoopAccesses *hoist, uint32_t header,
                                 uint32_t before, uint32_t v, uint32_t g,
                                 uint32_t depth)
{
    const vir::Function *f = hoist->f;
    const vir::Block &k = f->blocks[header];

    if (hoist_home(hoist, v) != header)
        return v == g;
    if (v < k.first + k.parameter_count)
        return f->extra[f->insns[vir::block_terminator(f, before)].c + v -
                        k.first] == g;
    const vir::Insn &x = f->insns[v], &y = f->insns[g];
    const vir::OpcodeInfo &info = vir::opcode_info(x.op);

    if (!depth || x.op != y.op || x.type != y.type || x.flags != y.flags)
        return false;
    const auto same = [&](uint32_t of_x, uint32_t of_y) {
        return hoist_first_value_is(hoist, header, before, of_x, of_y,
                                    depth - 1);
    };
    if (x.op == vir::Op::Load)
        return x.b == y.b && x.c == y.c && same(x.a, y.a) &&
               hoist_first_load_is(hoist, header, before, v, g);
    /* (what is undefined for the one is for the other, which ran before it) */
    if ((info.effects & ~uint32_t{vir::VirEffectUf}) != vir::VirEffectP ||
        (info.form != vir::VirFormStd && info.form != vir::VirFormExt &&
         info.form != vir::VirFormCc))
        return false;
    if (x.op == vir::Op::Select) {
        if (!same(x.c, y.c))
            return false;
    } else if (x.c != y.c) {
        return false;
    }
    return same(x.a, y.a) && same(x.b, y.b);
}

/* a signed test of a number against a constant: value <holds> constant */
struct NumberTest {
    uint32_t value = 0;
    int64_t constant = 0;
    IntCondition holds = IntCondition::Eq;

    bool operator==(const NumberTest &) const = default;
};

/* `a <holds> number` as such a test.  32-bit x extended and times S, against k * S, is x against k
   (no such product leaves 64 bits): what induction-offsets makes of a counter's test */
inline bool number_test_make(const vir::Function *f, IntCondition holds,
                             uint32_t a, int64_t number, NumberTest *test)
{
    int64_t scale = 1;

    test->constant = number;
    if (f->insns[a].type == vir::Type::I32)
        test->constant = static_cast<int32_t>(number);
    test->value = a;
    test->holds = holds;
    switch (holds) {
    case IntCondition::Eq:
    case IntCondition::Ne:
    case IntCondition::Slt:
    case IntCondition::Sle:
    case IntCondition::Sgt:
    case IntCondition::Sge:
        break;
    default:
        return true;
    }
    if (f->insns[a].type != vir::Type::I64)
        return true;
    if ((f->insns[a].op == vir::Op::Mul || f->insns[a].op == vir::Op::Shl) &&
        alias::integer_constant(f, f->insns[a].b, &scale)) {
        if (f->insns[a].op == vir::Op::Shl) {
            if (scale < 0 || scale > 30)
                return true;
            scale = int64_t{1} << scale;
        }
        a = f->insns[a].a;
    }
    const vir::Insn &extension = f->insns[a];
    if (scale <= 0 || scale > INT32_MAX || test->constant % scale ||
        extension.op != vir::Op::Ext ||
        (extension.flags & 7u) != (2u | vir::VirInsnFlagMs) ||
        f->insns[extension.a].type != vir::Type::I32)
        return true;
    /* (a constant that 32 bits do not hold is not one of the narrow test) */
    if (test->constant / scale != static_cast<int32_t>(test->constant / scale))
        return true;
    test->constant /= scale;
    test->value = extension.a;
    return true;
}

/* `a <holds> b` as such a test; false when neither is a constant */
inline bool number_test_of(const vir::Function *f, IntCondition holds,
                           uint32_t a, uint32_t b, NumberTest *test)
{
    int64_t number = 0;

    if (alias::integer_constant(f, a, &number)) {
        std::swap(a, b);
        holds = int_condition_swapped(holds);
    }
    return alias::integer_constant(f, b, &number) &&
           number_test_make(f, holds, a, number, test);
}

/* v, of the header or from in front, is a constant in the first round: `0 + 8` */
inline bool loop_first_number(const LoopAccesses *hoist, uint32_t header,
                              uint32_t before, uint32_t v, int64_t *number)
{
    const vir::Function *f = hoist->f;
    const vir::Block &k = f->blocks[header];
    const uint32_t arguments = f->insns[vir::block_terminator(f, before)].c;
    const auto first = [&](uint32_t x) {
        if (x >= k.first && x < k.first + k.parameter_count)
            return f->extra[arguments + x - k.first];
        return x;
    };
    int64_t a = 0, b = 0;

    if (alias::integer_constant(f, first(v), number))
        return true;
    if (v < k.first + k.parameter_count || v >= k.first + k.insn_count)
        return false;
    const vir::Insn &in = f->insns[v];
    const uint32_t operands = integer_operands(in);
    return operands && alias::integer_constant(f, first(in.a), &a) &&
           (operands == 1 || alias::integer_constant(f, first(in.b), &b)) &&
           integer_fold(in, a, b, number);
}

/* v, which the header branches on, is not zero in the first round: a constant, or the block in
   front, `before`, is entered only when a branch on the same number goes to it */
inline bool loop_first_number_is_not_zero(const LoopAccesses *hoist,
                                          uint32_t header, uint32_t before,
                                          uint32_t v)
{
    const vir::Function *f = hoist->f;
    const vir::Block &k = f->blocks[header], &front = f->blocks[before];
    const uint32_t arguments = f->insns[vir::block_terminator(f, before)].c;
    int64_t number = 0;

    if (v < k.first + k.parameter_count &&
        vir::alias::integer_constant(f, f->extra[arguments + v - k.first],
                                     &number))
        return number != 0;
    if (front.predecessor_count != 1)
        return false;
    const uint32_t above = f->extra[front.predecessor_first];
    const vir::Insn &guard = f->insns[vir::block_terminator(f, above)];
    return guard.op == vir::Op::Brif && guard.b == before &&
           guard.c != before &&
           hoist_first_value_is(hoist, header, before, v, guard.a, 4);
}

/* the header's test sends the first round into the loop: it compares two constants, or the block
   in front, `before`, is entered only behind the same test (guard-loops) */
inline bool loop_first_round_runs(const LoopAccesses *hoist, uint32_t header,
                                  uint32_t before)
{
    constexpr uint32_t depth = 4;
    const vir::Function *f = hoist->f;
    const vir::Insn &branch = f->insns[vir::block_terminator(f, header)],
                    &entry = f->insns[vir::block_terminator(f, before)];

    if (branch.op != vir::Op::Brif || entry.op != vir::Op::Br)
        return false;
    const vir::Insn &test = f->insns[branch.a];
    if (hoist_home(hoist, branch.a) != header)
        return false;
    /* (`while (n--)`: a branch on a number itself) */
    if (test.op != vir::Op::Icmp)
        return hoist->in_loop[branch.b] == hoist->stamp &&
               loop_first_number_is_not_zero(hoist, header, before, branch.a);
    vir::IntCondition stay = vir::int_condition(&test);
    if (hoist->in_loop[branch.b] != hoist->stamp)
        stay = vir::int_condition_inverted(stay);
    const vir::Block &k = f->blocks[header];
    std::array<uint32_t, 2> first = {test.a, test.b};
    std::array<int64_t, 2> number = {};
    std::array<bool, 2> known = {};

    for (uint32_t i = 0; i < 2; i++) {
        if (first[i] >= k.first && first[i] < k.first + k.parameter_count)
            first[i] = f->extra[entry.c + first[i] - k.first];
        known[i] =
            loop_first_number(hoist, header, before, first[i], &number[i]);
    }
    if (known[0] && known[1])
        return vir::compare_constants(static_cast<uint32_t>(stay),
                                      f->insns[test.a].type, number[0],
                                      number[1]);
    if (f->blocks[before].predecessor_count != 1)
        return false;
    const uint32_t above = f->extra[f->blocks[before].predecessor_first];
    const vir::Insn &guard = f->insns[vir::block_terminator(f, above)];
    if (guard.op != vir::Op::Brif || guard.b == guard.c)
        return false;
    const vir::Insn &asked = f->insns[guard.a];
    if (asked.op != vir::Op::Icmp)
        return false;
    vir::IntCondition holds = vir::int_condition(&asked);
    if (guard.b != before)
        holds = vir::int_condition_inverted(holds);
    NumberTest now, then;
    uint32_t constant = 1;
    vir::IntCondition against = stay;
    if (known[0]) {
        constant = 0;
        against = vir::int_condition_swapped(stay);
    }
    if (known[constant] &&
        number_test_make(f, against, first[1 - constant], number[constant],
                         &now) &&
        number_test_of(f, holds, asked.a, asked.b, &then) &&
        (hoist_home(hoist, now.value) != header) && now == then &&
        f->insns[now.value].type == f->insns[then.value].type)
        return true;
    if (f->insns[asked.a].type != f->insns[test.a].type)
        return false;
    if (holds == stay &&
        hoist_first_value_is(hoist, header, before, test.a, asked.a, depth) &&
        hoist_first_value_is(hoist, header, before, test.b, asked.b, depth))
        return true;
    return holds == vir::int_condition_swapped(stay) &&
           hoist_first_value_is(hoist, header, before, test.a, asked.b,
                                depth) &&
           hoist_first_value_is(hoist, header, before, test.b, asked.a, depth);
}

} // namespace vir
