#ifndef VCC_CODEGEN_INTERNAL_H
#define VCC_CODEGEN_INTERNAL_H
/*
 * codegen-internal.h: the code generator's shared header: the emitter's types (the unit-wide `emitter`, the
 * per-function `ecx`, values, bindings, the item stream of the object backend), the helpers every
 * backend uses (types, symbols, references, constant folding, the optimizer helpers of opt/), and the
 * prototypes of the files in codegen/.  arm64's a64impl.h is included at its end.
 *
 * Every file of the code generator compiles alone; a shared function is VPRIV (extern).
 * A function here is called from many threads, one ecx each: the emitter's unit-wide tables are
 * shared and either immutable after the prepass, atomic, or under a named mutex (emu, cmu, dmu);
 * everything else of a function lives in its ecx.  The comment below is the design of the direct
 * arm64 emitter; the shared walker (walk/) and VIR (codegen/vir/) reuse its helpers and tables.
 */
/*
 * vcc code generator: arm64 (AAPCS64, Linux ELF) straight from frontend/c/'s AST.
 *
 * No IR, no SSA, no optimisation passes.  What the kernel needs from an
 * -O0-class compiler, and nothing more:
 *
 *   - integer constant folding while generating (every expression yields a
 *     constant, a symbol address + offset, or a register);
 *   - no code behind constant conditions: a reachability flag follows
 *     branches, so if (IS_ENABLED(..)), compiletime_assert, constant
 *     switches and code after return/noreturn calls are not emitted;
 *   - __always_inline calls are expanded with constant arguments bound to
 *     the parameters, so asm "i" operands, __builtin_constant_p and
 *     conditions see constants again (arch_static_branch,
 *     alternative_has_cap_likely); an inlined body whose live returns all
 *     return the same constant is that constant to the caller;
 *   - lazy emission: static functions and objects are emitted only when
 *     emitted code or data refers to them;
 *   - from -O1 on (cc_options.opt), the three items below; at -O0 locals
 *     and inlined params and results live in stack slots;
 *   - the emitted function's most used scalar locals and params whose
 *     address is never needed (prepass: luse, lnoreg) live in callee-saved
 *     registers x28 down (CODEGEN_BINDING_LOCAL_REGISTER, CODEGEN_LVALUE_LOCAL_REGISTER; VCC_LREGS, default 6), the rest
 *     in stack slots; expression temporaries in x9-x15 and the remaining
 *     x19-x28.  An inlined call's params that its body never writes keep
 *     the argument's register (CODEGEN_BINDING_REGISTER), and its result comes back in a
 *     register (fnctx.retreg), not through slots.  Out of temporaries, a
 *     function is generated again without either;
 *   - a b to a label right after it is dropped, and opt.c removes the
 *     register copies this leaves (liveness, copy propagation).
 *
 * The kernel also relies on what clang -O2 folds beyond that: a
 * BUILD_BUG_ON inside a plain static or inline function that only folds
 * once the function is inlined where its arguments are constants.  Such
 * functions are inlined too: plain inline functions that call an error()
 * function directly, and static functions in which an error() call
 * survived folding (need_fold: the TU is generated again with them
 * inlined).  An error() call that still survives is one clang removes with
 * value ranges; it becomes a trap.  __builtin_constant_p follows clang's
 * rules (front-end fold, else 0 with side effects or for pointers, else
 * the operand after inlining).
 *
 * Output goes through a narrow instruction-record interface (struct ins,
 * 16 bytes): codegen appends records per function, a backend turns them
 * into assembly text (assembled by clang -c for verification) or, later,
 * into machine code via the assembler's encoder.  Functions are
 * independent: worker threads take them from a queue, each with its own
 * record buffer, text buffer and binding tables (mmap'd, indexed by 32-bit
 * sym/label/node numbers); chunks are stitched in a fixed order at the end.
 */
#include "common/attributes.h"
#include "codegen/x86-stencil.h"
#include "port/sync.h"
#include <stdarg.h>
#include <atomic>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "common/span.h"

#include "frontend/c/ccint.h"
#include "frontend/c/constant-operations.h"
#include "codegen/emit.h"
#include "as/as.h"
#include "obj/obj.h"
#include "driver/driver.h"
#include "port/job-regions.h"
#include "common/text-buffer.h"

#include "identifier-equal.h"

/* functions one file defines and another calls (external: each file compiles alone) */
#ifndef VPRIV
#define VPRIV
#endif

/* Exact allocation/cell analysis shared by machine-record optimizers. */
#include "rec/slots.h"
namespace codegen
{

#define N(i) (&c->nodes[i])
/* Apple arm64 (Mach-O): '_' names, GOT for symbols outside the TU, variadic
 * arguments on the stack, va_list a char *, stack arguments packed */
#define CODEGEN_IS_DARWIN(c) ((c)->o->target == pp::PpDarwin)
/* the x86-64 CPU: codegen/walk/ and arch/x64/codegen/ generate the functions (PLAN-x86.md), for
 * x86-64 Linux and Windows x64 */
#define CODEGEN_IS_X64(c) PP_IS_X86_64((c)->o->target)
/* Windows x64 (MinGW-w64, PLAN-win64.md): the OS branches (COFF, SEH unwind directives, the
 * Microsoft calling convention, LLP64) */
#define CODEGEN_IS_WIN64(c) ((c)->o->target == pp::PpWin64)
/* -g's DWARF version: -gdwarf-N, else clang's default (MinGW 4, else 5); below 5 the main file is .file 1 */
#define CODEGEN_DWARF_VERSION(c)                                               \
    ((c)->o->dbg_version ? (c)->o->dbg_version : CODEGEN_IS_WIN64(c) ? 4 : 5)

/*
 * Whether the symbol's definition is in this TU's object: a defined or
 * tentative variable, a function with a body that is emitted.  An inline-only
 * definition (GNU extern inline: glibc's <ctype.h> islower when optimizing)
 * is a declaration here, as clang's available_externally: default
 * visibility, its address through the GOT under -fPIE and -fPIC.
 */
/* a symbol offset the relocation itself can carry: ELF RELA 32 bits here, a
 * Mach-O ARM64_RELOC_ADDEND 24 bits signed (clang adds the rest in code) */
#define CODEGEN_SYMBOL_OFFSET_FITS(c, off)                                     \
    (CODEGEN_IS_DARWIN(c) ? (off) >= -(1 << 23) && (off) < (1 << 23)           \
                          : (off) >= INT32_MIN && (off) <= INT32_MAX)
#define T(c, t) AST_TYPE_OF(c, t)
#define KIND(c, t) AST_TYPE_KIND_OF(c, t)

} // namespace codegen
#include "../arch/a64/codegen/instruction.h"
#include "rec/record.h"
#include "flow/flow.h"
#include "flow/values.h"
#include "vir/failure.h"
namespace codegen
{

/* arm64's direct emitter: the canary's store and the sibling calls' checks, in records it may drop */
inline constexpr uint32_t CODEGEN_CANARY_SPAN_MAX = 16;

/* references to things with a symbol: kind in the top 4 bits */
enum {
    CodegenReferenceSymbol = 0,
    CodegenReferenceString = 1,
    CodegenReferenceLabel = 2,
    CodegenReferenceName = 3,
    CodegenReferenceTable = 4,
    CodegenReferenceTlsLe = 5,
    CodegenReferenceTlsBase = 6,
    CodegenReferenceTlsOffset = 7,
    /* VIR x86-64, general dynamic: the callee of a call that returns the
       variable's address (__tls_get_addr through the TLSGD sequence) */
    CodegenReferenceTlsGd = 8
};
#define CODEGEN_REFERENCE_MAKE(k, i) (((uint32_t)(k) << 28) | (uint32_t)(i))
#define CODEGEN_REFERENCE_KIND(r) ((r) >> 28)
#define CODEGEN_REFERENCE_INDEX(r) ((r) & 0x0fffffffu)

/* ---------------- emitter state ---------------- */

struct CodegenChunk {
    uint64_t key; /* output order */
    const char *text;
    size_t length;
    const uint32_t *
        log; /* the item's log (ecx.rlog): what a later round needs to reuse it */
    uint32_t log_count;
};

/*
 * A round that marks functions for inlining (need_fold) is followed by
 * another; a function whose generation never asked about a function marked
 * since then comes out the same, so the next round reuses its chunk.  The
 * log says what its generation did outside the chunk: references (claims of
 * statics and strings, weak undefined syms), prepass walks (which queue
 * __used static locals), and the static functions whose mark it read.
 */
enum { CodegenLogReference, CodegenLogDependency, CodegenLogWalk };
struct CodegenKeepEntry {
    uint64_t key;
    const char *text;
    size_t length;
    const uint32_t *log;
    uint32_t log_count;
};
struct CodegenKeep {
    uint32_t *indexes; /* per sym: kent index + 1 */
    CodegenKeepEntry *entries;
    char *bytes;
    uint32_t *logs;
    size_t index_count, entry_count, byte_count, log_count;
};

/* analysis bits (prepass, read-only while emitting) */
enum {
    CodegenFloatFactSeen = 1,
    CodegenFloatFactNonnegative = 2,
    CodegenFloatFactZero = 4,
    CodegenFloatFactBad = 8
};
enum {
    CodegenSymbolWritten = 1,
    CodegenSymbolCleanupFunction = 2,
    CodegenSymbolMustFold = 4,
    CodegenSymbolConstantWritten = 8,
    CodegenSymbolConstantMultiple = 16,
    CodegenSymbolUsed = 32,
    CodegenSymbolNoInline = 64,
    CodegenSymbolArrayEscapes =
        128 /* a local array used other than as a[CONST] */
};
/* USED: a local or param read; NOINL: a static local holds a label address (one copy of the code only) */
/* CWRITE: only ever assigned integer constants (all cwval unless CMULTI) */ /* per sym; MUSTFOLD: a function that calls an error() function */
enum {
    CodegenNodeHasLabel = 1,
    CodegenNodeHasAlloca = 2,
    /* a function's body: it may hand an address in its frame to someone (no sibling calls) */
    CodegenNodeFrameExposed = 4,
    /* a function's body: it calls setjmp (or a returns_twice function), so a
       block's locals keep their storage after the block (walk: a longjmp may
       come back into a block left since) */
    CodegenNodeCallsSetjmp = 8,
    /* a function's body: it calls __builtin_setjmp, whose resume sees the locals as memory
       holds them (GCC's): VIR keeps every local in its slot, unpromoted */
    CodegenNodeBuiltinSetjmp = 16,
    /* a function's body: it takes a label's address (&&l), which names one place in the
       function (LLVM inlines no function with a blockaddress) */
    CodegenNodeLabelAddress = 32,
    /* a function's body: it declares a cleanup variable, in a statement or in a statement
       expression (walk: with -fexceptions it gets an exception table) */
    CodegenNodeHasCleanup = 64
}; /* per node: statement contains a label or case */

struct CodegenCallEdge {
    uint32_t callee, call;
};

/* Tarjan's numbering, kept across the searches of VIR's inlining sizes (prepass.c) */
struct CodegenInlineSearchState {
    uint32_t *index, *low, *stack, *calls, *next, count;
    uint8_t *on_stack;
};

inline constexpr auto CODEGEN_RECORD_PASS_MAX = 24;

/* a set of the pass table's rows, a bit each */
struct VirbuildRowSet {
    std::array<uint64_t, 2> word;

