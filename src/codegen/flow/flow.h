/* Target-independent block adjacency and bounded backward mask dataflow.
 * Source ranges, effects and transformations belong to adapters. No machine
 * register numbering, record layout or operand-stack model is assumed.
 */
#ifndef VCC_EMIT_FLOW_H
#define VCC_EMIT_FLOW_H
#include "common/attributes.h"
#include <stdbool.h>
#include <stdint.h>
namespace codegen
{

struct EmFlowEdge {
    uint32_t from, to;
};

struct EmFlowGraph {
    uint32_t blocks = 0, edges = 0;
    uint32_t *succ_off = nullptr, *succ = nullptr, *pred_off = nullptr,
             *pred = nullptr; /* in storage */
    common::vector<uint32_t> storage;
    bool valid = false, has_pred = false;
};

struct EmFlowTransfer {
    uint64_t use, def, exit;
};

struct EmFlowLive {
    common::vector<uint64_t> in, out;
    common::vector<uint32_t> queue;
    common::vector<uint8_t> queued;
    uint64_t work = 0;
    bool valid = false;
};

/* IDs are dense [0,blocks). Duplicates and self edges are legal. Failure
 * invalidates the graph; no previously built adjacency may then be used. */
VPRIV bool em_flow_build(EmFlowGraph *g, uint32_t blocks,
                         const EmFlowEdge *edges, uint32_t count,
                         bool predecessors);
/* out[b] = exit[b] | union(in[successors]); in[b] = use[b] | (out[b]&~def[b]).
 * Valid only after convergence. Work counts each block evaluation and each
 * successor/predecessor visited, including a queued predecessor. Budget zero
 * disables analysis. A failed analysis must never authorize a transformation.
 */
VPRIV bool em_flow_liveness(const EmFlowGraph *g, const EmFlowTransfer *t,
                            EmFlowLive *live, uint32_t budget);
VPRIV void em_flow_graph_free(EmFlowGraph *g) VUNUSED;
VPRIV void em_flow_live_free(EmFlowLive *live) VUNUSED;
} // namespace codegen
#endif
