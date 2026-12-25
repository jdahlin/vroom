/*
 * slot-address-loads (doc/PLAN-vir-passes.md P5, the port of codegen/vir/load-of-slot-address.cpp):
 * a load through a pointer that is one of several frame slots' addresses (a select or a block
 * parameter of them: an inlined std::min, max or clamp returning a reference to an argument, or
 * `c ? a : b` of two objects, whose fields are at an offset from the address chosen) loads the
 * values instead and chooses between them.  The addresses then go no further, so
 * promote-again turns the slots into SSA values.  Loading a slot that is not chosen is safe: a
 * frame slot can always be read.
 *
 * An address outside the frame may be among them (std::min of a local and a field), when it can
 * be read where its load goes: it is the one loaded whenever that point is reached (an edge into
 * the merge, nothing between it and the load), or it was read on the way there.  Only for slots
 * that are exposed nowhere: another stays in memory whatever is done here.
 *
 * A load is rewritten only when its whole tree of selects and parameters ends in slot addresses
 * whose bytes nothing writes between where the tree merges and the load.  The rewrite then goes
 * one level a round, on the editing layer (vir/edit.h): load(select c, x, y) becomes select c,
 * load x, load y in place; load(parameter p of block m) becomes a new parameter of m, its
 * argument from each predecessor a load at that predecessor's end.  The loads made are of the
 * subtrees, which the next round rewrites in turn.  Each block is rebuilt at most once a round:
 * all of its loads through a select (that rewrite edits only the load's block), or one load
 * through a parameter (that one edits the parameter's block and its predecessors too).
 *
 * At the end, the selects, i2p, p2i and block parameters that only passed a pointer on and
 * that nothing reads any more go: promotion counts any use of a slot's address as an escape.
 *
 * Scratch: thread-local arrays reserved once (MAP_NORESERVE).
 */
#include "../vir-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"

