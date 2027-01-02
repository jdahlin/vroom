/*
 * simplify (doc/PLAN-vir-passes.md P4, the port of codegen/vir/simplify.cpp, rules.cpp,
 * value-numbering.cpp and load-forwarding.cpp): one walk over the dominator tree rewrites each
 * instruction (simplify/rules.cpp) and then looks it up: a pure one among the block's earlier
 * ones (x86-64: index arithmetic among the dominators' too), a load among those of the block
 * and of the blocks that lead to it alone (a block with one predecessor continues its memory
 * state; anything that may write memory starts a new one, and a store remembers its value for a
 * load of the same address and type), and a load among the dominators' when nothing between
 * may write its bytes (simplify/load-forwarding.cpp).  Then each load or store whose address is
 * base + constant gets its own ptradd in front of it, what nothing reads goes, strlen of a string
 * literal is its length, strcpy of a short one a memcpy, and memcmp of 1, 2, 4 or 8 bytes against
 * a literal, tested for zero, one load and a compare.
 *
 * The library and string rules ask the compiler (vir::SimplifyHost); the x86 operator rules are
 * the x86-64 target's own pass (arch/x64/vir/operators.cpp);
 * without it (virtest) they do not apply.  The pass's state is the pre-IR's (simplify-internal.h);
 * it is committed on the editing layer: replaced values become nops (canon drops them), blocks
 * whose list changed order or gained a ptradd are rebuilt from it, and the new constants go in
 * the entry block (canon moves them to the constant region).
 */
#include <algorithm>
#include <utility>

#include "simplify/simplify-internal.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/target-traits.h"
#include "common/scoped-cleanup.h"
#include "port/reserve.h"

#include "simplify/load-forwarding.cpp"
#include "simplify/rules.cpp"
#include "simplify/lanes.cpp"
#include "simplify/value-numbering.cpp"

namespace vir::simplify
{

namespace
{

struct Arrays {
    uint32_t *block_of{}, *forward{}, *next{}, *inserted_before{},
        *use_counts{}, *pointer_copies{}, *positions{}, *writers{}, *stack{},
        *table_log{}, *new_constants{}, *path_marks{}, *path_queue{};
    common::ClearableHashIndex value_table, constant_table;
    ValueEntry *value_entries{};
    vir::Insn *original{}; /* the instructions as they came */
    uint32_t *first{}, *end_generations{}, *end_slot_generations{},
        *dominator_first_child{}, *dominator_next_sibling{},
        *block_end_positions{}, *loop_innermost{}, *loop_start{}, *loop_end{},
        *loop_parent{};                      /* per block */
    uint8_t *released{};                     /* per value */
    uint8_t *loop_is_merged{}, *reordered{}; /* per block */
    uint8_t *escaped{};                      /* per slot */
    uint8_t *slot_text_state{};              /* per slot */
    const char **slot_text{};                /* per slot */
    uint64_t *slot_text_size{};              /* per slot */
    bool
        ready{}; /* every array reserved (a failed reservation ends the job half way) */
};
thread_local Arrays simplify_arrays;

template <typename T> T *reserve(size_t count)
{
    return static_cast<T *>(port::vreserve(count * sizeof(T), "vir: simplify"));
}

void arrays_init()
{
    Arrays *a = &simplify_arrays;
    constexpr size_t values = vir::MAX_INS, blocks = vir::MAX_BLK;

    if (a->ready)
        return;
    *a = Arrays{}; /* (what a failed attempt reserved stays mapped, unused) */
    a->block_of = reserve<uint32_t>(values);
    a->forward = reserve<uint32_t>(values);
    a->next = reserve<uint32_t>(values);
    a->inserted_before = reserve<uint32_t>(values);
    a->use_counts = reserve<uint32_t>(values);
    a->released = reserve<uint8_t>(values);
    a->pointer_copies = reserve<uint32_t>(values);
    a->positions = reserve<uint32_t>(values);
    a->writers = reserve<uint32_t>(values);
    a->stack = reserve<uint32_t>(values + 2 * blocks);
    a->table_log = reserve<uint32_t>(6 * values + 2);
    a->new_constants = reserve<uint32_t>(values);
    a->value_entries = reserve<ValueEntry>(3 * values + 1);
    a->original = reserve<vir::Insn>(values);
    a->first = reserve<uint32_t>(blocks);
    a->end_generations = reserve<uint32_t>(blocks);
    a->end_slot_generations = reserve<uint32_t>(blocks);
    a->dominator_first_child = reserve<uint32_t>(blocks);
    a->dominator_next_sibling = reserve<uint32_t>(blocks);
    a->block_end_positions = reserve<uint32_t>(blocks);
    a->path_marks = reserve<uint32_t>(blocks);
    a->path_queue = reserve<uint32_t>(blocks);
    a->loop_innermost = reserve<uint32_t>(blocks);
    a->loop_start = reserve<uint32_t>(blocks);
    a->loop_end = reserve<uint32_t>(blocks);
    a->loop_parent = reserve<uint32_t>(blocks);
    a->loop_is_merged = reserve<uint8_t>(blocks);
    a->reordered = reserve<uint8_t>(blocks);
    a->escaped = reserve<uint8_t>(vir::MAX_SLOT);
    a->slot_text_state = reserve<uint8_t>(vir::MAX_SLOT);
    a->slot_text = reserve<const char *>(vir::MAX_SLOT);
    a->slot_text_size = reserve<uint64_t>(vir::MAX_SLOT);
    a->ready = true;
}

/* the state over f: blocks, lists, tables; every value its own */
void state_init(State *state, vir::Function *f, const vir::PassContext *ctx)
{
    Arrays *a = &simplify_arrays;
    uint32_t n = f->insn_count;

    *state = {};
    state->f = f;
    state->host = ctx->simplify_host;
    state->traits = &vir::target_traits(f);
    if (ctx->x86_operator_code) {
        thread_local BitwiseCodes codes; /* (looked up by name: once) */
        if (!codes.known)
            codes = {.known = true,
                     .op_and = ctx->x86_operator_code("pand"),
                     .op_or = ctx->x86_operator_code("por"),
                     .op_xor = ctx->x86_operator_code("pxor")};
        state->bitwise = codes;
    }
    state->value_count = n;
    state->block_of = a->block_of, state->forward = a->forward,
    state->next = a->next;
    state->inserted_before = a->inserted_before,
    state->use_counts = a->use_counts;
    state->released = a->released;
    state->positions = a->positions, state->writers = a->writers,
    state->stack = a->stack;
    state->table_log = a->table_log, state->value_entries = a->value_entries;
    state->new_constants = a->new_constants, state->first = a->first;
    state->end_generations = a->end_generations;
    state->end_slot_generations = a->end_slot_generations;
    state->dominator_first_child = a->dominator_first_child;
    state->dominator_next_sibling = a->dominator_next_sibling;
    state->block_end_positions = a->block_end_positions;
    state->path_marks = a->path_marks, state->path_queue = a->path_queue;
    state->loop_innermost = a->loop_innermost,
    state->loop_start = a->loop_start;
    state->loop_end = a->loop_end, state->loop_parent = a->loop_parent;
    state->loop_is_merged = a->loop_is_merged, state->reordered = a->reordered;
    state->escaped = a->escaped;
    state->slot_text_state = a->slot_text_state,
    state->slot_text = a->slot_text;
    state->slot_text_size = a->slot_text_size;
    memset(state->slot_text_state, 0, f->slot_count);
    state->slot_text_scanned = false;
    for (uint32_t v = 0; v < n; v++) {
        state->block_of[v] = NONE, state->forward[v] = v, state->next[v] = 0;
        state->inserted_before[v] = 0, state->use_counts[v] = 0,
        state->released[v] = 0, state->positions[v] = 0;
        a->pointer_copies[v] = 0;
    }
    for (uint32_t b = 0; b < f->block_count; b++) {
        const vir::Block *k = &f->blocks[b];
        uint32_t end = k->first + k->insn_count,
                 terminator = vir::block_terminator(f, b), previous = 0;

        if (terminator)
            end = terminator;
        state->first[b] = 0, state->reordered[b] = 0, state->path_marks[b] = 0;
        state->dominator_first_child[b] = NONE,
        state->dominator_next_sibling[b] = NONE;
        for (uint32_t v = k->first; v < k->first + k->insn_count; v++)
            state->block_of[v] = b;
        for (uint32_t v = k->first + k->parameter_count; v < end; v++) {
            if (previous)
                state->next[previous] = v;
            else
                state->first[b] = v;
            previous = v;
        }
    }
    state->value_table = &a->value_table;
    state->value_table->clear();
    state->constant_table = &a->constant_table;
    state->constant_table->clear();
    for (uint32_t v = 1; v < f->constant_count; v++)
        constant_seed(state, v);
    memcpy(a->original, f->insns, n * sizeof(vir::Insn));
}

/* the uses of every value, whether a call names memcmp, and the i64 loads read only as
   pointers (they become ptr loads: no integer carrier) */
bool uses_count(State *state)
{
    vir::Function *f = state->f;
    uint32_t *pointer_copies = simplify_arrays.pointer_copies;
    bool has_memcmp = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t terminator = vir::block_terminator(f, b);

        for (uint32_t q = state->first[b];; q = state->next[q]) {
            uint32_t x = q;

            if (!q)
                x = terminator;
            if (!x)
                break;
            vir::Insn *in = &f->insns[x];

            vir::OperandIterator it = vir::operand_iterator(f, in, false);
            for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));)
                use_count_increment(state, *o);
            if (!has_memcmp && in->op == vir::Op::Call && state->host)
                has_memcmp = state->host->named_memcmp(state->host->host,
                                                       &f->insns[in->a]);
            if (in->op == vir::Op::I2p &&
                !(in->flags & vir::VirInsnFlagExposed))
                pointer_copies[in->a]++;
            if (!q)
                break;
        }
    }
    /* (fold-constants leaves the i2p that would drop the copy: the load keeps its type) */
    for (uint32_t q = 0; q < state->value_count && !state->constants_only;
         q++) {
        vir::Insn *in = &f->insns[q];

        if (in->op == vir::Op::Load && in->type == vir::Type::I64 &&
            !(in->flags & (vir::VirInsnFlagVol | vir::VirInsnFlagMs)) &&
            vir::insn_width_log2(in->flags) == 3 && pointer_copies[q] &&
            pointer_copies[q] == state->use_counts[q])
            in->type = vir::Type::Ptr;
    }
    return has_memcmp;
}

