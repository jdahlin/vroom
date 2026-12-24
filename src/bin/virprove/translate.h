/*
 * translate.h: VIR functions as Alive2's IR, for virprove (doc/PLAN-vir-alive2.md).
 *
 * Alive2 checks a pair: the function before a pass and after it.  Both sides must have the same
 * parameters, result and globals, though a pass may have dropped the last use of one: Interface
 * collects them from both functions first.
 */
#ifndef VCC_VIRPROVE_TRANSLATE_H
#define VCC_VIRPROVE_TRANSLATE_H

#include <map>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "ir/function.h"
#include "vir/vir.h"

namespace virprove
{

/* thrown for a function the translation does not cover */
struct Unsupported {
    std::string reason;

    explicit Unsupported(const char *what) : reason("target opcode")
    {
        if (what)
            reason = what;
    }
};

struct GlobalSymbol {
    std::string name;
    bool is_function;
    bool
        is_literal; /* a string the unit does not hold: the compiler knows its bytes, the proof does not */
};

struct SharedSlot {
    uint64_t size;
    uint32_t align;
    bool is_exposed = false;
    bool differs = false; /* another size or alignment after the pass */
};

struct Interface {
    std::map<uint32_t, SharedSlot> slots; /* by the id the dump gives */
    bool has_events = false; /* what Alive2 does not let touch a slot */
    bool has_overlaid_slots = false;
    bool has_p2i = false;
    bool has_high_bits_read = false;
    bool has_pointer_high_bits_read = false;
    bool has_scaled = false;   /* a multiplication or shift */
    bool has_equality = false; /* of 64-bit numbers */
    std::set<std::tuple<vir::Op, uint32_t, uint32_t>>
        source_tags; /* operation, width, alias tag */
    bool has_new_tag = false;
    std::map<std::pair<uint32_t, uint32_t>, vir::Type>
        parameters; /* by group and piece, those that are read */
    std::vector<vir::Type> results;
    bool has_results = false;
    std::vector<GlobalSymbol> globals;
    unsigned width = 0;    /* the last access's, in bytes */
    bool one_width = true; /* every access of both functions has it */
    /* (callee's symbol, "" of an indirect call, and position) where one of them passes a pointer */
    std::set<std::pair<std::string, uint32_t>> pointer_arguments;
    /* A slot's address in memory: a number there, and another one in each of the two functions. */
    bool stores_slot_address = false;
    bool has_i2p = false;
    bool pointer_access = false;     /* a load or store of a ptr */
    bool word_access = false;        /* ... of 8 bytes or more that is no ptr */
    bool stores_parts = false;       /* a store of less */
    bool pointers_are_words = false; /* memory holds a pointer as its address */

    void add(const vir::Function &f, const vir::Unit &u,
             const std::vector<uint32_t> &slot_ids, bool is_source);
    static uint32_t id_of(const std::vector<uint32_t> &ids, uint32_t slot);
    bool is_shared(uint32_t id) const;
    bool has_shared_slots() const;
    /* what a proof of the pair rests on beyond the translation, "" for nothing */
    std::string_view assumption() const;

    /* parts of add() */
    void high_bits_add(const vir::Function &f, const vir::Insn &in);
    void slots_add(const vir::Function &f, const std::vector<uint32_t> &ids);
};

/* slot_ids: the ids of the function's slots, the same in both functions of a pair (the dump's `; slots`) */
IR::Function translate(const vir::Function &f, const vir::Unit &u,
                       const std::vector<uint32_t> &slot_ids,
                       const Interface &interface);

} // namespace virprove
#endif
