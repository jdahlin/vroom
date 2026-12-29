/* Dense-ID CSR topology, for native records. */
module;

#include <stddef.h>
#include <stdint.h>
#include <string.h>

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

bool em_flow_build(EmFlowGraph *g, uint32_t blocks, const EmFlowEdge *edges,
                   uint32_t count, bool predecessors)
{
    g->valid = false;
    g->has_pred = false;
    g->blocks = g->edges = 0;
    if (!blocks || (count && !edges))
        return false;
    /* Leave room for adjacency offsets and one reusable construction cursor. */
    uint64_t selected = 0;
    if (predecessors) {
        selected = 3;
    } else {
        selected = 2;
    }
    uint64_t selected_2 = 0;
    if (predecessors) {
        selected_2 = 2;
    } else {
        selected_2 = 1;
    }
    uint64_t words =
        selected * (static_cast<uint64_t>(blocks) + 1) + selected_2 * count;
    if (words > UINT32_MAX || words > SIZE_MAX / sizeof(uint32_t))
        return false;
    for (const auto &edge : common::vspan(edges, count))
        if (edge.from >= blocks || edge.to >= blocks)
            return false;
    g->storage.resize_for_overwrite(words);
    g->succ_off = g->storage.data();
    g->succ = g->succ_off + blocks + 1;
    if (predecessors) {
        g->pred_off = g->succ + count;
    } else {
        g->pred_off = nullptr;
    }
    if (predecessors) {
        g->pred = g->pred_off + blocks + 1;
    } else {
        g->pred = nullptr;
    }
    uint32_t *cursor = nullptr;
    if (predecessors) {
        cursor = g->pred + count;
    } else {
        cursor = g->succ + count;
    }
    memset(g->succ_off, 0,
           (static_cast<size_t>(blocks) + 1) * sizeof(uint32_t));
    if (predecessors)
        memset(g->pred_off, 0,
               (static_cast<size_t>(blocks) + 1) * sizeof(uint32_t));
    for (const auto &edge : common::vspan(edges, count)) {
        g->succ_off[edge.from + 1]++;
        if (predecessors)
            g->pred_off[edge.to + 1]++;
    }
    for (uint32_t b = 1; b <= blocks; b++) {
        g->succ_off[b] += g->succ_off[b - 1];
        if (predecessors)
            g->pred_off[b] += g->pred_off[b - 1];
    }
    memcpy(cursor, g->succ_off, static_cast<size_t>(blocks) * sizeof(*cursor));
    for (const auto &edge : common::vspan(edges, count))
        g->succ[cursor[edge.from]++] = edge.to;
    if (predecessors) {
        memcpy(cursor, g->pred_off,
               static_cast<size_t>(blocks) * sizeof(*cursor));
        for (const auto &edge : common::vspan(edges, count))
            g->pred[cursor[edge.to]++] = edge.from;
    }
    g->blocks = blocks;
    g->edges = count;
    g->has_pred = predecessors;
    g->valid = true;
    return true;
}

void em_flow_graph_free(EmFlowGraph *g)
{
    g->storage.release();
    *g = {};
}
} // namespace codegen

} // extern "C++"