namespace vir::slot_address_loads
{

namespace
{

constexpr int LOAD_DEPTH = 6;
constexpr uint32_t LOAD_LEAVES = 8; /* loads one rewritten load may become */
constexpr uint32_t TREE_LOOKS = 64;
constexpr uint32_t ROUNDS = LOAD_DEPTH + 2;

/* what a round does to a block */
struct Action {
    uint32_t
        load; /* the load through a parameter rewritten in this block, 0 none */
    uint32_t
        merge; /* that load's pointer is a parameter of this block + 1, 0 a select */
    uint32_t
        parameter; /* a load through this block's parameter: it gets a new one, 0 none */
    uint32_t
        pred_load; /* the load whose new parameter this block's br passes an argument to */
    uint32_t pred_arg;   /* ... the address that argument loads */
    int64_t pred_offset; /* ... how far from it */
    uint32_t pred_count; /* ... the target's parameters before */
    uint32_t round;      /* the round that claimed the block, + 1 */
    bool
        selects; /* loads through a select are rewritten here (State::select_round) */
};

struct State {
    uint32_t *block_of; /* per instruction */
    Action *action;     /* per block */
    uint32_t *live;     /* per instruction: the sweep's mark */
    uint32_t *stack;    /* per instruction */
    uint32_t *
        select_round; /* per instruction: the round that rewrites this load through a
                               select, + 1 */
    uint8_t *exposed; /* per slot, once exposed_known */
    bool exposed_known;
    uint32_t *made; /* per block: the new parameter it got this round */
    uint32_t *list; /* a br's new argument list */
};

thread_local State state;

template <typename T> void reserve(T *&p, uint64_t n)
{
    if (!p)
        p = static_cast<T *>(port::vreserve(static_cast<size_t>(n) * sizeof(T),
                                            "vir: slot-address-loads"));
}

void state_reserve()
{
    reserve(state.block_of, VIR_MAX_INS);
    reserve(state.action, VIR_MAX_BLK);
    reserve(state.live, VIR_MAX_INS);
    reserve(state.stack, VIR_MAX_INS);
    reserve(state.select_round, VIR_MAX_INS);
    reserve(state.made, VIR_MAX_BLK);
    reserve(state.exposed, VIR_MAX_SLOT);
    reserve(state.list, VIR_MAX_BPARAM + 1);
}

/* v without the pointer/integer round trip of an inlined call's pointer argument */
uint32_t pointer_of(const vir::Function *f, uint32_t v)
{
    while (v < f->insn_count &&
           (f->insns[v].op == vir::Op::I2p || f->insns[v].op == vir::Op::P2i))
        v = f->insns[v].a;
    return v;
}

/* the farthest from an address that a field is looked for */
constexpr int64_t OFFSET_MAX = 1 << 20;

/* ... and without the constants added on the way, which go to *offset */
uint32_t base_of(const vir::Function *f, uint32_t v, int64_t *offset)
{
    int64_t k = 0;

    v = pointer_of(f, v);
    while (v < f->insn_count && f->insns[v].op == vir::Op::Ptradd &&
           vir::alias::integer_constant(f, f->insns[v].b, &k) &&
           k <= OFFSET_MAX && k >= -OFFSET_MAX && *offset + k <= OFFSET_MAX &&
           *offset + k >= -OFFSET_MAX) {
        *offset += k;
        v = pointer_of(f, f->insns[v].a);
    }
    return v;
}

/* value v is block parameter number *j of its block */
bool parameter_of(const vir::Function *f, uint32_t v, uint32_t *j)
{
    if (v < f->constant_count || v >= f->insn_count ||
        f->insns[v].op != vir::Op::Bparam)
        return false;
    const vir::Block *k = &f->blocks[state.block_of[v]];

    *j = v - k->first;
    return *j < k->parameter_count && k->predecessor_count;
}

/* the br that ends block b (a target with parameters is reached only by one, rule C4), or 0 */
uint32_t br_of(const vir::Function *f, uint32_t b)
{
    uint32_t t = vir::block_terminator(f, b);

    if (!t || f->insns[t].op != vir::Op::Br)
        return 0;
    return t;
}

/* the bytes of the slots that a load may read: found first, then nothing may write them */
struct Leaves {
    std::array<vir::alias::SlotRange, LOAD_LEAVES> range = {};
    uint32_t count = 0;
    bool found = false;
    uint32_t looked = 0;  /* addresses looked at, TREE_LOOKS at most */
    bool outside = false; /* an address that is no slot's is among them */
};

/* v, seen for the first time, onto the stack */
void mark(uint32_t *n, uint32_t v)
{
    if (!state.live[v]) {
        state.live[v] = 1;
        state.stack[(*n)++] = v;
    }
}

/* a use of a slot's address that does not expose the slot (SPEC-vir 6.4), operand k of in */
bool use_keeps_private(const vir::Insn &in, uint32_t k)
{
    switch (in.op) {
    case vir::Op::Load:
    case vir::Op::Store:
    case vir::Op::Memset:
    case vir::Op::Ptradd:
        return k == 0;
    case vir::Op::Memcpy:
        return k <= 1;
    case vir::Op::Select:
    case vir::Op::Icmp:
    case vir::Op::Br: /* (their results' uses are looked at) */
        return true;
    default:
        return false;
    }
}

/* the slots that v may be based on, exposed */
void based_on_expose(const vir::Function *f, uint32_t v)
{
    uint32_t n = 0;
    mark(&n, v);
    while (n) {
        v = state.stack[--n];
        const vir::Insn &in = f->insns[v];
        uint32_t j = 0;
        if (in.op == vir::Op::Slotaddr && in.a < f->slot_count) {
            state.exposed[in.a] = 1;
        } else if (in.op == vir::Op::Ptradd) {
            mark(&n, in.a);
        } else if (in.op == vir::Op::Select) {
            mark(&n, in.b);
            mark(&n, in.c);
        } else if (parameter_of(f, v, &j)) {
            const vir::Block &m = f->blocks[state.block_of[v]];
            for (uint32_t k = 0; k < m.predecessor_count; k++) {
                const uint32_t br = br_of(f, f->extra[m.predecessor_first + k]);
                if (br)
                    mark(&n, f->extra[f->insns[br].c + j]);
            }
        }
    }
}

/* the slots exposed (SPEC-vir 6.4), for this round: a pointer that is based on none of the
   others does not reach them (6.5) */
void exposed_find(vir::Function *f)
{
    if (state.exposed_known)
        return;
    state.exposed_known = true;
    for (uint32_t i = 0; i < f->slot_count; i++)
        state.exposed[i] = 0;
    for (uint32_t i = 0; i < f->insn_count; i++)
        state.live[i] = 0;
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::OperandIterator it{};
        vir::operand_iterator_init(&it, f, &f->insns[i], false);
        while (const uint32_t *p = vir::operand_iterator_next(&it))
            if (*p < f->insn_count && !use_keeps_private(f->insns[i], it.pos))
                based_on_expose(f, *p);
    }
}

/* may write memory, or not return */
constexpr uint32_t MEMORY_EFFECTS =
    vir::VirEffectW | vir::VirEffectC | vir::VirEffectA | vir::VirEffectF;

/* whether x, which may write memory, may write bytes of the leaves */
bool may_write_leaves(vir::Function *f, const vir::Insn &x,
                      const Leaves &leaves)
{
    vir::alias::SlotRange range = {};
    bool through_pointer = x.op == vir::Op::Store || x.op == vir::Op::Memset;
    int64_t length = 0;

    if (x.op == vir::Op::Store && (x.flags & vir::VirInsnFlagVol))
        return true;
    bool known = vir::alias::slot_access(f, &x, &range);
    if (vir::alias::memcpy_length(f, &x, &length)) {
        through_pointer = true;
        known = vir::alias::slot_address(f, x.a, &range.slot, &range.offset);
        range.size = static_cast<uint64_t>(length);
    }
    if (!known && !through_pointer && x.op != vir::Op::Call)
        return true;
    if (!known && through_pointer) {
        uint32_t base = x.a;
        while (base < f->insn_count && f->insns[base].op == vir::Op::Ptradd)
            base = f->insns[base].a;
        /* (what a select or a parameter is based on is not followed) */
        if (base < f->insn_count && (f->insns[base].op == vir::Op::Slotaddr ||
                                     f->insns[base].op == vir::Op::Select ||
                                     f->insns[base].op == vir::Op::Bparam))
            return true;
    }
    if (!known)
        exposed_find(f);
    for (uint32_t k = 0; k < leaves.count; k++) {
        if (known && vir::alias::overlap(range, leaves.range[k]))
            return true;
        if (!known && state.exposed[leaves.range[k].slot])
            return true;
    }
    return false;
}

/* whether no instruction of block b before `at` (the block's end if not in it) writes the
   leaves' bytes */
bool unwritten(vir::Function *f, uint32_t b, uint32_t at, const Leaves &leaves)
{
    const vir::Block *k = &f->blocks[b];

    for (uint32_t i = k->first + k->parameter_count;
         i < k->first + k->insn_count && i != at; i++) {
        const vir::Insn *x = &f->insns[i];

        if ((vir::opcode_info(x->op).effects & MEMORY_EFFECTS) &&
            may_write_leaves(f, *x, leaves))
            return false;
        if (x->op == vir::Op::Load && (x->flags & vir::VirInsnFlagVol))
            return false;
    }
    return true;
}

/* what lies between the point a tree is looked at from and the load it is for */
struct Path {
    bool certain = true; /* reached, this address is the one loaded */
    bool quiet = true;   /* nothing may write memory or not return */
};

/* whether no instruction of block b before `at` (the block's end if not in it) has an effect on
   memory */
bool block_quiet(const vir::Function *f, uint32_t b, uint32_t at)
{
    const vir::Block &k = f->blocks[b];

    for (uint32_t i = k.first; i < k.first + k.insn_count && i != at; i++)
        if ((vir::opcode_info(f->insns[i].op).effects & MEMORY_EFFECTS) ||
            (f->insns[i].op == vir::Op::Load &&
             (f->insns[i].flags & vir::VirInsnFlagVol)))
            return false;
    return true;
}

/* whether size bytes at base + offset are read on every way to the point before `at` of block b
   (0: b's end), nothing after that being able to free them */
bool read_before(const vir::Function *f, uint32_t base, int64_t offset,
                 uint32_t b, uint32_t at, uint32_t size, uint64_t align)
{
    for (int steps = 0; steps < 8; steps++) {
        const vir::Block &k = f->blocks[b];
        uint32_t i = k.first + k.insn_count;
        if (at)
            i = at;
        while (i-- > k.first) {
            const vir::Insn &x = f->insns[i];
            if (vir::opcode_info(x.op).effects &
                (vir::VirEffectC | vir::VirEffectA | vir::VirEffectF))
                return false;
            if (x.op != vir::Op::Load || (x.flags & vir::VirInsnFlagVol))
                continue;
            int64_t distance = 0;
            if (base_of(f, x.a, &distance) == base && distance == offset &&
                vir::alias::access_bytes(f, &x) >= size &&
                1ull << VIR_INSN_FLAG_ALIGN_LOG2(x.flags) >= align)
                return true;
        }
        if (k.predecessor_count != 1)
            return false;
        b = f->extra[k.predecessor_first];
        at = 0;
    }
    return false;
}

bool tree_possible(vir::Function *f, uint32_t v, int64_t distance, uint32_t b,
                   uint32_t at, uint32_t size, uint64_t align, int depth,
                   Path path, Leaves *leaves);

/*
 * Whether v + distance, read at the point before instruction `at` of block b (0: b's end), is a
 * tree of slot addresses whose slots hold there what they held where the tree merges.
 */
bool tree_follow(vir::Function *f, uint32_t v, int64_t distance, uint32_t b,
                 uint32_t at, uint32_t size, uint64_t align, int depth,
                 Path path, Leaves *leaves)
{
    uint32_t slot = 0, j = 0;
    int64_t offset = 0;

    v = base_of(f, v, &distance);
    if (vir::alias::slot_address(f, v, &slot, &offset)) {
        offset += distance;
        if (leaves->found)
            return true;
        if (leaves->count == LOAD_LEAVES)
            return false;
        leaves->range[leaves->count++] = {
            .slot = slot, .offset = offset, .size = size};
        /* (a negative offset is outside the slot: a load of an arm not chosen would read
           before it) */
        /* (and as aligned as the load says: each leaf's load makes that claim) */
        return slot < f->slot_count && offset >= 0 &&
               static_cast<uint64_t>(offset) + size <= f->slot[slot].size &&
               f->slot[slot].align >= align &&
               static_cast<uint64_t>(offset) % align == 0;
    }
    if (depth >= LOAD_DEPTH || v >= f->insn_count)
        return false;
    const vir::Insn *x = &f->insns[v];

    if (x->op == vir::Op::Select) {
        path.certain = false;
        return tree_possible(f, x->b, distance, b, at, size, align, depth + 1,
                             path, leaves) &&
               tree_possible(f, x->c, distance, b, at, size, align, depth + 1,
                             path, leaves);
    }
    if (!parameter_of(f, v, &j))
        return false;
    /* back from the load to the parameter's block, nothing writing */
    uint32_t merge = state.block_of[v];
    for (int steps = 0;; steps++) {
        if (leaves->found && !unwritten(f, b, at, *leaves))
            return false;
        path.quiet = path.quiet && block_quiet(f, b, at);
        if (b == merge)
            break;
        if (f->blocks[b].predecessor_count != 1 || steps >= 8)
            return false;
        b = f->extra[f->blocks[b].predecessor_first];
        at = 0;
        path.certain = path.certain && br_of(f, b);
    }
    const vir::Block *m = &f->blocks[merge];

    for (uint32_t k = 0; k < m->predecessor_count; k++) {
        uint32_t p = f->extra[m->predecessor_first + k], br = br_of(f, p);

        if (!br || !tree_possible(f, f->extra[f->insns[br].c + j], distance, p,
                                  0, size, align, depth + 1, path, leaves))
            return false;
    }
    return true;
}

/* the same, where v need not lead to slots alone: what cannot be followed to them is an address
   outside the frame, if it can be read there */
bool tree_possible(vir::Function *f, uint32_t v, int64_t distance, uint32_t b,
                   uint32_t at, uint32_t size, uint64_t align, int depth,
                   Path path, Leaves *leaves)
{
    if (++leaves->looked > TREE_LOOKS)
        return false;
    const Leaves before = *leaves;
    if (tree_follow(f, v, distance, b, at, size, align, depth, path, leaves))
        return true;
    /* (one that leads to slots too, or that has no end in sight, would keep their addresses) */
    if (leaves->count != before.count || depth >= LOAD_DEPTH)
        return false;
    const uint32_t looked = leaves->looked;
    *leaves = before;
    leaves->looked = looked;
    leaves->outside = true;
    uint32_t slot = 0;
    int64_t offset = 0;
    v = base_of(f, v, &distance);
    if (!path.quiet || vir::alias::slot_address(f, v, &slot, &offset))
        return false;
    return path.certain || read_before(f, v, distance, b, at, size, align);
}

bool possible(vir::Function *f, uint32_t v, int64_t distance, uint32_t b,
              uint32_t at, uint32_t size, uint64_t align)
{
    Leaves leaves;

    if (!tree_follow(f, v, distance, b, at, size, align, 0, Path{}, &leaves))
        return false;
    if (leaves.outside) {
        if (!leaves.count)
            return false;
        exposed_find(f);
        for (uint32_t k = 0; k < leaves.count; k++)
            if (state.exposed[leaves.range[k].slot])
                return false;
    }
    leaves.found = true;
    leaves.looked = 0;
    return tree_follow(f, v, distance, b, at, size, align, 0, Path{}, &leaves);
}

/* whether some load reads through a select or a block parameter: the others need no CFG */
bool candidates(const vir::Function *f)
{
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        if (f->insns[i].op != vir::Op::Load)
            continue;
        int64_t offset = 0;
        uint32_t pointer = base_of(f, f->insns[i].a, &offset);

        if (pointer < f->insn_count &&
            (f->insns[pointer].op == vir::Op::Select ||
             f->insns[pointer].op == vir::Op::Bparam))
            return true;
    }
    return false;
}