    static constexpr VirbuildRowSet row(uint32_t i)
    {
        VirbuildRowSet s = {};

        s.word[i / 64] = 1ull << (i % 64);
        return s;
    }
    static constexpr VirbuildRowSet all()
    {
        return {{~0ull, ~0ull}};
    }
    bool has(uint32_t i) const
    {
        return word[i / 64] >> (i % 64) & 1;
    }
    explicit operator bool() const
    {
        return (word[0] | word[1]) != 0;
    }
    VirbuildRowSet operator~() const
    {
        return {{~word[0], ~word[1]}};
    }
    VirbuildRowSet operator|(VirbuildRowSet o) const
    {
        return {{word[0] | o.word[0], word[1] | o.word[1]}};
    }
    VirbuildRowSet operator&(VirbuildRowSet o) const
    {
        return {{word[0] & o.word[0], word[1] & o.word[1]}};
    }
    VirbuildRowSet &operator|=(VirbuildRowSet o)
    {
        return *this = *this | o;
    }
    VirbuildRowSet &operator&=(VirbuildRowSet o)
    {
        return *this = *this & o;
    }
};

/* -fvir-passes (codegen/vir/pass-table.cpp reads it, once per TU) */
struct VirbuildPassSwitch {
    VirbuildRowSet skip;   /* left out */
    VirbuildRowSet verify; /* the check runs after it */
    bool time; /* per pass: runs, changed, instructions (with -fvir-stats) */
    bool
        analyses; /* a VIR pass's `keeps` is checked against a fresh computation (vir_pass_run) */
    bool
        active; /* skip, verify or time: virbuild_function_emit takes the instrumented path */
    uint32_t dump_after; /* -fvir-dump-after: its row + 1 (0: none) */
    bool
        dump_after_all; /* ... =all: every row that runs, dump_after (canon) on */
    const char *
        dump_function; /* ... only the function of this name (NULL: every function) */
};

/* -g -O0: where a function's named locals and parameters are: offsets from the value of the
   DWARF register frame_register (debug-unit.cpp's DW_AT_frame_base) */
struct CodegenDebugLocal {
    uint32_t symbol;
    bool is_placed;   /* offset is the lowering's, not yet the VIR walker's */
    bool is_indirect; /* the slot holds the object's address (a VLA, an
                         over-aligned local, the caller's copy) */
    bool
        is_variable; /* -O1 and up: in a VIR builder's variable, no slot (offset unused): its
                         debug values say where it is (PLAN-debuginfo D5d) */
    int64_t offset;
    uint8_t base_register; /* offset is from this DWARF register, not the
                              frame base (0: the frame base) */
    uint32_t scope;        /* the block that declares it (0: the function) */
    /* VIR: the slots made when it was noted; it is in the newest of them at
       its offset (the walker reuses a dead block's storage) (0: any) */
    uint32_t slot_limit;
    /* the next local of its block (index + 1, 0 none; a list per CodegenDebugScope) and, with
       is_variable, the VIR builder's variable */
    uint32_t next_in_scope, variable;
};
/* a block of a function: its parent and, once printed, the line rows it
   spans: [first_row, end_row), UINT32_MAX as end_row the function's end */
struct CodegenDebugScope {
    uint32_t parent;
    uint32_t first_row, end_row;
    bool is_ranged;   /* it has rows of its own, apart from its siblings' */
    bool has_objects; /* it or a block inside it declares something */
    uint32_t locals;  /* the first local it declares (index + 1, 0 none) */
};
/* a statement's location, noted in the block it is in */
struct CodegenDebugPosition {
    uint32_t scope, location;
};
#define CODEGEN_DEBUG_INLINE_LOCATION 0xf0000000u
inline constexpr uint8_t CODEGEN_DEBUG_NO_FRAME_BASE = 0xff;
inline constexpr uint8_t CODEGEN_DEBUG_CFA_FRAME_BASE =
    0xfe; /* DW_OP_call_frame_cfa */
/* -g: a call the walker inlined (numbered from 1 per function; 0 is the
   function itself): the call it is in, the callee and the call's place */
struct DebugInline {
    uint32_t parent, function, call_location;
};
/* an instruction's location in an inlined call, as VIR carries it: the
   location id CODEGEN_DEBUG_INLINE_LOCATION | index into these */
struct DebugInlineLocation {
    uint32_t location, inline_call;
};
/* the inlined calls of a printed function, for its DW_TAG_inlined_subroutine
   entries: each with its line rows, [first, end) pairs (end UINT32_MAX: the
   function's end), at ranges[first_range ..] */
struct DebugInlineNode {
    uint32_t parent, function, call_file, call_line, call_column;
    uint32_t first_range, range_count;
};
struct DebugInlineTree {
    uint32_t count;         /* nodes, numbered from 1 */
    DebugInlineNode *nodes; /* [count + 1] */
    uint32_t *ranges;       /* pairs of rows */
};
/* PLAN-debuginfo D5d: where a variable is from mark start to mark end (codegen::debug_mark_add) */
enum class DebugRangeKind : uint8_t {
    Register, /* DWARF register reg */
    Frame,    /* value: an offset from the frame base */
    Constant  /* value: the variable's value */
};
struct DebugRange {
    uint32_t symbol, start, end;
    DebugRangeKind kind;
    uint8_t reg;
    int64_t value;
};
struct CodegenDebugFrame {
    uint8_t
        frame_register; /* CODEGEN_DEBUG_NO_FRAME_BASE: none (a frame addressed from sp) */
    codegen::DebugRange
        *ranges; /* -O1 and up: the variables' locations, by symbol */
    uint32_t range_count;
    uint32_t count;
    uint32_t scope_count;      /* blocks, numbered from 1 */
    CodegenDebugScope *scopes; /* [scope_count + 1] */
    CodegenDebugLocal locals[];
};

struct CodegenUnit {
    cc::Context *compile_context;
    const cc::Options *options;
    std::atomic<uint8_t> *claimed;      /* per sym: queued for emission */
    std::atomic<uint8_t> *strings_done; /* per string: emitted */
    std::atomic<uint8_t> *
        symbol_referenced; /* per sym: referenced (.weak/.hidden of undefined syms) */
    std::atomic<uint8_t> *
        refptr; /* WIN64, per sym: reached through .refptr.NAME (the stub in the tail) */
    std::atomic<uint8_t>
        stack_guard_refptr; /* WIN64: -fstack-protector read .refptr.__stack_chk_guard */
    std::atomic<uint8_t> *walked;
    uint16_t *function_node_counts; /* per function: AST nodes (prepass) */
    uint8_t *
        inline_parameter_reads; /* parameter references outside a direct (void)param discard */
    uint8_t *
        once; /* VIR lowering on: per function, bit 0 when its one reference is a direct call (codegen_function_once_flags), bit 1 when it calls setjmp (prepass); else NULL */
    /* VIR lowering on (with once): the direct call graph the prepass records, per
	   function its size with the callees it inlines and its recursion group, computed
	   on first use (codegen_inline_size, codegen_recursion_group) */
    CodegenCallEdge *
        call_edges; /* a reservation: appended under call_edge_mutex, never moved */
    uint32_t call_edge_count, *call_edge_offsets, *call_edge_counts,
        *recursion_groups;
    uint16_t *inline_sizes;
    std::atomic<uint8_t> *
        inline_sized; /* per function: inline_sizes and recursion_groups are final */
    port::Mutex call_edge_mutex, inline_size_mutex;
    CodegenInlineSearchState inline_search; /* under inline_size_mutex */
    uint16_t *
        local_use_weights; /* per local: uses weighted by loop depth (prepass) */
    uint8_t *
        local_needs_memory; /* per local: needs memory (address taken, asm operand, {} init) */
    uint32_t *
        function_local_span; /* per function: [2s] lowest, [2s+1] highest local sym seen */
    /* per local: the function that refers to it.  A function's span holds
       others' locals too: C++'s lowering makes a function's symbols while it
       is making another's */
    uint32_t *local_owner;
    int local_register_count; /* locals given callee-saved registers per function (VCC_LREGS) */
    /* this round's number among all rounds of the process: what
       em_argument_borrowed's per-thread answers were found in */
    uint64_t borrow_serial;
    bool cleanups_disabled; /* VCC_NOOPT: no opt.c clean-ups (to compare) */
    I128 *constant_written_values;
    /* per CODEGEN_SYMBOL_CONSTANT_WRITTEN variable: the one constant it is assigned */ /* per function: prepass state (0 no, 1 running, 2 done) */
    uint8_t *symbol_flags; /* SA_* per sym */
    uint8_t *float_facts; /* FF_* per floating local: what every write stores */
    uint8_t *node_flags;  /* NA_* per node */
    uint8_t *function_flags; /* CodegenNode* of each function, by symbol */
    uint8_t *label_flags;    /* per label: LR_* */
    uint16_t
        *label_cleanup_depth; /* per label: cleanup depth at its definition */
    /* work queue (syms) */
    port::Mutex queue_mutex;
    port::Cond queue_condition;
    uint32_t *queue;
    uint32_t queue_head, queue_tail;
    int busy_count, thread_count, done;
    /* output */
    port::Mutex chunk_mutex;
    CodegenChunk *chunks;
    uint32_t chunk_count;
    std::atomic<int> errors;
    std::atomic<bool>
        internal_error; /* one of them is vcc's, not the program's */
    std::atomic<uint64_t> record_total, function_total, object_total,
        inline_total;
    std::atomic<uint64_t> print_nanoseconds, walk_nanoseconds, walk_total;
    uint8_t *
        inline_everywhere; /* per sym: static function to inline everywhere (kept across rounds) */
    std::atomic<uint32_t> newly_marked_count; /* marked this round */
    std::atomic<uint32_t> nerrcall;
    /* error() calls dropped (not folded) */ /* VCC_EMIT_STATS: time in a64_function_finish */
    const CodegenKeep
        *previous_keep; /* the previous round's functions, or NULL */
    bool stats;
    /* -fvir-stats: functions through VIR and the reasons it gave up on one (codegen/vir/build-attempt.cpp) */
    bool vir_statistics;
    std::atomic<uint64_t> vir_attempted, vir_lowered;
    /* -fvir-stats: instructions spent per outcome (port/performance-counters.h): the build and
	   the lowering of lowered functions, the build of those that failed in it, and the build
	   plus lowering of those the lowering refused */
    std::atomic<uint64_t> vir_cost_build_ok, vir_cost_lower_ok,
        vir_cost_build_failed, vir_cost_lower_failed;
    VirbuildPassSwitch vir_pass_switch; /* -fvir-passes */
    struct {
        std::atomic<uint32_t> count;
        uint32_t sym;    /* the first function that failed so (under emu) */
        char detail[96]; /* ... and what the reason leaves out */
    } vir_failures[VirbuildFailureCount];
    /* VCC_REC_STATS: what each record clean-up pass did, [0 direct, 1 VIR][pass][runs, changed, removed, added] (func.c) */
    bool record_statistics;
    std::atomic<uint64_t> record_pass_counts[CODEGEN_RECORD_PASS_MAX][4];
    bool
        object_text; /* VCC_OBJ_TEXT: objects through the printer and as_run (checks the object backend) */
    port::Mutex debug_mutex; /* -g: the file table */
    char **debug_files;      /* .file N (1-based) names */
    uint32_t debug_file_count, debug_file_capacity;
    port::Mutex diagnostic_mutex; /* diagnostics */
    uint32_t errcall[256]; /* error() call sites already reported (under emu) */
    uint32_t nerrcall_loc;
    CodegenDebugFrame *
        *debug_frames; /* per function symbol; NULL: not described */
    codegen::DebugInlineTree *
        *debug_inline_trees; /* -g: per function symbol; NULL: none inlined */