/* rewriting and numbering over the dominator tree */
void dominator_tree_walk(State *state)
{
    const vir::Function *f = state->f;
    uint32_t top = 0, *stack = state->stack;

    for (uint32_t b = f->block_count;
         b-- > 1;) { /* (pushed in reverse: kept in order) */
        uint32_t d = f->blocks[b].immediate_dominator;

        if (d == NONE)
            continue;
        state->dominator_next_sibling[b] = state->dominator_first_child[d];
        state->dominator_first_child[d] = b;
    }
    stack[top++] = 0, stack[top++] = 0;
    while (top) {
        uint32_t phase = stack[--top], b = stack[--top];

        if (phase) { /* leaving b: its entries go */
            while (state->table_log_count > phase - 1) {
                state->table_log_count -= 2;
                uint32_t hash = state->table_log[state->table_log_count],
                         hidden = state->table_log[state->table_log_count + 1],
                         entry = --state->value_entry_count;
                if (hidden)
                    state->value_table->replace(hash, entry, hidden - 1);
                else
                    state->value_table->erase(hash, entry);
            }
            continue;
        }
        stack[top++] = b, stack[top++] = state->table_log_count + 1;
        if (f->blocks[b].predecessor_count == 1) {
            uint32_t p = f->extra[f->blocks[b].predecessor_first];

            state->memory_generation = state->end_generations[p];
            state->slot_generation = state->end_slot_generations[p];
        } else {
            state->memory_generation = ++state->block_generations;
            state->slot_generation = ++state->block_generations;
        }
        state->block = ++state->block_generations;
        block_values_number(state, b);
        /* a terminator that writes (an invoke: a call that may unwind) ends the memory state
           too: no successor reuses it */
        uint32_t end = vir::block_terminator(f, b);
        if (end && (vir::opcode_info(f->insns[end].op).effects &
                    (vir::VirEffectW | vir::VirEffectC | vir::VirEffectA)))
            state->memory_generation = ++state->block_generations;
        state->end_generations[b] = state->memory_generation;
        state->end_slot_generations[b] = state->slot_generation;
        for (uint32_t c = state->dominator_first_child[b]; c != NONE;
             c = state->dominator_next_sibling[c])
            stack[top++] = c, stack[top++] = 0;
    }
}

/*
 * base + constant as an address is the load's or store's own operand on the CPU, but the
 * lowering folds only a ptradd that its one user follows directly; numbering gives a block's
 * accesses to one field a shared ptradd, which then costs an instruction and a register.  So
 * each such access gets its own copy just before it (the shared one dies when nothing else
 * reads it).  Only offsets every CPU here encodes: -256..255, or a multiple of the access size
 * up to 4095 of them.
 */
