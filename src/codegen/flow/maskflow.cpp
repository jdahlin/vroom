/* Monotone backward may-liveness with explicit edge/work budget. */
#include "../codegen-internal.h"
namespace codegen
{

static bool em_flow_live_grow(EmFlowLive *live, uint32_t blocks)
{
    if (blocks <= live->capacity)
        return true;
    uint32_t capacity = 0;
    if (live->capacity) {
        capacity = live->capacity;
    } else {
        capacity = 16;
    }
    while (capacity < blocks) {
        if (capacity > UINT32_MAX / 2) {
            capacity = blocks;
        } else {
            capacity = capacity * 2;
        }
    }
    if (static_cast<uint64_t>(capacity) > SIZE_MAX / sizeof(uint64_t))
        return false;
    /* Keep each old pointer valid if any later allocation fails. Capacity is
	 * committed only when all buffers can accommodate the new function. */
    auto *m = static_cast<uint64_t *>(
        realloc(live->in, static_cast<size_t>(capacity) * sizeof(uint64_t)));
    if (!m)
        return false;
    live->in = m;
    m = static_cast<uint64_t *>(
        realloc(live->out, static_cast<size_t>(capacity) * sizeof(*m)));
    if (!m)
        return false;
    live->out = m;
    auto *q = static_cast<uint32_t *>(
        realloc(live->queue, static_cast<size_t>(capacity) * sizeof(uint32_t)));
    if (!q)
        return false;
    live->queue = q;
    auto *queued = static_cast<uint8_t *>(
        realloc(live->queued, static_cast<size_t>(capacity)));
    if (!queued)
        return false;
    live->queued = queued;
    live->capacity = capacity;
    return true;
}

VPRIV bool em_flow_liveness(const EmFlowGraph *g, const EmFlowTransfer *t,
                            EmFlowLive *live, uint32_t budget)
{
    live->valid = false;
    live->work = 0;
    if (!budget || !g->valid || !g->has_pred || !g->blocks || !t ||
        !em_flow_live_grow(live, g->blocks))
        return false;
    uint32_t n = g->blocks, head = 0, tail = 0, pending = n;
    memset(live->in, 0, static_cast<size_t>(n) * sizeof(*live->in));
    memset(live->out, 0, static_cast<size_t>(n) * sizeof(*live->out));
    memset(live->queued, 1, static_cast<size_t>(n));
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

VPRIV void em_flow_live_free(EmFlowLive *live)
{
    free(live->in);
    free(live->out);
    free(live->queue);
    free(live->queued);
    memset(live, 0, sizeof(*live));
}
} // namespace codegen