    /* the chunk_count elements at chunks */
    auto chunks_range() const
    {
        return common::vspan(chunks, chunk_count);
    }
};

struct CodegenValue {
    uint8_t kind; /* V_* */
    uint8_t register_number,
        register_high; /* CODEGEN_VALUE_REGISTER: r; CODEGEN_VALUE_REGISTER_PAIR: r (low), r2 (high) */
    uint32_t reference; /* CODEGEN_VALUE_ADDRESS */
    I128
        integer; /* CODEGEN_VALUE_CONSTANT value / CODEGEN_VALUE_ADDRESS addend */
};

enum {
    CodegenValueNone,
    CodegenValueConstant,
    CodegenValueAddress,
    CodegenValueRegister,
    CodegenValueRegisterPair
};

/* per-sym binding inside a function instance */
enum {
    BNone,
    CodegenBindingSlot,
    CodegenBindingConstant,
    CodegenBindingIndirect,
    CodegenBindingRegister,
    CodegenBindingLocalRegister
};
/* CODEGEN_BINDING_REGISTER: an inlined call's read-only param in temporary v.r; CODEGEN_BINDING_LOCAL_REGISTER: a local or param of the
   emitted function that lives in callee-saved register v.r for the whole function */

/* per user label (prepass): referenced, defined so far, target of a jump back (or &&) */
enum {
    CodegenLabelReferenced = 1,
    CodegenLabelDefined = 2,
    CodegenLabelBackward = 4
};

struct CodegenBinding {
    uint32_t instance;
    uint8_t kind;
    uint8_t register_number; /* register variable: asm("xN") (0xff: none) */
    int64_t slot;       /* CODEGEN_BINDING_SLOT, CODEGEN_BINDING_INDIRECT */
    CodegenValue value; /* CODEGEN_BINDING_CONSTANT */
};

struct CodegenLabel {
    uint32_t instance, id;
};

/* label_states: a label once placed (or dropped); a later edge to it is a jump back */
enum : uint8_t {
    CodegenLabelStateOpen = 0,
    CodegenLabelStatePlaced,
    CodegenLabelStateDropped
};

#define CODEGEN_NESTING_CAPACITY                                               \
    (1u << 22) /* loops/switches and cleanups in scope */
struct CodegenLoop {
    uint32_t break_label, continue_label; /* local labels (cont 0: switch) */
    int cleanup_depth;
};

struct
    CodegenFunctionInstance { /* one function instance: the emitted function or an inlined body */
    uint32_t function, instance, call;
    uint32_t return_label;
    int64_t return_slot;
    uint8_t
        return_register; /* inlined: the result's temporary + 1 (0: in retslot) */
    cc::AstQualifiedType return_type;
    bool is_inlined;
    bool constant_is_ok, any_ret;
    CodegenValue constant;
    int cleanup_base; /* cleanup stack depth at entry */
    int loop_depth;   /* loop stack depth at entry */
    CodegenFunctionInstance *outer;
};

#define CODEGEN_TEMPORARY_COUNT 17
#define CODEGEN_LOCAL_REGISTER_MAX 10 /* x19-x28 */
#define CODEGEN_LOCAL_REGISTERS_DEFAULT                                        \
    6 /* the rest stay expression temporaries */
#define CODEGEN_INLINE_FREE_FAST 5
#define CODEGEN_INLINE_FREE_SAFE 8

/* a stack slot handed out by slot() (offsets are reused across scopes) */
struct CodegenSlotAllocation {
    int64_t offset;
    uint64_t size;
};
#define CODEGEN_SLOT_ALLOCATION_CAPACITY (1u << 20)
/*
 * At -O1 and up a record addressing a frame slot (A64_OP_LD/A64_OP_ST, add/sub
 * immediate with rn A64_REGISTER_FRAME) names the live allocation it is inside in
 * rm | ra << 8 (index + 1; 0: none found, or past 65535).  Slots are
 * reused once a scope ends, so this tells opt.c which accesses belong to
 * one object.  An address at the start of an allocation that is also just
 * past the end of the live one below names that one too, in cond | sh << 8
 * (CODEGEN_SLOT_TAG_SECOND).  a64_function_finish clears the tags before the frame layout.
 */
#define CODEGEN_SLOT_TAG(i) ((uint32_t)(i)->rm | (uint32_t)(i)->ra << 8)
#define CODEGEN_SLOT_TAG_SECOND(i)                                             \
    ((uint32_t)(i)->condition | (uint32_t)(i)->shift << 8)

#define CODEGEN_VLA_SIZE_MAX                                                   \
    64 /* VLA size expressions live at once in a function */

struct CodegenJumpTable {
    uint32_t table_label, first_entry, entry_count;
};

struct CodegenDataRelocation {
    uint64_t offset;
    uint32_t reference, sequence;
    int64_t addend;
    uint32_t subtrahend, size_bytes;
    bool image_relative;
};

struct CodegenDebugRow {
    uint32_t record_index, file, line, column;
    uint32_t inline_call; /* the inlined call it is in (0: none) */
    /* PLAN-debuginfo D5d: 0 a line row; else a mark, mark - 1 its id: only a label
       (.Ldbg_mFUNCTION_ID) where a variable's location starts or ends.  In the row table so
       that whatever moves or drops records moves the marks with the rows */
    uint32_t mark;
};

/* The LSDA's type and action tables of one function (codegen/eh-table.cpp, doc/PLAN-vir-eh.md E3): the
   catch types in first-use order (a filter value is the 1-based index; symbol 0 is catch (...)) and one
   action chain per distinct list of catch types a call site can see. */
#define CODEGEN_EH_TYPES 32
#define CODEGEN_EH_CHAINS 32
#define CODEGEN_EH_CHAIN_TYPES 32
struct CodegenEhChain {
    uint32_t types
        [CODEGEN_EH_CHAIN_TYPES]; /* catch types, innermost first (0: catch (...), the chain's end) */
    uint32_t count;
    bool
        cleanup; /* a cleanup runs on the way (the chain ends in filter 0 unless it ends in catch (...)) */
    bool closed; /* a catch (...) was added: nothing outside it is reachable */
    uint16_t offset; /* in the action table, of the first record */
    /* a filter (AST_CATCH_FILTER), the chain's last entry in types: its catch types */
    uint32_t filter[CODEGEN_EH_CHAIN_TYPES], filter_count;
    /* more clauses or allowed types than a chain holds: an error */
    bool overflow;
};
/* types[i] of a chain: the filter of the chain's filter[] */
constexpr uint32_t CODEGEN_EH_FILTER = 0xfffffffeu;
struct CodegenEhLsda {
    uint32_t types[CODEGEN_EH_TYPES], type_count;
    CodegenEhChain chains[CODEGEN_EH_CHAINS];
    uint32_t chain_count, action_size;
    uint8_t actions[CODEGEN_EH_CHAINS * (CODEGEN_EH_CHAIN_TYPES + 1) * 2];
    /* the exception specification table (after the type table's base): per filter its types' indices
       (uleb128, below 128), then 0; a filter value is -(1 + the offset of its list) */
    uint8_t specs[64];
    uint32_t spec_size;
};
struct CodegenContext {
    CodegenUnit *unit;
    /* AST_NODE_CALL_INTO: the frame slot of the address the next call
       writes its in-memory result at (0: none) */
    int64_t call_destination;
    /* the call being lowered is a return statement's musttail call: the lowering's call op takes
       it, and jumps or refuses */
    bool musttail;
    /* the call being lowered is in tail position (em_tail_site) of a function that lets no frame
       address out: the lowering's call op jumps where it can */
    bool sibling;
    uint32_t
        tail_sites[64]; /* the calls in tail position (em_tail_sites_find) */
    uint32_t tail_site_count;
    cc::Context *compile_context;
    /* records of the function being emitted */
    A64Record *records;
    uint32_t record_count, record_capacity;
    CodegenSlotAllocation
        *slot_allocations; /* the function's slot() allocations */
    uint32_t slot_allocation_count;
    uint32_t *live_slots,
        live_slot_count; /* the live ones (indices into sla, deepest last) */
    /* the branches made now test a loop's condition that may be taken to end it */
    bool finite_condition;
    int volatile_untag_depth; /* inside a volatile access: its records stay untagged */
    uint32_t
        access_alias_class; /* the typed load or store being lowered: its alias class
                                    (walk_alias_class_t; 0: it may alias anything) */
    cc::AstQualifiedType
        copied_vector; /* the 16-byte vector type a copy moves, or 0 */
    uint32_t
        current_location; /* innermost statement being generated (diagnostics) */
    uint32_t reuse_from,
        reuse_to; /* temporary substitution within one pure expression */
    CodegenDebugRow *debug_rows; /* -g: a row at record k */
    uint32_t debug_row_count, debug_row_capacity;
    CodegenDebugLocal *debug_locals; /* -g -O0: the function's so far */
    uint32_t debug_local_count, debug_local_capacity;
    /* -g -O1 and up: the lowering's runs as ranges (offsets before the frame's delta) */
    codegen::DebugRange *debug_ranges;
    uint32_t debug_range_count, debug_range_capacity;
    /* the target's: record k emits no bytes (a label), so marks on both sides of it are one
       address (codegen_debug_frame_store joins ranges across it); NULL: none is */
    bool (*debug_record_is_empty)(const CodegenContext *e, uint32_t k);
    CodegenDebugScope *debug_scopes; /* [debug_scope_count + 1] */
    uint32_t debug_scope_count, debug_scope_capacity, debug_scope_current;
    CodegenDebugPosition *debug_positions;
    uint32_t debug_position_count, debug_position_capacity;
    codegen::DebugInline *debug_inlines; /* -g: [debug_inline_count + 1] */
    uint32_t debug_inline_count, debug_inline_capacity, debug_inline_current;
    codegen::DebugInlineLocation *debug_inline_locations;
    uint32_t debug_inline_location_count, debug_inline_location_capacity;
    const char
        *debug_last_file_name; /* the last file looked up, and its number */
    uint32_t debug_last_file_name_length, debug_last_file_number;
    common::Tbuf raw;  /* inline asm text */
    common::Tbuf out;  /* this thread's output text */
    common::Tbuf data; /* scratch: data object bytes */
    CodegenDataRelocation
        *relocations; /* sub: ref subtracted (0: none); sz 4 or 8 (0: 8) */
    uint32_t relocation_count;
    uint64_t relocation_end; /* end of the highest relocated word */
    uint32_t
        data_object; /* the symbol of the data object being emitted (names it when a node has no location) */
    /* bindings */
    CodegenBinding *bindings; /* per sym */
    CodegenLabel *label_map;  /* per label */
    uint32_t *
        case_labels; /* per node (AST_NODE_CASE / AST_NODE_DEFAULT): local label */
    uint32_t *
        label_reference_counts; /* per local label: branches to it; CODEGEN_LABEL_EXTERNAL: also reached from outside the records */
    uint32_t label_count, label_capacity;
    uint8_t *label_states; /* per local label: CodegenLabelState* */
    uint32_t next_instance;
    /* frame */
    int64_t frame_offset, frame_maximum;
    /* arm64's direct emitter: the function calls setjmp, so a block's storage is not reused
       after the block (a longjmp may come back into it) */
    bool frame_keeps_blocks;
    uint32_t
        frame_alignment; /* largest slot alignment; over 16 the prologue realigns sp */
    /* VLA sizes, evaluated where their declaration is reached (walk/statement.c vla_fix) */
    struct {
        uint32_t node, instance;
        int64_t slot;
    } vsz[CODEGEN_VLA_SIZE_MAX];
    uint32_t vla_size_count;
    int64_t
        compound_literal_top; /* frame offset above the block's compound literals (kept past statements) */
    int64_t outgoing_argument_bytes_max; /* outgoing stack argument bytes */
    bool dynamic_frame, has_calls, is_variadic;
    /* arm64's direct emitter, -fstack-protector*: the canary's slot (allocated first: above
       every local), the RAW record after the entry that stores it, and whether the function
       needs it (an array, aggregate or address-taken local, alloca, a VLA; -all: always) */
    int64_t canary_slot;
    uint32_t canary_spans[CODEGEN_CANARY_SPAN_MAX][2],
        canary_span_count; /* [first, end) */
    bool canary_needed;
    /* the VIR returns a value the C function type has not (Apple's C++
       constructors and destructors return this) */
    bool returns_in_register;
    bool
        discarded_scalar; /* lowering exposed an already-emitted unused scalar result */
    int64_t variadic_register_save_slot; /* variadic register save area */
    int named_general_register_count,
        named_stack_bytes; /* variadic: named GPR args, named stack bytes */
    int named_vector_register_count;
    int64_t
        variadic_vector_save_slot; /* variadic (Linux): named FP/SIMD args, the v0-v7 save area */
    int next_vector_register; /* classify: next SIMD/FP argument register */
    /* temporaries */
    uint32_t temporaries_in_use; /* bit i: tempregs[i] in use */
    uint32_t
        temporaries_reserved; /* ... of those, never handed out: CODEGEN_BINDING_LOCAL_REGISTER variables', x28 once falign > 16 */
    int inline_free_temporaries; /* free temporaries an inlined call keeps (0: CODEGEN_INLINE_FREE_SAFE) */
    int spill; /* last try: a binary operator's left value waits in a frame slot */
    int local_register_candidate_count; /* CODEGEN_BINDING_LOCAL_REGISTER candidates of the emitted function: sym, register */
    uint32_t local_register_symbols[CODEGEN_LOCAL_REGISTER_MAX];
    uint8_t local_register_numbers[CODEGEN_LOCAL_REGISTER_MAX];
    uint32_t
        callee_saved_used; /* callee-saved registers used (bit = x number) */
    bool
        saves_d8_d15; /* arm64: an asm clobbers one of d8-d15, so the prologue saves q8-q15 */
    /* control */
    bool is_reachable;
    int dry_run_depth; /* inside dry(): code is generated and thrown away, no references */
    CodegenLoop
        *loops; /* (nesting is bounded by the node count: reserved for it) */
    int loop_count;
    uint32_t *cleanups; /* syms with cleanup, innermost last */
    int cleanup_count;
    /* exceptions in arm64's direct emitter (options->eh; arch/a64/codegen/eh.cpp): each call's
       labels and the cleanups live there as a node of a tree (symbol, parent; 0: none, UINT32_MAX:
       a call in a landing pad), and per node its landing pad's label */
    struct CodegenEhSite *eh_sites;
    struct CodegenEhNode *eh_nodes;
    uint32_t eh_site_count, eh_node_count, eh_node_capacity, eh_terminate_pad;
    int64_t
        eh_slot; /* the exception, at a landing pad (a slot of the whole function) */
    int64_t eh_selector_slot; /* ... and the selector (catch scopes) */
    CodegenEhLsda eh_lsda;
    int eh_cleanup_limit; /* while cleanup k runs on the normal path: k (it no longer covers calls) */
    bool eh_function, eh_in_pads, eh_cover;
    CodegenFunctionInstance *function_instance;
    int inline_depth;
    uint32_t top_symbol; /* sym being emitted */
    uint32_t
        asm_statement_count; /* inline asm statements emitted in it so far (%=) */
    uint32_t *cases;         /* scratch for switch case collection */
    uint32_t *
        weak_references; /* weak undefined syms, and undefined ones with a visibility
                             attribute, this thread referenced first */
    uint32_t weak_reference_count;
    uint32_t case_count;
    uint32_t *jump_table_labels, jump_table_label_count,
        jump_table_label_capacity; /* jump tables of the function: case labels, table after table */
    CodegenJumpTable
        *jump_tables; /* table label, first entry in jtl, entries */
    uint32_t jump_table_count, jump_table_capacity;
    uint32_t *round_log; /* this round's item logs: (RL_*, value) pairs */
    size_t round_log_count,
        round_log_item_start; /* ... and where the current item's starts */
    jmp_buf bail_jump;
    struct WalkState
        *walk_state; /* X86: the walker's state (codegen/walk/walk.h) */
    struct X64LoweringContext
        *x64_context; /* X86: arch/x64/codegen/ state (x64-internal.h) */
    struct VirbuildContext
        *vir_builder; /* the VIR builder's state (codegen/vir/, PLAN-vir.md) */
    bool
        vir_try; /* the VIR walker runs: an error is not reported, it makes the function fall back */
    const char *vir_failure_reason;  /* ... and why (NULL: it did not fail) */
    uint32_t vir_local_variable_max; /* the locals and promoted fields the VIR
                                        builder makes variables (0: its limit,
                                        VIRBUILD_LOCAL_VARIABLE_MAX) */
    char vir_failure_message
        [128]; /* a walker or emitter diagnostic's text, when that is why */
    bool
        msabi; /* X86: the next WALK_LOWER(classify/call/params/va_*) uses the Microsoft x64 convention
				   (the walker sets it from cc_func_abi right before each; PLAN-win64.md WIN2) */
    struct EmSwitchValuesData
        *switch_values; /* accepted tables of this real function */

