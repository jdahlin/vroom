/* Bounded physical-register liveness before two-address lowering. Topology and
 * convergence are shared; x86 retains effects, flags and epilogue contracts.
 */
module;

#include <array>
#include <stdint.h>
#include <stdlib.h>
#include "common/literal.h"

module codegen;

import :internal;
import :x64;

extern "C++" {

namespace codegen
{

static constexpr auto X_DEAD_BLOCKS = 256;
static constexpr auto X_DEAD_EDGES = 1024;
static constexpr auto X_DEAD_RECORDS = 65536;
#define X_DEAD_FLAGS (UINT64_C(1) << 63)
#define X_DEAD_DELETED UINT8_C(0xff)

static thread_local struct {
    EmFlowGraph graph;
    EmFlowLive live;
    std::array<EmFlowEdge, X_DEAD_EDGES> edges{};
    std::array<EmFlowTransfer, X_DEAD_BLOCKS> transfer{};
    std::array<uint32_t, X_DEAD_BLOCKS + 1> start{};
    struct Label {
        uint32_t label, block;
    };
    std::array<Label, X_DEAD_BLOCKS> labels{};
} x64_dead_work;

/* Keep this in sync with the implicit printer epilogue: integer/aggregate and
 * SSE result registers, frame/canary bases and stack restoration. Callee-save
 * registers are conservatively live too, even when the epilogue reloads them.
 * x87 results have no mask bit, but every x87 record is non-removable.
 */
static uint64_t x64_dead_exit()
{
    return register_bit(Rax) | register_bit(Rdx) | register_bit(Xmm0) |
           register_bit(Xmm0 + 1) | register_bit(Rsp) | register_bit(Rbp) |
           register_bit(R12) | register_bit(Rbx) | register_bit(R13) |
           register_bit(R14) | register_bit(R15);
}

static uint64_t x64_dead_use(RecordEffects f)
{
    return f.used | ((f.flags & RecordEffectReadsFlags) ? X_DEAD_FLAGS : 0);
}

static uint64_t x64_dead_def(RecordEffects f)
{
    return f.defines | ((f.flags & RecordEffectWritesFlags) ? X_DEAD_FLAGS : 0);
}

static bool x64_dead_removable(RecordEffects f)
{
    return (f.flags & RecordEffectPure) &&
           !(f.flags &
             (RecordEffectLoad | RecordEffectStore | RecordEffectTrap |
              RecordEffectFloat | RecordEffectCall | RecordEffectBarrier |
              RecordEffectLabel)) &&
           f.branch == RecordBranchNone;
}

static bool x64_dead_edge(uint32_t from, uint32_t to, uint32_t *count)
{
    if (*count == X_DEAD_EDGES)
        return false;
    x64_dead_work.edges[(*count)++] = VCC_LITERAL(EmFlowEdge, from, to);
    return true;
}

static bool x64_dead_target(uint32_t label, uint32_t labels, uint32_t *target)
{
    /* At most 256 labels. No per-function allocation or label-ID-sized array. */
    for (uint32_t k = 0; k < labels; k++)
        if (x64_dead_work.labels[k].label == label) {
            *target = x64_dead_work.labels[k].block;
            return true;
        }
    return false;
}

void x64_dead_budget(CodegenContext *e, uint32_t budget)
{
    X64LoweringContext *x = e->x64_context;
    uint32_t n = x->record_count, blocks = 1, labels = 0, edges = 0;
    uint32_t *start = x64_dead_work.start.data();
    EmFlowTransfer *transfer = x64_dead_work.transfer.data();

    /* The normal epilogue contract below does not cover interrupt returns.
	 * Opaque asm (including valid naked bodies) is rejected by the scan.
	 */
    if (x->interrupt ||
        (e->compile_context && e->walk_state->function_symbol &&
         (e->compile_context->syms[e->walk_state->function_symbol].flags &
          cc::AstSymbolFlagNoreturn)) ||
        n < 2 || n > X_DEAD_RECORDS)
        return;
    start[0] = 0;
    for (uint32_t k = 0; k < n; k++) {
        const Record *i = &x->records[k];

        /* An opaque record or escaped label could add unrepresented entries
		 * or edges. Decline the whole function without modifying any record.
		 */
        if (i->opcode >= X64OpCount || i->opcode == X64OpRaw ||
            i->opcode == X64OpNamed || i->opcode == X64OpEhmark ||
            i->opcode == X64OpJmpr || i->opcode == X64OpJmpm ||
            i->opcode == X64OpLeal)
            return;
        if (k &&
            (i->opcode == X64OpLabel || x->records[k - 1].opcode == X64OpJmp ||
             x->records[k - 1].opcode == X64OpJcc ||
             x->records[k - 1].opcode == X64OpReturn)) {
            if (blocks == X_DEAD_BLOCKS)
                return;
            start[blocks++] = k;
        }
        if (i->opcode == X64OpLabel) {
            uint32_t previous = 0;

            if (labels == X_DEAD_BLOCKS ||
                x64_dead_target(i->label, labels, &previous))
                return;
            x64_dead_work.labels[labels].label = i->label;
            x64_dead_work.labels[labels++].block = blocks - 1;
        }
    }
    start[blocks] = n;
    for (uint32_t b = 0; b < blocks; b++) {
        EmFlowTransfer t = {.use = 0};

        for (uint32_t k = start[b]; k < start[b + 1]; k++) {
            RecordEffects f = x64_record_effects(e, &x->records[k]);
            uint64_t use = x64_dead_use(f);

            if (f.branch != RecordBranchNone &&
                x->records[k].opcode != X64OpJmp &&
                x->records[k].opcode != X64OpJcc &&
                x->records[k].opcode != X64OpReturn)
                return;
            t.use |= use & ~t.def;
            /* RECORD_EFFECT_WRITES_FLAGS describes an output, not necessarily a complete
			 * replacement of every condition flag. Keep the aggregate flag
			 * token live across writers until a finer target proof exists.
			 */
            t.def |= f.defines;
        }
        const Record *last = &x->records[start[b + 1] - 1];
        if (last->opcode == X64OpJmp || last->opcode == X64OpJcc) {
            uint32_t target = 0;

            if (!x64_dead_target(last->label, labels, &target) ||
                !x64_dead_edge(b, target, &edges))
                return;
        }
        if (last->opcode == X64OpReturn) {
            t.exit = x64_dead_exit();
        } else if (last->opcode != X64OpJmp) {
            if (b + 1 < blocks) {
                if (!x64_dead_edge(b, b + 1, &edges))
                    return;
            } else {
                t.exit = x64_dead_exit();
            }
        }
        transfer[b] = t;
    }
    if (budget == UINT32_MAX)
        budget = n + 32 * (blocks + edges) + 64;
    if (!em_flow_build(&x64_dead_work.graph, blocks, x64_dead_work.edges.data(),
                       edges, true) ||
        !x64_dead_work.graph.valid ||
        !em_flow_liveness(&x64_dead_work.graph, transfer, &x64_dead_work.live,
                          budget) ||
        !x64_dead_work.live.valid)
        return;
    /* Only a converged analysis authorizes mutation. Removing records during
	 * this backward sweep is conservative across blocks: successor facts were
	 * computed with all original uses, so no second fixed point is needed.
	 */
    bool changed = false;
    for (uint32_t b = 0; b < blocks; b++) {
        uint64_t live = x64_dead_work.live.out[b];

        for (uint32_t k = start[b + 1]; k-- > start[b];) {
            RecordEffects f = x64_record_effects(e, &x->records[k]);
            uint64_t def = x64_dead_def(f);

            if (def && !(def & live) && x64_dead_removable(f)) {
                x->records[k].opcode = X_DEAD_DELETED;
                changed = true;
            } else {
                live = x64_dead_use(f) | (live & ~f.defines);
            }
        }
    }
    if (!changed)
        return;
    uint32_t out = 0, cursor = 0;
    for (uint32_t k = 0; k < n; k++) {
        if (!e->debug_rows.empty())
            codegen_debug_rows_remap(e, &cursor, k, out);
        if (x->records[k].opcode != X_DEAD_DELETED)
            x->records[out++] = x->records[k];
    }
    if (!e->debug_rows.empty())
        codegen_debug_rows_remap(e, &cursor, UINT32_MAX, out);
    x->record_count = out;
}

void x64_dead(CodegenContext *e)
{
    if (e->discarded_scalar)
        x64_dead_budget(e, UINT32_MAX);
}
} // namespace codegen

} // extern "C++"
