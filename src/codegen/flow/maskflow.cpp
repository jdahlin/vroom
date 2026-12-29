/* Monotone backward may-liveness with explicit edge/work budget. */
module;

#include <stdint.h>
#include <stdlib.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_flow_liveness(const EmFlowGraph *g, const EmFlowTransfer *t,
                      EmFlowLive *live, uint32_t budget)
{
    live->valid = false;
    live->work = 0;
    if (!budget || !g->valid || !g->has_pred || !g->blocks || !t)
        return false;
    uint32_t n = g->blocks, head = 0, tail = 0, pending = n;
    live->in.assign(n, 0);
    live->out.assign(n, 0);
    live->queued.assign(n, 1);
    live->queue.resize_for_overwrite(n);
    /* Reverse order usually propagates acyclic facts in a single visit. */
    for (uint32_t i = 0; i < n; i++)
        live->queue[i] = n - 1 - i;
    while (pending) {
        if (live->work == budget)
            return false;
        live->work++;
        uint32_t b = live->queue[head];
        if (head + 1 == n) {
            head = 0;
        } else {
            head = head + 1;
        }
        pending--;
        live->queued[b] = 0;
        uint64_t out = t[b].exit;
        for (uint32_t i = g->succ_off[b]; i < g->succ_off[b + 1]; i++) {
            if (live->work == budget)
                return false;
            live->work++;
            out |= live->in[g->succ[i]];
        }
        uint64_t in = t[b].use | (out & ~t[b].def);
        live->out[b] = out;
        if (in == live->in[b])
            continue;
        live->in[b] = in;
        for (uint32_t i = g->pred_off[b]; i < g->pred_off[b + 1]; i++) {
            if (live->work == budget)
                return false;
            live->work++;
            uint32_t p = g->pred[i];
            if (!live->queued[p]) {
                live->queue[tail] = p;
                if (tail + 1 == n) {
                    tail = 0;
                } else {
                    tail = tail + 1;
                }
                pending++;
                live->queued[p] = 1;
            }
        }
    }
    live->valid = true;
    return true;
}

void em_flow_live_free(EmFlowLive *live)
{
    live->in.release();
    live->out.release();
    live->queue.release();
    live->queued.release();
    *live = {};
}
} // namespace codegen

} // extern "C++"
