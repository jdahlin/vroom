/* The simplifier's value numbering: pure instructions and loads of the dominators (ported from
 * the pre-IR's, removed with its simplifier; VIR's constants are one value each already). */
#include <array>
#include <bit>
#include "common/hash.h"
#include "simplify-internal.h"
#include "vir/alias.h"

namespace vir::simplify
{

/* the table's entry for key x; when it has none, an empty entry that value_add puts in the
   table (the next lookup reuses it) */
ValueEntry *value_table_lookup(State *state, const ValueEntry *x)
{
    uint64_t h = common::hash_combine(
        common::hash_combine(0, common::pair_key(x->a, x->b)),
        common::pair_key(x->c, x->generation));
    h = common::hash_combine(
        h, std::to_underlying(x->opcode) |
               static_cast<uint64_t>(x->far_load) << 16 |
               static_cast<uint64_t>(std::to_underlying(x->type)) << 24 |
               static_cast<uint64_t>(x->flags) << 32);
    state->value_hash = static_cast<uint32_t>(h);
    uint32_t found =
        state->value_table->find(state->value_hash, [&](uint32_t i) {
            const ValueEntry *t = &state->value_entries[i];
            return t->opcode == x->opcode && t->far_load == x->far_load &&
                   t->type == x->type && t->flags == x->flags && t->a == x->a &&
                   t->b == x->b && t->c == x->c &&
                   t->generation == x->generation;
        });
    if (found == common::no_index) {
        ValueEntry *t = &state->value_entries[state->value_entry_count];
        *t = {};
        return t;
    }
    state->value_hit_entry = found;
    return &state->value_entries[found];
}

void debug_values_widen(const State *state, uint32_t v)
{
    vir::Function *f = state->f;

    for (uint32_t i = 0; i < f->debug_value_count; i++)
        if (f->debug_values[i].value &&
            state->resolve(f->debug_values[i].value) == v)
            f->debug_values[i].constant.flags |= vir::VIR_DEBUG_VALUE_LOW32;
}

void debug_values_narrow(const State *state, uint32_t v)
{
    vir::Function *f = state->f;

    for (uint32_t i = 0; i < f->debug_value_count; i++) {
        vir::DebugValue &d = f->debug_values[i];

        if (d.value && state->resolve(d.value) == v &&
            !(d.constant.flags & vir::VIR_DEBUG_VALUE_LOW32))
            d.value = 0;
    }
}

void debug_values_forget(const State *state, uint32_t v)
{
    vir::Function *f = state->f;

    /* (a debug value may name one that v replaced) */
    for (uint32_t i = 0; i < f->debug_value_count; i++) {
        uint32_t &value = f->debug_values[i].value;

        if (value && state->resolve(value) == v)
            value = 0;
    }
}

namespace
{

/* q's operands through the replacements */
void operands_resolve(State *state, uint32_t q)
{

    vir::OperandIterator it =
        vir::operand_iterator(state->f, &state->f->insns[q], false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        *o = state->resolve(*o);
}

void operands_use_decrement(State *state, uint32_t q)
{

    vir::OperandIterator it =
        vir::operand_iterator(state->f, &state->f->insns[q], false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
        use_count_decrement(state, *o);
    if (const vir::Insn &in = state->f->insns[q]; in.op == vir::Op::Trunc)
        conversion_release(state, in.a);
}

/* q is replaced by r: r takes q's uses */
void value_forward(State *state, uint32_t q, uint32_t r)
{
    if (!state->is_constant(r) && state->use_counts[q]) {
        use_count_increment(state, r);
        state->use_counts[r] += state->use_counts[q] - 1;
    }
    operands_use_decrement(state, q);
    state->use_counts[q] = 0;
    state->forward[q] = r;
}

/* q, a load of the bytes a store of another type left (value v): its truncation or extension
   in place of the load */
bool load_from_store_rewrite(State *state, uint32_t q, uint32_t v)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    uint32_t w = VIR_INSN_FLAG_WIDTH_LOG2(in.flags);
    vir::Type vt = f->insns[v].type;

    if (in.type == vir::Type::I32 && vt == vir::Type::I64 && w == 2)
        f->insns[q] = vir::Insn{.op = vir::Op::Trunc,
                                .type = vir::Type::I32,
                                .flags = 0,
                                .a = v,
                                .b = 0,
                                .c = 0};
    else if (w < 3 && vir::type_size(vt) <= vir::type_size(in.type))
        f->insns[q] = vir::Insn{
            .op = vir::Op::Ext,
            .type = in.type,
            .flags = static_cast<uint16_t>(w | (in.flags & vir::VirInsnFlagMs)),
            .a = v,
            .b = 0,
            .c = 0};
    else
        return false;
    use_count_decrement(state, in.a), use_count_increment(state, v);
    return true;
}

/* load q through an address that a select chose, `*(c ? p : q)`, where both *p and *q are known: the
   choice of the two values (std::min's and std::max's, which hand on references).  Floats only
   where c compares the two: then it is a minimum or a maximum, else it would be a branch. */
bool chosen_load_rewrite(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    const vir::Insn in = f->insns[q];
    Address address = {};

    address_decompose(state, in.a, &address);
    if (address.slot || state->is_constant(address.base) ||
        f->insns[address.base].op != vir::Op::Select)
        return false;
    const vir::Insn choice = f->insns[address.base];
    std::array<uint32_t, 2> values = {choice.b, choice.c};

    for (uint32_t &side : values) {
        Address known = {};
        bool ok = false;

        address_decompose(state, side, &known);
        known.off = static_cast<int64_t>(static_cast<uint64_t>(known.off) +
                                         static_cast<uint64_t>(address.off));
        if (known.off <= -FAR_LOAD_OFFSET_MAX ||
            known.off >= FAR_LOAD_OFFSET_MAX)
            return false;
        const ValueEntry *entry = far_load_find(state, q, &known, &ok);
        if (!ok)
            return false;
        side = state->resolve(entry->value);
        if (f->insns[side].type != in.type)
            return false;
    }
    const uint32_t condition = state->resolve(choice.a);
    const vir::Insn &compare = f->insns[condition];
    if (in.type != vir::Type::I32 && in.type != vir::Type::I64 &&
        in.type != vir::Type::Ptr) {
        const uint32_t a = state->resolve(compare.a),
                       b = state->resolve(compare.b);

        if (compare.op != vir::Op::Fcmp ||
            !((a == values[0] && b == values[1]) ||
              (a == values[1] && b == values[0])))
            return false;
    }
    f->insns[q] = {.op = vir::Op::Select,
                   .type = in.type,
                   .a = condition,
                   .b = values[0],
                   .c = values[1]};
    use_count_decrement(state, in.a);
    use_count_increment(state, condition);
    use_count_increment(state, values[0]);
    use_count_increment(state, values[1]);
    return true;
}

/* q, a load of the bytes an earlier load of the other integer type read (value v; a truncation
   retyped it) */
bool load_retyped_rewrite(State *state, uint32_t q, uint32_t v)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];
    vir::Type vt = f->insns[v].type;