void address_offsets_fold(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t b = 0; b < f->block_count; b++) {
        for (uint32_t q = state->first[b], pq = 0; q;
             pq = q, q = state->next[q]) {
            vir::Insn in = f->insns[q];
            uint32_t w = 1u << vir::insn_width_log2(in.flags);
            int64_t k = 0;

            if ((in.op != vir::Op::Load && in.op != vir::Op::Store &&
                 in.op != vir::Op::Aload && in.op != vir::Op::Astore) ||
                q >= state->value_count || state->resolve(q) != q ||
                (in.op == vir::Op::Load && !state->use_counts[q] &&
                 !(in.flags & vir::VirInsnFlagVol)))
                continue;
            uint32_t a = state->resolve(in.a);
            if (a >= state->value_count || f->insns[a].op != vir::Op::Ptradd ||
                state->is_constant(a) ||
                !value_integer_constant(state, state->resolve(f->insns[a].b),
                                        &k) ||
                !((k >= -256 && k <= 255) ||
                  (k > 0 && !(k % w) && k / w <= 4095)))
                continue;
            if (a == pq && state->use_counts[a] == 1)
                continue; /* (its own already) */
            uint32_t n = f->insn_count;

            if (n >= vir::MAX_INS) {
                state->full = true;
                return;
            }
            f->insns[n] = vir::Insn{.op = vir::Op::Ptradd,
                                    .type = vir::Type::Ptr,
                                    .flags = f->insns[a].flags,
                                    .a = state->resolve(f->insns[a].a),
                                    .b = state->resolve(f->insns[a].b),
                                    .c = 0};
            f->insn_count = n + 1;
            state->block_of[n] = b, state->forward[n] = n,
            state->use_counts[n] = 0;
            state->released[n] = 0;
            state->positions[n] = 0, state->inserted_before[n] = 0;
            state->next[n] = q;
            if (pq)
                state->next[pq] = n;
            else
                state->first[b] = n;
            state->reordered[b] = 1;
            f->insns[q].a = n;
            use_count_decrement(state, a),
                use_count_increment(state, f->insns[n].a);
        }
    }
}

/* a call that only computes its result: with the result unread it is nothing */
bool only_computes(const vir::Insn &call)
{
    return vir::op_is_call(call.op) &&
           call.flags &
               (vir::VirInsnFlagCallPure | vir::VirInsnFlagCallConst) &&
           !(call.flags &
             (vir::VirInsnFlagCallMusttail | vir::VirInsnFlagCallNoreturn));
}

/* what nothing reads goes (a nop; FP status flags are not kept: no FENV_ACCESS); conversions_only:
   only the conversions a front end puts on a value (a call's result taken and dropped,
   f(); at -O0: its ext.4s or i2p), nothing the source computes */
void dead_remove(State *state, bool conversions_only)
{
    vir::Function *f = state->f;
    uint32_t *stack = state->stack, ns = 0;

    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t q = state->first[b]; q; q = state->next[q])
            if (q < state->value_count && state->resolve(q) == q &&
                !state->use_counts[q])
                stack[ns++] = q;
    while (ns) {
        uint32_t q = stack[--ns];
        vir::Op op = f->insns[q].op;
        uint32_t eff = vir::opcode_info(op).effects;

        if (state->resolve(q) != q || state->use_counts[q] ||
            state->is_constant(q) || op == vir::Op::Nop)
            continue;
        /* (and loads with their addresses: what a product folded to 0 read, himeno's
           0 * mt->mrows * mt->mcols) */
        if (conversions_only && op != vir::Op::Ext && op != vir::Op::Trunc &&
            op != vir::Op::I2p && op != vir::Op::P2i && op != vir::Op::Load &&
            op != vir::Op::Ptradd)
            continue;
        /* an unused F instruction of a fenv function may still raise (SPEC 10.2) */
        if (vir::may_raise(op) && (f->flags & vir::VirFunctionFlagFenv))
            continue;
        if (op == vir::Op::Load) {
            if (f->insns[q].flags & vir::VirInsnFlagVol)
                continue;
        } else if (op == vir::Op::Call) {
            if (!only_computes(f->insns[q]))
                continue;
        } else if (((eff & static_cast<uint32_t>(
                               ~(vir::VirEffectUf | vir::VirEffectF))) !=
                        vir::VirEffectP ||
                    op == vir::Op::Bparam || op == vir::Op::Param) &&
                   !vir::pure_where_defined(f, f->insns[q])) {
            continue;
        }

        vir::OperandIterator it = vir::operand_iterator(f, &f->insns[q], false);
        for (uint32_t *o = nullptr; (o = vir::operand_iterator_next(&it));) {
            uint32_t x = state->resolve(*o);

            if (!state->released[q])
                use_count_decrement(state, x);
            if (x < state->value_count && !state->is_constant(x) &&
                !state->use_counts[x] && f->insns[x].op != vir::Op::Bparam)
                stack[ns++] = x;
        }
        f->insns[q] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
    }
}

/* the string literal a pointer points into, its length from there in *length; false if it is
   not one of bytes with a terminator after it */
bool literal_string(const State *state, uint32_t v, uint64_t *length)
{
    const vir::Insn *at = &state->f->insns[v];
    uint64_t size = 0;

    if (at->op != vir::Op::Symaddr)
        return false;
    const char *bytes =
        state->host->string_bytes(state->host->host, at->a, &size);
    uint64_t offset =
        static_cast<uint64_t>(at->b) | static_cast<uint64_t>(at->c) << 32;

    if (!bytes || offset >= size)
        return false;
    const char *end =
        static_cast<const char *>(memchr(bytes + offset, 0, size - offset));

    if (!end)
        return false;
    *length = static_cast<uint64_t>(end - (bytes + offset));
    return true;
}

/* whether the call copies a string as strcpy does: strcpy itself, or the checked one that
   _FORTIFY_SOURCE makes of it, where the literal it copies fits the object (its last argument:
   the object's size, -1 where that is not known) */
bool is_string_copy(const State *state, const vir::Insn *call)
{
    const vir::Function *f = state->f;
    const uint32_t *list = &f->extra[call->c];
    const vir::LibraryFunction name =
        state->host->library_function(state->host->host, &f->insns[call->a]);
    uint64_t length = 0;
    int64_t room = 0;

    if (name == vir::LibraryFunction::Strcpy)
        return list[0] == 2;
    return name == vir::LibraryFunction::StrcpyChecked && list[0] == 3 &&
           state->host->string_bytes &&
           value_integer_constant(state, list[3], &room) &&
           literal_string(state, state->resolve(list[2]), &length) &&
           length < static_cast<uint64_t>(room);
}

/* the bytes of the string a pointer is known to point to, up to and including its terminator: a
   string literal, or a local array that nothing but copies of one literal (strcpy, memcpy) writes
   and strcmp, strlen and loads read (so whenever a read happens, one copy has: the read of an
   array never assigned is undefined).  *length is the string's length; false if v is neither */
bool known_slot_string(const State *state, uint32_t slot, const char **bytes,
                       uint64_t *length);

