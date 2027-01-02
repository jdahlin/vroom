/*
 * internal.h: what the parts of slot promotion (../slot-promotion.cpp) share: the fields of the slots, and the thread's
 * arrays.
 */
#ifndef VIR_PASS_SLOT_PROMOTION_INTERNAL_H
#define VIR_PASS_SLOT_PROMOTION_INTERNAL_H

#include "../../vir-internal.h"
#include "../block-snapshot.h"
#include "vir/alias.h"
#include "vir/edit.h"
#include "vir/pass.h"
#include "vir/target-traits.h"

namespace vir::slot_promotion
{

inline constexpr uint32_t PROMOTE_FIELDS = 1u << 20, PROMOTE_POOL = 1u << 24,
                          PROMOTE_MEMSET = 0x80000000u,
                          PROMOTE_SPREAD = 0x40000000u;

struct Field {
    vir::alias::SlotRange range;
    vir::Type type; /* of its stores */
    uint32_t next;  /* the slot's next field + 1, 0 none */
    bool mixed;    /* integer accesses of more than one width or offset in it */
    bool stays;    /* in memory: something about its accesses rules it out */
    bool by_lanes; /* a vector whose halves or lanes are written */
    bool by_parts; /* loads read a part of it, or it as another type */
    /* what its accesses are */
    bool read, written;
    bool
        written_solid; /* a value is stored that takes instructions to take apart */
    bool has_float, has_double, has_pointer;
    bool has_other_integer; /* an i64 but 0 is stored */
    bool has_integer;       /* of 4 bytes */
    bool spread;            /* its accesses are of several pieces */
    bool integers;          /* a piece of an integer, joined by shifts */
    uint32_t into;          /* its accesses are of this field + 1, 0 its own */
    uint32_t
        group; /* the pieces of one group stay in memory together: its number, 0 none */
};

/* a block's parameter for a field, or a field's value at the end of a block */
struct FieldValue {
    uint32_t field, value;
};

struct Memset {
    uint32_t insn;
    vir::alias::SlotRange range;
};

/* the thread's arrays, reserved once (MAP_NORESERVE: touched as used) */
struct State {
    uint32_t
        *field_of; /* per instruction: field + 1, PROMOTE_MEMSET | memset, 0 */
    uint32_t *block_of;   /* per instruction */
    uint32_t *slot_first; /* per slot: its first field + 1 */
    uint8_t *bad;         /* per slot */
    Field *fields;
    uint32_t *by_place; /* the fields by slot and offset, the widest first */
    Memset *memsets;
    uint32_t *access_first,
        *accesses; /* per field: its accesses, by instruction */
    uint32_t *frontier_first, *frontier; /* per block: its dominance frontier */
    uint32_t *live, *defined, *placed, *has_parameter,
        *work; /* per block: the field (+1) last marked */
    uint8_t *
        entry_live; /* per field: its zero is read, before any write on some path from the entry or by value_before */
    uint32_t *phi_first, *phi_count; /* per block, into phis */
    FieldValue *phis, *phis_sorted;
    uint32_t *end_first, *end_count; /* per block, into ends */
    FieldValue *ends;
    uint32_t *order; /* blocks in dominator preorder */
    uint32_t *current,
        *current_set; /* per field: the value now, and the block it is for + 1 */
    uint32_t *zero;   /* per field: its value read before any store */
    uint32_t *terminator; /* per block: its terminator's copy */
    uint32_t *touched;    /* the fields the block being rebuilt wrote */
    uint32_t *
        slot_variable; /* per slot: the variable its memory is (+1, D5b), when one field is all of it */
    /* per such slot: where its memory record is (the block and instruction): only what the
       record's place dominates is the variable's */
    uint32_t *slot_bind_block, *slot_bind_before;
    uint32_t *bound; /* those slots, by slot_bind_before */
    uint32_t bound_count;
};

inline thread_local State state;

/* copies.cpp: the copies into and out of slots that promotion can take become loads and stores of their fields; how many.
   state.block_of has the block of every instruction, and vir::snapshot::blocks the blocks */
uint32_t copies_divide(vir::Function *f);

/* fields.cpp */
/* the fields: what rules a slot out, each access's field (field_of), each field's type; how many */
uint32_t fields_find(const vir::Function *f, uint32_t *memset_count);
/* field k stays in memory, and with it the other pieces of its group */
void field_keep(uint32_t k);
/* the value a load of a mixed i64 field narrower than 8 bytes converts: the field truncated to i32 */
vir::Type load_carrier(const Field &g, const vir::Insn *in);
/* the conversion a load of type ty (flags fl) applies to the stored value of type st: Op::Nop
   none, Op::Ext/P2i/I2p/Bitcast one instruction; false if it takes more */
bool load_conversion(vir::Type st, vir::Type ty, uint32_t fl, vir::Op *op);

} // namespace vir::slot_promotion

#endif