    /* the record_count elements at records */
    auto records_range() const
    {
        return common::vspan(records, record_count);
    }
};
enum {
    CodegenLibraryMemcpy,
    CodegenLibraryMemset,
    CodegenLibraryMemmove,
    CodegenLibraryUdivti3,
    CodegenLibraryDivti3,
    CodegenLibraryUmodti3,
    CodegenLibraryModti3,
    CodegenLibraryStrlen,
    CodegenLibraryAshlti3,
    CodegenLibraryLshrti3,
    CodegenLibraryAshrti3,
    CodegenLibraryFloattisf,
    CodegenLibraryFloattidf,
    CodegenLibraryFloatuntisf,
    CodegenLibraryFloatuntidf,
    CodegenLibraryFixsfti,
    CodegenLibraryFixdfti,
    CodegenLibraryFixunssfti,
    CodegenLibraryFixunsdfti,
    CodegenLibraryAddtf3,
    CodegenLibrarySubtf3,
    CodegenLibraryMultf3,
    CodegenLibraryDivtf3,
    CodegenLibraryEqtf2,
    CodegenLibraryNetf2,
    CodegenLibraryLttf2,
    CodegenLibraryLetf2,
    CodegenLibraryGttf2,
    CodegenLibraryGetf2,
    CodegenLibraryUnordtf2,
    CodegenLibraryExtenddftf2,
    CodegenLibraryExtendsftf2,
    CodegenLibraryTrunctfdf2,
    CodegenLibraryTrunctfsf2,
    CodegenLibraryFloatsitf,
    CodegenLibraryFloatditf,
    CodegenLibraryFloatunsitf,
    CodegenLibraryFloatunditf,
    CodegenLibraryFloattitf,
    CodegenLibraryFloatuntitf,
    CodegenLibraryFixtfsi,
    CodegenLibraryFixtfdi,
    CodegenLibraryFixunstfsi,
    CodegenLibraryFixunstfdi,
    CodegenLibraryFixtfti,
    CodegenLibraryFixunstfti,
    CodegenLibraryExtendxftf2,
    CodegenLibraryTrunctfxf2,
    CodegenLibraryExtendbfsf2,
    CodegenLibraryTruncsfbf2,
    CodegenLibraryTruncdfbf2,
    CodegenLibraryTruncxfbf2,
    CodegenLibraryTrunctfbf2,
    CodegenLibraryExtendhfsf2,
    CodegenLibraryTruncsfhf2,
    CodegenLibraryTruncdfhf2,
    CodegenLibraryTruncxfhf2,
    CodegenLibraryTrunctfhf2,
    CodegenLibraryFloattixf,
    CodegenLibraryFloatuntixf,
    CodegenLibraryFixxfti,
    CodegenLibraryFixunsxfti,
    CodegenLibraryFloorf,
    CodegenLibraryCeilf,
    CodegenLibraryTruncf,
    CodegenLibraryRoundf,
    CodegenLibraryRintf,
    CodegenLibraryNearbyintf,
    CodegenLibraryFabsf,
    CodegenLibraryMulsc3,
    CodegenLibraryMuldc3,
    CodegenLibraryDivsc3,
    CodegenLibraryDivdc3,
    FnMain,                      /* (MinGW: main calls __main first) */
    CodegenLibraryStackChkGuard, /* -fstack-protector on arm64 (data, through the GOT) */
    CodegenLibraryStackChkFail
};
#define CODEGEN_FIXED_REFERENCE(k)                                             \
    CODEGEN_REFERENCE_MAKE(CodegenReferenceName, 0x8000000u + (uint32_t)(k))

/* a shuffle as VIR operations: `steps` shifts of each operand, then one
   instruction on the two (or, one operand, on the first) */
VPRIV bool x64_x86_shift_immediate_code(uint32_t code, uint32_t count,
                                        uint32_t *out);
VPRIV bool x64_x86_operator_is(uint32_t code, const char *is);
VPRIV uint32_t x64_x86_operator_code(const char *mnemonic);
using X64X86Shuffle = codegen::X86Shuffle;

/* ---------------- object backend: records -> machine code ---------------- */

/*
 * With cc_options.emit == 2 a chunk is a stream of items instead of text:
 *
 *   CODEGEN_ITEM_TEXT   directives (section switches, .globl/.type/.size, aliases,
 *             top-level asm), run by the TU's assembler (as_snippet_assemble);
 *   CODEGEN_ITEM_CODE   a function's records (prologue and epilogue included) and its
 *             inline asm text, encoded here with a64.h straight into the
 *             current frag; asm statements go through as_snippet_assemble in place;
 *   CODEGEN_ITEM_X64    x86 records, using the assembler encoder and relaxation;
 *             unhandled records, prologues, CFI and DWARF remain CODEGEN_ITEM_TEXT.
 *   CODEGEN_ITEM_DATA   an object's bytes and relocations; CODEGEN_ITEM_LABEL + CODEGEN_ITEM_BYTES: a
 *             string literal.
 *
 * Replaying the chunks in output order makes exactly the ElfObj calls the
 * assembler makes for the text the printer would have written (sections,
 * symbol registration order, mapping symbols, fixups), so the object is
 * byte-identical with the text path; bench/vcc-asdiff.py checks that.
 * Branches inside a function without inline asm are resolved here; with
 * inline asm (which may name the labels: asm goto) labels are .LBB symbols.
 */
enum {
    CodegenItemText = 1,
    CodegenItemCode,
    CodegenItemData,
    CodegenItemLabel,
    CodegenItemBytes,
    CodegenItemSymbolHeader,
    CodegenItemFunctionEnd,
    CodegenItemObjectSize,
    CodegenItemX64
};
struct CodegenItem {
    uint32_t kind, length;
}; /* len payload bytes follow, padded to 8 */
struct CodegenCodeHeader {
    uint32_t function_id, record_count, raw_count, label_count, symbol_labels,
        padding;
};
struct CodegenDataHeader {
    uint64_t size, count;
    uint32_t relocation_count, zero;
};
struct CodegenItemRelocation {
    uint64_t offset;
    uint32_t reference, sequence;
    int64_t addend;
    uint32_t subtrahend, size_bytes;
    bool image_relative;
};
/*
 * A symbol's header after its section directive, what the assembler does
 * for ".globl/.weak s; .hidden/.protected s; .p2align p2; .type s,@function
 * or @object; s:" (CODEGEN_ITEM_SYMBOL_HEADER), for ".Lfe<s>: .size s, .Lfe<s>-s" (CODEGEN_ITEM_FUNCTION_END)
 * and ".size s, n" (CODEGEN_ITEM_OBJECT_SIZE), without the text.
 */
struct CodegenSymbolHeader {
    uint32_t symbol;
    uint8_t bind, visibility, alignment_log2, is_function;
}; /* bind: 0, STB_GLOBAL, STB_WEAK */
struct CodegenObjectSize {
    uint32_t symbol, padding;
    uint64_t size;
};

/* replay state: one per TU */
struct CodegenCommitContext {
    cc::Context *compile_context;
    as::Context *assembler;
    obj::ElfObj *object;
    uint32_t *symbol_cache, *string_cache,
        *label_cache; /* ref -> ElfSym (0: not yet) */
    uint32_t
        *label_word_offsets; /* direct labels: word offset in the function */
    uint32_t *
        word_buffer; /* direct functions: the words, before they go to the frag */
    struct CodegenCommitPatch *patches; /* ... and the records with a fixup */
    uint32_t *label_symbols, *label_serials,
        serial; /* functions with inline asm: label -> .LBB symbol (valid if lser == ser) */
    struct CodegenCommitLabel *labels; /* ... label state */
    struct CodegenCommitPendingBranch
        *pending; /* ... branches waiting for their label */
    struct {
        uint32_t function, label, symbol;
    } x64_labels[256];        /* recent .LBB lookups in this TU */
    common::Tbuf name_buffer; /* name scratch */
};

/* a pending fixup on word k of an instruction */
struct CodegenCommitFixup {
    uint8_t word_index, label_flag;
    uint32_t type, reference;
    int64_t offset;
};
struct CodegenCommitPatch {
    uint32_t record_index, word_position;
    CodegenCommitFixup fixup;
    uint8_t is_relaxed;
}; /* record k at word at; lng: relaxed (a64_commit_relax) */
struct CodegenCommitLabel {
    uint32_t serial, flags, fragment, offset, pending;
};
struct CodegenCommitPendingBranch {
    uint32_t next, record_index, fragment, offset;
    uint8_t *bytes;
}; /* a branch waiting for its label */

/* ---------------- lvalues ---------------- */

enum {
    CodegenLvalueFrame,
    CodegenLvalueSymbol,
    CodegenLvalueRegister,
    CodegenLvalueGlobalRegister,
    CodegenLvalueLocalRegister,
    CodegenLvalueVariable
};
/* CODEGEN_LVALUE_LOCAL_REGISTER: a CODEGEN_BINDING_LOCAL_REGISTER variable, value in r (no address).
   CODEGEN_LVALUE_VARIABLE: a variable of a virtual lowering target (PLAN-vir.md, SPEC-vir.md
   X3), its number in lval.ref, no address.  Only that target makes one; the
   real targets treat it as an internal error. */

struct CodegenLvalue {
    uint8_t kind;
    uint8_t
        register_number; /* CODEGEN_LVALUE_REGISTER: base register (a temp, owned); CODEGEN_LVALUE_GLOBAL_REGISTER: the register */
    uint8_t is_bitfield; /* bit-field */
    uint8_t is_signed;   /* bit-field signedness */
    uint8_t
        may_alias; /* reached through a union member: may alias anything (as clang) */
    uint32_t align; /* known alignment of the address */
    int64_t
        dynamic_bit_slot; /* packed vector lane: saved dynamic bit index, 0 for static */
    uint16_t bit_offset, width; /* bit-field: bits from the byte at off */
    uint32_t reference;         /* CODEGEN_LVALUE_SYMBOL */
    int64_t offset; /* byte offset (CODEGEN_LVALUE_FRAME: slot offset) */
    /* bit-field: the record it is in, at offset record_offset (as offset), record_size bytes
       (0 unknown): its access unit stays inside (clang's access units) */
    int64_t record_offset;
    uint64_t record_size;
};

enum {
    A64AbiArgumentIgnore,
    A64AbiArgumentRegister,
    A64AbiArgumentStack,
    A64AbiArgumentReferenceRegister,
    A64AbiArgumentReferenceStack,
    A64AbiArgumentVectorRegister,
    A64AbiArgumentHfa,
    A64AbiArgumentBoolLanes
}; /* A64_ABI_ARGUMENT_VECTOR_REGISTER: float/double in v<reg>; A64_ABI_ARGUMENT_HFA: nreg members of fsz bytes in v<reg>.. */

struct A64AbiArgument {
    uint8_t kind, register_number, register_count, float_member_size;
    int32_t
        stack_offset; /* A64_ABI_ARGUMENT_STACK / A64_ABI_ARGUMENT_REFERENCE_STACK: offset in the argument area */
    uint32_t size;
};

/* ---------------- spilling caller-saved temporaries around calls ---------------- */

/* ins.sh of the A64_OP_ST/A64_OP_LD pair a64_abi_temporaries_spill/unspill put around a call (opt.c drops dead ones) */
#define A64_SPILL_RECORD 1

struct A64AbiSpill {
    uint32_t mask;
    int64_t slots[CODEGEN_TEMPORARY_COUNT];
};

#define CODEGEN_LOG_CAPACITY ((size_t)1 << 28)

/* ---------------- calls ---------------- */

/* exceptions in arm64's direct emitter (codegen_context's eh_sites, eh_nodes) */
struct CodegenEhSite {
    uint32_t begin, end, node;
};
struct CodegenEhNode {
    uint32_t symbol, parent, pad;
    uint32_t
        action; /* VIR's landing pads (vir): the call site action of the pad's clauses */
    bool vir;
};

struct A64CallArgument {
    CodegenValue value;
    cc::AstQualifiedType type;
    A64AbiArgument argument;
    int64_t
        slot; /* value parked in a frame slot (-1: v is a constant/address) */
};

/* ---------------- across files ---------------- */

/* opt/switch-values.c: bounded integer-result tables, no AST mutation. */
struct EmSwitchValuesRecipe {
    I128 lo;
    uint64_t values[256], fallback;
    cc::AstQualifiedType ty;
    uint32_t destination;
    uint16_t slots;
    uint8_t selector_bits, element_bytes;
    bool is_return;
};
VPRIV bool em_switch_values_plan(cc::Context *c, uint32_t n,
                                 EmSwitchValuesRecipe *r);
VPRIV bool em_switch_values_queue(CodegenContext *e, uint32_t n,
                                  const EmSwitchValuesRecipe *r);
VPRIV void em_switch_values_reset(CodegenContext *e);
VPRIV void em_switch_values_emit(CodegenContext *e);
/* tu.c */
VPRIV void *codegen_memory_reserve(size_t n);
/* unit-emit.cpp: a definition emitted whether or not anything refers to it */
VPRIV bool codegen_symbol_is_root(cc::Context *c, uint32_t s);
/* psabi-warnings.cpp: -Wpsabi; the number that -Werror made errors */
VPRIV int codegen_psabi_warn(cc::Context *c);
/* type.c */
/* what the type predicates read: the unit's type table, from a context (the C front end's) or
   a table alone */
struct TypeView {
    const cc::AstTypeTable &types;
    TypeView(const cc::Context *c) : types(c->types)
    {
    }
    TypeView(const cc::AstTypeTable &table) : types(table)
    {
    }
    const TypeView *operator->() const
    {
        return this;
    }
};

static inline cc::AstQualifiedType codegen_type_primitive(int k);
static inline bool codegen_kind_is_integer(int k);
static inline bool codegen_type_is_integer(codegen::TypeView c,
                                           cc::AstQualifiedType t);
static inline bool codegen_type_is_pointer(codegen::TypeView c,
                                           cc::AstQualifiedType t);
static inline bool codegen_type_is_float(codegen::TypeView c,
                                         cc::AstQualifiedType t);
static inline bool codegen_type_is_record(codegen::TypeView c,
                                          cc::AstQualifiedType t);
/* a C++ class returned and passed by address whatever its size */
static inline bool codegen_type_is_in_memory(codegen::TypeView c,
                                             cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) &&
           (c->types.tags[T(c, t)->aux].flags & cc::AstRecordFlagCallsInMemory);
}
static inline bool codegen_type_is_array(codegen::TypeView c,
                                         cc::AstQualifiedType t);