bool known_string(const State *s, uint32_t v, const char **bytes,
                  uint64_t *length)
{
    vir::Function *f = s->f;
    uint32_t slot = 0;
    int64_t offset = 0;
    uint64_t size = 0;

    if (literal_string(s, v, length)) {
        const vir::Insn *at = &f->insns[v];
        uint64_t start =
            static_cast<uint64_t>(at->b) | static_cast<uint64_t>(at->c) << 32;

        *bytes = s->host->string_bytes(s->host->host, at->a, &size) + start;
        return true;
    }
    if (!vir::alias::slot_address(f, v, &slot, &offset) || offset ||
        slot >= f->slot_count)
        return false;
    return known_slot_string(s, slot, bytes, length);
}

/* what a local array is, for every slot at once (one scan of the function, not one per slot):
   state->slot_text_state[slot] is 1 when only copies of one string literal write it and nothing
   but reads of its elements use its address (slot_text, slot_text_size: that literal's bytes
   and their count, the terminator included), else 2 */
void slot_strings_compute(const State *state)
{
    vir::Function *f = state->f;

    state->slot_text_scanned = true;
    memset(state->slot_text_state, 2, f->slot_count);
    if (!state->host || !state->host->library_function ||
        !state->host->string_bytes)
        return; /* (virtest: no compiler behind it) */
    /* the slots a strcpy or a memcpy writes are the only candidates (0), the rest are answered */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        const vir::Insn *in = &f->insns[i];
        uint32_t destination = 0;

        if (in->op == vir::Op::Memcpy)
            destination = in->a;
        else if (in->op == vir::Op::Call && is_string_copy(state, in))
            destination = f->extra[in->c + 1];
        else
            continue;
        uint32_t slot = 0;
        int64_t offset = 0;

        if (vir::alias::slot_address(f, state->resolve(destination), &slot,
                                     &offset) &&
            slot < f->slot_count)
            state->slot_text_state[slot] = 0;
    }
    common::AutoFree derived =
        static_cast<uint32_t *>(calloc(f->insn_count, sizeof(uint32_t)));
    if (!derived) {
        memset(state->slot_text_state, 2, f->slot_count);
        return;
    }
    /* derived[i]: slot + 1 for a pointer computed from that array's address (an indexed
       element), which may only be read */
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn *in = &f->insns[i];
        vir::OperandIterator it = {};
        bool library = false;

        if (in->op == vir::Op::Nop)
            continue;
        if (in->op == vir::Op::Call) {
            vir::LibraryFunction name = state->host->library_function(
                state->host->host, &f->insns[in->a]);
            library = name == vir::LibraryFunction::Strcmp ||
                      name == vir::LibraryFunction::Strlen;
            /* strcpy(array, literal), its result unused: the copy memcpy of it will be (the
               fold of it comes later in the pass than the loads this serves) */
            if (is_string_copy(state, in) && !state->use_counts[i]) {
                uint32_t other = 0,
                         source = state->resolve(f->extra[in->c + 2]);
                int64_t o = 0;
                uint64_t length_here = 0;

                if (vir::alias::slot_address(
                        f, state->resolve(f->extra[in->c + 1]), &other, &o) &&
                    other < f->slot_count && !o &&
                    state->slot_text_state[other] != 2 &&
                    literal_string(state, source, &length_here) &&
                    !f->insns[source].b && !f->insns[source].c) {
                    uint64_t literal_size = 0;
                    const char *here = state->host->string_bytes(
                        state->host->host, f->insns[source].a, &literal_size);

                    if (state->slot_text_state[other] == 1 &&
                        (state->slot_text_size[other] != length_here + 1 ||
                         memcmp(state->slot_text[other], here,
                                length_here + 1))) {
                        state->slot_text_state[other] = 2;
                        continue;
                    }
                    state->slot_text_state[other] = 1;
                    state->slot_text[other] = here;
                    state->slot_text_size[other] = length_here + 1;
                    continue;
                }
            }
        }
        it = vir::operand_iterator(f, in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));) {
            uint32_t x = *p, other = 0;
            int64_t o = 0;

            if (x < f->insn_count)
                x = state->resolve(x);
            if (!vir::alias::slot_address(f, x, &other, &o) ||
                other >= f->slot_count || state->slot_text_state[other] == 2)
                continue;
            if (in->op == vir::Op::Ptradd && it.pos == 0) {
                derived[i] = other + 1;
                continue;
            }
            if (in->op == vir::Op::Load && it.pos == 0)
                continue; /* (a read of an element, at a constant offset or not) */
            if (o || (!library && (in->op != vir::Op::Memcpy || it.pos != 0))) {
                state->slot_text_state[other] = 2;
                continue;
            }
            if (library)
                continue;
            /* a copy of the whole of a literal, its terminator included */
            const vir::Insn *source = &f->insns[state->resolve(in->b)];
            int64_t n = 0;
            uint64_t length_here = 0;

            if (!value_integer_constant(state, in->c, &n) || n <= 0 ||
                !literal_string(state, state->resolve(in->b), &length_here) ||
                static_cast<uint64_t>(n) != length_here + 1 || source->b ||
                source->c) {
                state->slot_text_state[other] = 2;
                continue;
            }
            uint64_t literal_size = 0;
            const char *here = state->host->string_bytes(
                state->host->host, source->a, &literal_size);

            if (state->slot_text_state[other] == 1 &&
                (state->slot_text_size[other] != static_cast<uint64_t>(n) ||
                 memcmp(state->slot_text[other], here,
                        state->slot_text_size[other]))) {
                state->slot_text_state[other] = 2;
                continue;
            }
            state->slot_text_state[other] = 1;
            state->slot_text[other] = here;
            state->slot_text_size[other] = static_cast<uint64_t>(n);
        }
    }
    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn *in = &f->insns[i];

        if (in->op == vir::Op::Nop)
            continue;
        vir::OperandIterator it = vir::operand_iterator(f, in, false);
        for (const uint32_t *p = nullptr;
             (p = vir::operand_iterator_next(&it));)
            if (*p < f->insn_count && derived[state->resolve(*p)] &&
                !(in->op == vir::Op::Load && it.pos == 0))
                state->slot_text_state[derived[state->resolve(*p)] - 1] = 2;
    }
    /* a slot left a candidate (0) was written by nothing known */
    for (uint32_t slot = 0; slot < f->slot_count; slot++)
        if (state->slot_text_state[slot] == 0)
            state->slot_text_state[slot] = 2;
}

/* known_string of the local array `slot` (its address, at offset 0, and what is computed from it) */
bool known_slot_string(const State *state, uint32_t slot, const char **bytes,
                       uint64_t *length)
{
    if (!state->slot_text_scanned)
        slot_strings_compute(state);
    if (state->slot_text_state[slot] != 1)
        return false;
    *bytes = state->slot_text[slot];
    *length = state->slot_text_size[slot] - 1;
    return true;
}

} // namespace

/* load q reads bytes of a local array that only copies of one string literal write: the
   constant they are (the cached known_slot_string of its slot), sign- or zero-extended as the
   load says */