/* whether block b is free this round (claimed by no rewrite yet) */
bool block_free(uint32_t b, uint32_t round)
{
    return state.action[b].round != round + 1;
}

void block_claim(uint32_t b, uint32_t round)
{
    if (state.action[b].round != round + 1)
        state.action[b] = Action{.load = 0,
                                 .merge = 0,
                                 .parameter = 0,
                                 .pred_load = 0,
                                 .pred_arg = 0,
                                 .pred_offset = 0,
                                 .pred_count = 0,
                                 .round = round + 1,
                                 .selects = false};
}

/* whether block b takes another load through a select this round: free, or claimed by such
   loads alone */
bool block_takes_select(uint32_t b, uint32_t round)
{
    const Action &a = state.action[b];

    return block_free(b, round) ||
           (a.selects && !a.load && !a.parameter && !a.pred_load);
}

/* the loads this round rewrites, each claiming the blocks it edits; whether there is one */
bool round_plan(vir::Function *f, uint32_t round)
{
    bool any = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            state.block_of[i] = b;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t q = k->first + k->parameter_count;
             q < k->first + k->insn_count; q++) {
            const vir::Insn *load = &f->insns[q];

            if (load->op != vir::Op::Load ||
                (load->flags & vir::VirInsnFlagVol))
                continue;
            int64_t offset = 0;
            uint32_t pointer = base_of(f, load->a, &offset), j = 0;
            uint32_t size = vir::alias::access_bytes(f, load);
            bool select = pointer < f->insn_count &&
                          f->insns[pointer].op == vir::Op::Select;

            if ((!select && !parameter_of(f, pointer, &j)) || size > 16 ||
                (select && !block_takes_select(b, round)) ||
                (!select && !block_free(b, round)) ||
                !possible(f, pointer, offset, b, q, size,
                          1ull << VIR_INSN_FLAG_ALIGN_LOG2(load->flags)))
                continue;
            if (select) {
                block_claim(b, round);
                state.action[b].selects = true;
                state.select_round[q] = round + 1;
                any = true;
                continue;
            }
            /* the parameter's block and its predecessors, all free (b may be among them) */
            uint32_t merge = state.block_of[pointer];
            const vir::Block *m = &f->blocks[merge];
            bool free = block_free(merge, round);

            for (uint32_t e = 0; e < m->predecessor_count && free; e++)
                free = block_free(f->extra[m->predecessor_first + e], round);
            /* (the merge takes one more parameter before the sweep drops any) */
            if (!free || m->parameter_count >= VIR_MAX_BPARAM)
                continue;
            block_claim(b, round);
            state.action[b].load = q;
            state.action[b].merge = merge + 1;
            block_claim(merge, round);
            state.action[merge].parameter = q;
            for (uint32_t e = 0; e < m->predecessor_count; e++) {
                uint32_t p = f->extra[m->predecessor_first + e],
                         br = br_of(f, p);

                block_claim(p, round);
                state.action[p].pred_load = q;
                state.action[p].pred_arg = f->extra[f->insns[br].c + j];
                state.action[p].pred_offset = offset;
                state.action[p].pred_count = m->parameter_count;
            }
            any = true;
        }
    }
    return any;
}