static inline bool codegen_type_is_function(codegen::TypeView c,
                                            cc::AstQualifiedType t);
static inline bool codegen_type_is_void(codegen::TypeView c,
                                        cc::AstQualifiedType t);
static inline bool codegen_type_is_vector(codegen::TypeView c,
                                          cc::AstQualifiedType t);
static inline bool codegen_type_is_record_like(codegen::TypeView c,
                                               cc::AstQualifiedType t);
static inline bool codegen_type_is_aggregate(codegen::TypeView c,
                                             cc::AstQualifiedType t);
static inline uint64_t codegen_type_size(codegen::TypeView c,
                                         cc::AstQualifiedType t);
static inline uint32_t codegen_type_alignment(codegen::TypeView c,
                                              cc::AstQualifiedType t);
static inline bool codegen_type_is_signed(cc::Context *c,
                                          cc::AstQualifiedType t);
static inline bool codegen_type_is_long_double(codegen::TypeView c,
                                               cc::AstQualifiedType t);
static inline bool codegen_type_is_wide(codegen::TypeView c,
                                        cc::AstQualifiedType t);
/* the width and signedness of an integer, pointer or _BitInt type (not
   bool's conversion) */
VPRIV common::IntegerType integer_type(cc::Context *c, cc::AstQualifiedType t);
VPRIV I128 codegen_integer_truncate(cc::Context *c, I128 v,
                                    cc::AstQualifiedType t);
/* opt/divpow2.c */
VPRIV bool em_divpow2(cc::Context *c, cc::AstQualifiedType ty, int *op,
                      I128 *rhs);
/* opt/sdivpow2.c: bias negative dividends to preserve truncation toward zero. */
struct EmSdivpow2Recipe {
    uint8_t bits, shift;
    bool negative, remainder;
};
VPRIV bool em_sdivpow2(cc::Context *c, cc::AstQualifiedType ty, int op,
                       I128 rhs, EmSdivpow2Recipe *r);
/* opt/mulconst.c: shift for x + (x << shift), or zero to retain multiply. */
VPRIV unsigned em_mulconst(unsigned bits, I128 rhs);

/* opt/udivconst.c: unsigned32/64 reciprocal; quotient = high_bits(n*magic),
 * optional ((n-q)>>1)+q correction, then shift. compare means q=(n>=d). */
struct EmUdivconstRecipe {
    uint64_t divisor, magic;
    uint8_t bits, shift;
    bool add, compare, remainder;
};
VPRIV bool em_udivconst32(uint32_t divisor, bool remainder,
                          EmUdivconstRecipe *r);
VPRIV bool em_udivconst64(uint64_t divisor, bool remainder,
                          EmUdivconstRecipe *r);
VPRIV bool em_udivconst(cc::Context *c, cc::AstQualifiedType ty, int op,
                        I128 rhs, EmUdivconstRecipe *r);
VPRIV bool a64_udivconst_ok(CodegenContext *e, CodegenValue a,
                            const EmUdivconstRecipe *r);
VPRIV CodegenValue a64_udivconst(CodegenContext *e, CodegenValue a,
                                 const EmUdivconstRecipe *r);
/* opt/sdivconst.c: reciprocal for a positive divisor magnitude. Signed high
 * product, optional numerator addition, arithmetic shift, then sign correction. */
struct EmSdivconstRecipe {
    uint64_t divisor;
    int64_t magic;
    uint8_t bits, shift;
    bool add, negative, remainder;
};
VPRIV bool em_sdivconst32(int32_t divisor, bool remainder,
                          EmSdivconstRecipe *r);
VPRIV bool em_sdivconst64(int64_t divisor, bool remainder,
                          EmSdivconstRecipe *r);
VPRIV bool em_sdivconst(cc::Context *c, cc::AstQualifiedType ty, int op,
                        I128 rhs, EmSdivconstRecipe *r);
VPRIV bool a64_sdivconst_ok(CodegenContext *e, CodegenValue a,
                            const EmSdivconstRecipe *r);
VPRIV CodegenValue a64_sdivconst(CodegenContext *e, CodegenValue a,
                                 const EmSdivconstRecipe *r);
/* opt/mulshift.c and opt/xor-not.c: machine recipes, no operand evaluation. */
VPRIV bool em_bound_constant(cc::Context *c, uint32_t n, I128 *value);
VPRIV int em_cmpbounds(CodegenContext *e, uint32_t n, uint32_t *operand);
VPRIV int em_repeated_integer(CodegenContext *e, uint32_t n);
VPRIV bool em_sibling_values(CodegenContext *e, uint32_t n);
VPRIV bool em_decl_reuse_values(CodegenContext *e, uint32_t decl,
                                uint32_t consumer, const uint32_t *killed,
                                uint32_t nkilled, uint32_t *from, uint32_t *to);
VPRIV bool em_block_value_reuse(CodegenContext *e, const cc::Node *block,
                                uint32_t first, uint32_t i, uint32_t *from,
                                uint32_t *to);
VPRIV uint32_t em_double_unary(CodegenContext *e, uint32_t n);

VPRIV bool em_mulshift(cc::Context *c, cc::AstQualifiedType ty, int *op,
                       I128 *rhs);
VPRIV bool em_xor_not(cc::Context *c, cc::AstQualifiedType ty, int op,
                      I128 rhs);
/* opt/identity.c */
enum { EmIdNone, EmIdLeft, EmIdZero, EmIdOnes, EmIdTrue };
VPRIV int em_bin_identity(cc::Context *c, cc::AstQualifiedType ty, int op,
                          I128 rhs);
/* opt/switch.c: inclusive ranges in controlling-type order. Preparation only
 * for tree dispatch (>=8 cases); no allocation or target state in the policy.
 * Preparation rejects wrapped/overlapping ranges: callers retain the chain. */
struct EmSwitchCase {
    I128 lo, hi;
    uint32_t target;
};
enum { EmSwitchLinear, EmSwitchTree, EmSwitchTable };
VPRIV int em_switch_strategy(uint32_t n, I128 lo, I128 hi, bool ranges,
                             bool tables);
VPRIV bool em_switch_prepare(EmSwitchCase *cases, uint32_t n, unsigned bits,
                             bool sg);
/* One bounded membership test for a run of stacked case labels. The original
 * body remains intact; node names its final case label, not a new destination. */
struct EmSwitchBitsetRecipe {
    I128 lo;
    uint64_t mask;
    uint32_t node;
    uint8_t span, bits;
};
VPRIV bool em_switch_bitset_plan(cc::Context *c, uint32_t body,
                                 uint32_t nlabels, unsigned bits, bool sg,
                                 EmSwitchBitsetRecipe *out);
/* opt/unusedinit.c: bounded recipes for never-referenced integer declarations. */
enum { EmUnusedKeep, EmUnusedOmit, EmUnusedEval };
VPRIV bool em_unused_local(CodegenContext *e, uint32_t s, uint32_t fn);
VPRIV unsigned em_unused_init(CodegenContext *e, const cc::Node *decl,
                              uint32_t fn, unsigned budget);
/* opt/locals.c: eligibility and bounded selection from the existing prepass. */
/* opt/tail.c: exact direct forwarding wrappers; target capability/ABI checks follow. */
/* musttail.cpp: what keeps every target from guaranteeing the tail call at the call node call, and
   the error saying what keeps this one from it */
VPRIV void codegen_musttail_check(CodegenContext *e, uint32_t call,
                                  uint32_t function);
VPRIV VNORETURN void codegen_musttail_refuse(CodegenContext *e,
                                             const char *why);
VPRIV bool codegen_prepass_lvalue_is_outside_frame(cc::Context *c, uint32_t n);
VPRIV bool em_tail_caller_ok(CodegenContext *e, uint32_t fn);
VPRIV bool em_tail_target_ok(CodegenContext *e, uint32_t s);
VPRIV bool em_tail_returns_twice(CodegenContext *e, uint32_t s);
VPRIV void em_tail_sites_find(CodegenContext *e, uint32_t fn);
VPRIV bool em_tail_site(const CodegenContext *e, uint32_t call);
VPRIV uint32_t em_argument_borrowed(cc::Context *c, uint64_t serial,
                                    uint32_t fn, uint32_t i, uint32_t arg);
VPRIV uint32_t a64_tail_ref(const CodegenContext *e);
VPRIV bool em_local_eligible(CodegenContext *e, uint32_t s);
/* rec/fallthrough.c: opaque records; no shared struct layout is assumed. */
struct RecordLayout {
    size_t stride, op_offset, label_offset;
    uint8_t jump_op, label_op;
};
VPRIV uint32_t record_fallthrough_drop(
    void *records, uint32_t count, const RecordLayout *layout,
    void (*remap)(void *, uint32_t, uint32_t), void *ctx);
/* rec/unreachable.c: unknown opcodes and opaque records are entry barriers. */
VPRIV uint32_t
record_unreachable_remove(void *records, uint32_t count, size_t stride,
                          size_t op_offset, const uint8_t *flow, size_t nflow,
                          void (*remap)(void *, uint32_t, uint32_t), void *ctx);
/* rec/copies.c: inclusive block end, whole-register t/v below 64. The target
 * preflights each rewritten record without mutation (apply=false); applying
 * the same rewrite must then succeed. Existing conservative liveness is only
 * enlarged, and no effects/liveness table is built by this scan.
 */
struct RecordCopyScan {
    void *records;
    size_t stride, op_offset;
    uint8_t deleted_op;
    const void *flags;
    size_t flags_stride;
    uint16_t opaque_mask;
    uint64_t *read, *live;
    const uint64_t *write;
    /* Optional on-demand effects. False is an opaque boundary. With no live
	 * array a copy must reach an explicit overwrite; block end proves nothing.
	 */
    bool (*inspect)(void *ctx, uint32_t j, uint64_t *read, uint64_t *write);
    bool (*rewrite)(void *ctx, uint32_t j, uint8_t from, uint8_t to,
                    bool apply);
    void *ctx;
};
VPRIV bool record_copy_forward(const RecordCopyScan *s, uint32_t k,
                               uint32_t end, uint8_t t, uint8_t v);
/* logical-immediate.c */
extern const char a64_condition_names[][8];
VPRIV bool a64_logical_immediate_is_encodable(uint64_t v, int x);
static inline void a64_register_name_append(common::Tbuf *b, int r, int x);
/* tu.c */
extern const uint8_t codegen_temporary_registers[CODEGEN_TEMPORARY_COUNT];