bool literal_load_value(State *state, uint32_t q, uint32_t *value)
{
    const vir::Insn in = state->f->insns[q];
    Address address = {};

    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64) ||
        (in.flags & vir::VirInsnFlagVol))
        return false;
    uint32_t width = 1u << vir::insn_width_log2(in.flags);

    address_decompose(state, in.a, &address);
    if (!address.slot || address.off < 0 ||
        address.base >= state->f->slot_count)
        return false;
    uint32_t slot = address.base;

    if (!state->slot_text_scanned)
        slot_strings_compute(state);
    if (state->slot_text_state[slot] != 1 ||
        static_cast<uint64_t>(address.off) + width >
            state->slot_text_size[slot])
        return false;
    uint64_t u = 0;

    for (uint32_t i = 0; i < width; i++)
        u |=
            static_cast<uint64_t>(static_cast<uint8_t>(
                state->slot_text[slot][static_cast<uint64_t>(address.off) + i]))
            << (8 * i);
    auto k = static_cast<int64_t>(u);

    if ((in.flags & vir::VirInsnFlagMs) && width < 8 && (u >> (8 * width - 1)))
        k -= static_cast<int64_t>(1ull << (8 * width));
    *value = constant_integer(state, in.type, k);
    return true;
}

/* load q reads read-only data of this unit: the number or address it holds (a virtual table's
   entry, whose call is then direct) */
bool constant_data_load_value(State *state, uint32_t q, uint32_t *value)
{
    const vir::Insn in = state->f->insns[q];
    const uint32_t width = 1u << vir::insn_width_log2(in.flags);

    const bool is_float =
        in.type == vir::Type::F32 || in.type == vir::Type::F64;
    if ((in.type != vir::Type::I32 && in.type != vir::Type::I64 &&
         in.type != vir::Type::Ptr && !is_float))
        return false;
    Address address = {};
    address_decompose(state, in.a, &address);
    if (address.slot)
        return false;
    const vir::Insn &base = state->f->insns[address.base];
    vir::ConstantData data = {};
    if (base.op == vir::Op::Data) {
        const uint32_t *words = &state->f->extra[base.a];
        if (address.off < 0 ||
            static_cast<uint64_t>(address.off) + width > uint64_t{*words} * 4)
            return false;
        uint64_t bytes = 0;
        for (uint32_t i = 0; i < width; i++)
            bytes |= uint64_t{vir::data_byte(
                         words, static_cast<uint64_t>(address.off) + i)}
                     << (8 * i);
        data.value = static_cast<int64_t>(bytes);
    } else if (!state->host || !state->host->constant_data ||
               base.op != vir::Op::Symaddr ||
               !state->host->constant_data(
                   state->host->host, base.a,
                   address.off +
                       static_cast<int64_t>(uint64_t{base.c} << 32 | base.b),
                   width, &data))
        return false;
    if (data.is_address) {
        const auto addend = static_cast<uint64_t>(data.value);
        if (in.type != vir::Type::Ptr)
            return false;
        *value = constant_make(state, vir::Op::Symaddr, vir::Type::Ptr,
                               data.reference, static_cast<uint32_t>(addend),
                               static_cast<uint32_t>(addend >> 32));
        return *value != 0;
    }
    auto k = static_cast<uint64_t>(data.value);
    if (is_float && width == vir::type_size(in.type)) {
        *value = constant_make(state, vir::Op::Fconst, in.type, 0,
                               static_cast<uint32_t>(k),
                               static_cast<uint32_t>(k >> 32));
        return *value != 0;
    }
    if (is_float || (in.type == vir::Type::Ptr && k))
        return false;
    if ((in.flags & vir::VirInsnFlagMs) && width < 8 &&
        (k >> (8 * width - 1) & 1))
        k -= uint64_t{1} << (8 * width);
    *value = constant_integer(state, in.type, static_cast<int64_t>(k));
    return *value != 0;
}

