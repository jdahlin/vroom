/*
 * The VIR interpreter (SPEC-vir.md section 13, doc/PLAN-vir-passes.md P1): runs one function of a
 * unit on given or generated arguments and writes what it observably did to a log, so that a
 * pass can be checked by running the function before and after it (virtest --equiv).
 *
 * It is a function-level reference, not yet section 13's whole-unit `virrun`: every call is to a
 * stub that returns a value derived from the callee's name and the arguments and writes nothing;
 * memory outside the function's slots (symbols, what pointer arguments and call results point
 * at, any integer address) reads as bytes derived from the seed and the address until it is
 * written.  The log holds the calls with their arguments, the volatile accesses, the returned
 * values and, at the end, every byte written outside the slots.
 *
 * run_program is the other use: a front end's compile-time evaluation.  There the functions called are
 * run too, the symbols' data is read, and memory is only what these have: an access elsewhere is UB.
 */
#ifndef VCC_VIR_INTERPRET_H
#define VCC_VIR_INTERPRET_H
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <string_view>

#include "common/buffer.h"
#include "vir/vir.h"

namespace vir
{

enum class RunStatus : uint8_t {
    Ok, /* returned, or stopped at a trap: the log is complete */
    Ub, /* immediate undefined behaviour (section 13.4's cases it checks) */
    Unsupported, /* an instruction the interpreter does not model */
    Timeout,     /* more than RunOptions::steps instructions */
};

struct RunOptions {
    uint64_t seed = 1; /* arguments and unwritten bytes */
    /* the unwritten frame bytes' own seed, when not 0 (the same arguments, other bytes) */
    uint64_t unwritten_seed = 0;
    /* ... or zeros, what a pass that drops the slot usually reads instead */
    bool unwritten_zero = false;
    /* 4 or 8: small numbers in place of random ones.  Unwritten memory outside the frame holds 0 to 255
       in words of that many bytes, so that a loop whose bound is read from memory ends and its bound
       shows; a generated integer argument is 0, below 16, or an index above 255 */
    uint32_t small_word = 0;
    uint64_t steps = 1000000; /* instructions executed at most */
    /* by block, how often the run was in it: added to (null: not counted) */
    uint32_t *block_visits = nullptr;
    /* the argument pieces in order (group, piece), in place of generated ones */
    const uint64_t *args = nullptr;
    const uint64_t *args_hi =
        nullptr; /* a vector piece's high 64 bits, by the same index */
    uint32_t arg_count = 0;
    /* the number that places a symbol or a slot in memory, by its index in the unit or function (null:
       the index): two units of one function, before and after a pass, that number their symbols and
       slots otherwise run in the same memory with the same numbers.  Distinct numbers. */
    const uint32_t *symbol_numbers = nullptr;
    const uint32_t *slot_numbers = nullptr;
    /* by a symbol's index in the unit: its data never change and the compiler knows them (null: none
       does), which the unit does not hold (RunReport::literal) */
    const bool *constant_symbols = nullptr;
    /* an access through a pointer the function visibly makes from a slot's address, landing outside every
       slot, is UB.  Off: it is an access to outside memory, as through a pointer whose origin does not
       show (one kept in a slot), so that a pass that makes the origin visible changes nothing */
    bool check_based = true;
    /* a frame address passed as a result's `sret` pointer is logged without its value: copy elision
       has a call write its result to its destination instead of a slot of its own */
    bool any_result_slot = false;
    /* a call of the function to itself runs it, each activation with slots of its own, in place of a stub;
       only for a function whose arguments and one result are in registers */
    bool runs_itself = false;
    /* every NaN that arithmetic makes is the same one: 7.4.2 leaves its sign and payload open */
    bool one_nan = false;
};

struct RunReport {
    vir::RunStatus status;
    /* the run read or wrote memory outside its slots, or called something */
    bool outside;
    /* the run read an address as an integer (p2i) or ordered two addresses: the result
       may depend on where the interpreter put things */
    bool addresses;
    /* the run read bytes of a slot or alloca area nothing had written (unspecified, 6.1) */
    bool unwritten;
    /* the run read or wrote where the interpreter puts slots, but in none of f's: a slot's address and
       an offset read from memory, say, which is undefined (6.2) */
    bool past_slots;
    /* the run read bytes of a string literal (a symbol `.L.str...`) or of a constant symbol, which the
       unit does not hold: the compiler knows them and may fold the load */
    bool literal;
    /* the run read bytes of a symbol: the unit does not hold a constant's, which the compiler
       knows and a pass may have asked it for (vir::SimplifyHost::constant_integers) */
    bool symbols;
    uint64_t steps;
    /* run_program: the source location where the program's function was when the run
       stopped, and where the one it called was; 0: nothing says */
    std::array<uint32_t, 2> stopped_at;
    std::array<char, 200>
        message; /* why, for Ub and Unsupported: `@f bN.I: ...` (as the verifier's) */
};

/* runs f (loaded from u) and appends its log to log */
vir::RunReport run(const vir::Function *f, const vir::Unit *u,
                   const vir::RunOptions &options, common::Buffer *log);
const char *run_status_name(vir::RunStatus s);

/* an address in data: 8 bytes at offset */
struct RunAddress {
    uint64_t offset;
    uint32_t symbol;
    uint64_t addend;
};

struct RunData {
    const uint8_t *bytes;
    uint64_t size;
    const RunAddress *addresses;
    uint32_t address_count;
};

/* what a run's memory has at an address */
struct RunPlace {
    enum class Kind : uint8_t {
        None,   /* a number */
        Gone,   /* memory that is no more, or the result's own */
        Lost,   /* what const_allocate returned, that is freed or not global */
        Heap,   /* what const_allocate returned and const_make_global had: its
                   number is the symbol */
        Symbol, /* symbol's data or function, offset bytes on */
        Frame,  /* a slot of the function that is run, of size bytes */
    };
    Kind kind = Kind::None;
    uint32_t symbol = 0;
    uint64_t offset = 0;
    uint64_t size = 0;
    uint32_t align = 1; /* Heap's */
};

/* the memory of a run that has ended: only its user knows by the types which of the bytes are
   addresses, so it asks for each */
struct RunMemory {
    void *run;
    vir::RunPlace (*place)(void *run, uint64_t address);
    /* false: not all of them are there */
    bool (*copy)(void *run, uint64_t address, uint64_t size, uint8_t *bytes);
};

/* where a run finds what the functions name: symbols are the numbers in them */
struct RunHost {
    void *context;
    /* symbol's function, or null */
    const vir::Function *(*function)(void *context, uint32_t symbol);
    /* symbol's data, which stay where they are; false: it has none */
    bool (*data)(void *context, uint32_t symbol, RunData *out);
    /* ... how many bytes they are; 0: none, or not known */
    uint64_t (*size)(void *context, uint32_t symbol);
    /* the name of one with neither, which may be of the C library's or the compiler's run time: those
       that only compute or copy are run, and Rust's const_allocate, const_deallocate and
       const_make_global */
    std::string_view (*name)(void *context, uint32_t symbol);
    /* f has returned, its slots are still there; false: its result cannot be used */
    bool (*finish)(void *context, const vir::RunMemory &memory);
};

/* runs f, whose one parameter is the address of result_size bytes for it to write: result */
vir::RunReport run_program(const vir::Function *f, const RunHost &host,
                           uint64_t steps, uint8_t *result,
                           uint64_t result_size);

} // namespace vir
#endif
