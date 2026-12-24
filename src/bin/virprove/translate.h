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

struct Interface {
    std::map<std::pair<uint32_t, uint32_t>, vir::Type>
        parameters; /* by group and piece, those that are read */
    std::vector<vir::Type> results;
    bool has_results = false;
    std::vector<GlobalSymbol> globals;
    unsigned width = 0;    /* the last access's, in bytes */
    bool one_width = true; /* every access of both functions has it */
    /* The unit does not say how a symbol is aligned: as the source function's best aligned access claims, so
       that a pass that claims more is refuted. */
    uint64_t global_align = 1;
    /* (callee's symbol, "" of an indirect call, and position) where one of them passes a pointer */
    std::set<std::pair<std::string, uint32_t>> pointer_arguments;
    /* A slot's address in memory: a number there, and another one in each of the two functions. */
    bool stores_slot_address = false;
    bool has_i2p = false;
    bool pointer_access = false;     /* a load or store of a ptr */
    bool word_access = false;        /* ... of 8 bytes or more that is no ptr */
    bool stores_parts = false;       /* a store of less */
    bool pointers_are_words = false; /* memory holds a pointer as its address */

    void add(const vir::Function &f, const vir::Unit &u, bool is_source);
};

IR::Function translate(const vir::Function &f, const vir::Unit &u,
                       const Interface &interface);

} // namespace virprove
#endif