namespace
{

/* strlen of a string literal is its length, and strcpy of a short one whose result nothing
   reads is a copy of its bytes: what an inlined argument makes known only here
   (std::string("abc")) */
void literal_string_call_fold(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    vir::Insn call = f->insns[q];

    if (q >= state->value_count || f->extra[call.c] < 1 || f->extra[call.c] > 3)
        return;
    vir::LibraryFunction name =
        state->host->library_function(state->host->host, &f->insns[call.a]);
    uint32_t arguments = f->extra[call.c];
    /* (a third is the size of the object that __strcpy_chk writes) */
    uint32_t source =
        state->resolve(f->extra[call.c + std::min(arguments, 2u)]);
    uint64_t length = 0;
    const char *text = nullptr;

    if (name == vir::LibraryFunction::Strcmp && arguments == 2 &&
        call.type == vir::Type::I64) {
        const char *x = nullptr, *y = nullptr;
        uint64_t length_y = 0;

        if (!known_string(state, state->resolve(f->extra[call.c + 1]), &x,
                          &length) ||
            !known_string(state, state->resolve(f->extra[call.c + 2]), &y,
                          &length_y))
            return;
        int order = strcmp(x, y);
        int64_t sign = 0;

        if (order < 0)
            sign = -1;
        else if (order > 0)
            sign = 1;
        uint32_t k = constant_integer(state, vir::Type::I64, sign);

        if (!k)
            return;
        state->forward[q] = k;
        f->insns[q] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
        return;
    }
    if (name == vir::LibraryFunction::Strlen && arguments == 1 &&
        call.type == vir::Type::I64 &&
        known_string(state, source, &text, &length)) {
        uint32_t k = constant_integer(state, vir::Type::I64,
                                      static_cast<int64_t>(length));

        if (!k)
            return;
        state->forward[q] = k;
        f->insns[q] = vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
    } else if (!state->use_counts[q] && is_string_copy(state, &call) &&
               literal_string(state, source, &length) && length < 128) {
        uint32_t destination = state->resolve(f->extra[call.c + 1]);
        /* (an argument passed as an integer, a pointer local read from its slot: memcpy takes
           a ptr) */
        if (f->insns[destination].type != vir::Type::Ptr)
            return;
        uint32_t bytes = constant_integer(state, vir::Type::I64,
                                          static_cast<int64_t>(length) + 1);

        if (!bytes)
            return;
        f->insns[q] = vir::Insn{.op = vir::Op::Memcpy,
                                .type = vir::Type::Void,
                                .flags = 0,
                                .a = destination,
                                .b = source,
                                .c = bytes};
    }
}

/* a single-use memcmp result tested against zero needs only byte equality: the call becomes a
   load at its own place (no store between moves ahead of the read), the compared word exactly
   the length asked for */
void literal_memcmp_fold(State *state, uint32_t q)
{
    vir::Function *f = state->f;
    vir::Insn cmp = f->insns[q];
    int64_t zero = 0, size = 0;
    bool branch = cmp.op == vir::Op::Brif;

    if (!branch &&
        (cmp.flags > 1 || !value_integer_constant(state, cmp.b, &zero) || zero))
        return;
    uint32_t trunc = state->resolve(cmp.a);
    if (trunc >= state->value_count || state->use_counts[trunc] != 1 ||
        f->insns[trunc].op != vir::Op::Trunc ||
        f->insns[trunc].type != vir::Type::I32 || f->insns[trunc].flags)
        return;
    uint32_t id = state->resolve(f->insns[trunc].a);
    vir::Insn call = f->insns[id];
    if (id >= state->value_count || state->use_counts[id] != 1 ||
        call.op != vir::Op::Call || call.type != vir::Type::I64 ||
        f->extra[call.c] != 3)
        return;
    const vir::Insn *fn = &f->insns[call.a];
    if (fn->op != vir::Op::Symaddr || fn->b || fn->c ||
        state->host->library_function(state->host->host, fn) !=
            vir::LibraryFunction::Memcmp ||
        !value_integer_constant(state, f->extra[call.c + 3], &size) ||
        (size != 1 && size != 2 && size != 4 && size != 8))
        return;
    for (unsigned side = 0; side < 2; side++) {
        uint32_t ptr = f->extra[call.c + 1 + side];
        const vir::Insn *literal = &f->insns[f->extra[call.c + 2 - side]];
        uint64_t n = 0;

        if (f->insns[ptr].type != vir::Type::Ptr ||
            literal->op != vir::Op::Symaddr || literal->b || literal->c)
            continue;
        const char *bytes =
            state->host->string_bytes(state->host->host, literal->a, &n);
        if (!bytes || static_cast<uint64_t>(size) > n)
            continue;
        uint64_t bits = 0;
        for (int i = 0; i < size; i++)
            bits |= static_cast<uint64_t>(static_cast<unsigned char>(bytes[i]))
                    << (8 * i);
        vir::Type type = vir::Type::I32;
        uint16_t width = 0;

        if (size == 8)
            type = vir::Type::I64, width = 3;
        else if (size == 4)
            width = 2;
        else if (size == 2)
            width = 1;
        uint32_t value =
            constant_integer(state, type, static_cast<int64_t>(bits));

        if (!value)
            return;
        f->insns[id] = vir::Insn{.op = vir::Op::Load,
                                 .type = type,
                                 .flags = width,
                                 .a = ptr,
                                 .b = 0,
                                 .c = 0};
        if (branch) {
            f->insns[trunc] = vir::Insn{.op = vir::Op::Icmp,
                                        .type = vir::Type::I32,
                                        .flags = 1,
                                        .a = id,
                                        .b = value,
                                        .c = 0};
        } else {
            f->insns[trunc] =
                vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
            f->insns[q].a = id;
            f->insns[q].b = value;
        }
        return;
    }
}

/* a branch on `icmp eq c, 0` or `icmp ne c, 1` of a compare c is one on c with its targets exchanged: what is left
   where compare_negate has no opposite condition (`<` of floats) or c has another reader */
void negated_branches_swap(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Brif)
            continue;
        const uint32_t condition = state->resolve(f->insns[t].a);
        const vir::Insn &negated = f->insns[condition];
        int64_t k = 0;
        const uint32_t against = negated.flags & 15; /* (0: eq, 1: ne) */
        if (negated.op != vir::Op::Icmp || against > 1 ||
            !value_integer_constant(state, negated.b, &k) || k != against)
            continue;
        const uint32_t compare = state->resolve(negated.a);
        if (f->insns[compare].op != vir::Op::Icmp &&
            f->insns[compare].op != vir::Op::Fcmp)
            continue;
        use_count_decrement(state, condition);
        use_count_increment(state, compare);
        f->insns[t].a = compare;
        std::swap(f->insns[t].b, f->insns[t].c);
        constexpr uint16_t hints =
            vir::VirInsnFlagLikely | vir::VirInsnFlagUnlikely;
        if (f->insns[t].flags & hints) /* (never both) */
            f->insns[t].flags ^= hints;
        vir::analyses_invalidate(f); /* (the preorder follows the targets') */
    }
}

/* the condition `v` asks only whether a field of a word is zero, (x >> k) & m: x & (m << k) says the same without
   the shift, and a target tests x with it.  (For a mask that is an immediate everywhere) */
void tested_field_unshift(State *state, uint32_t v)
{
    vir::Function *f = state->f;
    const vir::Insn mask = f->insns[v];
    int64_t bits = 0, count = 0;

    if (mask.op != vir::Op::And || state->use_counts[v] != 1 ||
        (mask.type != vir::Type::I32 && mask.type != vir::Type::I64) ||
        !value_integer_constant(state, state->resolve(mask.b), &bits) ||
        bits <= 0 || bits > INT32_MAX)
        return;
    /* (of the low half of a wide word too) */
    uint32_t reader = v, shift = state->resolve(mask.a);
    if (f->insns[shift].op == vir::Op::Trunc && state->use_counts[shift] == 1)
        reader = shift, shift = state->resolve(f->insns[shift].a);
    const vir::Insn field = f->insns[shift];
    if ((field.op != vir::Op::Lshr && field.op != vir::Op::Ashr) ||
        state->use_counts[shift] != 1 ||
        (reader == v && field.type != mask.type) ||
        !value_integer_constant(state, state->resolve(field.b), &count) ||
        count <= 0 || count > 30 || bits > INT32_MAX >> count)
        return;
    const uint32_t moved = constant_integer(state, mask.type, bits << count);
    if (!moved)
        return;
    const uint32_t word = state->resolve(field.a);
    use_count_increment(state, word), use_count_increment(state, moved);
    use_count_decrement(state, shift), use_count_decrement(state, mask.b);
    f->insns[reader].a = word;
    f->insns[v].b = moved;
}

void tested_fields_unshift(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t b = 0; b < f->block_count; b++) {
        for (uint32_t q = state->first[b]; q; q = state->next[q]) {
            const vir::Insn &in = f->insns[q];
            int64_t k = 0;
            if (state->forward[q] != q)
                continue;
            if (in.op == vir::Op::Select ||
                (in.op == vir::Op::Icmp && (in.flags & 15) < 2 &&
                 value_integer_constant(state, state->resolve(in.b), &k) && !k))
                tested_field_unshift(state, state->resolve(in.a));
        }
        const uint32_t t = vir::block_terminator(f, b);
        if (t && f->insns[t].op == vir::Op::Brif)
            tested_field_unshift(state, state->resolve(f->insns[t].a));
    }
}

/* a flag that a loop's round turns over, j != 1 passed for the j that is 0 or 1, is j ^ 1: a cycle
   a round for the three of a compare, its setcc and an extension (Misc/whetstone).  Behind the
   other rules, which make the compare of what was written (`if (j == 1) j = 0; else j = 1;`) */
