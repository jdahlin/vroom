/*
 * The simplifier on VIR (doc/PLAN-vir-passes.md P4): what its files share (rules.cpp,
 * value-numbering.cpp, load-forwarding.cpp, and the driver ../simplify.cpp, which includes them).
 *
 * The port of codegen/vir/simplify.h.  The pre-IR's mutable form is kept as the pass's own state
 * over the canonical function: each block's instructions but its parameters and terminator as a
 * list (`next`, `first`), a replacement per value (`forward`), and instructions rewritten in place
 * in f->insns.  Values the pass makes (constants, an address's own ptradd) are appended to
 * f->insns past the function's end; constants have no block (`block_of`), as on the pre-IR.  The
 * driver commits all of it through the editing layer (vir/edit.h).
 */
#ifndef VCC_VIR_PASS_SIMPLIFY_INTERNAL_H
#define VCC_VIR_PASS_SIMPLIFY_INTERNAL_H

#include "../../vir-internal.h"
#include "vir/alias.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir::simplify
{

inline constexpr uint32_t NONE = vir::BLOCK_NONE;

struct ValueEntry {
    vir::Op opcode;
    vir::Type type;
    uint32_t flags, a, b, c, generation, value;
    bool far_load; /* far_load_find's key for the bytes at an address */
    uint32_t
        source; /* far_load: the load that read value, or the store that wrote it (not
                   part of the key) */
}; /* (key) -> value */

struct Address {
    uint32_t base;
    bool slot;
    int64_t off;
};

inline constexpr int64_t FAR_LOAD_OFFSET_MAX =
    int64_t{1} << 40; /* offsets beyond are not compared */
inline constexpr uint32_t FAR_LOAD_WRITERS_MAX =
    32; /* writers looked at per load */

/* the x86 operator codes of the bitwise instructions, which a vector wider than 16 bytes has in
   place of and, or and xor; known: the compiler gave them */
struct BitwiseCodes {
    bool known;
    uint32_t op_and, op_or, op_xor;
};

struct State {
    vir::Function *f;
    const vir::SimplifyHost *host; /* nullptr: no library or string rules */
    const vir::TargetTraits *traits;
    BitwiseCodes bitwise;
    bool full; /* the instruction array is full: nothing is committed */
    bool
        constants_only; /* fold-constants (-O0, -O1): only an instruction whose operands are all
                            constants is rewritten, nothing numbered or forwarded */
    bool
        compares_shared; /* a compare seen so far is read by more than the branch behind it */
    uint32_t
        value_count; /* f->insn_count at the start: the pass's own values come after */

    uint32_t *block_of; /* per value: its block, NONE for a constant */
    uint32_t
        *forward;   /* per value: the value that replaces it (itself if none) */
    uint32_t *next; /* per value: the next in its block's list, 0 at the end */
    uint32_t *first; /* per block: the first of its list, 0 when empty */
    uint32_t *
        inserted_before; /* per value: a ptradd the pass put in front of it, 0 none */
    uint32_t *use_counts; /* uses per value */
    /* per value: a conversion without uses whose operand is not counted as
       used by it (conversion_release) */
    uint8_t *released;
    uint32_t *
        stack; /* shared by passes over loops, dominators and dead instructions */
    uint8_t *
        reordered; /* per block: its list changed order or gained instructions */

    /* pure instructions and loads of the dominators, by content: the entries */
    common::ClearableHashIndex *value_table;
    ValueEntry *value_entries; /* the entries, in the order they were added */
    uint32_t value_entry_count, value_hash, /* the last lookup's */
        value_hit_entry;                    /* ... and the entry it found */
    uint32_t
        block_entry_first; /* the first entry the block being numbered added */
    uint32_t *table_log,
        table_log_count; /* the entries added, in order, each its hash and, plus one, the entry it hid
                            (undone leaving a block) */
    common::ClearableHashIndex *constant_table; /* constants by content */
    uint32_t *new_constants,
        new_constant_count; /* the constants the pass made */

    uint32_t memory_generation, block_generations,
        *end_generations; /* the memory state loads are keyed by; per block at its end */
    uint32_t slot_generation,
        *end_slot_generations; /* ... of slots whose address does not escape (vir/alias.h) */
    uint32_t
        block; /* the generation of pure instructions: one kept live into other blocks
                       costs a register more often than it saves an instruction */
    uint32_t *dominator_first_child,
        *dominator_next_sibling; /* the dominator tree */

    /* loads across blocks (far_load_find): positions in block order, what may write, the loops */
    uint32_t *positions; /* per value: its position (0: none) */
    uint32_t *writers,
        writer_count; /* the instructions that may write memory, by position */
    uint32_t *block_end_positions; /* per block: the position of its end */
    uint32_t *loop_innermost; /* per block: its innermost loop, NONE none */
    uint32_t *loop_start, *loop_end,
        *loop_parent; /* per loop: first and last block, parent */
    uint8_t
        *loop_is_merged; /* ... made of retreating edges to different blocks */
    /* per block: path_stamp when it lies on a path from the earlier load's block to the later
       one's (far_load_find); the walk's queue */
    uint32_t *path_marks, *path_queue, path_stamp;
    uint8_t *escaped; /* per slot: its address escapes (vir/alias.h) */
    uint8_t *
        slot_text_state; /* per slot: 0 not asked, 1 only a copy of one literal writes it, 2 not */
    mutable bool
        slot_text_scanned;    /* slot_strings_compute has answered every slot */
    const char **slot_text;   /* ... that literal's bytes */
    uint64_t *slot_text_size; /* ... and their count, the terminator included */

    uint32_t resolve(uint32_t v) const
    {
        while (forward[v] != v)
            v = forward[v];
        return v;
    }
    bool is_constant(uint32_t v) const
    {
        return block_of[v] == NONE;
    }
    /* adds t, the entry the last lookup missed with, logged to be undone */
    void value_add(const ValueEntry *t)
    {
        if (t != &value_entries[value_entry_count])
            VBUG("value_add: not the entry of the last miss");
        value_table->insert(value_hash, value_entry_count++);
        table_log[table_log_count++] = value_hash;
        table_log[table_log_count++] = 0;
    }
    /* a new entry for the key the last lookup found, in front of the found one (an outer
       block's) until this block is left: its copy, for the caller to change */
    ValueEntry *value_shadow()
    {
        ValueEntry *t = &value_entries[value_entry_count];

        *t = value_entries[value_hit_entry];
        value_table->replace(value_hash, value_hit_entry, value_entry_count++);
        table_log[table_log_count++] = value_hash;
        table_log[table_log_count++] = value_hit_entry + 1;
        return t;
    }
};

/* the bytes a load or store accesses */
inline uint32_t access_bytes(const vir::Function *f, const vir::Insn *in)
{
    vir::Type type = in->type;

    if (in->op == vir::Op::Store)
        type = f->insns[in->b].type;
    if (vir::type_is_vector(type))
        return vir::type_size(type);
    return 1u << vir::insn_width_log2(in->flags);
}

/* rules.cpp */
void use_count_increment(State *state, uint32_t v);
/* v is rewritten in place to another value: no source variable has it any more */
void debug_values_forget(const State *state, uint32_t v);
/* the i32 v becomes an i64 whose low half it is; an i64 v becomes its low half, which a
   variable that was that i32 still is */
void debug_values_widen(const State *state, uint32_t v);
void debug_values_narrow(const State *state, uint32_t v);
void use_count_decrement(State *s, uint32_t v);
void conversion_release(State *state, uint32_t v);
bool value_integer_constant(const State *s_state, uint32_t v, int64_t *k);
void constant_seed(State *state, uint32_t v);
uint32_t constant_make(State *state, vir::Op op, vir::Type ty, uint32_t a,
                       uint32_t b, uint32_t c);
uint32_t constant_integer(State *state2, vir::Type ty, int64_t k);
bool insn_simplify(State *state3, uint32_t q, uint32_t *r);
void constant_second(State *state4, uint32_t q);
/* a bitcast, vextract or vinsert (lanes.cpp) */
bool lanes_simplify(State *state, uint32_t q, uint32_t *r);
bool neon_operands_simplify(State *state, uint32_t q);
bool halves_simplify(State *state, uint32_t q, uint32_t *r);
bool mask_choice_simplify(State *state, uint32_t q, uint32_t *r);
bool opcode_is_commutative(vir::Op op);

/* value-numbering.cpp */
ValueEntry *value_table_lookup(State *state5, const ValueEntry *x);
void block_values_number(State *state6, uint32_t b);

/* load-forwarding.cpp */
void address_decompose(const State *state7, uint32_t a, Address *address);
void far_load_init(State *state8);
/* the type a load's entry is keyed by (value numbering's and the far table's), for an access of
   type t: an i32 and an i64 load of the same bytes (the width and the sign are in the key's
   flags) find each other, and the value found is retyped (load_retyped_rewrite).  A rule may
   widen a numbered load in place (a load.4u whose ext.4u reads it) before the next load of the
   same bytes is reached. */
inline vir::Type load_key_type(vir::Type t)
{
    if (t == vir::Type::I32)
        return vir::Type::I64;
    return t;
}

bool literal_load_value(State *state, uint32_t q, uint32_t *value);
bool constant_data_load_value(State *state, uint32_t q, uint32_t *value);

uint32_t far_word_find(State *s, uint32_t q, const Address *address);
ValueEntry *far_load_find(State *s, uint32_t q, const Address *address,
                          bool *ok);
void far_store_note(State *s_state, uint32_t q, uint32_t b);
bool store_is_of_loaded(State *state, uint32_t q);

} // namespace vir::simplify

#endif
