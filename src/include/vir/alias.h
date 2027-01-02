/*
 * What VIR's memory passes know about which accesses can touch which bytes (doc/PLAN-vir-passes.md
 * P5): one place for the rules, so that slot promotion, and the load forwarding and dead-store
 * removal that follow it, answer the same way.
 *
 * Today: frame slots.  An access whose address operand is a `slotaddr` constant touches the bytes
 * [offset, offset + size) of that slot and no other object's (SPEC-vir.md 6.3).  A slot whose
 * address is used in any other way escapes: what reads or writes it is then not known, and a pass
 * that needs every access of a slot leaves it alone.  That is stricter than the exposed set of
 * SPEC 6.4 (a memcpy or a non-zero memset of the slot is an escape here too: promotion has no field
 * for them).
 *
 * And what two pointers are based on (Pointers): a pointer the function was given cannot point into
 * its own frame, which was made after it.  The memory of the function's result (`param 0xffff.0`)
 * is reached through that parameter alone while its address does not escape: a caller passes
 * storage nothing else names yet (SPEC-vir.md 6.3; clang's `noalias sret`).  Nor does a pointer
 * from anywhere else (loaded, returned by a call) point into a slot that is only accessed through
 * its address and offsets from it.
 *
 * And what an access leaves room for (Access): one of more bytes than a scalar variable has is not
 * in it.  Nor is one at p + 16 in an int, for a pointer p of the program itself (loaded or a
 * parameter): p points into its object or right behind it ([expr.add]/4), and 16 bytes on are
 * outside the variable.  -fwrapv takes that second rule away.
 */
#ifndef VCC_VIR_ALIAS_H
#define VCC_VIR_ALIAS_H

#include "common/int128.h"
#include "vir/vir.h"

namespace vir
{
struct PassContext;
} // namespace vir

