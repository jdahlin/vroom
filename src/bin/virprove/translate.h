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
    uint32_t align = 1; /* what the source function is sure of */
};

struct SharedSlot {
    uint64_t size;
    uint32_t align;
    bool is_exposed = false;
    bool differs = false; /* another size or alignment after the pass */
};

/* the id, among the slots', of argument group g's bytes in memory */
constexpr uint32_t memory_parameter_id(uint32_t g)
{
    return 0x80000000u + g;
}

/* A pointer that is a parameter, a call's result or an `i2p` reaches everything exposed (6.3), which is all outside memory
   as one piece.  Alive2 has that in objects, and an access over the end of one into the next is an error there; and Z3
   is slow with a pointer to anything.  So a pair that is not proved is checked once more with such pointers held to one
   object, as C's are, and is proved under that assumption. */
enum class Reach : uint8_t {
    Everything,
    PointersHeld, /* a parameter or a call's result to the object it points at */
    NumbersHeld, /* ... and an `i2p` of a sum with one address in it to that one's */
};

struct Interface {
    std::map<uint32_t, SharedSlot>
        slots; /* by the id the dump gives, or memory_parameter_id() */
    bool has_events = false; /* what Alive2 does not let touch a slot */
    bool has_overlaid_slots = false;
    bool has_address_as_number = false;
    /* alias tags by operation, type, width and address ("" for any) */
    std::map<std::tuple<vir::Op, vir::Type, uint32_t, std::string>,
             std::set<uint32_t>>
        source_tags;
    bool has_new_tag = false;
    std::map<std::pair<uint32_t, uint32_t>, vir::Type>
        parameters; /* by group and piece, those that are read */
    std::vector<vir::Type> results;
    bool has_results = false;
    unsigned result_bits =
        0; /* of one i64, what the caller may read; 0: another result */
    unsigned target_result_bits =
        0; /* ... as the function after the pass has it */
    std::vector<GlobalSymbol> globals;
    unsigned width = 0;    /* the last access's, in bytes */
    bool one_width = true; /* every access of both functions has it */
    /* (callee's symbol, "" of an indirect call, and position) where one of them passes a pointer */
    std::set<std::pair<std::string, uint32_t>> pointer_arguments;
    /* A slot's or symbol's address in memory: a number there, for a slot another one in each function, and
       the pointer read back may reach a neighbouring object, which the slot or symbol itself may not. */
    bool stores_object_address = false;
    bool has_i2p = false;
    bool loads_pointer = false;
    bool stores_pointer = false;
    bool loads_parts = false;  /* a load of less than 8 bytes that is no ptr */
    bool word_access = false;  /* ... of 8 bytes or more that is no ptr */
    bool stores_parts = false; /* a store of less */
    bool pointers_are_words = false; /* memory holds a pointer as its address */

    Reach reach = Reach::Everything;
    bool has_outside_pointer = false; /* a parameter or a call's result */
    bool has_summed_pointer = false;  /* `i2p` of a sum with one address */

    /* `i2p` of the address of a slot or symbol, as an integer (6.7), before the pass and after it */
    unsigned source_round_trips = 0, target_round_trips = 0;

    void add(const vir::Function &f, const vir::Unit &u,
             const std::vector<uint32_t> &slot_ids, bool is_source);
    static uint32_t id_of(const std::vector<uint32_t> &ids, uint32_t slot);
    bool is_shared(uint32_t id) const;
    bool has_shared_slots() const;
    /* Only one of the functions has round trips, which are the pointer they began with (6.7): those the pass took away, as
       an assumption, and those it made, which may reach no more than that. */
    bool round_trips_fold() const;
    /* reach makes a difference */
    bool is_held() const;
    /* what a proof of the pair rests on beyond the translation */
    std::vector<std::string_view> assumptions() const;

    /* parts of add() */
    void tag_add(const vir::Function &f, const vir::Unit &u,
                 const std::vector<uint32_t> &ids, const vir::Insn &in,
                 bool is_source);
    void slots_add(const vir::Function &f, const std::vector<uint32_t> &ids);
};

/* slot_ids: the ids of the function's slots, the same in both functions of a pair (the dump's `; slots`) */
IR::Function translate(const vir::Function &f, const vir::Unit &u,
                       const std::vector<uint32_t> &slot_ids,
                       const Interface &interface);

} // namespace virprove
#endif