void flags_flip(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Br)
            continue;
        const vir::Insn jump = f->insns[t];
        const vir::Block &to = f->blocks[jump.a];

        for (uint32_t i = 0; i < to.parameter_count; i++) {
            const uint32_t q = state->resolve(f->extra[jump.c + i]);
            const vir::Insn in = f->insns[q];
            int64_t k = 0;

            if (in.op != vir::Op::Icmp || in.flags > 1 ||
                state->resolve(in.a) != to.first + i ||
                f->insns[to.first + i].type != vir::Type::I32 ||
                !value_integer_constant(state, in.b, &k) || k != in.flags ||
                !value_is_boolean(state, to.first + i, 4))
                continue;
            const uint32_t one = constant_integer(state, vir::Type::I32, 1);
            if (!one)
                return;
            use_count_decrement(state, in.b);
            use_count_increment(state, one);
            f->insns[q] = vir::Insn{.op = vir::Op::Xor,
                                    .type = vir::Type::I32,
                                    .a = to.first + i,
                                    .b = one};
        }
    }
}

/* a branch on a value that a branch above it decided is one on a constant (thread-branches makes
   it a jump) */
void repeated_branches_fold(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Brif)
            continue;
        const uint32_t condition = state->resolve(f->insns[t].a);
        if (state->is_constant(condition))
            continue;
        const int decided = dominating_comparison(state, b, condition, 1, 0);
        if (decided < 0)
            continue;
        const uint32_t constant =
            constant_integer(state, vir::Type::I32, decided);
        if (!constant)
            return;
        use_count_decrement(state, condition);
        f->insns[t].a = constant;
    }
}

/* the library and string rules (they ask the host) */
void library_calls_fold(State *state, bool has_memcmp)
{
    vir::Function *f = state->f;

    if (!state->host)
        return;
    for (uint32_t b = 0; b < f->block_count; b++)
        for (uint32_t q = state->first[b]; q; q = state->next[q])
            if (f->insns[q].op == vir::Op::Call && state->forward[q] == q)
                literal_string_call_fold(state, q);
    for (uint32_t b = 0; has_memcmp && b < f->block_count; b++) {
        for (uint32_t q = state->first[b]; q; q = state->next[q])
            if (f->insns[q].op == vir::Op::Icmp && state->forward[q] == q)
                literal_memcmp_fold(state, q);
        uint32_t terminator = vir::block_terminator(f, b);
        if (terminator && f->insns[terminator].op == vir::Op::Brif)
            literal_memcmp_fold(state, terminator);
    }
}

/* the instructions that changed, were replaced or removed (0: f is as it came, but for its
   appended values) */
uint32_t changes_count(const State *state)
{
    const vir::Function *f = state->f;
    const vir::Insn *original = simplify_arrays.original;
    uint32_t changes = 0;

    for (uint32_t v = 0; v < state->value_count; v++)
        if (state->forward[v] != v ||
            memcmp(&f->insns[v], &original[v], sizeof(vir::Insn)))
            changes++;
    for (uint32_t b = 0; b < f->block_count; b++)
        changes += state->reordered[b];
    return changes;
}

/* the edits on the editing layer: replaced values become nops, reordered blocks (and the entry,
   for the new constants) are rebuilt from their lists */
bool commit(State *state)
{
    vir::Function *f = state->f;

    for (uint32_t v = 0; v < state->value_count; v++)
        if (state->forward[v] != v)
            f->insns[v] =
                vir::Insn{.op = vir::Op::Nop, .type = vir::Type::Void};
    if (state->new_constant_count)
        state->reordered[0] = 1;
    vir::Editor ed(f);

    for (uint32_t v = 0; v < state->value_count; v++)
        if (state->forward[v] != v)
            ed.replace(v, state->resolve(v));
    for (uint32_t b = 0; b < f->block_count; b++) {
        if (!state->reordered[b])
            continue;
        uint32_t first = f->blocks[b].first,
                 parameters = f->blocks[b].parameter_count,
                 terminator = vir::block_terminator(f, b);

        ed.block_restart(b);
        for (uint32_t i = first; i < first + parameters; i++)
            ed.copy(i);
        if (!b)
            for (uint32_t i = 0; i < state->new_constant_count; i++) {
                uint32_t k = state->new_constants[i];

                ed.replace(k, ed.insert(f->insns[k], first));
            }
        for (uint32_t q = state->first[b]; q; q = state->next[q]) {
            if (f->insns[q].op == vir::Op::Nop)
                continue;
            if (q >= state->value_count)
                ed.replace(q, ed.insert(f->insns[q], state->next[q]));
            else
                ed.copy(q);
        }
        if (terminator)
            ed.copy(terminator);
    }
    return ed.finish();
}

/* a brif on a constant becomes a br to the target it takes (C4: neither target takes
   parameters); canon then drops the block no longer reached */
/* &other != this, of a local variable's address: decided (vir/alias.h).  It is written as a compare
   of a value with itself, which the rules fold; the variable can be promoted then */
bool frame_compares_decide(vir::Function *f, const vir::PassContext *ctx)
{
    vir::alias::Pointers pointers;
    bool any = false;

    for (uint32_t q = f->constant_count; q < f->insn_count && f->slot_count;
         q++) {
        vir::Insn &in = f->insns[q];
        if (in.op != vir::Op::Icmp || (in.flags & 15) > 1 ||
            f->insns[in.a].type != vir::Type::Ptr)
            continue;
        if (!pointers.f)
            pointers = vir::alias::pointers_describe(f, ctx);
        if (!vir::alias::compares_frame_address(pointers, in))
            continue;
        in.b = in.a;
        in.flags ^= 1; /* eq: a != a */
        any = true;
    }
    return any;
}

/* an invoke that only computes a result nothing reads is a jump to its normal block; canon drops
   the landing pad no longer reached */
bool unread_invokes_fold(vir::Function *f)
{
    common::AutoFree<uint8_t> uses = nullptr;
    bool any = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        const uint32_t t = vir::block_terminator(f, b);
        if (!t || f->insns[t].op != vir::Op::Invoke ||
            !only_computes(f->insns[t]))
            continue;
        if (!uses) {
            uses = static_cast<uint8_t *>(calloc(f->insn_count, 1));
            if (!uses)
                return any;
            vir::uses_count(f, uses.get());
        }
        if (uses[t])
            continue;
        const uint32_t *list = &f->extra[f->insns[t].c];
        f->insns[t] = vir::Insn{
            .op = vir::Op::Br, .type = vir::Type::Void, .a = list[1 + list[0]]};
        any = true;
    }
    return any;
}

/* where switch `in` goes when its selector is a constant; NONE: it is not one, or a block whose address
   is taken would lose an edge */