namespace vir::alias
{

/* bytes [offset, offset + size) of a slot */
struct SlotRange {
    uint32_t slot;
    int64_t offset;
    uint64_t size;
};

/* whether `bytes` at the address v can be read wherever the function is: in a frame slot, or in what a parameter
   says is readable (SPEC-vir.md 7.5) */
bool is_readable(const vir::Function *f, uint32_t v, uint64_t bytes);
/* whether v is a slotaddr constant: its slot and addend */
bool slot_address(const vir::Function *f, uint32_t v, uint32_t *slot,
                  int64_t *offset);
/* the bytes a load or a store moves (a vector's size, else the width flag) */
uint32_t access_bytes(const vir::Function *f, const vir::Insn *in);
/* an integer constant's value, an i32's with zeros above */
inline bool integer_constant(const vir::Function *f, uint32_t v,
                             uint64_t *value)
{
    if (v >= f->insn_count || f->insns[v].op != vir::Op::Iconst)
        return false;
    *value = f->insns[v].b | static_cast<uint64_t>(f->insns[v].c) << 32;
    return true;
}
inline bool integer_constant(const vir::Function *f, uint32_t v, int64_t *value)
{
    uint64_t bits = 0;

    if (!integer_constant(f, v, &bits))
        return false;
    *value = static_cast<int64_t>(bits);
    return true;
}
/* an integer constant's value as a signed number of its type */
inline bool signed_constant(const vir::Function *f, uint32_t v, int64_t *value)
{
    if (!integer_constant(f, v, value))
        return false;
    if (f->insns[v].type == vir::Type::I32)
        *value = static_cast<int32_t>(*value);
    return true;
}
/* v without the constants added to it, which go to *offset */
uint32_t without_constants(const vir::Function *f, uint32_t v,
                           uint64_t *offset);
/* a memset with 0 of a constant, positive length: that length */
bool memset_zero_length(const vir::Function *f, const vir::Insn *in,
                        int64_t *length);
/* the slot range a load, store or zero memset with a slotaddr address touches */
bool slot_access(const vir::Function *f, const vir::Insn *in,
                 vir::alias::SlotRange *range);
/* escaped[s] = 1 for each slot whose address is used as anything but the address operand of a
   load, a store or a zero memset (f->slot_count bytes, cleared first); with copies_followed, for
   a caller that follows them, nor of a memcpy of a constant length */
void slots_escaping(const vir::Function *f, uint8_t *escaped,
                    bool copies_followed = false);
/* a memcpy of a constant, positive length that is not volatile: that length */
bool memcpy_length(const vir::Function *f, const vir::Insn *in,
                   int64_t *length);
/* ... in the thread's own bytes, until its next call */
const uint8_t *slots_escaping(const vir::Function *f);

/* the two slots may be the same bytes, at different times (SPEC-vir.md 6.8): an access of one does
   not move across an access of the other.  A pass that only drops an access, or takes its value
   from an earlier one, need not ask */
bool slots_overlaid(const vir::Function *f, uint32_t a, uint32_t b);
/* whether op may write memory it is not given as a load/store address: a store, a call, an
   atomic, asm, a barrier, va_start/va_arg */
bool may_write(vir::Op op);
/* whether instruction w may write any byte of r, given the escape flags of slots_escaping: an
   access of a slot range writes only that range, and nothing else reaches a slot whose address
   does not escape */
bool slot_may_be_written(const vir::Function *f, const uint8_t *escaped,
                         const vir::Insn *w, const vir::alias::SlotRange &r);

/* v is the address of an argument passed in memory: an object of the function's own, by value */
bool is_memory_argument(const vir::Function *f, uint32_t v);

/* what the addresses of a function are based on */
struct Pointers {
    const vir::Function *f = nullptr;
    /* the parameter that points at the result, 0: there is none, or its address escapes */
    uint32_t result = 0;
    /* which symbols are storage of their own; nullptr: not asked */
    const vir::PassContext *context = nullptr;
    /* per slot: something else than an access may have its address; in the thread's own bytes,
       until its next pointers_describe */
    const uint8_t *exposed = nullptr;
};
Pointers pointers_describe(const vir::Function *f,
                           const vir::PassContext *context = nullptr);
/* no byte reached from address a is one reached from address b */
bool pointers_distinct(const Pointers &pointers, uint32_t a, uint32_t b);
/* in is an equality compare of a slot's address, which nothing but accesses and such compares has,
   with a pointer that is based on something else: they differ.  (Where the slot is behind another
   variable its address may be that one's end: which it is is unspecified, [expr.eq]/3, but every
   compare must say the same.  So of a slot whose address is known elsewhere, none is decided.) */
bool compares_frame_address(const Pointers &pointers, const vir::Insn &in);

/* so many bytes at an address and an offset, 0: not known how many */
struct Access {
    uint32_t address = 0, bytes = 0;
    int64_t offset = 0;
};

/* the two have no byte in common, whatever is reached from the addresses otherwise */
bool accesses_distinct(const Pointers &pointers, Access a, Access b);
/* ... of a load or store each */
bool accesses_distinct(const Pointers &pointers, const vir::Insn &a,
                       const vir::Insn &b);

inline bool overlap(const vir::alias::SlotRange &x,
                    const vir::alias::SlotRange &y)
{
    /* (in 128 bits: an addend near INT64_MAX plus a size would wrap) */
    return x.slot == y.slot &&
           static_cast<common::Int128>(x.offset) <
               static_cast<common::Int128>(y.offset) + y.size &&
           static_cast<common::Int128>(y.offset) <
               static_cast<common::Int128>(x.offset) + x.size;
}

/* every byte of inner is in outer */
inline bool covers(const vir::alias::SlotRange &outer,
                   const vir::alias::SlotRange &inner)
{
    return outer.slot == inner.slot && outer.offset <= inner.offset &&
           static_cast<common::Int128>(inner.offset) + inner.size <=
               static_cast<common::Int128>(outer.offset) + outer.size;
}

} // namespace vir::alias
#endif
