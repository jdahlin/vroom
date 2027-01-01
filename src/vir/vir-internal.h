/*
 * vir-internal.h: VIR's internal declarations, shared by the files of the unity module (opcode-table.c, vir.c,
 * print.c, parse.c, verify.c, facts.c, layout.c).  Another module includes include/vir/vir.h, not this.
 *
 * It holds the thread's context (struct vir_context: the arrays every function of the thread lives in,
 * and the constant table with its generation), and the few functions that cross a file (the
 * terminator of a block, successor lists, the constant table, unit allocation).  A shared function
 * is (extern, every file compiles alone).  vir_context is per thread and not locked: a function and its context are
 * used by one thread.  loops.c, register-allocation.c, register-allocation-check.c and register-allocation-print.c are separate translation units
 * (own statics) and include this too.
 */
#ifndef VCC_VIR_INTERNAL_H
#define VCC_VIR_INTERNAL_H

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <array>
#include "common/attributes.h"
#include "port/job-regions.h"
#include "common/buffer.h"
#include "common/hash-table.h"
#include "vir/vir.h"

#ifndef VPRIV
#define VPRIV
#endif

namespace vir
{

/* The thread's reservations (22.2), made once; nothing is cleared per function
 * (22.3). */
struct Context {
    std::array<vir::Insn *, 2>
        insns{}; /* source and destination of a copying sweep */
    int current{};
    std::array<vir::Block *, 2> blocks{};
    vir::Slot *slots{};
    uint32_t *extra_words{}, *scratch{}, *auxiliary{};
    std::array<vir::Location *, 2> locations{};
    int block_current{}, location_current{};
    std::array<vir::DebugValue *, 2> debug_values{};
    int debug_value_current{};
    /* the editor's, when debug values exist (D5a): per value, its copy (vir::BLOCK_NONE none); per
       debug value, 3 words: the old range of the block it was in when that block was restarted
       (start, end) and the block (all 0: not in a restarted block) */
    uint32_t *debug_anchor{}, *debug_restart{};
    /* join-blocks: per instruction, where the records before a br it removes go */
    uint32_t *debug_joined{};
    common::ClearableHashIndex constants; /* by content (constant_find) */
    bool fail{};
    uint32_t cfg_mark{},
        cfg_end{}; /* extra before the predecessor lists, and after */
    /* what Editor::finish keeps is compared with a fresh computation (vir::pass_run's checks);
       the stale analysis it found, or null */
    bool check_analyses{};
    const char *stale_analysis{};
    std::array<uint32_t *, 12> bs{}; /* per block scratch (dominators, canon) */
    uint32_t *sc{}; /* successor lists (CSR) built by vir_cfg_build's users */
    vir::Context *inner{}; /* ContextScope's, kept for the next; or null */
};

uint32_t block_terminator(
    const vir::Function *f,
    uint32_t
        b); /* index of block b's terminator (its last real instruction), or 0 */
bool successors_build(
    vir::Function *f, uint32_t *off,
    uint32_t *succ); /* successor lists; false if a target is out of range */
/* every block after the blocks it goes to, but for the back edges of loops, into order (postorder,
   then what block 0 does not reach); returns how many are reached.  off and succ are
   successors_build's lists, stack and left scratch, a word per block.
   A backward dataflow that walks its blocks so is done after one round where there is no loop, a
   forward one in the opposite order.  The blocks' own order is no substitute: a function's cleanups
   are a chain from the last object to the first, which may stand against it, and a round would
   then take the answer one block further */
uint32_t blocks_postorder(const vir::Function *f, const uint32_t *off,
                          const uint32_t *succ, uint32_t *order,
                          uint32_t *stack, uint32_t *left);
/* the name of the first valid analysis of `which` that a fresh computation does not reproduce, or
   null; f is as it was */
const char *analyses_stale(vir::Function *f, uint32_t which);
/* 6.4: how operand pos of instruction ins (x) uses a pointer: an access or
 * comparison (SAFE), an exposure (SINK) or a value derived from it (FLOW:
 * *out, the derived value or the branch's block parameter) */
inline constexpr int VirVerifyExposureSafe = 0, VirVerifyExposureSink = 1,
                     VirVerifyExposureFlow = 2;
int verify_exposure_use(vir::Function *f, const vir::Insn *x, uint32_t ins,
                        uint32_t pos, uint32_t *out);
/* the first debug value at or after instruction q (D5a: sorted by before) */
uint32_t debug_value_first(const vir::Function *f, uint32_t q);
void constant_table_rebuild(vir::Function *f);
uint32_t constant_find(const vir::Context *x, const vir::Function *f,
                       vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                       uint32_t c);
void constant_enter(vir::Context *x, const vir::Insn &k, uint32_t v);
const char *unit_string_copy(vir::Unit *u, const char *s,
                             size_t n); /* a copy owned by the unit */

/* a printf into a vbuffer, and a one-line error for the verifier and the parser */
#define VIR_FORMAT_PRINTF VFORMAT(2, 3)

/* vir::canon once dominators_build ran on the control flow as it is (bs[2] holds its order) */
bool canon_dominated(vir::Function *f, const uint32_t *replaced,
                     bool reverse_postorder = false);
} // namespace vir
#endif