/* a load like `load` (its type and flags) `offset` bytes from the address v points to, made before
   instruction `at`: its address a pointer, never the integer under an i2p (a round the budget
   ends after keeps it) */
uint32_t load_of(vir::Editor &ed, const vir::Function *f, const vir::Insn &load,
                 uint32_t v, int64_t offset, uint32_t at)
{
    vir::Insn y = load;
    uint32_t pointer = pointer_of(f, v);

    if (f->insns[pointer].type == vir::Type::Ptr)
        y.a = pointer;
    else if (f->insns[v].type == vir::Type::Ptr)
        y.a = v;
    else
        y.a = ed.insert(
            vir::Insn{.op = vir::Op::I2p, .type = vir::Type::Ptr, .a = v}, at);
    y.a = vir::address_past(ed, y.a, offset, at);
    return ed.insert(y, at);
}

/* block b rebuilt for this round's rewrites */
void block_rebuild(vir::Editor &ed, vir::Function *f, uint32_t b,
                   uint32_t round)
{
    const Action a = state.action[b];
    const vir::Block old = f->blocks[b];
    uint32_t i = old.first, end = old.first + old.insn_count;

    ed.block_restart(b);
    for (; i < old.first + old.parameter_count; i++)
        ed.copy(i);
    if (a.parameter)
        state.made[b] = ed.insert(vir::Insn{.op = vir::Op::Bparam,
                                            .type = f->insns[a.parameter].type},
                                  old.first);
    for (; i < end; i++) {
        const vir::Insn x = f->insns[i];

        if (a.selects && x.op == vir::Op::Load &&
            state.select_round[i] == round + 1) {
            int64_t offset = 0;
            const vir::Insn select = f->insns[base_of(f, x.a, &offset)];
            vir::Insn y = select;

            y.type = x.type;
            /* (each arm's load runs whichever the select picks: the original's alias tag
               would be a claim about the bytes the other arm holds, SPEC-vir 7.2) */
            vir::Insn arm = x;

            arm.b = 0;
            y.b = load_of(ed, f, arm, select.b, offset, i);
            y.c = load_of(ed, f, arm, select.c, offset, i);
            ed.replace(i, ed.insert(y, i));
            continue;
        }
        if (i == a.load) {
            ed.replace(i, state.made[a.merge - 1]);
            continue;
        }
        if (a.pred_load && x.op == vir::Op::Br) {
            uint32_t v = load_of(ed, f, f->insns[a.pred_load], a.pred_arg,
                                 a.pred_offset, i);

            for (uint32_t k = 0; k < a.pred_count; k++)
                state.list[k] = f->extra[x.c + k];
            state.list[a.pred_count] = v;
            uint32_t list = vir::extra_add(f, state.list, a.pred_count + 1),
                     br = ed.copy(i);

            if (br)
                f->insns[br].c = list;
            continue;
        }
        ed.copy(i);
    }
}

