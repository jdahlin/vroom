module;

// (the standard library headers that the ones below include: [using.headers]/3)
#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <errno.h>
#include <initializer_list>
#include <limits.h>
#include <limits>
#include <optional>
#include <setjmp.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include <time.h>
#include <type_traits>
#include <utility>

module codegen:internal;

extern "C++" {
// (what the files share of vcc's: an importer of the partition sees the names, not the macros)
#include "vir/all.h"
#include "common/attributes.h"
#include "codegen/x86-stencil.h"
#include "port/sync.h"
#include "common/span.h"
#include "frontend/cplusplus/c/unit.h"
#include "frontend/cplusplus/c/constant-operations.h"
#include "codegen/emit.h"
#include "as/as.h"
#include "obj/obj.h"
#include "port/job-regions.h"
#include "common/text-buffer.h"
#include "common/vector.h"
#include "port/intern.h"
#include "common/indexed-table.h"
#include "common/fail.h"
#include "common/literal.h"
#include "common/keep-extremum.h"
#include "common/hash-table.h"
#include "common/scratch.h"
#include "port/jump.h"
#include "arch/wasm/features.h"
#include "arch/a64/a64.h"
#include "common/softfloat.h"
#include "common/bytes.h"
#include "common/format.h"
#include "common/startup.h"
#include "port/cpu.h"
#include "port/buffer-regions.h"
#include "arch/wasm/vector-operators.h"
#include "port/reserve.h"
#include "common/leb128.h"
#include "common/dwarf.h"
#include "arch/x64/x86-builtins.h"
#include "frontend/x86-instructions.h"
#include "frontend/x86-stencil-names.h"
#include "common/scoped-cleanup.h"
#include "frontend/cplusplus/c/ast-builder.h"
#include "common/hash.h"
#include "codegen/initializer-section.h"
#include "port/clock.h"
#include "arch/wasm/as/wasmas.h"
#include "port/path.h"
#include "port/phase-times.h"
#include "port/memory.h"
#include "port/fd.h"
#include "common/buffer.h"
#include "port/task.h"
#include "port/performance-counters.h"
#include "common/int128.h"
#include "codegen/lane-operations.h"
#include "codegen/pass-order.h"
#include "common/checked-arithmetic.h"
#include "common/nonzero-or.h"
#include "port/stack-guard.h"
#include "codegen/gen.h"
#include "common/record-stream.h"
#include "common/zero-squeeze.h"
#include "codegen/link-exports.h"
#include "codegen/link-unit.h"

/*
 * internal.cppm: the code generator's shared header: the emitter's types (the unit-wide `emitter`, the
 * per-function `ecx`, values, bindings, the item stream of the object backend), the helpers every
 * backend uses (types, symbols, references, constant folding, the optimizer helpers of opt/), and the
 * prototypes of the files in codegen/.  arm64's a64impl.h is included at its end.
 *
 * Every file of the code generator compiles alone; a shared function is (extern).
 * A function here is called from many threads, one ecx each: the emitter's unit-wide tables are
 * shared and either immutable after the prepass, atomic, or under a named mutex (emu, cmu, dmu);
 * everything else of a function lives in its ecx.  The comment below is the design of the direct
 * arm64 emitter; the shared walker (walk/) and VIR (codegen/vir/) reuse its helpers and tables.
 */
/*
 * vcc code generator: arm64 (AAPCS64, Linux ELF) straight from frontend/cplusplus/c/'s AST.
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


#include "identifier-equal.h"


/* Exact allocation/cell analysis shared by machine-record optimizers. */
#include "rec/slots.h"
namespace codegen
{

/* what the type predicates read: the unit's type table, from a context (the C front end's) or
   a table alone */
struct TypeView {
    const cc::AstTypeTable &types;
    TypeView(const cc::Unit *c) : types(c->types)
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

/* node i of the unit */
inline cc::Node *ast_node(cc::Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
inline const cc::Node *ast_node(const cc::Unit *c, uint32_t i)
{
    return &c->nodes[i];
}
/* the type t without its qualifiers, and its kind */
inline const auto *ast_type(TypeView c, cc::AstQualifiedType t)
{
    return &c->types.ty[cc::ast_type_index(t)];
}
inline auto ast_type_kind(TypeView c, cc::AstQualifiedType t)
{
    return c->types.ty[cc::ast_type_index(t)].kind;
}
/* Apple arm64 (Mach-O): '_' names, GOT for symbols outside the TU, variadic
 * arguments on the stack, va_list a char *, stack arguments packed */
inline bool target_is_darwin(const cc::Unit *c)
{
    return c->o->target == pp::PpDarwin;
}
/* the x86-64 CPU: codegen/walk/ and arch/x64/codegen/ generate the functions, for
 * x86-64 Linux and Windows x64 */
inline bool target_is_x64(const cc::Unit *c)
{
    return pp::target_is_x86_64(c->o->target);
}
/* Windows x64 (MinGW-w64, PLAN-win64.md): the OS branches (COFF, SEH unwind directives, the
 * Microsoft calling convention, LLP64) */
inline bool target_is_win64(const cc::Unit *c)
{
    return c->o->target == pp::PpWin64;
}
/* Windows, either CPU: what is the OS's and not the CPU's (COFF, LLP64, the
 * CRT's tables); the calling convention and frames of the two differ */
inline bool target_is_windows(const cc::Unit *c)
{
    return pp::target_is_windows(c->o->target);
}
/* Windows on arm64 (doc/PLAN-win-arm64.md): AAPCS64 with variadic arguments
 * in the general registers and on the stack, x18 the TEB's */
inline bool target_is_winarm64(const cc::Unit *c)
{
    return c->o->target == pp::PpWinArm64;
}
/* WebAssembly, either width (doc/PLAN-wasm.md): arch/wasm/vir/ lowers VIR to
 * the assembler's text; where the walker asks "not x86-64" it gets arm64's
 * answers unless this is asked first */
inline bool target_is_wasm(const cc::Unit *c)
{
    return pp::target_is_wasm(c->o->target);
}
/* data as .long and .quad (arm64's assemblers read .word and .xword) */
inline bool has_gnu_directives(const cc::Unit *c)
{
    return target_is_x64(c) || target_is_wasm(c);
}
/* -g's DWARF version: -gdwarf-N, else clang's default (MinGW 4, else 5); below 5 the main file is .file 1 */
inline int dwarf_version(const cc::Unit *c)
{
    if (c->o->dbg_version)
        return c->o->dbg_version;
    return target_is_windows(c) ? 4 : 5;
}

/*
 * Whether the symbol's definition is in this TU's object: a defined or
 * tentative variable, a function with a body that is emitted.  An inline-only
 * definition (GNU extern inline: glibc's <ctype.h> islower when optimizing)
 * is a declaration here, as clang's available_externally: default
 * visibility, its address through the GOT under -fPIE and -fPIC.
 */
/* a symbol offset the relocation itself can carry: ELF RELA 32 bits here, a
 * Mach-O ARM64_RELOC_ADDEND 24 bits signed, arm64 COFF the 21 bits of adrp's
 * own field (clang adds the rest in code) */
constexpr int64_t codegen_symbol_offset_bits(bool darwin, bool windows_arm64)
{
    if (darwin)
        return 24;
    if (windows_arm64)
        return 21;
    return 32;
}
inline bool symbol_offset_fits(const cc::Unit *c, int64_t offset)
{
    const int64_t above = offset >> (codegen_symbol_offset_bits(target_is_darwin(c), target_is_winarm64(c)) - 1);
    return above == 0 || above == -1;
}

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
    /* x86-64: a thread-local's address, local-exec (its offset from the thread pointer is known at
       link time) and initial-exec (it is in the GOT) */
    CodegenReferenceTlsLe = 5,
    CodegenReferenceTlsIe = 7,
    /* an x86-64 record's: its memory operand is in %fs, off its base register */
    CodegenReferenceThread = 6,
    /* VIR x86-64, general dynamic: the callee of a call that returns the
       variable's address (__tls_get_addr through the TLSGD sequence) */
    CodegenReferenceTlsGd = 8
};
constexpr uint32_t reference_make(uint32_t kind, uint32_t index)
{
    return kind << 28 | index;
}
constexpr uint32_t reference_kind(uint32_t reference)
{
    return reference >> 28;
}
constexpr uint32_t reference_index(uint32_t reference)
{
    return reference & 0x0fffffffu;
}

/* ---------------- emitter state ---------------- */

struct CodegenChunk {
    uint64_t key; /* output order */
    const char *text;
    size_t length;
    const uint32_t *
        log; /* the item's log (ecx.rlog): what a later round needs to reuse it */
    uint32_t log_count;
    uint32_t hack_next; /* the same item's next chunk + 1 */
    bool hack_committed;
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
    CodegenNodeHasCleanup = 64,
    /* a function's body: what it is depends on its arguments as the source has them
       (__builtin_constant_p, an asm's immediate operand, a call of an error() function), or it calls
       one of which that is true and which is small enough for the walker to inline */
    CodegenNodeNeedsSource = 128
}; /* per node: statement contains a label or case */

struct CodegenCallEdge {
    uint32_t callee, call;
};

/* Tarjan's numbering, kept across the searches of VIR's inlining sizes (prepass.c) */
struct CodegenInlineSearchState {
    uint32_t *index, *low, *stack, *calls, *next, count;
    uint8_t *on_stack;
    bool running; /* true to one that takes the mutex: the last one failed */
};

inline constexpr auto CODEGEN_RECORD_PASS_MAX = 24;

/* a set of the pass table's rows, a bit each */
struct VirbuildRowSet {
    static constexpr uint32_t ROWS = 192;
    std::array<uint64_t, 3> word;

    static constexpr VirbuildRowSet row(uint32_t i)
    {
        VirbuildRowSet s = {};

        s.word[i / 64] = 1ull << (i % 64);
        return s;
    }
    static constexpr VirbuildRowSet all()
    {
        return {{~0ull, ~0ull, ~0ull}};
    }
    bool has(uint32_t i) const
    {
        return word[i / 64] >> (i % 64) & 1;
    }
    explicit operator bool() const
    {
        return (word[0] | word[1] | word[2]) != 0;
    }
    VirbuildRowSet operator~() const
    {
        return {{~word[0], ~word[1], ~word[2]}};
    }
    VirbuildRowSet operator|(VirbuildRowSet o) const
    {
        return {
            {word[0] | o.word[0], word[1] | o.word[1], word[2] | o.word[2]}};
    }
    VirbuildRowSet operator&(VirbuildRowSet o) const
    {
        return {
            {word[0] & o.word[0], word[1] & o.word[1], word[2] & o.word[2]}};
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
inline constexpr uint32_t debug_inline_location = 0xf0000000u;
inline constexpr uint8_t CODEGEN_DEBUG_NO_FRAME_BASE = 0xff;
inline constexpr uint8_t CODEGEN_DEBUG_CFA_FRAME_BASE =
    0xfe; /* DW_OP_call_frame_cfa */
/* -g: a call the walker inlined (numbered from 1 per function; 0 is the
   function itself): the call it is in, the callee and the call's place */
struct DebugInline {
    uint32_t parent, function, call_location;
};
/* an instruction's location in an inlined call, as VIR carries it: the
   location id debug_inline_location | index into these */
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
    bool is_from_entry; /* an argument, in the register it came in: from the function's first byte on, not
                           from start */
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
    cc::Unit *compile_context;
    const cc::Options *options;
    std::atomic<uint8_t> *claimed; /* per sym: queued for emission */
    uint32_t *
        owned_head; /* per function: its first emit_owner'd symbol, a chain through owned_next */
    uint32_t *owned_next;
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
    /* virbuild_circles_find, of the functions as they were before anything was inlined; null: not asked */
    const common::vector<uint8_t> *circles;
    /* per symbol: a static variable whose loads are its initial value (codegen_unwritten_statics); or NULL */
    uint8_t *unwritten_statics;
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
    /* HACK: the object written while functions are generated.  Functions wait
       on a stack, data and strings in the queue; an item that is done has its
       first chunk + 1, or UINT32_MAX for none */
    bool hack_pipeline;
    uint32_t *hack_stack, hack_stack_count;
    std::atomic<uint32_t> *hack_symbol_done, *hack_string_done;
    uint32_t hack_wanted; /* the item the writer waits for + 1 */
    bool hack_wants;
    int busy_count, thread_count, done;
    /* a slot left through the job's exit: the others stop */
    std::atomic<bool> failed;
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
    port::Mutex debug_mutex;            /* -g: the file table */
    common::vector<char *> debug_files; /* .file N (1-based) names */
    port::Mutex diagnostic_mutex;       /* diagnostics */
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
    uint8_t
        align_log2; /* of a value in memory: what its address is aligned to (0: not known) */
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

/* per user label (prepass): referenced, defined so far, target of a jump back (or &&) */
enum {
    CodegenLabelReferenced = 1,
    CodegenLabelDefined = 2,
    CodegenLabelBackward = 4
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

inline constexpr uint32_t temporary_count = 17;
/* a stack slot handed out by slot() (offsets are reused across scopes) */
struct CodegenSlotAllocation {
    int64_t offset;
    uint64_t size;
};
inline constexpr uint32_t slot_allocation_capacity = 1u << 20;
/*
 * At -O1 and up a record addressing a frame slot (A64_OP_LD/A64_OP_ST, add/sub
 * immediate with rn A64_REGISTER_FRAME) names the live allocation it is inside in
 * rm | ra << 8 (index + 1; 0: none found, or past 65535).  Slots are
 * reused once a scope ends, so this tells opt.c which accesses belong to
 * one object.  An address at the start of an allocation that is also just
 * past the end of the live one below names that one too, in cond | sh << 8
 * (slot_tag_second).  a64_function_finish clears the tags before the frame layout.
 */
template <class Instruction> uint32_t slot_tag(const Instruction *i)
{
    return static_cast<uint32_t>(i->rm) | static_cast<uint32_t>(i->ra) << 8;
}
template <class Instruction> uint32_t slot_tag_second(const Instruction *i)
{
    return static_cast<uint32_t>(i->condition) | static_cast<uint32_t>(i->shift)
                                                     << 8;
}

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

/* What a landing pad handles, innermost first (codegen/eh-table.cpp). */
struct CodegenEhChain {
    common::vector<uint32_t>
        types; /* catch types (0: catch (...), the chain's end) */
    /* a filter (AST_CATCH_FILTER), the chain's last entry in types: its catch types */
    common::vector<uint32_t> filter;
    bool
        cleanup; /* a cleanup runs on the way (the chain ends in filter 0 unless it ends in catch (...)) */
    bool closed; /* a catch (...) was added: nothing outside it is reachable */

    void clear()
    {
        types.clear();
        filter.clear();
        cleanup = closed = false;
    }
};
/* types[i] of a chain: the filter of the chain's filter[] */
inline constexpr uint32_t CODEGEN_EH_FILTER = 0xfffffffeu;
/* a record of the action table */
struct CodegenEhAction {
    int32_t ar_filter;
    uint32_t next;   /* 1 + the offset of the record that follows (0: none) */
    uint32_t offset; /* its own */
};
/* The LSDA's type and action tables of one function (codegen/eh-table.cpp, doc/PLAN-vir-eh.md E3): the
   catch types in first-use order (a filter value is the 1-based index; symbol 0 is catch (...)) and the
   action records.  They grow: a function has as many handlers as its source ([implimits]). */
struct CodegenEhLsda {
    common::vector<uint32_t> ttype_entries;
    common::vector<CodegenEhAction> actions;
    common::vector<uint8_t> action_table; /* the bytes of actions */
    /* the exception specification table (after the type table's base): per filter its types' indices
       (uleb128), then 0; a filter value is -(1 + the offset of its list) */
    common::vector<uint8_t> exception_specs;
    CodegenEhChain chain; /* the one being made */

    void clear()
    {
        ttype_entries.clear();
        actions.clear();
        action_table.clear();
        exception_specs.clear();
        chain.clear();
    }
    void release()
    {
        ttype_entries.release();
        actions.release();
        action_table.release();
        exception_specs.release();
        chain.types.release();
        chain.filter.release();
    }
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
    cc::Unit *compile_context;
    /* records of the function being emitted */
    A64Record *records;
    uint32_t record_count, record_capacity;
    CodegenSlotAllocation
        *slot_allocations; /* the function's slot() allocations */
    uint32_t slot_allocation_count;
    uint32_t *live_slots,
        live_slot_count; /* the live ones (indices into sla, deepest last) */
    /* the jump made now is the back edge of a loop that may be taken to end */
    bool finite_back_edge;
    int volatile_untag_depth; /* inside a volatile access: its records stay untagged */
    /* the sides of the copy being lowered that are volatile objects (WalkVolatileCopy) */
    bool copy_reads_volatile, copy_writes_volatile;
    uint32_t
        access_alias_class; /* the typed load or store being lowered: its alias class
                                    (walk_alias_class_t; 0: it may alias anything) */
    bool access_is_pointer; /* ... and whether it is of a pointer type */
    bool access_is_boolean; /* ... or of _Bool: 0 or 1 */
    cc::AstQualifiedType
        copied_vector; /* the 16-byte vector type a copy moves, or 0 */
    uint32_t copied_from_align,
        copied_to_align; /* ... and what its two addresses are aligned to */
    uint32_t
        current_location; /* innermost statement being generated (diagnostics) */
    uint32_t reuse_from,
        reuse_to; /* temporary substitution within one pure expression */
    common::vector<CodegenDebugRow> debug_rows; /* -g: a row at record k */
    common::vector<CodegenDebugLocal>
        debug_locals; /* -g -O0: the function's so far */
    /* -g -O1 and up: the lowering's runs as ranges (offsets before the frame's delta) */
    common::vector<codegen::DebugRange> debug_ranges;
    /* the target's: record k emits no bytes (a label), so marks on both sides of it are one
       address (codegen_debug_frame_store joins ranges across it); NULL: none is */
    bool (*debug_record_is_empty)(const CodegenContext *e, uint32_t k);
    common::vector<CodegenDebugScope> debug_scopes; /* scope k at k - 1 */
    uint32_t debug_scope_current;
    common::vector<CodegenDebugPosition> debug_positions;
    common::vector<codegen::DebugInline>
        debug_inlines; /* -g: call k at k - 1 */
    uint32_t debug_inline_current;
    common::vector<codegen::DebugInlineLocation> debug_inline_locations;
    const char
        *debug_last_file_name; /* the last file looked up, and its number */
    uint32_t debug_last_file_name_length, debug_last_file_number;
    common::Buffer raw;  /* inline asm text */
    common::Buffer out;  /* this thread's output text */
    common::Buffer data; /* scratch: data object bytes */
    CodegenDataRelocation
        *relocations; /* sub: ref subtracted (0: none); sz 4 or 8 (0: 8) */
    uint32_t relocation_count;
    uint64_t relocation_end; /* end of the highest relocated word */
    uint32_t
        data_object; /* the symbol of the data object being emitted (names it when a node has no location) */
    CodegenLabel *label_map; /* per label */
    uint32_t *
        case_labels; /* per node (AST_NODE_CASE / AST_NODE_DEFAULT): local label */
    uint32_t *
        label_reference_counts; /* per local label: branches to it; CODEGEN_LABEL_EXTERNAL: also reached from outside the records */
    uint32_t label_count, label_capacity;
    uint8_t *label_states; /* per local label: CodegenLabelState* */
    /* frame */
    int64_t frame_offset, frame_maximum;
    uint32_t
        frame_alignment; /* largest slot alignment; over 16 the prologue realigns sp */
    int64_t outgoing_argument_bytes_max; /* outgoing stack argument bytes */
    bool dynamic_frame, has_calls, is_variadic;
    /* arm64's direct emitter, -fstack-protector*: the canary's slot (allocated first: above
       every local), the RAW record after the entry that stores it, and whether the function
       needs it (an array, aggregate or address-taken local, alloca, a VLA; -all: always) */
    int64_t canary_slot;
    bool canary_needed;
    /* arm64: the general registers the function's returns leave its result in
       (bit r: xr), from the VIR: not every front end gives a C type */
    uint32_t result_registers;
    bool
        discarded_scalar; /* lowering exposed an already-emitted unused scalar result */
    /* arm64: from x29 to the arguments on the stack: past the frame record,
       and Windows' 64 bytes of a variadic function's register words */
    int32_t incoming_arguments_offset;
    int64_t variadic_register_save_slot; /* variadic register save area */
    int named_general_register_count,
        named_stack_bytes; /* variadic: named GPR args, named stack bytes */
    int named_vector_register_count;
    int64_t
        variadic_vector_save_slot; /* variadic (Linux): named FP/SIMD args, the v0-v7 save area */
    /* temporaries */
    uint32_t temporaries_in_use; /* bit i: tempregs[i] in use */
    uint32_t
        callee_saved_used; /* callee-saved registers used (bit = x number) */
    bool
        saves_d8_d15; /* arm64: an asm clobbers one of d8-d15, so the prologue saves q8-q15 */
    /* control */
    bool is_reachable;
    int dry_run_depth; /* inside dry(): code is generated and thrown away, no references */
    /* exceptions in arm64's direct emitter (options->eh; arch/a64/codegen/eh.cpp): each call's
       labels and the cleanups live there as a node of a tree (symbol, parent; 0: none, UINT32_MAX:
       a call in a landing pad), and per node its landing pad's label */
    struct CodegenEhSite *eh_sites;
    struct CodegenEhNode *eh_nodes;
    uint32_t eh_site_count, eh_node_count, eh_node_capacity, eh_terminate_pad;
    CodegenEhLsda eh_lsda;
    int eh_cleanup_limit; /* while cleanup k runs on the normal path: k (it no longer covers calls) */
    bool eh_function;
    uint32_t top_symbol; /* sym being emitted */
    uint32_t
        asm_statement_count; /* inline asm statements emitted in it so far (%=) */
    uint32_t *cases;         /* scratch for switch case collection */
    uint32_t *
        weak_references; /* weak undefined syms, and undefined ones with a visibility
                             attribute, this thread referenced first */
    uint32_t weak_reference_count;
    uint32_t case_count;
    common::vector<uint32_t>
        jump_table_labels; /* jump tables of the function: case labels, table after table */
    common::vector<CodegenJumpTable>
        jump_tables;     /* table label, first entry in jtl, entries */
    uint32_t *round_log; /* this round's item logs: (RL_*, value) pairs */
    size_t round_log_count,
        round_log_item_start;
    uint32_t hack_first_chunk, hack_last_chunk; /* + 1, of the item at hand */
    common::vector<uint32_t> hack_pending; /* ... and where the current item's starts */
    jmp_buf bail_jump;
    struct WalkState
        *walk_state; /* X86: the walker's state (codegen/walk/walk.cppm) */
    struct X64LoweringContext
        *x64_context; /* X86: arch/x64/codegen/ state (x64.cppm) */
    struct VirbuildContext
        *vir_builder; /* the VIR builder's state (codegen/vir/) */
    bool
        vir_try; /* the VIR walker runs: an error is not reported, it makes the function fall back */
    const char *vir_failure_reason; /* ... and why (NULL: it did not fail) */
    const struct HackChunk *hack_replay; /* HACK: the same function but for its symbols, as items */
    uint32_t hack_names[256];
    uint32_t hack_name_count;
    size_t hack_log;
    bool hack_reduced; /* HACK: the function is as its reduction left it */
    bool measures_inline_cost;      /* virbuild_inline_cost_measure */
    bool reduces_functions;         /* virbuild_functions_reduce */
    bool saves_functions;           /* virbuild_function_save */
    bool
        callee_found; /* a load of read-only data was a function's address: a call of it may be
                          inlined now (the inline-found row) */
    uint32_t vir_local_variable_max; /* the locals and promoted fields the VIR
                                        builder makes variables (0: its limit,
                                        VIRBUILD_LOCAL_VARIABLE_MAX) */
    char vir_failure_message
        [128]; /* a walker or emitter diagnostic's text, when that is why */
    bool
        msabi; /* X86: the next WALK_LOWER(classify/call/params/va_*) uses the Microsoft x64 convention
				   (the walker sets it from cc_func_abi right before each; PLAN-win64.md WIN2) */
    common::vector<uint32_t>
        function_data; /* function-data.cpp: the constant words behind the function */
    uint32_t function_data_symbol;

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
    CodegenLibraryMulxc3,
    CodegenLibraryDivxc3,
    CodegenLibraryMultc3,
    CodegenLibraryDivtc3,
    CodegenLibraryAtomicLoad,
    CodegenLibraryAtomicStore,
    CodegenLibraryAtomicExchange,
    CodegenLibraryAtomicCompareExchange,
    FnMain,                      /* (MinGW: main calls __main first) */
    CodegenLibraryStackChkGuard, /* -fstack-protector on arm64 (data, through the GOT) */
    CodegenLibraryStackChkFail,
    CodegenLibraryClearCache
};
constexpr uint32_t fixed_reference(int k)
{
    return reference_make(CodegenReferenceName,
                          0x8000000u + static_cast<uint32_t>(k));
}

/* a shuffle as VIR operations: `steps` shifts of each operand, then one
   instruction on the two (or, one operand, on the first) */
bool x64_x86_shift_immediate_code(uint32_t code, uint32_t count,
                                        uint32_t *out);
bool x64_x86_operator_is(uint32_t code, const char *is);
uint32_t x64_x86_operator_code(const char *mnemonic);
uint64_t x64_x86_codes_fingerprint();
bool x64_x86_operator_of_floats(uint32_t code);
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
 * byte-identical with the text path; src/scripts/vcc-asdiff.py checks that.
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
    CodegenItemX64,
    CodegenItemHackShape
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
    cc::Unit *compile_context;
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
    } x64_labels[256];          /* recent .LBB lookups in this TU */
    common::Buffer name_buffer; /* name scratch */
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
   CODEGEN_LVALUE_VARIABLE: a variable of a virtual lowering target (SPEC-vir.md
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

/* the next copy moves a vector of type t from an address aligned to 1 << from_log2 to one aligned to `to` */
inline void codegen_copied_vector_set(CodegenContext *e, cc::AstQualifiedType t,
                                      uint32_t from_log2, uint32_t to)
{
    e->copied_vector = t;
    e->copied_from_align = 1U << from_log2;
    e->copied_to_align = std::max(to, 1U);
}

/* a member or an element `bytes` into the object at l: aligned as far as that offset keeps l's alignment */
inline void codegen_lvalue_advance(CodegenLvalue *l, uint64_t bytes)
{
    l->offset += static_cast<int64_t>(bytes);
    if (bytes)
        l->align =
            static_cast<uint32_t>(std::min<uint64_t>(l->align, bytes & -bytes));
}

/* of one function; one with more is refused */
inline constexpr uint32_t record_capacity = 1u << 24;
inline constexpr uint32_t label_capacity = 1u << 22;
inline constexpr size_t log_capacity = size_t{1} << 28;

/* ---------------- calls ---------------- */

/* exceptions in arm64's direct emitter (codegen_context's eh_sites, eh_nodes) */
struct CodegenEhSite {
    uint32_t cs_start, cs_end, node;
};
struct CodegenEhNode {
    uint32_t symbol, parent, pad;
    uint32_t
        action; /* VIR's landing pads (vir): the call site action of the pad's clauses */
    bool vir;
};

/* ---------------- across files ---------------- */

/* function-data.cpp: the constant words of the function's `data` instructions, one object behind it */
void function_data_queue(CodegenContext *e, uint32_t symbol,
                               const uint32_t *words, uint32_t count);
void function_data_emit(CodegenContext *e);
/* tu.c */
void *codegen_memory_reserve(size_t n);
/* unit-emit.cpp: a definition emitted whether or not anything refers to it */
bool codegen_symbol_is_root(cc::Unit *c, uint32_t s);
/* psabi-warnings.cpp: -Wpsabi; the number that -Werror made errors */
int codegen_psabi_warn(cc::Unit *c);
/* frame-size-warnings.cpp: -Wframe-larger-than=.  A target notes the bytes a
   function takes of the stack once its frame is laid out; the warnings come
   after the last round, and the result is the number that are errors */
void codegen_frame_size_note(CodegenContext *e, uint32_t s, uint64_t bytes);
void codegen_frame_sizes_begin(cc::Unit *c);
/* the functions of a round's chunks, and no others, are in the output */
void codegen_frame_sizes_round(const CodegenUnit *unit, cc::Unit *c);
int codegen_frame_sizes_warn(cc::Unit *c);
/* unit-emit.cpp: the unit's machine and format on obj; an error of the assembler over its text */
void codegen_object_target_set(cc::Unit *c, obj::ElfObj *obj);
VFORMAT(2, 3) void codegen_assembler_error_report(cc::Unit *c, const char *fmt, ...);
/* type.c */

inline cc::AstQualifiedType codegen_type_primitive(cc::AstTypeKind k);
/* the integer a register and an address are computed in: size_t, but on
   wasm32, whose addresses are 64-bit values in VIR (arch/wasm/vir) */
inline cc::AstQualifiedType codegen_word_type(const cc::Unit *c)
{
    return c->o->target == pp::PpWasm32
               ? codegen_type_primitive(cc::AstTypeKind::UnsignedLongLong)
               : c->t_size;
}
inline bool codegen_kind_is_integer(cc::AstTypeKind k);
inline bool codegen_type_is_integer(codegen::TypeView c,
                                           cc::AstQualifiedType t);
inline bool codegen_type_is_pointer(codegen::TypeView c,
                                           cc::AstQualifiedType t);
inline bool codegen_type_is_float(codegen::TypeView c,
                                         cc::AstQualifiedType t);
inline bool codegen_type_is_record(codegen::TypeView c,
                                          cc::AstQualifiedType t);
/* a C++ class returned and passed by address whatever its size */
inline bool codegen_type_is_in_memory(codegen::TypeView c,
                                             cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) &&
           (c->types.tags[ast_type(c, t)->aux].flags &
            cc::AstRecordFlagCallsInMemory);
}
inline bool codegen_type_is_array(codegen::TypeView c,
                                         cc::AstQualifiedType t);
inline bool codegen_type_is_function(codegen::TypeView c,
                                            cc::AstQualifiedType t);
inline bool codegen_type_is_void(codegen::TypeView c,
                                        cc::AstQualifiedType t);
inline bool codegen_type_is_vector(codegen::TypeView c,
                                          cc::AstQualifiedType t);
inline bool codegen_type_is_record_like(codegen::TypeView c,
                                               cc::AstQualifiedType t);
inline bool codegen_type_is_aggregate(codegen::TypeView c,
                                             cc::AstQualifiedType t);
inline uint64_t codegen_type_size(codegen::TypeView c,
                                         cc::AstQualifiedType t);
inline uint32_t codegen_type_alignment(codegen::TypeView c,
                                              cc::AstQualifiedType t);
inline bool codegen_type_is_signed(cc::Unit *c, cc::AstQualifiedType t);
inline bool codegen_type_is_long_double(codegen::TypeView c,
                                               cc::AstQualifiedType t);
inline bool codegen_type_is_wide(codegen::TypeView c,
                                        cc::AstQualifiedType t);
/* the width and signedness of an integer, pointer or _BitInt type (not
   bool's conversion) */
common::IntegerType integer_type(cc::Unit *c, cc::AstQualifiedType t);
I128 codegen_integer_truncate(cc::Unit *c, I128 v,
                                    cc::AstQualifiedType t);
/* opt/divpow2.c */
bool em_divpow2(cc::Unit *c, cc::AstQualifiedType ty, int *op, I128 *rhs);
/* opt/sdivpow2.c: bias negative dividends to preserve truncation toward zero. */
struct EmSdivpow2Recipe {
    uint8_t bits, shift;
    bool negative, remainder;
};
bool em_sdivpow2(cc::Unit *c, cc::AstQualifiedType ty, int op, I128 rhs,
                       EmSdivpow2Recipe *r);
/* opt/mulconst.c: shift for x + (x << shift), or zero to retain multiply. */
unsigned em_mulconst(unsigned bits, I128 rhs);

/* opt/mulshift.c and opt/xor-not.c: machine recipes, no operand evaluation. */
bool em_bound_constant(cc::Unit *c, uint32_t n, I128 *value);
int em_cmpbounds(CodegenContext *e, uint32_t n, uint32_t *operand);
int em_repeated_integer(CodegenContext *e, uint32_t n);
bool em_sibling_values(CodegenContext *e, uint32_t n);
bool em_decl_reuse_values(CodegenContext *e, uint32_t decl,
                                uint32_t consumer, const uint32_t *killed,
                                uint32_t nkilled, uint32_t *from, uint32_t *to);
bool em_block_value_reuse(CodegenContext *e, const cc::Node *block,
                                uint32_t first, uint32_t i, uint32_t *from,
                                uint32_t *to);
uint32_t em_double_unary(CodegenContext *e, uint32_t n);

bool em_mulshift(cc::Unit *c, cc::AstQualifiedType ty, int *op,
                       I128 *rhs);
bool em_xor_not(cc::Unit *c, cc::AstQualifiedType ty, int op, I128 rhs);
/* opt/identity.c */
enum { EmIdNone, EmIdLeft, EmIdZero, EmIdOnes, EmIdTrue };
int em_bin_identity(cc::Unit *c, cc::AstQualifiedType ty, int op,
                          I128 rhs);
/* opt/switch.c: inclusive ranges in controlling-type order. Preparation only
 * for tree dispatch (>=8 cases); no allocation or target state in the policy.
 * Preparation rejects wrapped/overlapping ranges: callers retain the chain. */
struct EmSwitchCase {
    I128 lo, hi;
    uint32_t target;
};
enum { EmSwitchLinear, EmSwitchTree, EmSwitchTable };
int em_switch_strategy(uint32_t n, I128 lo, I128 hi, bool ranges,
                             bool tables);
bool em_switch_prepare(EmSwitchCase *cases, uint32_t n, unsigned bits,
                             bool sg);
/* One bounded membership test for a run of stacked case labels. The original
 * body remains intact; node names its final case label, not a new destination. */
struct EmSwitchBitsetRecipe {
    I128 lo;
    uint64_t mask;
    uint32_t node;
    uint8_t span, bits;
};
bool em_switch_bitset_plan(cc::Unit *c, uint32_t body, uint32_t nlabels,
                                 unsigned bits, bool sg,
                                 EmSwitchBitsetRecipe *out);
/* opt/unusedinit.c: bounded recipes for never-referenced integer declarations. */
enum { EmUnusedKeep, EmUnusedOmit, EmUnusedEval };
bool em_unused_local(CodegenContext *e, uint32_t s, uint32_t fn);
unsigned em_unused_init(CodegenContext *e, const cc::Node *decl,
                              uint32_t fn, unsigned budget);
/* opt/locals.c: eligibility and bounded selection from the existing prepass. */
/* opt/tail.c: exact direct forwarding wrappers; target capability/ABI checks follow. */
/* musttail.cpp: what keeps every target from guaranteeing the tail call at the call node call, and
   the error saying what keeps this one from it */
void codegen_musttail_check(CodegenContext *e, uint32_t call,
                                  uint32_t function);
VNORETURN void codegen_musttail_refuse(CodegenContext *e,
                                             const char *why);
bool codegen_prepass_lvalue_is_outside_frame(cc::Unit *c, uint32_t n);
bool em_tail_caller_ok(CodegenContext *e, uint32_t fn);
bool em_tail_target_ok(CodegenContext *e, uint32_t s);
bool em_tail_returns_twice(CodegenContext *e, uint32_t s);
void em_tail_sites_find(CodegenContext *e, uint32_t fn);
bool em_tail_site(const CodegenContext *e, uint32_t call);
uint32_t em_argument_borrowed(cc::Unit *c, uint64_t serial, uint32_t fn,
                                    uint32_t i, uint32_t arg);
uint32_t a64_tail_ref(const CodegenContext *e);
bool em_local_eligible(CodegenContext *e, uint32_t s);
/* rec/fallthrough.c: opaque records; no shared struct layout is assumed. */
struct RecordLayout {
    size_t stride, op_offset, label_offset;
    uint8_t jump_op, label_op;
};
uint32_t record_fallthrough_drop(
    void *records, uint32_t count, const RecordLayout *layout,
    void (*remap)(void *, uint32_t, uint32_t), void *ctx);
/* rec/unreachable.c: unknown opcodes and opaque records are entry barriers. */
uint32_t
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
bool record_copy_forward(const RecordCopyScan *s, uint32_t k,
                               uint32_t end, uint8_t t, uint8_t v);
/* logical-immediate.c */
extern const char a64_condition_names[][8];
bool a64_logical_immediate_is_encodable(uint64_t v, int x);
inline void a64_register_name_append(common::Buffer *b, int r, int x);
/* tu.c */
VFORMAT(3, 4) void codegen_diagnostic_report(CodegenContext *e,
                                                   uint32_t loc,
                                                   const char *fmt, ...);
VFORMAT(3, 4) void codegen_error_report(CodegenContext *e, uint32_t loc,
                                              const char *fmt, ...);
VFORMAT(3, 4) VNORETURN
    void codegen_fatal_report(CodegenContext *e, uint32_t loc, const char *fmt,
                              ...);
/* type.c */
/*
 * What the back end reads of a symbol, in one place: today built from the C builder's cc::Sym, later from the unit's own
 * symbol table.  `index` is the canonical declaration's.  A consumer that
 * reads this and not c->syms[] moves with the table.
 */
struct SymbolInfo {
    uint32_t index;
    const char *name; /* null: unnamed */
    uint32_t name_length;
    cc::AstSymbolKind kind;
    cc::AstStorageClass storage;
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
    static SymbolInfo of(const cc::Unit *c, uint32_t s, bool canonical = true);
    /* the linker may take another definition, with another meaning: a weak one that is not a copy of
       the one definition ([basic.def.odr]: an inline function's, a template instance's), or that is
       written weak */
    bool replaceable() const
    {
        return (flags & cc::AstSymbolFlagWeak) &&
               (!(flags & cc::AstSymbolFlagComdat) || attributes->weak);
    }
    /* a function's parameters (symbols) and the location its definition
       starts at (its declaration's: none), whether its body is a node or the
       front end built it apart from the AST */
    uint32_t parameter_count(const cc::Unit *c) const
    {
        if (definition.defined)
            return definition.parameter_count;
        if (body)
            return c->nodes[body].aux;
        return 0;
    }
    uint32_t parameter(const cc::Unit *c, uint32_t i) const
    {
        if (definition.defined)
            return c->lists[definition.parameters + i];
        return c->lists[c->nodes[body].a + i];
    }
    uint32_t body_location(const cc::Unit *c) const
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
inline bool codegen_symbol_is_inline_only(const SymbolInfo &y)
{
    if (y.kind != cc::AstSymbolKind::Function ||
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
           y.storage != cc::AstStorageClass::Extern &&
           y.storage != cc::AstStorageClass::Static;
}

/* a call of a function with these flags stays a call: noinline, or -fno-inline,
   which always_inline overrides */
inline bool codegen_is_noinline(const CodegenUnit *unit, uint32_t flags)
{
    return (flags & cc::AstSymbolFlagNoinline) ||
           (!unit->options->optimize.inlining &&
            !(flags & cc::AstSymbolFlagAlwaysInline));
}

inline bool symbol_defined_here(const SymbolInfo &y)
{
    if (!(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    if (y.kind == cc::AstSymbolKind::Function && !y.has_body)
        return false;
    return !codegen_symbol_is_inline_only(y);
}
uint32_t codegen_symbol_canonical(const cc::Unit *c, uint32_t s);
/* cc::AstBodyFlag* of C function s: 0 without a body, and for C++, whose functions have no tree */
uint8_t codegen_body_flags(const cc::Unit *c, uint32_t s);
/* how many symbols the unit has: the size of every per-symbol array of the
   back end.  The one place that reads the C context's count, so a unit's
   own symbol table replaces it in one step */
inline uint32_t codegen_symbol_count(const cc::Unit *c)
{
    if (c->usyms)
        return c->nusym;
    return c->nsym;
}
/* ... and how many labels, the size of every per-label array */
inline uint32_t codegen_label_count(const cc::Unit *c)
{
    return c->nlabel;
}
const Attrs *codegen_symbol_attributes(const cc::Unit *c, uint32_t s);
inline bool codegen_function_is_naked(const cc::Unit *c, uint32_t s)
{
    return (codegen_symbol_attributes(c, s)->flags & CcAttributeFlagNaked) != 0;
}
/* the scope symbol's handlers: (type symbol or 0, label) pairs; NULL when s is not a catch scope */
inline const uint32_t *codegen_catch_scope(cc::Unit *c, uint32_t s,
                                                  uint32_t *count)
{
    const Attrs *a = codegen_symbol_attributes(c, s);

    if (!a->catch_count)
        return nullptr;
    *count = a->catch_count;
    return c->lists + a->catch_list + 1; /* [0] is the exception variable */
}

uint32_t
codegen_eh_ttype_index(CodegenContext *e, CodegenEhLsda *l,
                       uint32_t symbol); /* 1-based; catch (...): symbol 0 */
void codegen_eh_chain_node(
    CodegenEhChain *k, cc::Unit *c,
    uint32_t
        symbol); /* the node (a cleanup variable or a catch scope) added, innermost first */
uint32_t codegen_eh_action_record(
    CodegenContext *e,
    CodegenEhLsda *l); /* a call site's action field, of l->chain */
/* arm64, -fstack-protector*: the guard stored into e->canary_slot, and checked (func.cpp) */
void a64_canary_store_emit(CodegenContext *e);
void a64_canary_check_emit(CodegenContext *e);
} // namespace codegen
namespace vir
{
struct Function;
struct MathFunction;
struct TargetRegisters;
} // namespace vir
namespace codegen
{
uint32_t codegen_eh_vir_action_record(
    CodegenContext *e, CodegenEhLsda *l, const struct vir::Function *f,
    uint32_t b); /* the action of a VIR landing pad's clauses */
void codegen_lsda_header_append(common::Buffer *b, const CodegenEhLsda *l,
                                      uint32_t id,
                                      bool darwin); /* up to the call sites */
void
codegen_lsda_tables_append(common::Buffer *b, cc::Unit *c,
                           const CodegenEhLsda *l,
                           uint32_t id); /* after them: actions, types */

/* memcpy/memmove/memset declared by a header (symbol s, na arguments): clang's builtin at -O1 and up (not
 * under -ffreestanding/-fno-builtin[-NAME]).  LibraryKind::Other: not one */
inline cc::LibraryKind codegen_memory_function_kind(CodegenContext *e, uint32_t s,
                                               int na)
{
    cc::Unit *c = e->compile_context;
    const cc::Sym *y = &c->syms[s];

    if (na != 3 || e->unit->options->opt < 1 || e->unit->options->no_builtin ||
        y->sc == cc::AstStorageClass::Static ||
        !(y->flags & cc::AstSymbolFlagGlobal) ||
        codegen_symbol_attributes(c, s)->asmname)
        return cc::LibraryKind::Other;
    for (uint64_t disabled_builtin : e->unit->options->disabled_builtins)
        if (disabled_builtin)
            return cc::LibraryKind::Other;
    return codegen_identifier_is(y->name, "memcpy") ? cc::LibraryKind::Memcpy
           : codegen_identifier_is(y->name, "memmove")
               ? cc::LibraryKind::Memmove
           : codegen_identifier_is(y->name, "memset") ? cc::LibraryKind::Memset
                                                      : cc::LibraryKind::Other;
}
/* -g: ".Lfunc_begin<s>" (x86-64) or ".Lfb<s>", a local label at function s's
 * first byte: the debug information's addresses relocate against it, not against
 * the function's symbol, which a weak or COMDAT definition may take elsewhere */
void function_begin_append(const cc::Unit *c, common::Buffer *b,
                                 uint32_t s);
void codegen_symbol_name_append(cc::Unit *c, common::Buffer *b,
                                      uint32_t s, const char *prefix = "");
/* a name as the program gives it to the assembler (asm("..."), alias("...")) */
void codegen_assembler_name_append(common::Buffer *b, const char *name,
                                   const char *prefix);
bool codegen_symbol_name_is_quoted(cc::Unit *c, uint32_t s);
void codegen_reference_name_append(cc::Unit *c, common::Buffer *b,
                                         uint32_t r);
void codegen_reference_offset_append(cc::Unit *c, common::Buffer *b,
                                           uint32_t r, int64_t off);
/* darwin.c */
void a64_darwin_text_translate(common::Buffer *o, const char *t,
                                     size_t tn);
/* print.c */
void a64_print_label(common::Buffer *b, uint32_t fid, uint32_t l);
void a64_record_print(cc::Unit *c, common::Buffer *b, const A64Record *i,
                            uint32_t fid, const char *raw);
/* obj.c */
inline bool codegen_context_is_direct(const CodegenContext *e);
size_t codegen_item_open(CodegenContext *e, uint32_t kind);
void codegen_item_close(CodegenContext *e, size_t h);
void *codegen_item_room_need(CodegenContext *e, size_t n);
int a64_function_commit(CodegenCommitContext *context,
                              const CodegenCodeHeader *h);
int codegen_commit_fail(CodegenCommitContext *context, const char *msg);
uint32_t codegen_commit_symbol_find(CodegenCommitContext *context,
                                          uint32_t ref);
bool x64_record_object_prepare(CodegenContext *e, const Record *i,
                                     Record *out);
int x64_function_commit(CodegenCommitContext *context, const char *p,
                              size_t n);
int codegen_commit_chunk(CodegenCommitContext *context, const char *p,
                               size_t n);
/* label.c */
inline A64Record *a64_record_emit(CodegenContext *e, int op);
inline void a64_record_emit_three_registers(CodegenContext *e, int op,
                                                   int x, int rd, int rn,
                                                   int rm);
inline void a64_record_emit_three_registers_shifted(
    CodegenContext *e, int op, int x, int rd, int rn, int rm, int kind, int sh);
inline void a64_record_emit_four_registers(CodegenContext *e, int op,
                                                  int x, int rd, int rn, int rm,
                                                  int ra);
inline void a64_record_emit_immediate(CodegenContext *e, int op, int x,
                                             int rd, int rn, int64_t imm);
inline void a64_record_emit_bitfield(CodegenContext *e, int op, int x,
                                            int rd, int rn, int immr, int imms);
inline void a64_record_emit_move_immediate(CodegenContext *e, int x,
                                                  int rd, int64_t v);
inline void a64_record_emit_move(CodegenContext *e, int x, int rd,
                                        int rn);
inline void a64_record_emit_condition_set(CodegenContext *e, int rd,
                                                 int cond);
inline int a64_record_condition_set_last(CodegenContext *e,
                                                const CodegenValue *v);
inline void a64_record_emit_memory(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int base,
                                          int64_t off);
inline void a64_record_emit_symbol(CodegenContext *e, int op, int sz,
                                          int ext, int rd, int rn, uint32_t ref,
                                          int64_t off);
uint32_t a64_label_new(CodegenContext *e);
void a64_label_edge_add(CodegenContext *e, uint32_t l);
void deflabel(CodegenContext *e, uint32_t l);
void deflabel_loop(CodegenContext *e, uint32_t l, bool forced);
void a64_label_define_forced(CodegenContext *e, uint32_t l);
/* builtin.c: atomics, LSE or ldaxr/stlxr loops */
void a64_jump_emit(CodegenContext *e, uint32_t l);
void a64_branch_condition_emit(CodegenContext *e, int cond, uint32_t l);
void a64_branch_compare_zero_emit(CodegenContext *e, bool nz, int x,
                                        int r, uint32_t l);
void a64_branch_test_bit_emit(CodegenContext *e, bool nz, int r, int bit,
                                    uint32_t l);
uint32_t a64_record_word_count(const A64Record *i);
int64_t a64_frame_slot_allocate(CodegenContext *e, uint64_t size,
                                      uint32_t align);
void a64_record_slot_tag(CodegenContext *e, A64Record *i, int64_t off,
                               int64_t len);
inline CodegenValue codegen_value_constant(I128 i);
inline CodegenValue codegen_value_register(int r);
inline CodegenValue codegen_value_none();
void a64_reference_address_emit(CodegenContext *e, int rd, uint32_t ref,
                                      int64_t off);
int a64_lvalue_base_register(CodegenContext *e, const CodegenLvalue *l,
                                   int64_t *off, int size);
int a64_size_log2(uint64_t n);
void a64_lvalue_load(CodegenContext *e, int rd, const CodegenLvalue *l,
                           int n, int ext);
void a64_lvalue_store(CodegenContext *e, int rs, const CodegenLvalue *l,
                            int64_t extra, int n);
/* abi.c */
int a64_abi_hfa_classify(cc::Unit *c, cc::AstQualifiedType t, int *n);
int a64_abi_hfa_float_classify(cc::Unit *c, cc::AstQualifiedType t,
                                     int *n);
uint32_t a64_abi_type_alignment(cc::Unit *c, cc::AstQualifiedType t);
void a64_function_finish(
    CodegenContext *e,
    uint32_t
        s); /* arch/a64/codegen/func.cpp: optimise, lay out and print the records */
bool codegen_symbol_needs_got(cc::Unit *c, uint32_t ref);
/* the linker said that symbol s is in the image it makes, where nothing takes its place */
bool codegen_symbol_is_in_image(const cc::Unit *c, uint32_t s);
/* a function of the SVE procedure call standard, to be marked in its object */
inline bool codegen_symbol_is_variant_pcs(cc::Unit *c, uint32_t s)
{
    return (codegen_symbol_attributes(c, s)->flags &
            CcAttributeFlagVariantPcs) &&
           !target_is_windows(c) && !target_is_darwin(c);
}
int codegen_symbol_visibility(
    cc::Unit *c, uint32_t s); /* STV_*: attribute, pragma, -fvisibility= */
enum { Win64Imp = 1, Win64Refptr };
int sym_win64_indirect(
    cc::Unit *c,
    uint32_t ref); /* Windows: __imp_NAME, .refptr.NAME or direct (0) */
/* bind.c */
inline void codegen_log_append(CodegenContext *e, uint32_t tag,
                                      uint32_t v);
void codegen_reference_note(CodegenContext *e, uint32_t ref);
void codegen_reference_claim(CodegenContext *e, uint32_t ref);
/* the symbols emitted with function s (its static locals and their guards) */
void codegen_claim_owned(CodegenUnit *unit, uint32_t s);
int regvar_reg(cc::Unit *c, uint32_t s);
/* const, or an array of const: in read-only data */
bool codegen_type_is_all_const(const cc::Unit *c, cc::AstQualifiedType t);
/* a C record's initializer that says all of the record in one member as large as it: *type and *initializer are
   made the member's, again while that is such a record */
void codegen_sole_member_find(const cc::Unit *c, cc::AstQualifiedType *type,
                              uint32_t *initializer);
uint32_t codegen_symbol_alignment(cc::Unit *c, uint32_t s);
bool codegen_symbol_is_local_variable(cc::Unit *c, uint32_t s);
/* lval.c */
bool codegen_type_is_pointer_to_vla(cc::Unit *c,
                                          cc::AstQualifiedType ptr);
void opt_function(CodegenContext *e);
/* arch/a64/codegen/unreachable.cpp */
void a64_unreachable_remove(CodegenContext *e);
enum { OpfAll = 1, OpfCall = 2, OpfFrame = 4 };
uint64_t a64_registers_used(CodegenContext *e, unsigned *fl);
bool a64_function_is_frameless(CodegenContext *e, uint32_t n);
/* Pure control proofs: bounded shared walk, no committed target instructions. */
bool em_const_strcmp(cc::Unit *c, uint32_t n, I128 *value);
int em_const_truth(CodegenContext *e, uint32_t n,
                         int (*constant_p)(CodegenContext *, uint32_t));
/* fp.c */
inline void a64_record_emit_word(CodegenContext *e, uint32_t w);
inline uint32_t a64_word_fmov_to_vector(int d, int vr, int r);
inline uint32_t a64_word_fmov_from_vector(int d, int r, int vr);
inline uint32_t a64_word_fmov_high_to_vector(int vr, int r);
inline uint32_t a64_word_fmov_high_from_vector(int r, int vr);
void vr_store(CodegenContext *e, int sz, int vr, int base, int64_t off);
I128 ld_of_d(double x);
/* call.c */
void codegen_function_prepass_request(CodegenContext *e, uint32_t s);
bool codegen_inline_object_size(CodegenContext *e, uint32_t fn,
                                      uint32_t call, uint32_t pointer,
                                      uint32_t mode, I128 *size);
uint32_t codegen_call_direct_callee(cc::Unit *c, uint32_t fn,
                                          uint32_t *ref);
/* builtin.c */
uint32_t codegen_expression_casts_strip(cc::Unit *c, uint32_t n);
bool codegen_expression_has_side_effects(cc::Unit *c, uint32_t n);
/* expr.c */
/* cond.c */
int codegen_condition_fold(CodegenContext *e, uint32_t n);
/* known-bits.c */
bool codegen_constraint_immediate_fits(int ch, I128 v);
void codegen_expression_known_bits(CodegenContext *e, uint32_t n,
                                         uint64_t *k, uint64_t *v);
/* stmt.c */
/* arch/a64/codegen/eh.cpp: exceptions in the direct emitter */
void a64_eh_call_end(CodegenContext *e, uint32_t site);
bool a64_eh_wanted(const CodegenContext *e);
void a64_lsda_append(CodegenContext *e, common::Buffer *b, uint32_t s);
uint32_t
a64_eh_pad_node(CodegenContext *e, uint32_t label,
                uint32_t action); /* VIR: the node of a landing pad's label */
uint32_t a64_eh_call_site_begin(CodegenContext *e, uint32_t node);
/* codegen/vir/lower-memory.cpp: the locals moved to the VIR slots' offsets */
void virbuild_debug_locals_place(CodegenContext *e,
                                       const int64_t *offsets);
/* codegen/vir/lower-memory.cpp: the VIR slots' frame offsets, slots with disjoint lifetimes sharing one */
uint32_t virbuild_slot_count(const CodegenContext *e);
void virbuild_slots_place(CodegenContext *e, vir::Function *f, int64_t *offsets,
                          int64_t (*allocate)(CodegenContext *e, uint64_t size,
                                              uint32_t align));
/* debug-frame.cpp: -g -O0, the locals of the function being emitted: one given the walker's
   frame offset; the lowering's offset of record index (-1: none); and the finished frame, each
   local at its offset + delta from frame_register */
/* the function's blocks: forgotten when it starts; statement n entered (a
   block that is not the body opens one), returning what leave restores */
/* the context's -g buffers */
void codegen_debug_context_free(CodegenContext *e);
void codegen_debug_function_begin(CodegenContext *e);
void debug_prebuilt_locals(CodegenContext *e, uint32_t function);
/* the context's -g state kept with the function's VIR, and the context's again; false: none was kept */
void debug_function_save(CodegenContext *e, uint32_t function);
/* what debug_function_save keeps; empty without -g */
void debug_function_words(const CodegenContext *e,
                          common::vector<uint32_t> &words);
bool debug_function_load(CodegenContext *e, uint32_t function);
/* the source places of a call inlined on VIR (debug-saved.cpp) */
class DebugCopy final : public vir::CopyLocations
{
  public:
    explicit DebugCopy(CodegenContext *context) : e(context)
    {
    }
    void begin(uint32_t symbol, uint32_t call_location) override;
    uint32_t location(uint32_t of_callee) override;

  private:
    CodegenContext *e;
    const uint32_t *saved = nullptr; /* PrebuiltFunctions::debug_state */
    uint32_t function = 0;
    uint32_t call = 0; /* the call's location */
    uint32_t node = 0; /* the copy's in e->debug_inlines, from 1 */
    bool is_described = false;
};
/* the source locations that the state kept of the unit's functions names */
void debug_saved_locations_append(const cc::Unit *c,
                                        common::vector<uint32_t> *out);
void codegen_debug_scope_open(CodegenContext *e);
void codegen_debug_position_add(CodegenContext *e, uint32_t location);
uint32_t codegen_debug_statement_enter(CodegenContext *e, uint32_t n,
                                             uint32_t function);
void codegen_debug_statement_leave(CodegenContext *e, uint32_t scope);
/* line row `row` of function as .loc, with its label where blocks need one;
   and after the whole function: the rows each block spans */
void codegen_debug_row_append(CodegenContext *e, common::Buffer *b,
                                    uint32_t function, uint32_t row);
void codegen_debug_scopes_store(CodegenContext *e, uint32_t function);
/* -g: entering an inlined call of function at call_location; returns the
   call it is in, for debug_inline_leave */
uint32_t debug_inline_enter(CodegenContext *e, uint32_t function,
                                  uint32_t call_location);
void debug_inline_leave(CodegenContext *e, uint32_t outer);
/* the location id an instruction made now carries (the inlined call too) */
uint32_t debug_location_encode(CodegenContext *e, uint32_t location);
/* a location id's source location; the inlined call it is in, 0 none */
uint32_t debug_location_decode(const CodegenContext *e,
                                     uint32_t *location);
void codegen_debug_local_add(CodegenContext *e, uint32_t s,
                                   int64_t offset, bool is_placed,
                                   bool is_indirect);
void codegen_debug_frame_store(CodegenContext *e, uint32_t function,
                                     int frame_register, int64_t delta,
                                     int incoming_register);
/* D5d: the VIR builder's variables of the locals block `scope` declares have no value from
   here on (the walker leaves the block) */
void debug_scope_values_end(CodegenContext *e, uint32_t scope);
/* D5d: local `local` (an index of e->debug_locals) was declared here: from here on it is in its
   slot, unless it is a VIR builder's variable */
void debug_local_declared(CodegenContext *e, uint32_t local);
/* D5d: local s, declared here, is the constant value and is stored nowhere */
void debug_local_constant(CodegenContext *e, uint32_t s, int64_t value,
                                bool wide);
/* D5d: a range for the frame (codegen_debug_frame_store takes them) */
void debug_range_add(CodegenContext *e, const codegen::DebugRange &r);
/* debug-unit.cpp: -g's compile unit, after the code */
void codegen_debug_compile_unit_append(
    cc::Unit *c, common::Buffer *tail, const CodegenChunk *chunks,
    uint32_t chunk_count, CodegenDebugFrame *const *frames,
    codegen::DebugInlineTree *const *inlines);
void codegen_string_quote_append(common::Buffer *b, const char *s);
bool codegen_debug_location_get(CodegenContext *e, uint32_t loc,
                                      uint32_t *file, uint32_t *line,
                                      uint32_t *col);
void codegen_debug_row_add(
    CodegenContext *e,
    uint32_t loc); /* -g: a line-table row at the next record */
void codegen_debug_rows_remap(CodegenContext *e, uint32_t *j, uint32_t k,
                                    uint32_t n);
/* D5d: a mark (a label, no line) with id `id` at record record_index */
void debug_mark_add(CodegenContext *e, uint32_t record_index,
                          uint32_t id);
/* whether the printer writes row r: a line row, the last line row at its record */
bool debug_row_is_printed(const CodegenContext *e, uint32_t r);
/* the rows at record k from *row on (k UINT32_MAX: all that are left), as the printer
   writes them before that record */
void debug_rows_append(CodegenContext *e, common::Buffer *b,
                             uint32_t function, uint32_t *row, uint32_t k);
/* record k was deleted and the later ones moved down by one: the rows after it follow */
void debug_rows_record_delete(CodegenContext *e, uint32_t k);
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
void a64_asm_template_append(CodegenContext *e, common::Buffer *rb,
                                   const AstAsmStatement *a, uint32_t loc,
                                   const A64AsmOperand *op,
                                   const uint32_t *labels);
/* func.c */
void codegen_chunk_add(CodegenContext *e, uint64_t key, size_t start);
/* HACK: the item after a header: which shape the rest of the chunk is, and its symbols */
struct HackShapeItem {
    const struct HackShapeState *state;
    uint32_t count, own;
}; /* count references follow */
struct HackShapeState { mutable const as::HackAssembled *made; mutable bool asked; };
void hack_shape_item_append(CodegenContext *e, uint32_t s, const HackShapeState *state);
const HackShapeState *hack_chunk_state(const HackChunk *chunk);
/* HACK: arch/x64/codegen/lower.cpp */
const HackChunk *x64_hack_chunk_save(CodegenContext *e, uint32_t s, size_t start);
void x64_hack_chunk_replay(CodegenContext *e, uint32_t s, const HackChunk *was);
void codegen_symbol_header_append(CodegenContext *e, common::Buffer *b,
                                        uint32_t s, bool fn, const char *defsec,
                                        uint32_t align);
void codegen_constructor_entry_append(cc::Unit *c, common::Buffer *b,
                                            uint32_t s, bool fini);
/* the .pushsection of function s's jump tables */
void codegen_jump_table_section_append(cc::Unit *c, common::Buffer *b,
                                             uint32_t s);
/* arch/a64/codegen/darwin.cpp */
void a64_darwin_start_table_append(cc::Unit *c, common::Buffer *b,
                                         const CodegenUnit &unit);
/* data.c */
void codegen_data_object_emit(CodegenContext *e, uint32_t s);
void codegen_string_literal_emit(CodegenContext *e, uint32_t i);
bool codegen_constant_integers_read(CodegenContext *e, uint32_t s,
                                          uint64_t first, uint64_t count,
                                          uint64_t element_size, uint64_t *out);
/* the walker's ecx_free per lowering (codegen/walk/statement.cpp) */
void
virbuild_ecx_free(CodegenContext *e); /* codegen/vir/lower-call.cpp */
bool x64_vir_function_lower(CodegenContext *e, uint32_t s,
                                  const char **why);
/* codegen/function-output.cpp: the section of symbol s (or of the name
   suffix), as defsec's with the name appended */
void codegen_wasm_section_append(cc::Unit *c, common::Buffer *b,
                                       const char *defsec, uint32_t s,
                                       const char *suffix);
/* arch/wasm/vir/calls.cpp: the .functype line of function symbol
   `reference`, nothing for another reference */
void wasm_function_type_append(cc::Unit *c, common::Buffer *b,
                                     uint32_t reference);
/* arch/wasm/codegen/abi.cpp: a function type as one letter per parameter
   (i i32, l i64, f f32, d f64, v v128) and the result's, 0 for none; the
   letters one parameter of type t takes in it */
void wasm_abi_parameter_letters(cc::Unit *c, cc::AstQualifiedType t,
                                      common::vector<char> *letters);
struct WalkArgument;
/* how the WebAssembly C ABI passes t */
void wasm_abi_classify(cc::Unit *c, cc::AstQualifiedType t,
                             WalkArgument *a, bool unnamed);
/* the function type of the C type `type`, in those letters */
void wasm_abi_function_signature(cc::Unit *c, cc::AstQualifiedType type,
                                       common::vector<char> *parameters,
                                       char *result);
/* arch/wasm/vir/function.cpp: the built VIR as the assembler's text */
bool wasm_vir_function_lower(CodegenContext *e, uint32_t s,
                                   const char **why);
bool a64_vir_function_lower(
    CodegenContext *e, uint32_t s,
    const char **why); /* codegen/vir/a64.c: the built VIR as arm64 records */
/* data, not a function: a declaration without extern would
   be a tentative definition in every file that includes this header */

void virbuild_statistics_print(
    CodegenUnit
        *unit); /* -fvir-stats: one line of totals, one per reason (stderr) */
void virbuild_function_compile(CodegenContext *e, uint32_t s);
/* the size of s once it is optimized, where that decides whether its calls are
   inlined, into c->prebuilt_functions */
void virbuild_inline_cost_measure(CodegenContext *e, uint32_t s);
/* by symbol, whether the function in c->prebuilt_functions is one of several that call each other in a circle
   (recursion-groups.cpp) */
void virbuild_circles_find(const cc::Unit *c,
                                 common::vector<uint8_t> *circles);
/* PrebuiltFunctions::reduce_note's: each function optimized, callees first */
/* a function that virbuild_function_reduce made */
struct ReducedFunction {
    vir::Function function; /* vir::function_copy's */
    common::vector<uint32_t> debug_words;
    uint32_t symbol, cost;
    bool is_reduced; /* else it stays as it was */
};
/* before any function is compiled: each function a front end built is
   optimized with what it calls inlined, those it calls first.  The functions
   to reduce, in steps: step i's end at ends[i] in `order`, and a step's are
   reduced from what the steps before it left, so by any number of threads and
   in any order; virbuild_reduced_keep puts them in their places, on one
   thread, when all of the step are made.  `all`: also those that no function
   of the unit may have a copy of */
void virbuild_reductions_order(const CodegenContext *e, bool all,
                               common::vector<uint32_t> *order,
                               common::vector<uint32_t> *ends);
void virbuild_function_reduce(CodegenContext *e, uint32_t s,
                              ReducedFunction *made);
void virbuild_reduced_keep(cc::Unit *c, ReducedFunction *made);
/* C's function s walked to VIR and kept in c->prebuilt_functions, as another front end's are, so that its calls are
   inlined there; one that cannot be is walked when it is compiled */
bool virbuild_function_save(CodegenContext *e, uint32_t s);
/* ... every function that the unit's roots reach (link-unit.cpp).  `in_data`: the functions that data names; false:
   one could not be saved */
bool codegen_functions_save(CodegenContext *e,
                                  common::vector<uint8_t> *in_data);
/* that alone, of a unit no code is generated for yet (link-unit.cpp): the errors */
int codegen_unit_reduce(cc::Unit *c);
bool virbuild_allocation_check(CodegenContext *e, vir::Function *f,
                                     const vir::TargetRegisters *registers,
                                     bool returns_twice);
bool virbuild_function_try(
    CodegenContext *e,
    uint32_t
        s); /* codegen/vir/: s through VIR (-O2: cc_options.optimize.vir); false: emit it as before */
void virbuild_pass_switch_read(
    VirbuildPassSwitch *w, const char *items,
    const char *
        dump_after); /* -fvir-passes=ITEMS, -fvir-dump-after=PASS[@F] (NULL: none) */
void virbuild_walk_context_free(CodegenContext *e);
void x64_context_free(CodegenContext *e);
/* prepass.c */
bool codegen_expression_is_constant_index(cc::Unit *c, uint32_t n);
uint32_t codegen_expression_constant_index(cc::Unit *c, uint32_t n);
bool codegen_target_supports_sve(cc::Unit *c);
bool codegen_target_supports_bitint(cc::Unit *c);
void codegen_function_walk_ensure(CodegenUnit *unit, cc::Unit *c,
                                        uint32_t s);
/* `in_data`: every function is VIR now, but for what data names (codegen_functions_save) */
uint8_t *
codegen_function_once_flags(cc::Unit *c,
                            const common::vector<uint8_t> *in_data = nullptr);
/* unwritten-statics.cpp */
/* (`reached`: codegen_symbols_reached's, or null for what is not known) */
uint8_t *codegen_unwritten_statics(cc::Unit *c,
                                         const uint8_t *reached = nullptr);
/* per symbol of a unit built as VIR, whether anything that is emitted refers to it, or it is itself (link-unit.cpp) */
void codegen_symbols_reached(cc::Unit *c, common::vector<uint8_t> *out);
/* under VIR: a static function with one call */
inline constexpr uint32_t walk_inline_once_max = 4000;
/* under VIR: AST nodes of a callee with what it inlines (codegen_inline_size) */
inline constexpr uint32_t walk_inline_vir_max = 150;
inline constexpr uint32_t walk_inline_constant_factor = 4;
void codegen_inline_sizes_init(
    CodegenUnit *unit, cc::Unit *c,
    void *
        edge_space); /* before the workers: VIR's inlining sizes, on first use */
void codegen_inline_sizes_free(CodegenUnit *unit);
/* no copy of C's function s is made on VIR either: it is the library's to VIR (codegen_math_function), its static data
   name labels of its body, its locals would fill each caller's frame, or it reads the floating environment */
bool codegen_function_stays(CodegenUnit *unit, cc::Unit *c, uint32_t s);
/* whether a copy of s is the walker's to make: CodegenNodeNeedsSource */
bool codegen_inline_needs_source(CodegenUnit *unit, cc::Unit *c,
                                       uint32_t s);
uint32_t
codegen_inline_size(CodegenUnit *unit, cc::Unit *c,
                    uint32_t s); /* s's AST nodes with the callees it inlines */
uint32_t codegen_recursion_group(
    CodegenUnit *unit, cc::Unit *c,
    uint32_t s); /* equal for the functions of one recursion group */
bool codegen_inline_has_constant_argument(const CodegenUnit *unit,
                                                cc::Unit *c, uint32_t callee,
                                                uint32_t call);
bool virbuild_asm_is_crc32q(cc::Unit *c, const AstAsmStatement *a);
bool codegen_statement_is_tiny(cc::Unit *c, uint32_t n, bool vir);
const vir::MathFunction *codegen_math_function(const CodegenUnit *unit,
                                                     const cc::Unit *c,
                                                     uint32_t index);
bool codegen_inline_is_candidate(CodegenUnit *unit, cc::Unit *c,
                                       uint32_t s);
/* bytes of a callee's own locals: a larger frame stays a call */
inline constexpr uint64_t inline_frame_max = 16384;
bool inline_frame_too_large(CodegenUnit *unit, cc::Unit *c, uint32_t s);
/* VIR could inline a call to s (size aside) */ /* per function: 1 when its one reference in the TU is a direct call */
/* tu.c */
void codegen_work_enqueue(CodegenUnit *unit, uint32_t item);

/* ---------------- types (the few predicates the emitter needs) ---------------- */

inline cc::AstQualifiedType codegen_type_primitive(cc::AstTypeKind k)
{
    return cc::ast_qualified_type(k, 0);
}
inline bool codegen_kind_is_integer(cc::AstTypeKind k)
{
    return (k >= cc::AstTypeKind::Bool && k <= cc::AstTypeKind::Uint128) ||
           k == cc::AstTypeKind::Bitint || k == cc::AstTypeKind::UnsignedBitint ||
           k == cc::AstTypeKind::Enum;
}
inline bool codegen_type_is_bitint_big(codegen::TypeView c,
                                              cc::AstQualifiedType t)
{
    cc::AstTypeKind k = ast_type_kind(c, t);
    return k == cc::AstTypeKind::Bitint || k == cc::AstTypeKind::UnsignedBitint;
}
inline bool codegen_type_is_integer(codegen::TypeView c,
                                           cc::AstQualifiedType t)
{
    return codegen_kind_is_integer(ast_type_kind(c, t));
}
inline bool codegen_type_is_bitint(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    return ((ast_type_kind(c, t) >= cc::AstTypeKind::Char &&
             ast_type_kind(c, t) <= cc::AstTypeKind::Uint128) ||
            codegen_type_is_bitint_big(c, t)) &&
           !(ast_type(c, t)->flags & cc::AstTypeFlagAtomic) &&
           ast_type(c, t)->n;
}
inline bool codegen_type_is_pointer(codegen::TypeView c,
                                           cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Pointer;
}
inline bool codegen_type_is_float(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    cc::AstTypeKind k = ast_type_kind(c, t);
    return k >= cc::AstTypeKind::Bfloat16 && k <= cc::AstTypeKind::Float128;
}
inline bool codegen_type_is_record(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    cc::AstTypeKind k = ast_type_kind(c, t);
    return k == cc::AstTypeKind::Struct || k == cc::AstTypeKind::Union;
}
inline bool codegen_type_is_array(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Array;
}
inline bool codegen_type_is_function(codegen::TypeView c,
                                            cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Function;
}
inline bool codegen_type_is_void(codegen::TypeView c,
                                        cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Void;
}
inline bool codegen_type_is_vector(codegen::TypeView c,
                                          cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::Vector;
}
inline bool codegen_type_is_bool_vector(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_vector(c, t) &&
           ast_type_kind(c, ast_type(c, t)->base) == cc::AstTypeKind::Bool;
}
/* passed and returned like a record (vcc's own convention for vectors) */
inline bool codegen_type_is_record_like(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) || codegen_type_is_vector(c, t) ||
           codegen_type_is_bitint_big(c, t);
}
/* an SVE sizeless value: address-valued, in a frame slot of the largest vector length (a predicate's is 32 bytes) */
inline bool codegen_type_is_sve(codegen::TypeView c,
                                       cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::SveBuiltin &&
           ast_type(c, t)->size != 8;
}
/* WebAssembly's __externref_t: a value no memory holds, sizeless as SVE's */
inline bool codegen_type_is_externref(codegen::TypeView c,
                                             cc::AstQualifiedType t)
{
    return ast_type_kind(c, t) == cc::AstTypeKind::SveBuiltin &&
           ast_type(c, t)->size == 8;
}
inline bool codegen_type_is_sve_predicate(codegen::TypeView c,
                                                 cc::AstQualifiedType t)
{
    return codegen_type_is_sve(c, t) && ast_type(c, t)->size == 32;
}
inline bool codegen_type_is_aggregate(codegen::TypeView c,
                                             cc::AstQualifiedType t)
{
    return codegen_type_is_record(c, t) || codegen_type_is_array(c, t) ||
           codegen_type_is_vector(c, t) || codegen_type_is_sve(c, t) ||
           codegen_type_is_bitint_big(c, t);
}
inline uint64_t codegen_type_size(codegen::TypeView c,
                                         cc::AstQualifiedType t)
{
    return ast_type(c, t)->size;
}

/* a VLA somewhere in t's pointer/array chain (int a[n], int (*p)[n][4]) */
inline bool codegen_type_is_variably_modified(codegen::TypeView c,
                                                     cc::AstQualifiedType t)
{
    for (;;) {
        const cc::Ctype *a = ast_type(c, t);

        if (a->kind == cc::AstTypeKind::Array && (a->flags & cc::AstTypeFlagVla))
            return true;
        if (a->kind != cc::AstTypeKind::Array && a->kind != cc::AstTypeKind::Pointer)
            return false;
        t = a->base;
    }
}
inline uint32_t codegen_type_alignment(codegen::TypeView c,
                                              cc::AstQualifiedType t)
{
    return ast_type(c, t)->align;
}
inline bool codegen_type_is_signed(cc::Unit *c, cc::AstQualifiedType t)
{
    return cc::cc_is_signed(c, t);
}
/* long double: binary128, kept as its bits in a register pair (arithmetic: the __*tf* helpers) */
inline bool codegen_type_is_long_double(codegen::TypeView c,
                                               cc::AstQualifiedType t)
{
    return codegen_type_is_float(c, t) && codegen_type_size(c, t) == 16;
}
inline bool codegen_type_is_wide(codegen::TypeView c,
                                        cc::AstQualifiedType t)
{
    return (codegen_type_is_integer(c, t) || codegen_type_is_float(c, t)) &&
           codegen_type_size(c, t) == 16;
}

inline bool codegen_context_is_direct(const CodegenContext *e)
{
    return e->unit->options->emit == 2 && !e->unit->object_text;
}

/* ---------------- values ---------------- */

inline CodegenValue codegen_value_constant(I128 i)
{
    CodegenValue v = {.kind = CodegenValueConstant, .integer = i};
    return v;
}
inline CodegenValue codegen_value_register(int r)
{
    CodegenValue v = {.kind = CodegenValueRegister,
                      .register_number = static_cast<uint8_t>(r)};
    return v;
}
inline CodegenValue codegen_value_none()
{
    CodegenValue v = {.kind = CodegenValueNone};
    return v;
}

inline void codegen_log_append(CodegenContext *e, uint32_t tag,
                                      uint32_t v)
{
    if (e->round_log_count + 2 > log_capacity) [[unlikely]] {
        common::job_fail("emit log full");
    }
    e->round_log[e->round_log_count++] = tag;
    e->round_log[e->round_log_count++] = v;
}

} // namespace codegen
#include "../arch/a64/codegen/a64-internal.h"

} // extern "C++"