/* the tempregs index of x<r>, or -1 */
static inline int codegen_temporary_index(int r)
{
    static constexpr int8_t tidx_of[34] = {
        -1, -1, -1, -1, -1, -1, -1, -1, -1, 0,  1,  2,  3,  4,  5,  6,  -1,
        -1, -1, 7,  8,  9,  10, 11, 12, 13, 14, 15, 16, -1, -1, -1, -1, -1,
    };

    if (static_cast<unsigned>(r) < 34) {
        return tidx_of[r];
    }
    return -1;
}
VPRIV VFORMAT(3, 4) void codegen_diagnostic_report(CodegenContext *e,
                                                   uint32_t loc,
                                                   const char *fmt, ...);
VPRIV VFORMAT(3, 4) void codegen_error_report(CodegenContext *e, uint32_t loc,
                                              const char *fmt, ...);
VPRIV VFORMAT(3, 4) VNORETURN
    void codegen_fatal_report(CodegenContext *e, uint32_t loc, const char *fmt,
                              ...);
/* type.c */
/*
 * What the back end reads of a symbol, in one place (doc/PLAN-cxx-emit.md,
 * U2c): today built from the C builder's cc::Sym, later from the unit's own
 * symbol table.  `index` is the canonical declaration's.  A consumer that
 * reads this and not c->syms[] moves with the table.
 */
struct SymbolInfo {
    uint32_t index;
    const char *name; /* null: unnamed */
    uint32_t name_length;
    uint32_t kind;    /* cc::AstSymbol* */
    uint32_t storage; /* cc::AstStorage* */
    bool local;       /* declared in a function's block scope */
    uint32_t flags;   /* cc::AstSymbolFlag* */
    bool has_body; /* a function with a body, a variable with an initializer */
    uint32_t body; /* its node (0: none) */
    cc::FunctionDefinition definition; /* a function built apart from the AST */
    cc::AstQualifiedType type;
    const cc::RawData *raw;  /* a variable's bytes instead of a body */
    uint32_t location;       /* token of the declaration */
    uint32_t name_id;        /* the interned identifier (0: unnamed) */
    uint32_t typedef_symbol; /* declared with exactly this typedef's type */
    const Attrs *attributes;
    int64_t value;  /* an enumerator's */
    uint32_t align; /* the declared alignment (0: none) */
    /* canonical: the symbol's first declaration (a redeclaration at block
       scope names it), else exactly s */
    static SymbolInfo of(const cc::Context *c, uint32_t s,
                         bool canonical = true);
    /* a function's parameters (symbols) and the location its definition
       starts at (its declaration's: none), whether its body is a node or the
       front end built it apart from the AST */
    uint32_t parameter_count(const cc::Context *c) const
    {
        if (definition.defined)
            return definition.parameter_count;
        if (body)
            return c->nodes[body].aux;
        return 0;
    }
    uint32_t parameter(const cc::Context *c, uint32_t i) const
    {
        if (definition.defined)
            return c->lists[definition.parameters + i];
        return c->lists[c->nodes[body].a + i];
    }
    uint32_t body_location(const cc::Context *c) const
    {
        if (definition.defined)
            return definition.location;
        if (body)
            return c->nodes[body].loc;
        return location;
    }
};
/*
 * A C99 inline definition or GNU extern inline: not emitted (another TU
 * has the definition).
 */
static inline bool codegen_symbol_is_inline_only(const SymbolInfo &y)
{
    if (y.kind != cc::AstSymbolFunction ||
        !(y.flags & cc::AstSymbolFlagDefined) || !y.has_body)
        return false;
    if (y.flags & cc::AstSymbolFlagLinkonce)
        return false; /* a COMDAT definition (MSVC's inline): emitted where used */
    if ((y.flags & cc::AstSymbolFlagGnuInline) &&
        !(y.flags & cc::AstSymbolFlagInlineWithoutExtern))
        return true;
    return (y.flags & cc::AstSymbolFlagInline) &&
           !(y.flags & (cc::AstSymbolFlagGnuInline |
                        cc::AstSymbolFlagExternalDeclaration)) &&
           y.storage != cc::AstStorageExtern &&
           y.storage != cc::AstStorageStatic;
}

