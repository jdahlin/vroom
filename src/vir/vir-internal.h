/*
 * vir-internal.h: VIR's internal declarations, shared by the files of the unity module (opcode-table.c, vir.c,
 * print.c, parse.c, verify.c, facts.c, layout.c).  Another module includes include/vir/vir.h, not this.
 *
 * It holds the thread's context (struct vir_context: the arrays every function of the thread lives in,
 * and the constant table with its generation), and the few functions that cross a file (the
 * terminator of a block, successor lists, the constant table, unit allocation).  A shared function
 * is VPRIV (extern, every file compiles alone).  vir_context is per thread and not locked: a function and its context are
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
#include "vir/vir.h"

#ifndef VPRIV
#define VPRIV
#endif

namespace vir
{

/* The thread's reservations (22.2), made once; the generation stamps the
 * constant table (22.3) so that nothing is cleared per function. */
struct Cent {
    uint32_t gen, val;
};

struct Context {
    vir::Insn *insns[2]; /* source and destination of a copying sweep */
    int current;
    vir::Block *blocks[2];
    vir::Slot *slots;
    uint32_t *extra_words, *scratch, *auxiliary;
    vir::Location *locations[2];
    int block_current, location_current;
    std::array<vir::DebugValue *, 2> debug_values;
    int debug_value_current;
    /* the editor's, when debug values exist (D5a): per value, its copy (VIR_BLOCK_NONE none); per
       debug value, 3 words: the old range of the block it was in when that block was restarted
       (start, end) and the block (all 0: not in a restarted block) */
    uint32_t *debug_anchor, *debug_restart;
    /* join-blocks: per instruction, where the records before a br it removes go */
    uint32_t *debug_joined;
    /* the constant table: cmask + 1 of its entries are in use, doubled into
       ctab_spare when half full, so a function with few constants probes a
       few pages and not all of the reservation */
    vir::Cent *ctab, *ctab_spare;
    uint32_t cmask;
    uint32_t gen, ncon; /* the current generation; constants in the table */
    bool fail;
    uint32_t cfg_mark,
        cfg_end;      /* extra before the predecessor lists, and after */
    uint32_t *bs[12]; /* per block scratch (dominators, canon) */
    uint32_t *sc;     /* successor lists (CSR) built by vir_cfg_build's users */
    vir::Context *inner; /* ContextScope's, kept for the next; or null */
};
inline constexpr auto VIR_CONSTANT_TABLE_BITS = 24; /* the most entries */
inline constexpr uint32_t VIR_CONSTANT_TABLE_FIRST = 1U << 10;

VPRIV uint32_t block_terminator(
    const vir::Function *f,
    uint32_t
        b); /* index of block b's terminator (its last real instruction), or 0 */
VPRIV bool successors_build(
    vir::Function *f, uint32_t *off,
    uint32_t *succ); /* successor lists; false if a target is out of range */
/* 6.4: how operand pos of instruction ins (x) uses a pointer: an access or
 * comparison (SAFE), an exposure (SINK) or a value derived from it (FLOW:
 * *out, the derived value or the branch's block parameter) */
enum { VirVerifyExposureSafe, VirVerifyExposureSink, VirVerifyExposureFlow };
VPRIV int verify_exposure_use(vir::Function *f, const vir::Insn *x,
                              uint32_t ins, uint32_t pos, uint32_t *out);
VPRIV void constant_table_reset(vir::Context *c);
/* the first debug value at or after instruction q (D5a: sorted by before) */
VPRIV uint32_t debug_value_first(const vir::Function *f, uint32_t q);
VPRIV void constant_table_rebuild(vir::Function *f);
VPRIV uint32_t constant_find(vir::Context *x, const vir::Function *f,
                             vir::Op op, vir::Type ty, uint32_t a, uint32_t b,
                             uint32_t c, uint32_t *slot);
VPRIV const char *unit_string_copy(vir::Unit *u, const char *s,
                                   size_t n); /* a copy owned by the unit */
VPRIV void *unit_alloc(vir::Unit *u, size_t n);

/* a printf into a vbuffer, and a one-line error for the verifier and the parser */
#define VIR_FORMAT_PRINTF VFORMAT(2, 3)

/* vir::canon once dominators_build ran on the control flow as it is (bs[2] holds its order) */
bool canon_dominated(vir::Function *f, const uint32_t *replaced,
                     bool reverse_postorder = false);
} // namespace vir
#endif