/* one round's edit: the blocks it claimed, rebuilt (parameters' blocks first: the loads
   replaced read their new parameters) */
bool round_edit(vir::Function *f, uint32_t round)
{
    vir::Editor ed(f);
    uint32_t nb = f->block_count;

    for (uint32_t b = 0; b < nb; b++)
        if (state.action[b].round == round + 1 && state.action[b].parameter)
            block_rebuild(ed, f, b, round);
    for (uint32_t b = 0; b < nb; b++)
        if (state.action[b].round == round + 1 && !state.action[b].parameter)
            block_rebuild(ed, f, b, round);
    return ed.finish();
}

/* a value that only passes a pointer on */
bool passes_on(vir::Op op)
{
    return op == vir::Op::Select || op == vir::Op::I2p || op == vir::Op::P2i ||
           op == vir::Op::Bparam || op == vir::Op::Ptradd;
}

/* the operands of instruction i, live */
void mark_operands(vir::Function *f, uint32_t *n, uint32_t i)
{
    vir::OperandIterator it;
    const uint32_t *p = nullptr;

    vir::operand_iterator_init(&it, f, &f->insns[i], false);
    while ((p = vir::operand_iterator_next(&it)))
        if (*p < f->insn_count)
            mark(n, *p);
}

/*
 * The pointers the rewritten loads no longer read: promotion counts an address in a dead select
 * or block parameter as escaped.  A value other than those that pass a pointer on (and a br,
 * whose arguments are its target's parameters') is live with its operands; what a live one of
 * those is made of is live.
 */
