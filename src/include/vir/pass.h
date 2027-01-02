/*
 * VIR's passes (SPEC-vir.md 14): the
 * interface of a pass that works on the documented format, and the registry
 * that virtest and the compiler's pass table look passes up in.
 *
 * A pass gets a function in canonical form (SPEC-vir 2.4) that vir_verify
 * accepts, in the thread's vir_context, and returns one that is a refinement of
 * it (10.1) in canonical form, with whether it changed anything.  It
 * depends on nothing in frontend/, codegen/ or arch/.  The registry
 * (pass-list.c) has no order: the order of the -O2 pipeline is the builder's
 * table (codegen/vir/pass-table.cpp); virtest runs the order a test file or
 * --passes names.
 *
 * Scratch a pass may use between its calls to an analysis's getter:
 * f->scratch and vir_context.aux (a uint32_t per value), vir_context.bs[] (a uint32_t
 * per block); they are undefined when it returns.  A pass does not allocate.
 */
#ifndef VCC_VIR_PASS_H
#define VCC_VIR_PASS_H

#include <optional>

#include "vir/vir.h"

namespace vir
{

/* What the simplifier asks the compiler about (the emitter refs of symaddr are the
 * compiler's).  Absent (virtest), those rules do not apply. */
enum class LibraryFunction : uint8_t {
    None,
    Strlen,
    Strcpy,
    Memcmp,
    Strcmp,
    Malloc,
    Memcpy,
    Memmove,
    Memset,
    /* __memcpy_chk and its like: the object's size is the last argument */
    MemcpyChecked,
    MemmoveChecked,
    MemsetChecked,
    StrcpyChecked,
    Calloc,
    Free,
    /* called by a new- or delete-expression (no call of the program's own: C++ [expr.new]/13) */
    OperatorNew,
    OperatorDelete,
    Sqrt,
    Sqrtf,
    Fmin,
    Fminf,
    Fmax,
    Fmaxf,
    Fabs,
    Fabsf,
    Abs,
    Labs,
    Llabs,
    Floor,
    Floorf,
    Ceil,
    Ceilf,
    Trunc,
    Truncf,
    Round,
    Roundf,
    Roundeven,
    Roundevenf,
    Rint,
    Rintf,
    Nearbyint,
    Nearbyintf,
    Pow,
    Powf,
    Powi, /* the run-time library's: a power of an int */
    Powif
};
/* a function of the C library that math-calls computes: its arguments and result have one type */
struct MathFunction {
    enum class Operation : uint8_t {
        SquareRoot,
        Minimum,
        Maximum,
        Magnitude,
        MagnitudeOfInt, /* of the low 32 bits */
        MagnitudeOfLong
    };
    const char *name;
    vir::LibraryFunction function;
    Operation operation;
    vir::Type type;
    uint32_t arguments;
};
/* the one named name[0..length), NULL if none; whether call has m's arguments and result */
const vir::MathFunction *math_function_find(const char *name, size_t length);
bool math_call_fits(const vir::Function *f, const vir::Insn &call,
                    const vir::MathFunction &m);
/* a function of the C library that rounds a number to an integer (const-calls) */
struct RoundingFunction {
    const char *name;
    vir::LibraryFunction function;
    vir::RoundingMode mode;
    vir::Type type;
};
/* the one named name[0..length), nullptr if none */
const vir::RoundingFunction *rounding_function_find(const char *name,
                                                    size_t length);
/* x rounded to an integer (Current: to the nearest, as a program starts); every float is a double, and
   so is its result */
double number_round(double x, vir::RoundingMode mode);
/* the function of the C library by that name, None: no pass knows it */
vir::LibraryFunction library_function_find(const char *name, size_t length);
/* SimplifyHost::library_symbol: there is none */
inline constexpr uint32_t NO_LIBRARY_SYMBOL = UINT32_MAX;
/* SimplifyHost::constant_data's answer */
struct ConstantData {
    bool is_address;
    uint32_t reference;
    int64_t value; /* the number, or what is added to the address */
};
struct SimplifyHost {
    const void *host;
    /* the C library function a symaddr callee is (memcmp only when its declaration has the
       standard prototype), None if it may be the program's own */
    vir::LibraryFunction (*library_function)(const void *host,
                                             const vir::Insn *callee);
    /* the callee is a symbol named memcmp, whatever its declaration */
    bool (*named_memcmp)(const void *host, const vir::Insn *callee);
    /* the bytes of string literal `reference` when its elements are bytes; nullptr otherwise */
    const char *(*string_bytes)(const void *host, uint32_t reference,
                                uint64_t *size);
    /* the callee may return twice (setjmp and its kind): a local may be seen half assigned */
    bool (*returns_twice)(const void *host, const vir::Insn *callee);
    /* the bytes of the scalar global symbol reference names; 0 if unknown (nullptr: no host) */
    uint64_t (*symbol_size)(const void *host, uint32_t reference);
    /* the bytes of the object that symbol reference names, in every program this unit is linked
       into (least: no fewer): false where they are not known (nullptr: no host) */
    bool (*object_size)(const void *host, uint32_t reference, bool least,
                        uint64_t *size);
    /* the symbol is a variable defined here, not weak, not an alias: no other symbol names its
       bytes (nullptr: no host) */
    bool (*symbol_owns_storage)(const void *host, uint32_t reference);
    /* the linker may replace the function's definition (weak, outside the one definition's
       copies): a call of itself may reach another body (nullptr: no host) */
    bool (*function_replaceable)(const void *host, uint32_t reference);
    /* elements first .. first+count-1, zero-extended, of the array of element_size-byte
       integers that symbol reference names, when the unit defines it with them and it is
       constant: no other contents can be there (nullptr: no host) */
    bool (*constant_integers)(const void *host, uint32_t reference,
                              uint64_t first, uint64_t count,
                              uint64_t element_size, uint64_t *out);
    /* what `width` bytes at `offset` of read-only data defined here hold: another symbol's
       address (*is_address: *reference and the addend in *value) or a number; false: unknown
       (nullptr: no host) */
    bool (*constant_data)(const void *host, uint32_t reference, int64_t offset,
                          uint32_t width, vir::ConstantData *data);
    /* the symbol to call the C library's memset, memcpy or memmove by; NO_LIBRARY_SYMBOL where the
       compiler may make no such call (-ffreestanding, -fno-builtin, or the function is itself
       one of them; `new_call`, one whose signature the pass writes: Windows x64) */
    uint32_t (*library_symbol)(const void *host, vir::LibraryFunction function,
                               bool new_call);
    /* of a checked function of the C library (__strcpy_chk), the symbol of the one that it calls
       (strcpy); NO_LIBRARY_SYMBOL: another function */
    uint32_t (*function_unchecked)(const void *host, uint32_t reference);
};

/* an operation on lanes, wanted on a register of 32 or 64 bytes */
struct LaneRequest {
    vir::Op
        op; /* vsplat: of a scalar not known; select: the smallest or largest, by a condition */
    vir::Type lanes; /* what its lanes are, as the 128-bit vector of them */
    uint32_t bytes;
    uint32_t
        detail; /* a shift's count, a comparison's condition, an fma's flags */
};
/* ... as the x86 instruction `code` (x86dot's flags: is_fused) of its operands */
struct WideOperation {
    uint32_t code = 0;
    uint32_t then = 0;  /* a second one, of the first's result twice; 0 none */
    bool swaps = false; /* the operands trade places */
    bool turns_signs = false; /* each lane's sign bit is turned over first */
    bool inverts = false;     /* every bit of the result is turned over */
    bool is_fused = false;
};

struct PassContext {
    const vir::Unit *
        unit; /* virtest: the unit the function came from; the compiler: NULL */
    uint32_t
        budget; /* SPEC-vir 10.4: rounds a fixed point may take (default 4) */
    uint64_t changes; /* the pass adds the instructions it rewrote or removed */
    bool
        checked; /* -fvir-passes=verify or virtest: the pass may check its own invariants */
    bool
        check_analyses; /* -fvir-passes=analyses: vir::pass_run compares the analyses that an edit or the pass leaves with fresh ones (checked asks for it too) */
    /* vectorize's options (on unless turned off: virtest runs both) */
    bool no_vectorize;            /* -fno-vectorize */
    bool no_hoist_loop_constants; /* -fno-hoist-loop-constants */
    bool
        no_math_errno; /* -fno-math-errno: sqrt of a negative number is a NaN and no more */
    bool no_bit_tests; /* -O0: no switch is a test of a constant's bits */
    bool calls_sqrt;   /* -O0: a sqrt that may set errno stays a call */
    /* what a pass that makes one access of several may not make */
    bool no_vectors; /* -mgeneral-regs-only, -mno-sse */
    bool
        shuffles_any_bytes; /* one instruction does any Vshuffle (WebAssembly) */
    uint32_t
        vector_bytes; /* the widest vector the function may use; 0: not said, 16 */
    /* the accumulators vectorize spreads an integer sum over: 1 (0 too), 2 or 4 */
    uint32_t sum_accumulators;
    bool fused_addend_waits; /* an addition is faster than an fma */
    bool
        aligned_accesses; /* -mstrict-align: none wider than its claimed alignment */
    bool
        simplifies_after; /* the simplifier runs later (-O2 and up; virtest: always) */
    const char *
        vectorize_report; /* -fvir-vectorize-report: the function's name in its lines; NULL none */
    /* whether the symbol of a symaddr (its emitter ref) is storage of its own: defined in this
       unit, not weak, not an alias, so no other symbol names its bytes; NULL: no symbol is */
    bool (*symbol_owns_storage)(const void *data, uint32_t ref);
    /* its bytes when it is a scalar variable, else 0; NULL: not known */
    uint64_t (*symbol_size)(const void *data, uint32_t ref);
    const void *symbol_data;
    /* the function that a call of the symbol runs, as it was saved for the inliner; nullptr: not known, or another
       may be linked in its place.  NULL: no symbol's is */
    const vir::Function *(*called_body)(const void *data, uint32_t ref);
    bool minimum_size; /* -Oz: the shorter code, not the faster */
    bool for_size;     /* -Os, -Oz: no copy of code that only saves time */
    bool
        pointers_wrap; /* -fwrapv-pointer: a pointer plus a constant may be anywhere */
    const vir::SimplifyHost
        *simplify_host; /* the compiler's answers; NULL none */
    /* -fvir-bisect-limit=N (clang's -opt-bisect-limit): a pass that offers items asks bisect_item for each;
       the first N of a function run, the rest are left as they were; -fvir-bisect-print names each */
    bool bisect;
    uint32_t bisect_limit;
    bool bisect_print;
    const char *bisect_function; /* limit this function alone; NULL all */
    const char *function_name; /* the function being built, when bisect is on */
    bool no_jump_tables;       /* -fno-jump-tables: a switch is compares */
    uint32_t
        table_cases_min; /* a jump table has so many cases (the target's lowering); 0: 6 */
    uint8_t
        ccmp; /* -fvir-ccmp: 0 select (default), 1 all, 2 none (cc.h's CcCcmp*) */
    /* x86-64: the X86 opcode's operator code of an instruction mnemonic (the target's
       table, arch/x64); NULL elsewhere and in virtest */
    uint32_t (*x86_operator_code)(const char *mnemonic);
    bool
        compares_long_lanes; /* x86-64: SSE4.2, whose pcmpgtq orders 64-bit lanes */
    /* the widest register a vector loop may use, in bytes (0: 16), and what the target has for an
       operation on a wider one; NULL: nothing */
    uint32_t loop_vector_bytes;
    bool (*wide_operation)(const LaneRequest &request, WideOperation *out);
};

inline constexpr int VirPassBudget = 4;

/* whether item `id` of pass `pass` (what: "slot", ...) is to be transformed; counts per function, in the order asked */
bool bisect_item(const vir::PassContext *ctx, const char *pass,
                 const char *what, uint32_t id);

/* flags of a registry row */
inline constexpr int
    VirPassTargetFacts =
        1, /* reads vir_target_facts_get (there is no such table yet) */
    VirPassLate =
        2, /* makes what holds only where it stands (a carry behind its sum): no pass that rewrites sums may follow */
    VirPassLoops =
        4; /* its work is on loops: not run on a function that has none (vir::pass_run) */

struct PassInfo {
    const char *
        name; /* stable: -fvir-passes, `; PASSES:`, virtest --passes, the statistics */
    bool (*run)(
        vir::Function *f,
        vir::PassContext
            *ctx); /* canonical in, canonical out; whether it changed f */
    uint8_t
        needs; /* VIR_VALID_*: the analyses it asks for (it calls the getters itself) */
    uint8_t
        keeps; /* VIR_VALID_*: still valid after it if they were valid before (what is checked is what f->valid says) */
    uint8_t flags; /* VIR_PASS_* */
};

const vir::PassInfo *pass_find(const char *name,
                               size_t n); /* NULL: no such pass */
const vir::PassInfo *pass_list(uint32_t *n);

/* Runs p on f.  Returns whether it changed f.  When ctx->checked or ctx->check_analyses, then
 * after the run every analysis still valid in f->valid is computed again and compared with the one
 * the pass left, and so is what each vir::Editor::finish in it keeps; on a mismatch *err names it (err has n bytes) and f is left as
 * the pass made it.  *err is the empty string otherwise. */
bool pass_run(vir::Function *f, const vir::PassInfo *p, vir::PassContext *ctx,
              char *err, size_t n);

/* Drops the nops and the constants nothing uses from a canonical function, in place, and renumbers
 * the rest in the same order (operands, block ranges, source location runs, the constant table).
 * Blocks, edges and terminators do not change, so f->valid stays.  Returns the number of
 * instructions dropped (constants included). */
uint32_t function_compact(vir::Function *f);

/* Whether v may go when nothing uses it (dead-values.cpp): a pure instruction or a non-volatile
 * load, not a parameter. */
bool value_removable(const vir::Function *f, uint32_t v);

/* Drops the values nothing uses from a canonical function (dead-values.cpp): pure instructions
 * and non-volatile loads, transitively through their operands, then canon.  For a pass that
 * rewrites operands in place.  Uses f->scratch and the context's auxiliary array.  Returns the
 * number of instructions dropped (0 also when canon failed). */
uint32_t dead_values_remove(vir::Function *f);
/* ... as a pass: what those that change operands or parameters left */
bool dead_values_run(vir::Function *f, vir::PassContext *ctx);
/* in makes a value and has no effect but to be undefined for some operands (a division, a
   conversion of a floating-point value to an integer): one whose value a dominating one has, or
   that nothing uses, may go as a pure instruction may.  It is not one to execute earlier. */
bool pure_where_defined(const vir::Function *f, const vir::Insn &in);

/* Known bits (known-bits.cpp): out[v] = z | s << 8 for every value of f,
 * where an i32 or i64 value v of width w is below 2^z and the sign extension of its low s bits
 * (z = s = w: nothing known; other types: 64).  It builds the CFG; false if that fails. */
bool known_bits_compute(vir::Function *f, vir::PassContext *ctx, uint32_t *out);

/* the number that the i32 or i64 value v always is, by its operands' known bits (proven-value.cpp) */
std::optional<uint64_t> value_proven(vir::Function *f, uint32_t v);

/* the passes (pass/NAME.cpp), in the registry (pass-list.cpp) */
bool address_clone_run(vir::Function *f, vir::PassContext *ctx);
/* a constant added in front of an index is added behind it (vir/pass/row-offsets.cpp) */
bool row_offsets_run(vir::Function *f, vir::PassContext *ctx);
bool integer_addresses_run(vir::Function *f, vir::PassContext *ctx);
bool address_offsets_run(vir::Function *f, vir::PassContext *ctx);
bool address_sink_run(vir::Function *f, vir::PassContext *ctx);
bool float_extremes_run(vir::Function *f, vir::PassContext *ctx);
/* a store to a slot's bytes that no path reads (vir/pass/unread-stores.cpp) */
bool unread_stores_run(vir::Function *f, vir::PassContext *ctx);
/* what straight code computes alike is computed in lanes (vir/pass/slp.cpp) */
bool slp_run(vir::Function *f, vir::PassContext *ctx);
/* a jump to a block that only returns is a return (vir/pass/early-returns.cpp) */
bool early_returns_run(vir::Function *f, vir::PassContext *ctx);
/* each way into a short block that ends in a computed goto has the goto to itself (vir/pass/dispatch-copies.cpp) */
bool dispatch_copies_run(vir::Function *f, vir::PassContext *ctx);
/* the blocks in an order in which only a loop's edges go back (vir/pass/place-blocks.cpp) */
bool place_blocks_run(vir::Function *f, vir::PassContext *ctx);
/* a block from which every path traps is marked cold, which puts it behind the others
   (vir/pass/cold-blocks.cpp) */
bool cold_blocks_run(vir::Function *f, vir::PassContext *ctx);
bool scaled_tests_run(vir::Function *f, vir::PassContext *ctx);
bool step_compare_run(vir::Function *f, vir::PassContext *ctx);
/* a number that a branch found equal to a constant is that behind it
   (vir/pass/tested-values.cpp) */
bool tested_values_run(vir::Function *f, vir::PassContext *ctx);
bool null_checks_run(vir::Function *f, vir::PassContext *ctx);
bool load_sink_run(vir::Function *f, vir::PassContext *ctx);
bool rotate_form_run(vir::Function *f, vir::PassContext *ctx);
bool fused_chains_run(vir::Function *f, vir::PassContext *ctx);
bool multiply_steps_run(vir::Function *f, vir::PassContext *ctx);

/* an index scaled by 2, 4 or 8 for several loads and stores is scaled in each one's address
   (vir/pass/scaled-indexes.cpp) */
bool scaled_indexes_run(vir::Function *f, vir::PassContext *ctx);
bool carry_placement_run(vir::Function *f, vir::PassContext *ctx);
bool dead_params_run(vir::Function *f, vir::PassContext *ctx);
/* the function that rounds which the call is of, nullptr: none of them */
const vir::RoundingFunction *rounding_call(const vir::Function *f,
                                           const vir::PassContext *ctx,
                                           const vir::Insn &call);
bool const_calls_run(vir::Function *f, vir::PassContext *ctx);
bool factor_sums_run(vir::Function *f, vir::PassContext *ctx);
bool group_invariants_run(vir::Function *f, vir::PassContext *ctx);
bool vector_scalars_run(vir::Function *f, vir::PassContext *ctx);
bool loop_bases_run(vir::Function *f, vir::PassContext *ctx);
bool strided_indexes_run(vir::Function *f, vir::PassContext *ctx);
bool thread_branches_run(vir::Function *f, vir::PassContext *ctx);
bool switch_values_run(vir::Function *f, vir::PassContext *ctx);
bool wide_products_run(vir::Function *f, vir::PassContext *ctx);
bool narrow_parameters_run(vir::Function *f, vir::PassContext *ctx);
bool overwritten_stores_run(vir::Function *f, vir::PassContext *ctx);
bool slot_forwarding_run(vir::Function *f, vir::PassContext *ctx);
bool dead_stores_run(vir::Function *f, vir::PassContext *ctx);
/* a loop that tests first tests at its end when a load can then leave it; a load that reads what the
   round before stored takes that value */
bool rotate_loops_run(vir::Function *f, vir::PassContext *ctx);
/* a variable whose address only seldom made calls have is a copy of its own between them (slots-around-calls.cpp) */
bool slots_around_calls_run(vir::Function *f, vir::PassContext *ctx);
/* a loop that keeps a flag of two numbers is a loop for each (loop-states.cpp) */
bool loop_states_run(vir::Function *f, vir::PassContext *ctx);
/* loops nested in one header get one each (separate-loops.cpp) */
bool separate_loops_run(vir::Function *f, vir::PassContext *ctx);
/* the first test of a loop in front of it, where a load leaves the loop then (rotate-loops.cpp) */
bool guard_loops_run(vir::Function *f, vir::PassContext *ctx);
/* block parameters that carry a float's bits carry the float (float-parameters.cpp) */
bool float_parameters_run(vir::Function *f, vir::PassContext *ctx);
/* a sum of more than one word takes the carry of the word before from the flags (carry-chains.cpp) */
bool sum_order_run(vir::Function *f, vir::PassContext *ctx);
/* a sum that goes on with a term or without it adds the term or 0 (chosen-operands.cpp) */
bool chosen_operands_run(vir::Function *f, vir::PassContext *ctx);
/* whether one bit is set is a shift and the lowest bit (bit-tests.cpp) */
bool bit_tests_run(vir::Function *f, vir::PassContext *ctx);
/* a copied record of two fields is read and written by field (copied-fields.cpp) */
bool copied_fields_run(vir::Function *f, vir::PassContext *ctx);
/* a float constant that a block reads more than once is loaded once */
bool shared_constants_run(vir::Function *f, vir::PassContext *ctx);
bool carry_chains_run(vir::Function *f, vir::PassContext *ctx);
/* a number put together from bytes loaded side by side is one load (byte-loads.cpp) */
bool byte_loads_run(vir::Function *f, vir::PassContext *ctx);
/* bytes side by side joined with others by and, or or xor are done at once (wide-logic.cpp) */
bool wide_logic_run(vir::Function *f, vir::PassContext *ctx);
/* isconst and objsize, whose answer no pass found (constant-questions.cpp) */
bool constant_questions_run(vir::Function *f, vir::PassContext *ctx);
/* what objsize `question` gives, where the object is known */
std::optional<uint64_t> object_bytes_known(const vir::Function *f,
                                           const vir::SimplifyHost *host,
                                           const vir::Insn &question);
/* shifts and ors that reverse a value's bytes: bswap (byte-order.cpp) */
bool byte_order_run(vir::Function *f, vir::PassContext *ctx);
/* what every round stores in one place is stored behind the loop (sink-loop-stores.cpp) */
bool sink_loop_stores_run(vir::Function *f, vir::PassContext *ctx);
bool loop_carried_loads_run(vir::Function *f, vir::PassContext *ctx);
bool hoist_loop_loads_run(vir::Function *f, vir::PassContext *ctx);
bool hoist_loop_values_run(vir::Function *f, vir::PassContext *ctx);
/* an invariant address addition of an innermost loop made in front of it */
bool hoist_loop_addresses_run(vir::Function *f, vir::PassContext *ctx);
bool hoist_loop_constants_run(vir::Function *f, vir::PassContext *ctx);
bool hoist_small_constants_run(vir::Function *f, vir::PassContext *ctx);
/* accesses through one index share the sum of base and index, each with an offset of its own */
bool shared_bases_run(vir::Function *f, vir::PassContext *ctx);
bool increment_sink_run(vir::Function *f, vir::PassContext *ctx);
/* a counter that only its loop's test reads counts down to zero */
bool count_down_run(vir::Function *f, vir::PassContext *ctx);
/* a value that only one way out of a branch reads, made on that way */
bool branch_sink_run(vir::Function *f, vir::PassContext *ctx);
/* an int counter that its loop extends to index with counts in 64 bits (vir/pass/widen-counters.cpp) */
bool widen_counters_run(vir::Function *f, vir::PassContext *ctx);
/* what a dominating instruction computed is not computed again (vir/pass/common-values.cpp) */
bool common_values_run(vir::Function *f, vir::PassContext *ctx);
bool induction_offsets_run(vir::Function *f, vir::PassContext *ctx);
bool pointer_inductions_run(vir::Function *f, vir::PassContext *ctx);
bool unroll_two_run(vir::Function *f, vir::PassContext *ctx);
bool unroll_counted_run(vir::Function *f, vir::PassContext *ctx);
/* a loop that looks for the first element equal to a key reads two aligned vectors a round
   (vir/pass/search-loops.cpp) */
bool search_loops_run(vir::Function *f, vir::PassContext *ctx);
/* a loop that walks a sorted constant table to the first element that ends it becomes a
   binary search without branches (vir/pass/sorted-table.cpp) */
bool sorted_table_run(vir::Function *f, vir::PassContext *ctx);
/* a self call returned as it is becomes a jump to the start (vir/pass/tail-recursion.cpp) */
bool tail_recursion_run(vir::Function *f, vir::PassContext *ctx);
bool slot_promotion_run(vir::Function *f, vir::PassContext *ctx);
bool slot_address_loads_run(vir::Function *f, vir::PassContext *ctx);
/* a division by a constant is a product (vir/pass/constant-division.cpp) */
bool constant_division_run(vir::Function *f, vir::PassContext *ctx);
/* a division of 16-bit lanes is a product, or lane by lane (vir/pass/lane-division.cpp) */
bool lane_division_run(vir::Function *f, vir::PassContext *ctx);
/* a vector of the lanes of others is a shuffle (vir/pass/lane-moves.cpp; x86-64,
   WebAssembly) */
bool lane_moves_run(vir::Function *f, vir::PassContext *ctx);
/* a vector of constants stored in pieces is `vconst` (vir/pass/vector-constants.cpp; x86-64) */
bool vector_constants_run(vir::Function *f, vir::PassContext *ctx);
bool vector_elements_run(vir::Function *f, vir::PassContext *ctx);
/* a switch that no one table does is a search over tables and single cases (vir/pass/switch-tree.cpp) */
bool switch_tree_run(vir::Function *f, vir::PassContext *ctx);
/* a case that does what the default does for its value goes (vir/pass/default-cases.cpp) */
bool default_cases_run(vir::Function *f, vir::PassContext *ctx);
/* memcpy, memmove and memset of a few bytes in place, and the checked ones unchecked where the
   check cannot fail (vir/pass/memory-calls.cpp) */
bool memory_calls_run(vir::Function *f, vir::PassContext *ctx);
/* sqrt, fmin, fmax and fabs of the C library computed in place (vir/pass/math-calls.cpp) */
bool math_calls_run(vir::Function *f, vir::PassContext *ctx);
/* memory that is only written and freed is not allocated (vir/pass/unused-allocations.cpp) */
bool unused_allocations_run(vir::Function *f, vir::PassContext *ctx);
/* stores side by side of constants or of one value are one store; the second: of private slots
   alone (vir/pass/merge-stores.cpp) */
bool merge_stores_run(vir::Function *f, vir::PassContext *ctx);
bool merge_slot_stores_run(vir::Function *f, vir::PassContext *ctx);
/* the two lanes of a vector stored side by side are its store (vir/pass/pair-stores.cpp) */
bool pair_stores_run(vir::Function *f, vir::PassContext *ctx);
/* one vector stored twice side by side in a loop is a store of 32 bytes (vir/pass/wide-stores.cpp) */
bool wide_stores_run(vir::Function *f, vir::PassContext *ctx);
bool aggregate_copy_run(vir::Function *f, vir::PassContext *ctx);
bool delete_loops_run(vir::Function *f, vir::PassContext *ctx);
/* a branch whose two ways do nothing and meet again is a jump (vir/pass/dead-branches.cpp) */
bool dead_branches_run(vir::Function *f, vir::PassContext *ctx);
/* a loop that fills or copies memory is a call of memset or memcpy (vir/pass/fill-loops.cpp) */
bool joined_loads_run(vir::Function *f, vir::PassContext *ctx);
bool falling_indexes_run(vir::Function *f, vir::PassContext *ctx);
bool fill_loops_run(vir::Function *f, vir::PassContext *ctx);
/* a branch to a block the program does not come to is a jump past it (vir/pass/assumptions.cpp) */
bool assumptions_run(vir::Function *f, vir::PassContext *ctx);
/* equal blocks that end alike are one (vir/pass/merge-blocks.cpp) */
bool merge_blocks_run(vir::Function *f, vir::PassContext *ctx);
bool join_blocks_run(vir::Function *f, vir::PassContext *ctx);
bool redundant_extensions_run(vir::Function *f, vir::PassContext *ctx);
/* an extension of which nobody reads the extended bytes is its operand
   (vir/pass/demanded-bytes.cpp) */
bool demanded_bytes_run(vir::Function *f, vir::PassContext *ctx);
bool simplify_run(vir::Function *f, vir::PassContext *ctx);
bool fold_constants_run(vir::Function *f, vir::PassContext *ctx);
/* not a pass: the blocks in reverse postorder, then canon (pass/block-order.cpp); false if
   canon failed */
bool blocks_reverse_postorder(vir::Function *f);
void blocks_reorder(vir::Function *f, const uint32_t *order);
/* a loop's variable that every round leaves as it was (pass/steady-parameters.cpp) */
bool steady_parameters_run(vir::Function *f, vir::PassContext *ctx);
/* not a pass: trivial block parameters removed (pass/trivial-parameters.cpp), for the passes
   whose pre-IR rows were flagged ThenTrivial */
bool parameters_trivial_remove(vir::Function *f, vir::PassContext *ctx);
bool condition_merge_run(vir::Function *f, vir::PassContext *ctx);
bool if_conversion_run(vir::Function *f, vir::PassContext *ctx);
bool unroll_run(vir::Function *f, vir::PassContext *ctx);
/* ... the short scalar loops that the vectorizer left */
bool unroll_left_run(vir::Function *f, vir::PassContext *ctx);
bool unroll_branches_run(vir::Function *f, vir::PassContext *ctx);
bool loop_entry_fold_run(vir::Function *f, vir::PassContext *ctx);
bool vectorize_run(vir::Function *f, vir::PassContext *ctx);
bool vectorize_rest_run(vir::Function *f, vir::PassContext *ctx);

} // namespace vir
#endif