inline bool symbol_defined_here(const SymbolInfo &y)
{
    if (!(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    if (y.kind == cc::AstSymbolFunction && !y.has_body)
        return false;
    return !codegen_symbol_is_inline_only(y);
}
VPRIV uint32_t codegen_symbol_canonical(const cc::Context *c, uint32_t s);
/* how many symbols the unit has: the size of every per-symbol array of the
   back end.  The one place that reads the C context's count, so a unit's
   own symbol table replaces it in one step (doc/PLAN-cxx-emit.md U2c) */
static inline uint32_t codegen_symbol_count(const cc::Context *c)
{
    if (c->usyms)
        return c->nusym;
    return c->nsym;
}
/* ... and how many labels, the size of every per-label array */
static inline uint32_t codegen_label_count(const cc::Context *c)
{
    return c->nlabel;
}
VPRIV const Attrs *codegen_symbol_attributes(const cc::Context *c, uint32_t s);
/* the scope symbol's handlers: (type symbol or 0, label) pairs; NULL when s is not a catch scope */
static inline const uint32_t *codegen_catch_scope(cc::Context *c, uint32_t s,
                                                  uint32_t *count)
{
    const Attrs *a = codegen_symbol_attributes(c, s);

    if (!a->catch_count)
        return nullptr;
    *count = a->catch_count;
    return c->lists + a->catch_list + 1; /* [0] is the exception variable */
}

VPRIV uint32_t
codegen_eh_type_index(CodegenContext *e, CodegenEhLsda *l,
                      uint32_t symbol); /* 1-based; catch (...): symbol 0 */
VPRIV void codegen_eh_chain_node(
    CodegenEhChain *k, cc::Context *c,
    uint32_t
        symbol); /* the node (a cleanup variable or a catch scope) added, innermost first */
VPRIV uint32_t
codegen_eh_action(CodegenContext *e, CodegenEhLsda *l,
                  const CodegenEhChain *k); /* a call site's action field */
/* arm64, -fstack-protector*: the guard stored into e->canary_slot, and checked (func.cpp) */
VPRIV void a64_canary_store_emit(CodegenContext *e);
VPRIV void a64_canary_check_emit(CodegenContext *e);
} // namespace codegen
namespace vir
{
struct Function;
struct TargetRegisters;
} // namespace vir
namespace codegen
{
VPRIV uint32_t codegen_eh_vir_action(
    CodegenContext *e, CodegenEhLsda *l, const struct vir::Function *f,
    uint32_t b); /* the action of a VIR landing pad's clauses */
VPRIV void codegen_eh_table_begin(common::Tbuf *b, const CodegenEhLsda *l,
                                  uint32_t id); /* up to the call sites */
VPRIV void codegen_eh_table_end(common::Tbuf *b, cc::Context *c,
                                const CodegenEhLsda *l,
                                uint32_t id); /* after them: actions, types */

/* memcpy/memmove/memset declared by a header (symbol s, na arguments): clang's builtin at -O1 and up (not
 * under -ffreestanding/-fno-builtin[-NAME]).  CC_LIBRARY_KIND_MEMCPY.., or 0 */
static inline int codegen_memory_function_kind(CodegenContext *e, uint32_t s,
                                               int na)
{
    cc::Context *c = e->compile_context;
    const cc::Sym *y = &c->syms[s];

    if (na != 3 || e->unit->options->opt < 1 || e->unit->options->no_builtin ||
        y->sc == cc::AstStorageStatic ||
        !(y->flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, s)->asmname)
        return 0;
    for (uint64_t disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return 0;
    return CODEGEN_IDENTIFIER_IS(y->name, "memcpy") ? cc::CcLibraryKindMemcpy
           : CODEGEN_IDENTIFIER_IS(y->name, "memmove")
               ? cc::CcLibraryKindMemmove
           : CODEGEN_IDENTIFIER_IS(y->name, "memset") ? cc::CcLibraryKindMemset
                                                      : 0;
}
/* -g: ".Lfunc_begin<s>" (x86-64) or ".Lfb<s>", a local label at function s's
 * first byte: the debug information's addresses relocate against it, not against
 * the function's symbol, which a weak or COMDAT definition may take elsewhere */
VPRIV void function_begin_append(const cc::Context *c, common::Tbuf *b,
                                 uint32_t s);
VPRIV void codegen_symbol_name_append(cc::Context *c, common::Tbuf *b,
                                      uint32_t s, const char *prefix = "");
VPRIV bool codegen_symbol_name_is_quoted(cc::Context *c, uint32_t s);
VPRIV void codegen_reference_name_append(cc::Context *c, common::Tbuf *b,
                                         uint32_t r);
VPRIV void codegen_reference_offset_append(cc::Context *c, common::Tbuf *b,
                                           uint32_t r, int64_t off);
/* darwin.c */
VPRIV void a64_darwin_text_translate(common::Tbuf *o, const char *t, size_t tn);
/* print.c */
VPRIV void a64_print_label(common::Tbuf *b, uint32_t fid, uint32_t l);
VPRIV void a64_record_print(cc::Context *c, common::Tbuf *b, const A64Record *i,
                            uint32_t fid, const char *raw);
/* obj.c */
static inline bool codegen_context_is_direct(const CodegenContext *e);
VPRIV size_t codegen_item_open(CodegenContext *e, uint32_t kind);
VPRIV void codegen_item_close(CodegenContext *e, size_t h);
VPRIV void *codegen_item_room_need(CodegenContext *e, size_t n);
VPRIV int a64_function_commit(CodegenCommitContext *R,
                              const CodegenCodeHeader *h);
VPRIV int codegen_commit_fail(CodegenCommitContext *R, const char *msg);
VPRIV uint32_t codegen_commit_symbol_find(CodegenCommitContext *R,
                                          uint32_t ref);
VPRIV bool x64_record_object_prepare(CodegenContext *e, const Record *i,
                                     Record *out);
VPRIV int x64_function_commit(CodegenCommitContext *R, const char *p, size_t n);
VPRIV int codegen_commit_chunk(CodegenCommitContext *R, const char *p,
                               size_t n);
/* label.c */
static inline A64Record *a64_record_emit(CodegenContext *e, int op);
static inline void a64_record_emit_three_registers(CodegenContext *e, int op,
                                                   int x, int rd, int rn,
                                                   int rm);
static inline void a64_record_emit_three_registers_shifted(
    CodegenContext *e, int op, int x, int rd, int rn, int rm, int kind, int sh);
static inline void a64_record_emit_four_registers(CodegenContext *e, int op,
                                                  int x, int rd, int rn, int rm,
                                                  int ra);
static inline void a64_record_emit_immediate(CodegenContext *e, int op, int x,
                                             int rd, int rn, int64_t imm);
static inline void a64_record_emit_bitfield(CodegenContext *e, int op, int x,
                                            int rd, int rn, int immr, int imms);
static inline void a64_record_emit_move_immediate(CodegenContext *e, int x,
                                                  int rd, int64_t v);
static inline void a64_record_emit_move(CodegenContext *e, int x, int rd,
                                        int rn);
static inline void a64_record_emit_condition_set(CodegenContext *e, int rd,
                                                 int cond);
static inline int a64_record_condition_set_last(CodegenContext *e,
                                                const CodegenValue *v);
static inline void a64_record_emit_memory(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int base,
                                          int64_t off);
static inline void a64_record_emit_symbol(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int rn, uint32_t ref,
                                          int64_t off);
VPRIV uint32_t a64_label_new(CodegenContext *e);
VPRIV void a64_label_edge_add(CodegenContext *e, uint32_t l);
VPRIV void deflabel(CodegenContext *e, uint32_t l);
VPRIV void deflabel_loop(CodegenContext *e, uint32_t l, bool forced);
VPRIV void a64_label_define_forced(CodegenContext *e, uint32_t l);
/* builtin.c: atomics, LSE or ldaxr/stlxr loops */
VPRIV void a64_jump_emit(CodegenContext *e, uint32_t l);
VPRIV void a64_branch_condition_emit(CodegenContext *e, int cond, uint32_t l);
VPRIV void a64_branch_compare_zero_emit(CodegenContext *e, bool nz, int x,
                                        int r, uint32_t l);
VPRIV void a64_branch_test_bit_emit(CodegenContext *e, bool nz, int r, int bit,
                                    uint32_t l);
VPRIV uint32_t a64_record_word_count(const A64Record *i);
/* value.c */
VPRIV int treg(CodegenContext *e);
VPRIV void tfree(CodegenContext *e, int r);
VPRIV void val_free(CodegenContext *e, const CodegenValue *v);
VPRIV int64_t a64_frame_slot_allocate(CodegenContext *e, uint64_t size,
                                      uint32_t align);
VPRIV void a64_record_slot_tag(CodegenContext *e, A64Record *i, int64_t off,
                               int64_t len);
static inline CodegenValue codegen_value_constant(I128 i);
static inline CodegenValue codegen_value_register(int r);
static inline CodegenValue codegen_value_address(uint32_t ref, I128 off);
static inline CodegenValue codegen_value_none();
VPRIV void a64_reference_address_emit(CodegenContext *e, int rd, uint32_t ref,
                                      int64_t off);
VPRIV int toreg(CodegenContext *e, CodegenValue *v);
VPRIV void toreg2(CodegenContext *e, CodegenValue *v, bool sgn);
VPRIV int a64_lvalue_base_register(CodegenContext *e, const CodegenLvalue *l,
                                   int64_t *off, int size);
VPRIV int a64_size_log2(uint64_t n);
VPRIV void a64_lvalue_load(CodegenContext *e, int rd, const CodegenLvalue *l,
                           int n, int ext);
VPRIV void a64_lvalue_store(CodegenContext *e, int rs, const CodegenLvalue *l,
                            int64_t extra, int n);
VPRIV CodegenValue laddr(CodegenContext *e, CodegenLvalue *l);
VPRIV void copy_mem(CodegenContext *e, int dst, int src, uint64_t n);
/* abi.c */
VPRIV int a64_abi_hfa_classify(cc::Context *c, cc::AstQualifiedType t, int *n);
VPRIV int a64_abi_hfa_float_classify(cc::Context *c, cc::AstQualifiedType t,
                                     int *n);
VPRIV uint32_t a64_abi_type_alignment(cc::Context *c, cc::AstQualifiedType t);
VPRIV void a64_abi_temporaries_spill(CodegenContext *e, A64AbiSpill *s);
VPRIV void a64_abi_temporaries_restore(CodegenContext *e, const A64AbiSpill *s);
VPRIV void a64_call_memory_function_emit(CodegenContext *e, int fn, int a0,
                                         int a1, int a2, int64_t n);
VPRIV void a64_function_finish(
    CodegenContext *e,
    uint32_t
        s); /* arch/a64/codegen/func.cpp: optimise, lay out and print the records */
VPRIV bool codegen_symbol_needs_got(cc::Context *c, uint32_t ref);
VPRIV int codegen_symbol_visibility(
    cc::Context *c, uint32_t s); /* STV_*: attribute, pragma, -fvisibility= */
enum { Win64Imp = 1, Win64Refptr };
VPRIV int sym_win64_indirect(
    cc::Context *c,
    uint32_t ref); /* Windows: __imp_NAME, .refptr.NAME or direct (0) */
/* bind.c */
static inline int64_t codegen_compound_literal_keep(const CodegenContext *e,
                                                    int64_t mark);
static inline int X(cc::Context *c, cc::AstQualifiedType t);
static inline void codegen_log_append(CodegenContext *e, uint32_t tag,
                                      uint32_t v);
VPRIV void codegen_reference_note(CodegenContext *e, uint32_t ref);
VPRIV void codegen_reference_claim(CodegenContext *e, uint32_t ref);
VPRIV int regvar_reg(cc::Context *c, uint32_t s);
VPRIV uint32_t codegen_symbol_alignment(cc::Context *c, uint32_t s);
VPRIV bool codegen_symbol_is_local_variable(cc::Context *c, uint32_t s);
/* lval.c */
VPRIV bool codegen_type_is_pointer_to_vla(cc::Context *c,
                                          cc::AstQualifiedType ptr);
VPRIV CodegenValue load(CodegenContext *e, CodegenLvalue *l,
                        cc::AstQualifiedType t);
VPRIV bool is_atomic_lv(CodegenContext *e, const CodegenLvalue *l,
                        cc::AstQualifiedType t);
VPRIV int atomic_sz(CodegenContext *e, cc::AstQualifiedType t);
VPRIV int atomic_addr(CodegenContext *e, CodegenLvalue *l, bool *own);
VPRIV void store(CodegenContext *e, CodegenLvalue *l, cc::AstQualifiedType t,
                 CodegenValue *v);
/* arith.c */
VPRIV void extend(CodegenContext *e, int rd, int rs, int from, bool sgn);
VPRIV void opt_function(CodegenContext *e);
/* arch/a64/codegen/unreachable.cpp */
VPRIV void a64_unreachable_remove(CodegenContext *e);
enum { OpfAll = 1, OpfCall = 2, OpfFrame = 4 };
VPRIV uint64_t a64_registers_used(CodegenContext *e, unsigned *fl);
VPRIV bool a64_function_is_frameless(CodegenContext *e, uint32_t n);
/* Pure control proofs: bounded shared walk, no committed target instructions. */
VPRIV bool em_const_strcmp(cc::Context *c, uint32_t n, I128 *value);
VPRIV int em_const_truth(CodegenContext *e, uint32_t n,
                         int (*constant_p)(CodegenContext *, uint32_t));
/* fp.c */
static inline void a64_record_emit_word(CodegenContext *e, uint32_t w);
VPRIV int fpk(CodegenContext *e, cc::AstQualifiedType t);
static inline uint32_t a64_word_fmov_to_vector(int d, int vr, int r);
static inline uint32_t a64_word_fmov_from_vector(int d, int r, int vr);
static inline uint32_t a64_word_fmov_high_to_vector(int vr, int r);
static inline uint32_t a64_word_fmov_high_from_vector(int r, int vr);
VPRIV void vr_store(CodegenContext *e, int sz, int vr, int base, int64_t off);
VPRIV I128 ld_of_d(double x);
/* arith.c */
VPRIV CodegenValue a64_sdivpow2(CodegenContext *e, CodegenValue a,
                                const EmSdivpow2Recipe *r);
VPRIV bool a64_mulconst(CodegenContext *e, cc::AstQualifiedType ty, int r,
                        I128 rhs);
VPRIV void shift_imm(CodegenContext *e, int op, int x, int rd, int rn, int k);
VPRIV CodegenValue arith(CodegenContext *e, int op, cc::AstQualifiedType ty,
                         CodegenValue a, CodegenValue b);
/* call.c */
VPRIV void codegen_function_prepass_request(CodegenContext *e, uint32_t s);
VPRIV bool codegen_inline_object_size(CodegenContext *e, uint32_t fn,
                                      uint32_t call, uint32_t pointer,
                                      uint32_t mode, I128 *size);
VPRIV uint32_t codegen_call_direct_callee(cc::Context *c, uint32_t fn,
                                          uint32_t *ref);
/* builtin.c */
VPRIV uint32_t codegen_expression_casts_strip(cc::Context *c, uint32_t n);
VPRIV bool codegen_expression_has_side_effects(cc::Context *c, uint32_t n);
/* expr.c */
/* cond.c */
VPRIV int codegen_condition_fold(CodegenContext *e, uint32_t n);
/* known-bits.c */
VPRIV bool codegen_constraint_immediate_fits(int ch, I128 v);
VPRIV void codegen_expression_known_bits(CodegenContext *e, uint32_t n,
                                         uint64_t *k, uint64_t *v);
/* stmt.c */
/* arch/a64/codegen/eh.cpp: exceptions in the direct emitter */
VPRIV void a64_eh_call_end(CodegenContext *e, uint32_t site);
VPRIV bool a64_eh_wanted(const CodegenContext *e);
VPRIV void a64_eh_table(CodegenContext *e, common::Tbuf *b, uint32_t s);
VPRIV uint32_t
a64_eh_pad_node(CodegenContext *e, uint32_t label,
                uint32_t action); /* VIR: the node of a landing pad's label */
VPRIV uint32_t a64_eh_site_begin(CodegenContext *e, uint32_t node);
/* codegen/vir/lower-memory.cpp: the locals moved to the VIR slots' offsets */
VPRIV void virbuild_debug_locals_place(CodegenContext *e,
                                       const int64_t *offsets);
/* codegen/vir/lower-memory.cpp: the VIR slots' frame offsets, slots with disjoint lifetimes sharing one */
VPRIV uint32_t virbuild_slot_count(const CodegenContext *e);
void virbuild_slots_place(CodegenContext *e, vir::Function *f, int64_t *offsets,
                          int64_t (*allocate)(CodegenContext *e, uint64_t size,
                                              uint32_t align));
/* debug-frame.cpp: -g -O0, the locals of the function being emitted: one given the walker's
   frame offset; the lowering's offset of record index (-1: none); and the finished frame, each
   local at its offset + delta from frame_register */
/* the function's blocks: forgotten when it starts; statement n entered (a
   block that is not the body opens one), returning what leave restores */
/* the context's -g buffers */
VPRIV void codegen_debug_context_free(CodegenContext *e);
VPRIV void codegen_debug_function_begin(CodegenContext *e);
VPRIV void debug_prebuilt_locals(CodegenContext *e, uint32_t function);
VPRIV void codegen_debug_scope_open(CodegenContext *e);
VPRIV void codegen_debug_position_add(CodegenContext *e, uint32_t location);
VPRIV uint32_t codegen_debug_statement_enter(CodegenContext *e, uint32_t n,
                                             uint32_t function);
VPRIV void codegen_debug_statement_leave(CodegenContext *e, uint32_t scope);
/* line row `row` of function as .loc, with its label where blocks need one;
   and after the whole function: the rows each block spans */
VPRIV void codegen_debug_row_append(CodegenContext *e, common::Tbuf *b,
                                    uint32_t function, uint32_t row);
VPRIV void codegen_debug_scopes_store(CodegenContext *e, uint32_t function);
/* -g: entering an inlined call of function at call_location; returns the
   call it is in, for debug_inline_leave */
VPRIV uint32_t debug_inline_enter(CodegenContext *e, uint32_t function,
                                  uint32_t call_location);
VPRIV void debug_inline_leave(CodegenContext *e, uint32_t outer);
/* the location id an instruction made now carries (the inlined call too) */
VPRIV uint32_t debug_location_encode(CodegenContext *e, uint32_t location);
/* a location id's source location; the inlined call it is in, 0 none */
VPRIV uint32_t debug_location_decode(const CodegenContext *e,
                                     uint32_t *location);
VPRIV void codegen_debug_local_add(CodegenContext *e, uint32_t s,
                                   int64_t offset, bool is_placed,
                                   bool is_indirect);
VPRIV void codegen_debug_frame_store(CodegenContext *e, uint32_t function,
                                     int frame_register, int64_t delta,
                                     int incoming_register);
/* D5d: the VIR builder's variables of the locals block `scope` declares have no value from
   here on (the walker leaves the block) */
VPRIV void debug_scope_values_end(CodegenContext *e, uint32_t scope);
/* D5d: local `local` (an index of e->debug_locals) was declared here: from here on it is in its
   slot, unless it is a VIR builder's variable */
VPRIV void debug_local_declared(CodegenContext *e, uint32_t local);
/* D5d: local s, declared here, is the constant value and is stored nowhere */
VPRIV void debug_local_constant(CodegenContext *e, uint32_t s, int64_t value,
                                bool wide);
/* D5d: a range for the frame (codegen_debug_frame_store takes them) */
VPRIV void debug_range_add(CodegenContext *e, const codegen::DebugRange &r);
/* debug-unit.cpp: -g's compile unit, after the code */
VPRIV void codegen_debug_unit_append(cc::Context *c, common::Tbuf *tail,
                                     const CodegenChunk *chunks,
                                     uint32_t chunk_count,
                                     CodegenDebugFrame *const *frames,
                                     codegen::DebugInlineTree *const *inlines);
VPRIV void codegen_string_quote_append(common::Tbuf *b, const char *s);
VPRIV bool codegen_debug_location_get(CodegenContext *e, uint32_t loc,
                                      uint32_t *file, uint32_t *line,
                                      uint32_t *col);
VPRIV void codegen_debug_row_add(
    CodegenContext *e,
    uint32_t loc); /* -g: a line-table row at the next record */
VPRIV void codegen_debug_rows_remap(CodegenContext *e, uint32_t *j, uint32_t k,
                                    uint32_t n);
/* D5d: a mark (a label, no line) with id `id` at record record_index */
VPRIV void debug_mark_add(CodegenContext *e, uint32_t record_index,
                          uint32_t id);
/* whether the printer writes row r: a line row, the last line row at its record */
VPRIV bool debug_row_is_printed(const CodegenContext *e, uint32_t r);
/* the rows at record k from *row on (k UINT32_MAX: all that are left), as the printer
   writes them before that record */
VPRIV void debug_rows_append(CodegenContext *e, common::Tbuf *b,
                             uint32_t function, uint32_t *row, uint32_t k);
/* record k was deleted and the later ones moved down by one: the rows after it follow */
VPRIV void debug_rows_record_delete(CodegenContext *e, uint32_t k);
/* asm.c */
enum {
    A64AsmOperandRegister,
    A64AsmOperandImmediate,
    A64AsmOperandMemory,
    A64AsmOperandZero,
    A64AsmOperandVectorRegister,
    /* VIR's asm goto: the address of the slot an output's register is
       stored to on every way out (codegen/vir/lower-asm.cpp) */
    A64AsmOperandOutputSlot,
    A64AsmOperandSve, /* VIR: an SVE value's address; z/p in the descriptor */
    A64AsmOperandX87, /* VIR, x86-64: an x87 operand's address ("t", "u") */
    A64AsmOperandPair /* VIR, x86-64: a 16-byte "A" operand's address (rdx:rax) */
};
struct A64AsmOperand {
    uint8_t kind, register_number, fixed, is_output, is_input_output, is_wide;
    CodegenValue value; /* A64_ASM_OPERAND_IMMEDIATE: the constant / address */
    CodegenLvalue lvalue; /* outputs: where the result goes */
    cc::AstQualifiedType type;
    uint32_t name;
};
VPRIV void a64_asm_template_append(CodegenContext *e, common::Tbuf *rb,
                                   const AstAsmStatement *a, uint32_t loc,
                                   const A64AsmOperand *op,
                                   const uint32_t *labels);
/* func.c */
VPRIV void codegen_chunk_add(CodegenContext *e, uint64_t key, size_t start);
VPRIV void codegen_symbol_header_append(CodegenContext *e, common::Tbuf *b,
                                        uint32_t s, bool fn, const char *defsec,
                                        uint32_t align);
VPRIV void codegen_constructor_entry_append(cc::Context *c, common::Tbuf *b,
                                            uint32_t s, bool fini);
/* data.c */
VPRIV void codegen_data_object_emit(CodegenContext *e, uint32_t s);
VPRIV void codegen_string_literal_emit(CodegenContext *e, uint32_t i);
/* the walker's ecx_free per lowering (codegen/walk/statement.cpp) */
VPRIV void
virbuild_ecx_free(CodegenContext *e); /* codegen/vir/lower-call.cpp */
VPRIV bool x64_vir_function_lower(CodegenContext *e, uint32_t s,
                                  const char **why);
VPRIV bool a64_vir_function_lower(
    CodegenContext *e, uint32_t s,
    const char **why); /* codegen/vir/a64.c: the built VIR as arm64 records */
/* data, not a function: a declaration without extern would
   be a tentative definition in every file that includes this header */
extern const VirbuildFailureInfo virbuild_failure_table[VirbuildFailureCount];

VPRIV void virbuild_statistics_print(
    CodegenUnit
        *E); /* -fvir-stats: one line of totals, one per reason (stderr) */
VPRIV void virbuild_function_compile(CodegenContext *e, uint32_t s);
VPRIV bool virbuild_allocation_check(CodegenContext *e, vir::Function *f,
                                     const vir::TargetRegisters *registers,
                                     bool returns_twice);
VPRIV bool virbuild_function_try(
    CodegenContext *e,
    uint32_t
        s); /* codegen/vir/: s through VIR (-O2: cc_options.optimize.vir); false: emit it as before */
VPRIV void virbuild_pass_switch_read(
    VirbuildPassSwitch *w, const char *items,
    const char *
        dump_after); /* -fvir-passes=ITEMS, -fvir-dump-after=PASS[@F] (NULL: none) */
VPRIV void virbuild_walk_context_free(CodegenContext *e);
VPRIV void x64_context_free(CodegenContext *e);
/* prepass.c */
VPRIV bool codegen_expression_is_constant_index(cc::Context *c, uint32_t n);
VPRIV uint32_t codegen_expression_constant_index(cc::Context *c, uint32_t n);
VPRIV bool codegen_target_supports_sve(cc::Context *c);
VPRIV bool codegen_target_supports_bitint(cc::Context *c);
VPRIV void codegen_function_walk_ensure(CodegenUnit *E, cc::Context *c,
                                        uint32_t s);
VPRIV uint8_t *codegen_function_once_flags(cc::Context *c);
#ifndef WALK_INLINE_ONCE_MAX
#define WALK_INLINE_ONCE_MAX                                                   \
    4000 /* under VIR: a static function with one call */
#endif
#ifndef WALK_INLINE_VIR_MAX
#define WALK_INLINE_VIR_MAX                                                    \
    150 /* under VIR: AST nodes of a callee with what it inlines (codegen_inline_size) */
#endif
#ifndef WALK_INLINE_VIR_OUTSIDE_LOOP_MAX
#define WALK_INLINE_VIR_OUTSIDE_LOOP_MAX                                       \
    40 /* ... where the call is in no loop and the callee is not `inline` or a template */
#endif
#ifndef WALK_INLINE_CONSTANT_FACTOR
#define WALK_INLINE_CONSTANT_FACTOR 4
#endif
VPRIV void codegen_inline_sizes_init(
    CodegenUnit *E, cc::Context *c,
    void *
        edge_space); /* before the workers: VIR's inlining sizes, on first use */
VPRIV void codegen_inline_sizes_free(CodegenUnit *E);
VPRIV uint32_t
codegen_inline_size(CodegenUnit *E, cc::Context *c,
                    uint32_t s); /* s's AST nodes with the callees it inlines */
VPRIV uint32_t codegen_recursion_group(
    CodegenUnit *E, cc::Context *c,
    uint32_t s); /* equal for the functions of one recursion group */
VPRIV bool codegen_inline_has_constant_argument(const CodegenUnit *E,
                                                cc::Context *c, uint32_t callee,
                                                uint32_t call);
VPRIV bool virbuild_asm_is_crc32q(cc::Context *c, const AstAsmStatement *a);
VPRIV bool codegen_statement_is_tiny(cc::Context *c, uint32_t n, bool vir);
VPRIV bool codegen_inline_is_candidate(CodegenUnit *E, cc::Context *c,
                                       uint32_t s);
/* bytes of a callee's own locals: a larger frame stays a call */
inline constexpr uint64_t inline_frame_max = 16384;
VPRIV bool inline_frame_too_large(CodegenUnit *E, cc::Context *c, uint32_t s);
/* VIR could inline a call to s (size aside) */ /* per function: 1 when its one reference in the TU is a direct call */
/* tu.c */
VPRIV void codegen_work_enqueue(CodegenUnit *E, uint32_t item);

/* ---------------- types (the few predicates the emitter needs) ---------------- */

static inline cc::AstQualifiedType codegen_type_primitive(int k)
{
    return AST_QUALIFIED_TYPE(k, 0);
}
static inline bool codegen_kind_is_integer(int k)
{
    return (k >= cc::AstTypeBool && k <= cc::AstTypeUint128) ||
           k == cc::AstTypeBitint || k == cc::AstTypeUnsignedBitint ||
           k == cc::AstTypeEnum;
}
static inline bool codegen_type_is_bitint_big(codegen::TypeView c,
                                              cc::AstQualifiedType t)
{
    int k = KIND(c, t);
    return k == cc::AstTypeBitint || k == cc::AstTypeUnsignedBitint;
}
static inline bool codegen_type_is_integer(codegen::TypeView c,
                                           cc::AstQualifiedType t)
{
    return codegen_kind_is_integer(KIND(c, t));
}
static inline bool codegen_type_is_bitint(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    return ((KIND(c, t) >= cc::AstTypeChar &&
             KIND(c, t) <= cc::AstTypeUint128) ||
            codegen_type_is_bitint_big(c, t)) &&
           !(T(c, t)->flags & cc::AstTypeFlagAtomic) && T(c, t)->n;
}
static inline bool codegen_type_is_pointer(codegen::TypeView c,
                                           cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypePointer;
}
static inline bool codegen_type_is_float(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    int k = KIND(c, t);
    return k >= cc::AstTypeBfloat16 && k <= cc::AstTypeFloat128;
}
static inline bool codegen_type_is_record(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    int k = KIND(c, t);
    return k == cc::AstTypeStruct || k == cc::AstTypeUnion;
}
static inline bool codegen_type_is_array(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypeArray;
}
static inline bool codegen_type_is_function(codegen::TypeView c,
                                            cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypeFunction;
}
static inline bool codegen_type_is_void(codegen::TypeView c,
                                        cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypeVoid;
}
static inline bool codegen_type_is_vector(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypeVector;
}
static inline bool codegen_type_is_bool_vector(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_vector(c, t) &&
           KIND(c, T(c, t)->base) == cc::AstTypeBool;
}
/* passed and returned like a record (vcc's own convention for vectors) */
static inline bool codegen_type_is_record_like(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) || codegen_type_is_vector(c, t) ||
           codegen_type_is_bitint_big(c, t);
}
/* an SVE sizeless value: address-valued, in a frame slot of the largest vector length (a predicate's is 32 bytes) */
static inline bool codegen_type_is_sve(codegen::TypeView c,
                                       cc::AstQualifiedType t)
{
    return KIND(c, t) == cc::AstTypeSveBuiltin;
}
static inline bool codegen_type_is_sve_predicate(codegen::TypeView c,
                                                 cc::AstQualifiedType t)
{
    return codegen_type_is_sve(c, t) && T(c, t)->size == 32;
}
static inline bool codegen_type_is_aggregate(codegen::TypeView c,
                                             cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) || codegen_type_is_array(c, t) ||
           codegen_type_is_vector(c, t) || codegen_type_is_sve(c, t) ||
           codegen_type_is_bitint_big(c, t);
}
static inline uint64_t codegen_type_size(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    return T(c, t)->size;
}

/* Apple arm64: an integer under 4 bytes in a register is extended to 32 bits by its producer */
static inline bool codegen_type_is_darwin_narrow(cc::Context *c,
                                                 cc::AstQualifiedType t)
{
    return CODEGEN_IS_DARWIN(c) && T(c, t)->size < 4 &&
           codegen_type_is_integer(c, t);
}

/* a VLA somewhere in t's pointer/array chain (int a[n], int (*p)[n][4]) */
static inline bool codegen_type_is_variably_modified(codegen::TypeView c,
                                                     cc::AstQualifiedType t)
{
    for (;;) {
        const cc::Ctype *a = T(c, t);

        if (a->kind == cc::AstTypeArray && (a->flags & cc::AstTypeFlagVla))
            return true;
        if (a->kind != cc::AstTypeArray && a->kind != cc::AstTypePointer)
            return false;
        t = a->base;
    }
}
static inline uint32_t codegen_type_alignment(codegen::TypeView c,
                                              cc::AstQualifiedType t)
{
    return T(c, t)->align;
}
static inline bool codegen_type_is_signed(cc::Context *c,
                                          cc::AstQualifiedType t)
{
    return cc::cc_is_signed(c, t);
}
/* long double: binary128, kept as its bits in a register pair (arithmetic: the __*tf* helpers) */
static inline bool codegen_type_is_long_double(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_float(c, t) && codegen_type_size(c, t) == 16;
}
static inline bool codegen_type_is_wide(codegen::TypeView c,
                                        cc::AstQualifiedType t)
{
    return (codegen_type_is_integer(c, t) || codegen_type_is_float(c, t)) &&
           codegen_type_size(c, t) == 16;
}

static inline bool codegen_context_is_direct(const CodegenContext *e)
{
    return e->unit->options->emit == 2 && !e->unit->object_text;
}

/* ---------------- values ---------------- */

static inline CodegenValue codegen_value_constant(I128 i)
{
    CodegenValue v = {.kind = CodegenValueConstant, .integer = i};
    return v;
}
static inline CodegenValue codegen_value_register(int r)
{
    CodegenValue v = {.kind = CodegenValueRegister,
                      .register_number = static_cast<uint8_t>(r)};
    return v;
}
static inline CodegenValue codegen_value_address(uint32_t ref, I128 off)
{
    CodegenValue v = {
        .kind = CodegenValueAddress, .reference = ref, .integer = off};
    return v;
}
/* an undefined weak symbol's address may be 0: a register, never a CODEGEN_VALUE_ADDRESS (which every fold takes as nonzero) */
static inline bool codegen_reference_is_weak(const cc::Context *c, uint32_t ref)
{
    const cc::Sym *y = &c->syms[CODEGEN_REFERENCE_INDEX(ref)];

    return CODEGEN_REFERENCE_KIND(ref) == CodegenReferenceSymbol &&
           (y->flags & cc::AstSymbolFlagWeak) &&
           !(y->kind == cc::AstSymbolFunction
                 ? (y->flags & cc::AstSymbolFlagDefined) &&
                       (y->body || y->definition.defined)
                 : (y->flags &
                    (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)));
}
static inline CodegenValue codegen_value_none()
{
    CodegenValue v = {.kind = CodegenValueNone};
    return v;
}

/* a statement's temporaries end with it; compound literals live on to the end of their block */
static inline int64_t codegen_compound_literal_keep(const CodegenContext *e,
                                                    int64_t mark)
{
    if (mark > e->compound_literal_top) {
        return mark;
    }
    return e->compound_literal_top;
}

static inline int X(cc::Context *c, cc::AstQualifiedType t)
{
    if (codegen_type_size(c, t) == 8 || codegen_type_is_pointer(c, t) ||
        codegen_type_is_function(c, t)) {
        return 1;
    }
    return 0;
}
static inline void codegen_log_append(CodegenContext *e, uint32_t tag,
                                      uint32_t v)
{
    if (e->round_log_count + 2 > CODEGEN_LOG_CAPACITY) [[unlikely]] {
        common::job_fail("emit log full");
    }
    e->round_log[e->round_log_count++] = tag;
    e->round_log[e->round_log_count++] = v;
}

} // namespace codegen
#include "../arch/a64/codegen/a64-internal.h"
#include "common/fail.h"
#endif