bool sweep(vir::Function *f, uint64_t *changes)
{
    uint32_t n = 0;
    bool any = false;

    if (!vir::cfg_build(f))
        return false;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++) {
            state.block_of[i] = b;
            state.live[i] = 0;
        }
    }
    for (uint32_t v = 0; v < f->constant_count; v++)
        state.live[v] = 1;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (!passes_on(f->insns[i].op) && f->insns[i].op != vir::Op::Br)
                mark_operands(f, &n, i);
    }
    auto propagate = [&] {
        while (n) {
            uint32_t x = state.stack[--n], j = 0;

            if (f->insns[x].op != vir::Op::Bparam) {
                if (passes_on(f->insns[x].op))
                    mark_operands(f, &n, x);
                continue;
            }
            if (!parameter_of(f, x, &j))
                continue;
            const vir::Block *m = &f->blocks[state.block_of[x]];

            for (uint32_t e = 0; e < m->predecessor_count; e++) {
                uint32_t br = br_of(f, f->extra[m->predecessor_first + e]);

                if (br)
                    mark(&n, f->extra[f->insns[br].c + j]);
            }
        }
    };
    propagate();
    /* A p2i exposes its slot (SPEC-vir 6.3): a pointer an i2p makes may reach the slot through
       it, and a function stating exposure states it of the p2i too.  Then every p2i stays. */
    bool keep_exposures = (f->flags & vir::VirFunctionFlagExposure) != 0;

    for (uint32_t b = 0; b < f->block_count && !keep_exposures; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (f->insns[i].op == vir::Op::I2p && state.live[i])
                keep_exposures = true;
    }
    if (keep_exposures) {
        for (uint32_t b = 0; b < f->block_count; b++) {
            const vir::Block *k = &f->blocks[b];

            for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
                if (f->insns[i].op == vir::Op::P2i)
                    mark(&n, i);
        }
        propagate();
    }
    /* the blocks with a dead value, and those whose br passes to a dead parameter */
    for (uint32_t b = 0; b < f->block_count; b++)
        state.made[b] = 0;
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];

        for (uint32_t i = k->first; i < k->first + k->insn_count; i++)
            if (!state.live[i] && passes_on(f->insns[i].op)) {
                state.made[b] = 1;
                any = true;
            }
    }
    if (!any)
        return true;
    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t br = br_of(f, b);

        if (!br || !state.made[f->insns[br].a])
            continue;
        const vir::Block *t = &f->blocks[f->insns[br].a];
        uint32_t kept = 0;

        for (uint32_t j = 0; j < t->parameter_count; j++)
            if (state.live[t->first + j])
                state.list[kept++] = f->extra[f->insns[br].c + j];
        f->insns[br].c = vir::extra_add(f, state.list, kept);
        state.made[b] = 1;
    }
    vir::Editor ed(f);

    for (uint32_t b = 0; b < f->block_count; b++) {
        if (!state.made[b])
            continue;
        uint32_t first = f->blocks[b].first, count = f->blocks[b].insn_count;

        ed.block_restart(b);
        for (uint32_t i = first; i < first + count; i++) {
            if (!state.live[i] && passes_on(f->insns[i].op)) {
                (*changes)++;
                continue;
            }
            ed.copy(i);
        }
    }
    return ed.finish();
}

} // namespace

} // namespace vir::slot_address_loads