uint32_t switch_constant_target(const vir::Function *f, const vir::Insn &in)
{
    const vir::Insn &selector = f->insns[in.a];

    if (selector.op != vir::Op::Iconst)
        return NONE;
    uint64_t value = selector.b;
    if (selector.type == vir::Type::I64)
        value |= uint64_t{selector.c} << 32;
    const uint32_t target = vir::switch_target(f, &in, value);
    const uint32_t count = vir::switch_count(f, &in);
    if (target != in.b && (f->blocks[in.b].flags & vir::VirBlockFlagAddr))
        return NONE;
    for (uint32_t k = 0; k < count; k++) {
        const uint32_t dropped = vir::switch_case_get(f, &in, k).block;

        if (dropped != target &&
            (f->blocks[dropped].flags & vir::VirBlockFlagAddr))
            return NONE;
    }
    return target;
}

bool constant_branches_fold(vir::Function *f)
{
    bool any = false;

    for (uint32_t b = 0; b < f->block_count; b++) {
        uint32_t t = vir::block_terminator(f, b);

        if (t && f->insns[t].op == vir::Op::Switch) {
            const uint32_t target = switch_constant_target(f, f->insns[t]);
            if (target == NONE)
                continue;
            f->insns[t] = vir::Insn{
                .op = vir::Op::Br, .type = vir::Type::Void, .a = target};
            any = true;
            continue;
        }
        if (!t || f->insns[t].op != vir::Op::Brif ||
            f->insns[f->insns[t].a].op != vir::Op::Iconst)
            continue;
        const vir::Insn &k = f->insns[f->insns[t].a];
        uint32_t target = f->insns[t].c, dropped = f->insns[t].b;
        if (k.b || (k.type != vir::Type::I32 && k.c))
            target = f->insns[t].b, dropped = f->insns[t].c;
        /* a block whose address is taken may lose its last edge only with its labeladdrs */
        if (f->blocks[dropped].flags & vir::VirBlockFlagAddr)
            continue;
        f->insns[t] =
            vir::Insn{.op = vir::Op::Br, .type = vir::Type::Void, .a = target};
        any = true;
    }
    return any;
}

} // namespace

} // namespace vir::simplify

namespace vir
{

/* one round: the simplifier, then the brifs on constants it left (or found) as brs and the
   parameters that makes trivial; *folded: a branch folded, so the parameters' values are new
   constants for another round */
/* `(x & M) == x` asks that x has no bit outside M, `(x & ~M) == 0`: one use of x less, and the form
   that the test of an alignment has.  The mask, which only the compare reads, is written over: in
   front of the numbering, whose table has it by what it was. */
static uint32_t self_masks_rewrite(vir::simplify::State *state)
{
    vir::Function *f = state->f;
    const uint32_t end = f->insn_count;
    uint32_t count = 0;

    for (uint32_t q = f->constant_count; q < end; q++) {
        if (f->insns[q].op != vir::Op::Icmp || (f->insns[q].flags & 15) > 1)
            continue;
        const std::array<uint32_t, 2> sides = {f->insns[q].a, f->insns[q].b};
        for (uint32_t side = 0; side < 2; side++) {
            const uint32_t v = sides[side], x = sides[1 - side];
            const vir::Insn mask = f->insns[v];
            int64_t k = 0;

            if (mask.op != vir::Op::And || vir::type_is_vector(mask.type) ||
                state->use_counts[v] != 1 || mask.a != x ||
                !value_integer_constant(state, mask.b, &k))
                continue;
            const uint32_t outside = constant_integer(state, mask.type, ~k);
            const uint32_t zero = constant_integer(state, mask.type, 0);
            if (!outside || !zero)
                break;
            use_count_decrement(state, mask.b), use_count_decrement(state, x);
            use_count_increment(state, outside),
                use_count_increment(state, zero);
            debug_values_forget(state, v);
            f->insns[v].b = outside;
            f->insns[q].a = v;
            f->insns[q].b = zero;
            count++;
            break;
        }
    }
    return count;
}

static bool simplify_once(vir::Function *f, vir::PassContext *ctx, bool *folded,
                          bool constants_only)
{
    using vir::simplify::address_offsets_fold;
    using vir::simplify::arrays_init;
    using vir::simplify::changes_count;
    using vir::simplify::commit;
    using vir::simplify::constant_branches_fold;
    using vir::simplify::dead_remove;
    using vir::simplify::dominator_tree_walk;
    using vir::simplify::flags_flip;
    using vir::simplify::library_calls_fold;
    using vir::simplify::negated_branches_swap;
    using vir::simplify::repeated_branches_fold;
    using vir::simplify::State;
    using vir::simplify::state_init;
    using vir::simplify::unread_invokes_fold;
    using vir::simplify::uses_count;
    State state;

    *folded = false;
    if (!vir::cfg_build(f) || !vir::dominators_build(f))
        return false;
    arrays_init();
    state_init(&state, f, ctx);
    state.constants_only = constants_only;
    bool has_memcmp = uses_count(&state);
    uint32_t masks = 0;
    if (!constants_only)
        masks = self_masks_rewrite(&state);

    far_load_init(&state);
    dominator_tree_walk(&state);
    if (constants_only)
        dead_remove(&state, true);
    if (!constants_only) {
        address_offsets_fold(&state);
        repeated_branches_fold(&state);
        negated_branches_swap(&state);
        simplify::tested_fields_unshift(&state);
        flags_flip(&state);
        dead_remove(&state, false);
        library_calls_fold(&state, has_memcmp);
    }
    if (state.full) {
        vir::context_get()->fail = true;
        return false;
    }
    uint32_t changes = changes_count(&state) + masks;
    bool changed = changes != 0;

    if (!changes) {
        f->insn_count =
            state.value_count; /* (the constants made and not used) */
    } else {
        ctx->changes += changes;
        if (!commit(&state))
            return false;
    }
    if (constants_only)
        return changed;
    if (!vir::cfg_build(f))
        return changed;
    const bool constant = constant_branches_fold(f);
    if (unread_invokes_fold(f) || constant) {
        if (!vir::canon(f))
            return false;
        vir::parameters_trivial_remove(f, ctx);
        *folded = changed = true;
    }
    return changed;
}

/* rounds while a branch folds, at most budget (SPEC-vir 10.4) */
bool simplify_run(vir::Function *f, vir::PassContext *ctx)
{
    bool any = vir::simplify::frame_compares_decide(f, ctx), folded = true;

    for (uint32_t round = 0; folded && round < ctx->budget; round++)
        any |= simplify_once(f, ctx, &folded, false);
    return any;
}

/* fold-constants: each pure instruction whose operands are all constants is the constant it
   computes, at -O0 and -O1 as clang's IR builder folds them (the simplifier's own rules, nothing
   else of it: no numbering, no forwarding, no branch folded) */
bool fold_constants_run(vir::Function *f, vir::PassContext *ctx)
{
    bool folded = false;

    return simplify_once(f, ctx, &folded, true);
}

} // namespace vir