    if (in.type == vir::Type::I32 && vt == vir::Type::I64)
        f->insns[q] = vir::Insn{.op = vir::Op::Trunc,
                                .type = vir::Type::I32,
                                .flags = 0,
                                .a = v,
                                .b = 0,
                                .c = 0};
    else if (in.type == vir::Type::I64 && vt == vir::Type::I32 &&
             VIR_INSN_FLAG_WIDTH_LOG2(in.flags) < 3)
        f->insns[q] = vir::Insn{
            .op = vir::Op::Ext,
            .type = vir::Type::I64,
            .flags = static_cast<uint16_t>(in.flags & (3 | vir::VirInsnFlagMs)),
            .a = v,
            .b = 0,
            .c = 0};
    else
        return false;
    use_count_decrement(state, in.a), use_count_increment(state, v);
    return true;
}

/* the memory state an access at address a is keyed by: a slot whose address does not escape
   has its own (vir/alias.h: only its own accesses write it), everything else the shared one */
uint32_t memory_generation_of(const State *state, uint32_t a)
{
    uint32_t slot = 0;
    int64_t offset = 0;

    if (vir::alias::slot_address(state->f, state->resolve(a), &slot, &offset) &&
        !state->escaped[slot])
        return state->slot_generation;
    return state->memory_generation;
}

/* the entries of value v written to address a with 1 << w bytes by instruction source: v for a
   load of the same address and type, and for any load of that width */
void written_value_remember(State *state, uint32_t a, uint32_t w, uint32_t v,
                            uint32_t source)
{
    vir::Type vt = state->f->insns[v].type;

    if (vir::type_size(vt) && 1u << w == vir::type_size(vt)) {
        ValueEntry key = {.opcode = vir::Op::Load,
                          .type = load_key_type(vt),
                          .flags = w,
                          .a = a,
                          .b = 0,
                          .c = 0,
                          .generation = memory_generation_of(state, a),
                          .value = 0,
                          .far_load = false};
        ValueEntry *t = value_table_lookup(state, &key);

        if (!t->value)
            state->value_add(t);
        *t = key;
        t->value = v;
        t->source =
            source; /* (entry_holds: the written value holds every byte, whatever
                               made it) */
    }
    if (vt == vir::Type::I32 ||
        vt == vir::Type::I64) { /* (any load of its width) */
        ValueEntry key = {.opcode = vir::Op::Store,
                          .type = vir::Type::Void,
                          .flags = w,
                          .a = a,
                          .b = 0,
                          .c = 0,
                          .generation = memory_generation_of(state, a),
                          .value = 0,
                          .far_load = false};
        ValueEntry *t = value_table_lookup(state, &key);

        if (!t->value)
            state->value_add(t);
        *t = key;
        t->value = v;
    }
}

/* store q's entries (written_value_remember) */
void store_remember(State *state, uint32_t q)
{
    vir::Insn in = state->f->insns[q];

    if (in.flags & vir::VirInsnFlagVol)
        return;
    written_value_remember(state, in.a, VIR_INSN_FLAG_WIDTH_LOG2(in.flags),
                           in.b, q);
}

/* a zero memset of 1, 2, 4 or 8 bytes: the entries of a store of 0 of that width */
void zero_memset_remember(State *state, uint32_t q)
{
    vir::Insn in = state->f->insns[q];
    int64_t length = 0;

    if ((in.flags & vir::VirInsnFlagVol) ||
        !vir::alias::memset_zero_length(state->f, &in, &length) || length > 8 ||
        !std::has_single_bit(static_cast<uint64_t>(length)))
        return;
    vir::Type ty = vir::Type::I32;
    if (length == 8)
        ty = vir::Type::I64;
    written_value_remember(
        state, in.a,
        static_cast<uint32_t>(std::countr_zero(static_cast<uint64_t>(length))),
        constant_integer(state, ty, 0), q);
}

/* the key of a pure instruction q */
ValueEntry pure_key(const State *state, uint32_t q)
{
    vir::Insn in = state->f->insns[q];
    /* a value of a dominating block is reused: every operation but a comparison, which is
       tested where it is made (its flags are gone in another block, and it would be made a
       value).  arm64's integers stay in their block */
    uint32_t generation = 0;
    const bool floating = vir::opcode_info(in.op).effects & vir::VirEffectF;

    if (in.op == vir::Op::Icmp || in.op == vir::Op::Fcmp ||
        (!state->traits->keeps_integers && !floating))
        generation = state->block;
    /* (SPEC-vir.md 7.3: a floating-point operation reads an environment that only a write, a
       call or a store through a pointer, may change, where the function says so) */
    if (floating && (state->f->flags & vir::VirFunctionFlagFenv))
        generation = state->memory_generation;
    ValueEntry key = {.opcode = in.op,
                      .type = in.type,
                      .flags = in.flags,
                      .a = in.a,
                      .b = in.b,
                      .c = in.c,
                      .generation = generation,
                      .value = 0,
                      .far_load = false};
    /* (an operand the opcode does not have is no part of the value) */
    const vir::OpcodeInfo &info = vir::opcode_info(in.op);

    if (info.operand_kinds[0] == vir::VirOperandKindNone)
        key.a = 0;
    if (info.operand_kinds[1] == vir::VirOperandKindNone)
        key.b = 0;
    if (info.operand_kinds[2] == vir::VirOperandKindNone)
        key.c = 0;
    if (opcode_is_commutative(in.op) && in.a > in.b)
        key.a = in.b, key.b = in.a;
    return key;
}

/* q is a zero extension of a byte or word to i64 of an i32 whose own extension to i32 is
   numbered already: it extends that (a plain widening of a value whose upper half is clear,
   which the lowering gives for nothing) */
bool ext_widen_known(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    vir::Insn in = f->insns[q];

    if (in.type != vir::Type::I64 || (in.flags & vir::VirInsnFlagMs) ||
        VIR_INSN_FLAG_WIDTH_LOG2(in.flags) >= 2 ||
        f->insns[in.a].type != vir::Type::I32)
        return false;
    ValueEntry key = {.opcode = vir::Op::Ext,
                      .type = vir::Type::I32,
                      .flags = in.flags,
                      .a = in.a,
                      .b = 0,
                      .c = 0,
                      .generation = 0,
                      .value = 0,
                      .far_load = false};
    uint32_t v = value_table_lookup(state, &key)->value;

    if (!v)
        return false;
    v = state->resolve(v);
    if (f->insns[v].type != vir::Type::I32)
        return false;
    use_count_decrement(state, in.a), use_count_increment(state, v);
    f->insns[q] = vir::Insn{.op = vir::Op::Ext,
                            .type = vir::Type::I64,
                            .flags = 2,
                            .a = v,
                            .b = 0,
                            .c = 0};
    return true;
}

/* the instructions that end the memory state: anything that may write */
enum class Step : uint8_t { Next, Again };

/* whether t's value still is what t was entered as: a rule may rewrite an instruction in place
   after it was numbered (a load that one extension reads takes its sign and type), and the entry keyed on the old form must then not
   be matched */
/* address a is a pinned slot's (directly: a pinned slot's address does not flow elsewhere
   unless it escapes, and then its accesses are the exposed set's) */
bool slot_is_pinned(const vir::Function *f, uint32_t a)
{
    const vir::Insn &x = f->insns[a];

    return x.op == vir::Op::Slotaddr && x.a < f->slot_count &&
           (f->slot[x.a].flags & vir::VirSlotFlagPinned);
}

bool entry_holds(const State *state, const ValueEntry *t)
{
    uint32_t v = state->resolve(t->value);
    const vir::Insn &in = state->f->insns[v];

    if (t->opcode == vir::Op::Load) {
        if (in.op != vir::Op::Load)
            return true; /* (a stored value store_remember entered for the bytes) */
        const vir::Insn &from = state->f->insns[t->source];
        /* a load whose value a store wrote in full: the entry is the store's, not that load's */
        if (from.op == vir::Op::Store && from.b == t->value)
            return true;
        uint32_t width = in.flags & 3;

        /* an i32 load of all four bytes still holds them, whichever extension the entry's
           load had before a rule narrowed it in place: the load that finds it is retyped with
           its own (load_retyped_rewrite) */
        if (in.type == vir::Type::I32 && width == 2 && (t->flags & 3) == 2)
            return true;
        return load_key_type(in.type) == t->type &&
               (in.flags & (3 | vir::VirInsnFlagMs)) ==
                   (t->flags & (3 | vir::VirInsnFlagMs));
    }
    if (t->opcode == vir::Op::Store)
        return true; /* (a store's entry keys the value it wrote, not the store) */
    ValueEntry now = pure_key(state, v);
    return now.opcode == t->opcode && now.type == t->type &&
           now.flags == t->flags && now.a == t->a && now.b == t->b &&
           now.c == t->c;
}

/* one instruction, rewritten and numbered */
/* in is pure and every value it reads is a constant: what clang's IR builder folds as it
   builds, at every level */
static bool operands_all_constant(const State *state, const vir::Insn &in)
{
    const vir::OpcodeInfo &info = vir::opcode_info(in.op);
    const std::array<uint32_t, 3> operands = {in.a, in.b, in.c};
    bool any = false;

    if (!(info.effects & vir::VirEffectP) ||
        (info.effects &
         ~(vir::VirEffectP | vir::VirEffectF | vir::VirEffectUf)))
        return false;
    /* (addresses: left to the linker, as the walker leaves them; but a slot's address plus a
       constant is a frame offset, $s+k, which the walker makes too and the lowerings read as
       one operand: C++'s member of a local object at -O0, ptradd $1, 8) */
    bool frame = in.op == vir::Op::Ptradd && state->is_constant(in.a) &&
                 state->f->insns[in.a].op == vir::Op::Slotaddr;
    if (in.type == vir::Type::Ptr && !frame)
        return false;
    for (size_t i = 0; i < operands.size(); i++) {
        uint8_t kind = info.operand_kinds[i];
        bool value = (kind >= vir::VirOperandKindT &&
                      kind <= vir::VirOperandKindMulti) ||
                     kind == vir::VirOperandKindBitc ||
                     kind == vir::VirOperandKindConstv;
        if (!value)
            continue;
        if (!state->is_constant(operands[i]) ||
            (state->f->insns[operands[i]].type == vir::Type::Ptr && !frame))
            return false;
        any = true;
    }
    return any;
}

Step insn_number(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    uint32_t r = 0;
    ValueEntry key{}, *t = nullptr;

    operands_resolve(state, q);
    if (state->constants_only) {
        /* a select that a constant decides, or between one value and itself */
        if (f->insns[q].op == vir::Op::Select) {
            const uint32_t b = state->resolve(f->insns[q].b),
                           c = state->resolve(f->insns[q].c);
            int64_t chosen = 0;
            const bool decided = value_integer_constant(
                state, state->resolve(f->insns[q].a), &chosen);

            if (decided || b == c) {
                value_forward(state, q, !decided || chosen ? b : c);
                return Step::Next;
            }
        }
        /* trunc to i32 of 32-bit extensions of an i32: that i32 (the walker's int read back
           through long, eval_A's (double)(... + 1)), its extensions left for dead_remove */
        if (f->insns[q].op == vir::Op::Trunc &&
            f->insns[q].type == vir::Type::I32) {
            uint32_t x = state->resolve(f->insns[q].a);

            /* (at most 8 steps: a longer chain stays, the walk is not repeated per use) */
            for (int step = 0; step < 8 && x < state->value_count &&
                               f->insns[x].op == vir::Op::Ext &&
                               f->insns[x].type == vir::Type::I64 &&
                               VIR_INSN_FLAG_WIDTH_LOG2(f->insns[x].flags) == 2;
                 step++)
                x = state->resolve(f->insns[x].a);
            if (x != state->resolve(f->insns[q].a) &&
                f->insns[x].type == vir::Type::I32) {
                value_forward(state, q, x);
                return Step::Next;
            }
            /* trunc to i32 of a 4-byte load whose one use it is: an i32 load (an int slot
               read for a compare, ackermann's M == 0, which x86 then does on the slot) */
            if (x < state->value_count && f->insns[x].op == vir::Op::Load &&
                f->insns[x].type == vir::Type::I64 &&
                VIR_INSN_FLAG_WIDTH_LOG2(f->insns[x].flags) == 2 &&
                !(f->insns[x].flags & vir::VirInsnFlagVol) &&
                state->use_counts[x] == 1) {
                debug_values_narrow(state, x);
                f->insns[x].type = vir::Type::I32;
                f->insns[x].flags &= ~vir::VirInsnFlagMs;
                value_forward(state, q, x);
                return Step::Next;
            }
            /* ... of an i64: the trunc of that i64, whose low half is the same (a call's int
               result, ext.4s by the walker, then truncated for the return) */
            if (uint32_t a = state->resolve(f->insns[q].a);
                x != a && f->insns[x].type == vir::Type::I64) {
                use_count_decrement(state, a);
                use_count_increment(state, x);
                f->insns[q].a = x;
            }
        }
        /* ptradd (ptradd p, k1), k2 with the inner read once: ptradd p, k1 + k2 (a row, then
           an element: b[1][1], matmul_f64_4x4's 40(%rax) for leaq 32 then 8); the inner one
           left for dead_remove */
        if (int64_t k1 = 0, k2 = 0;
            f->insns[q].op == vir::Op::Ptradd &&
            value_integer_constant(state, state->resolve(f->insns[q].b), &k2)) {
            uint32_t inner = state->resolve(f->insns[q].a);
            int64_t total = 0;

            /* (the sum modulo 2^64, as ptradd: no signed overflow on the host) */
            if (inner < state->value_count &&
                f->insns[inner].op == vir::Op::Ptradd &&
                state->use_counts[inner] == 1 &&
                value_integer_constant(state, state->resolve(f->insns[inner].b),
                                       &k1) &&
                (total = static_cast<int64_t>(static_cast<uint64_t>(k1) +
                                              static_cast<uint64_t>(k2)),
                 total == static_cast<int32_t>(total))) {
                uint32_t sum = constant_integer(
                    state, f->insns[state->resolve(f->insns[q].b)].type, total);
                uint32_t base = state->resolve(f->insns[inner].a);

                use_count_decrement(state, inner);
                use_count_increment(state, base);
                f->insns[q].a = base;
                f->insns[q].b = sum;
                return Step::Again;
            }
        }
        /* x + 0, 0 + x, x - 0, x | 0, 0 | x: x (the walker's sum after a product folded to 0) */
        if ((f->insns[q].op == vir::Op::Add || f->insns[q].op == vir::Op::Sub ||
             f->insns[q].op == vir::Op::Or) &&
            (f->insns[q].type == vir::Type::I32 ||
             f->insns[q].type == vir::Type::I64)) {
            int64_t k = 0;

            if (value_integer_constant(state, state->resolve(f->insns[q].b),
                                       &k) &&
                k == 0) {
                value_forward(state, q, state->resolve(f->insns[q].a));
                return Step::Next;
            }
            if (f->insns[q].op != vir::Op::Sub &&
                value_integer_constant(state, state->resolve(f->insns[q].a),
                                       &k) &&
                k == 0) {
                value_forward(state, q, state->resolve(f->insns[q].b));
                return Step::Next;
            }
        }
        /* a 32-bit extension of an i32 load whose one use it is: the extending load (the
           load narrowed above for a trunc, then extended again for an index: movslq of the
           slot, not mov then movslq) */
        if (f->insns[q].op == vir::Op::Ext &&
            f->insns[q].type == vir::Type::I64 &&
            VIR_INSN_FLAG_WIDTH_LOG2(f->insns[q].flags) == 2) {
            uint32_t x = state->resolve(f->insns[q].a);

            if (x < state->value_count && f->insns[x].op == vir::Op::Load &&
                f->insns[x].type == vir::Type::I32 &&
                VIR_INSN_FLAG_WIDTH_LOG2(f->insns[x].flags) == 2 &&
                !(f->insns[x].flags & vir::VirInsnFlagVol) &&
                state->use_counts[x] == 1) {
                debug_values_widen(state, x);
                f->insns[x].type = vir::Type::I64;
                f->insns[x].flags = (f->insns[x].flags & ~vir::VirInsnFlagMs) |
                                    (f->insns[q].flags & vir::VirInsnFlagMs);
                value_forward(state, q, x);
                return Step::Next;
            }
        }
        /* an extension with sign from N bytes of a value already so from N or fewer: that
           value (a char loaded as load.1s, then ext.1s by the walker) */
        if (f->insns[q].op == vir::Op::Ext &&
            (f->insns[q].flags & vir::VirInsnFlagMs)) {
            uint32_t x = state->resolve(f->insns[q].a);
            const vir::Insn &src = f->insns[x];

            if (x < state->value_count && src.type == f->insns[q].type &&
                (src.op == vir::Op::Load || src.op == vir::Op::Ext) &&
                (src.flags & vir::VirInsnFlagMs) &&
                !(src.flags & vir::VirInsnFlagVol) &&
                VIR_INSN_FLAG_WIDTH_LOG2(src.flags) <=
                    VIR_INSN_FLAG_WIDTH_LOG2(f->insns[q].flags)) {
                value_forward(state, q, x);
                return Step::Next;
            }
        }
        /* a store of 1, 2 or 4 bytes writes its value's low bytes: the value under truncs and
           extensions that keep at least those bytes (print_element's char of an int) */
        if (f->insns[q].op == vir::Op::Store &&
            VIR_INSN_FLAG_WIDTH_LOG2(f->insns[q].flags) <= 2) {
            uint32_t w = VIR_INSN_FLAG_WIDTH_LOG2(f->insns[q].flags);
            uint32_t v = state->resolve(f->insns[q].b), x = v;

            for (int step = 0; step < 8; step++) { /* (bounded, as above) */
                const vir::Insn &in = f->insns[x];
                uint32_t next = 0;

                if (x >= state->value_count)
                    break;
                if (in.op == vir::Op::Trunc && in.type == vir::Type::I32) {
                    next = state->resolve(in.a);
                } else if (in.op == vir::Op::Ext &&
                           VIR_INSN_FLAG_WIDTH_LOG2(in.flags) >= w) {
                    next = state->resolve(in.a);
                } else {
                    break;
                }
                if (f->insns[next].type != vir::Type::I32 &&
                    f->insns[next].type != vir::Type::I64)
                    break;
                x = next;
            }
            /* (an i64 too: a call's char result, ext.1s by the walker before its byte store) */
            if (x != v && (f->insns[x].type == vir::Type::I32 ||
                           f->insns[x].type == vir::Type::I64)) {
                use_count_decrement(state, v);
                use_count_increment(state, x);
                f->insns[q].b = x;
            }
        }
        if (!operands_all_constant(state, f->insns[q])) {
            constant_second(state, q);
            return Step::Next;
        }
        for (int it = 0; insn_simplify(state, q, &r) && it < 8; it++)
            ;
        if (r != q)
            value_forward(state, q, state->resolve(r));
        return Step::Next;
    }
    for (int it = 0; insn_simplify(state, q, &r) && it < 8; it++)
        ; /* (rewritten in place: again) */
    if (r != q) {
        value_forward(state, q, state->resolve(r));
        return Step::Next;
    }
    vir::Op op = f->insns[q].op;
    uint32_t eff = vir::opcode_info(op).effects;

    if (op == vir::Op::Store && !slot_is_pinned(f, f->insns[q].a) &&
        store_is_of_loaded(state, q)) {
        use_count_decrement(state, f->insns[q].a);
        use_count_decrement(state, f->insns[q].b);
        f->insns[q] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        return Step::Next;
    }
    if (vir::alias::may_write(op)) {
        vir::alias::SlotRange written{};

        /* a write of a slot that does not escape ends only the slots' state; anything else
           only the shared one */
        if (vir::alias::slot_access(f, &f->insns[q], &written) &&
            !state->escaped[written.slot])
            state->slot_generation = ++state->block_generations;
        else
            state->memory_generation = ++state->block_generations;
    }
    /* a pinned slot is memory as the source wrote it (SPEC 6.4a): its stores are not
       remembered, its loads not forwarded */
    if ((op == vir::Op::Store || op == vir::Op::Load) &&
        slot_is_pinned(f, f->insns[q].a))
        return Step::Next;
    if (op == vir::Op::Memset && !slot_is_pinned(f, f->insns[q].a)) {
        zero_memset_remember(state, q);
        return Step::Next;
    }
    if (op == vir::Op::Store) {
        store_remember(state, q);
        far_store_note(state, q, state->block_of[q]);
        return Step::Next;
    }
    if (op == vir::Op::Load) {
        vir::Insn in = f->insns[q];

        if (in.flags & vir::VirInsnFlagVol)
            return Step::Next;
        uint32_t literal = 0;

        if (literal_load_value(state, q, &literal) ||
            constant_data_load_value(state, q, &literal)) {
            value_forward(state, q, literal);
            return Step::Next;
        }
        /* (before q's own lookup, whose empty slot another lookup would take) */
        if (state->positions[q] && chosen_load_rewrite(state, q))
            return Step::Again;
        key = {.opcode = vir::Op::Load,
               .type = load_key_type(in.type),
               .flags =
                   static_cast<uint32_t>(in.flags & (3 | vir::VirInsnFlagMs)),
               .a = in.a,
               .b = 0,
               .c = 0,
               .generation = memory_generation_of(state, in.a),
               .value = 0,
               .far_load = false};
        if ((in.type == vir::Type::I32 || in.type == vir::Type::I64) &&
            !value_table_lookup(state, &key)->value) {
            /* the value a store of this width left: truncated or extended to the load's */
            ValueEntry sk = {.opcode = vir::Op::Store,
                             .type = vir::Type::Void,
                             .flags = static_cast<uint32_t>(
                                 VIR_INSN_FLAG_WIDTH_LOG2(in.flags)),
                             .a = in.a,
                             .b = 0,
                             .c = 0,
                             .generation = memory_generation_of(state, in.a),
                             .value = 0,
                             .far_load = false};
            uint32_t v = value_table_lookup(state, &sk)->value;

            if (v && load_from_store_rewrite(state, q, state->resolve(v)))
                return Step::Again;
        }
    } else if (((eff & static_cast<uint32_t>(
                           ~(vir::VirEffectUf | vir::VirEffectF))) ==
                    vir::VirEffectP &&
                op != vir::Op::Bparam && op != vir::Op::Param &&
                op != vir::Op::Proj) ||
               vir::pure_where_defined(f, f->insns[q])) {
        key = pure_key(state, q);
    } else {
        return Step::Next;
    }
    t = value_table_lookup(state, &key);
    if (op == vir::Op::Ext && !t->value &&
        state->traits->narrow_results_are_wide) {
        if (ext_widen_known(state, q))
            key = pure_key(state, q);
        /* (also after a miss of the widening's own lookup: it set the slot value_add uses) */
        t = value_table_lookup(state, &key);
    }
    if (op == vir::Op::Load && !t->value && state->positions[q]) {
        Address address{};

        address_decompose(state, f->insns[q].a, &address);
        if (address.off > -FAR_LOAD_OFFSET_MAX &&
            address.off < FAR_LOAD_OFFSET_MAX) {
            bool ok = false;
            const uint32_t word = far_word_find(state, q, &address);

            if (word && load_from_store_rewrite(state, q, word))
                return Step::Again;
            /* this memory state's entry first: the two lookups may meet in one empty slot */
            state->value_add(t);
            *t = key;
            t->value = q;
            ValueEntry *g = far_load_find(state, q, &address, &ok);

            if (!ok) {
                if (!g->value) {
                    state->value_add(g);
                    g->value = q;
                } else {
                    /* q holds the bytes from here on: for the blocks it dominates (or in
                       place, an entry of this block's) */
                    ValueEntry distant = *g;

                    if (state->block_of[g->source] != state->block_of[q])
                        g = state->value_shadow();
                    *g = distant;
                    g->value = q;
                    g->source = q;
                }
                return Step::Next;
            }
            t = g; /* (q's own entry stays: it is forwarded to the same value) */
        }
    }
    if (t->value && !entry_holds(state, t)) {
        /* a dominator's entry stays as it is: taken over here, it would still name q when
           this block's subtree is left, in a sibling q does not dominate */
        if (static_cast<uint32_t>(t - state->value_entries) <
            state->block_entry_first)
            return Step::Next;
        /* (this block's own entry, logged already: q takes it over) */
        if (!t->far_load)
            *t = key;
        t->value = q;
        return Step::Next;
    }
    if (t->value && op == vir::Op::Load &&
        f->insns[state->resolve(t->value)].type != f->insns[q].type) {
        if (load_retyped_rewrite(state, q, state->resolve(t->value)))
            return Step::Again;
    }
    if (t->value &&
        f->insns[state->resolve(t->value)].type == f->insns[q].type) {
        value_forward(state, q, state->resolve(t->value));
        return Step::Next;
    }
    if (!t->value) {
        state->value_add(t);
        *t = key;
        t->value = q;
    }
    return Step::Next;
}

/* q in block b reads a compare that a branch above b decided: it reads 0 or 1.  Mostly the branch
   alone needs the compare then, and the CPU's flags are enough */
void decided_compares_fold(State *state, uint32_t b, uint32_t q)
{
    vir::Function *f = state->f;

    if (!state->compares_shared)
        return;
    vir::OperandIterator it = vir::operand_iterator(f, &f->insns[q], false);
    for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
        const uint32_t v = state->resolve(*o);
        const vir::Insn &compare = f->insns[v];
        int64_t k = 0;

        /* (one of this block: numbering it asked already) */
        if ((compare.op != vir::Op::Icmp && compare.op != vir::Op::Fcmp) ||
            state->block_of[v] == b)
            continue;
        int decided = dominating_comparison(state, b, v, 1, 0);
        if (decided < 0 && compare.op == vir::Op::Icmp &&
            value_integer_constant(state, state->resolve(compare.b), &k))
            decided = dominating_comparison(state, b, state->resolve(compare.a),
                                            compare.flags & 15, k);
        if (decided < 0)
            continue;
        const uint32_t constant =
            constant_integer(state, f->insns[v].type, decided);
        if (!constant)
            return;
        use_count_decrement(state, v);
        *o = constant;
        state->reordered[b] =
            1; /* (an argument is no field of the instruction) */
    }
}

} // namespace

/* the block's instructions, rewritten and numbered (the table holds what its dominators
   computed) */
void block_values_number(State *state, uint32_t b)
{
    const uint32_t t = vir::block_terminator(state->f, b);
    state->block_entry_first = state->value_entry_count;
    for (uint32_t q = state->first[b]; q; q = state->next[q]) {
        if (state->resolve(q) != q)
            continue;
        if (!state->constants_only)
            decided_compares_fold(state, b, q);
        while (insn_number(state, q) == Step::Again)
            ;
        const vir::Op op = state->f->insns[q].op;
        if ((op == vir::Op::Icmp || op == vir::Op::Fcmp) &&
            (state->resolve(q) != q || state->use_counts[q] > 1 ||
             state->f->insns[t].a != q))
            state->compares_shared = true;
    }
    if (t && !state->constants_only)
        decided_compares_fold(state, b, t);
}

} // namespace vir::simplify