namespace vir
{

bool slot_address_loads_run(vir::Function *f, vir::PassContext *ctx)
{
    using vir::slot_address_loads::candidates;
    using vir::slot_address_loads::round_edit;
    using vir::slot_address_loads::round_plan;
    using vir::slot_address_loads::ROUNDS;
    using vir::slot_address_loads::state;
    using vir::slot_address_loads::state_reserve;
    using vir::slot_address_loads::sweep;
    bool changed = false;

    if (!f->slot_count || !candidates(f))
        return false;
    state_reserve();
    /* (one level a round: a tree deeper than the budget keeps its loads, SPEC-vir 10.4) */
    for (uint32_t round = 0; round < ROUNDS && round < ctx->budget; round++) {
        if (!vir::cfg_build(f))
            return changed;
        for (uint32_t b = 0; b < f->block_count; b++)
            state.action[b].round = 0;
        for (uint32_t i = 0; i < f->insn_count; i++)
            state.select_round[i] = 0;
        state.exposed_known = false;
        if (!round_plan(f, round))
            break;
        for (uint32_t b = 0; b < f->block_count; b++)
            if (state.action[b].round == round + 1 && state.action[b].load)
                ctx->changes++;
        for (uint32_t i = 0; i < f->insn_count; i++)
            if (state.select_round[i] == round + 1)
                ctx->changes++;
        changed = true;
        if (!round_edit(f, round))
            return true;
    }
    if (changed && !sweep(f, &ctx->changes))
        return true;
    return changed;
}

} // namespace vir
