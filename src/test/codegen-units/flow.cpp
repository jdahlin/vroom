#include <array>
#include <assert.h>
#include "codegen/flow/graph.cpp"
#include "codegen/flow/maskflow.cpp"
namespace codegen
{

namespace
{
/* Independent oracle: for one bit, find a path to a use or live exit before
   any definition kills the old value. It reads the original edge list, not
   CSR adjacency or the solver's work list and transfer iteration. */
bool path_live(uint32_t start, unsigned bit, uint32_t n,
                      const EmFlowEdge *edges, uint32_t ne,
                      const EmFlowTransfer *t)
{
    std::array<uint8_t, 16> seen = {};
    std::array<uint32_t, 16> stack = {};
    uint32_t count = 1;
    uint64_t mask = UINT64_C(1) << bit;
    assert(n <= 16);
    stack[0] = start;
    seen[start] = 1;
    while (count) {
        uint32_t b = stack[--count];
        if (t[b].use & mask) return true;
        if (t[b].def & mask) continue;
        if (t[b].exit & mask) return true;
        for (uint32_t j = 0; j < ne; ++j) {
            uint32_t dest = edges[j].to;
            if (edges[j].from == b && !seen[dest]) {
                seen[dest] = 1;
                stack[count++] = dest;
            }
        }
    }
    return false;
}
void compare(const EmFlowLive *live, uint32_t n,
                    const EmFlowEdge *edges, uint32_t ne,
                    const EmFlowTransfer *t)
{
    assert(live->valid);
    for (uint32_t b = 0; b < n; ++b) {
        uint64_t in = 0, out = t[b].exit;
        for (unsigned bit = 0; bit < 64; ++bit) {
            uint64_t mask = UINT64_C(1) << bit;
            if (path_live(b, bit, n, edges, ne, t)) in |= mask;
            for (uint32_t j = 0; j < ne; ++j)
                if (edges[j].from == b && path_live(edges[j].to, bit, n, edges, ne, t))
                    out |= mask;
        }
        assert(live->in[b] == in && live->out[b] == out);
    }
}
void adjacency(const EmFlowGraph *g, const EmFlowEdge *edges, uint32_t ne)
{
    assert(g->valid && g->has_pred && g->edges == ne);
    assert(g->succ_off[g->blocks] == ne && g->pred_off[g->blocks] == ne);
    for (uint32_t b = 0; b < g->blocks; ++b) {
        for (uint32_t dest = 0; dest < g->blocks; ++dest) {
            uint32_t expected = 0, succ = 0, pred = 0;
            for (uint32_t j = 0; j < ne; ++j)
                expected += edges[j].from == b && edges[j].to == dest;
            for (uint32_t j = g->succ_off[b]; j < g->succ_off[b + 1]; ++j)
                succ += g->succ[j] == dest;
            for (uint32_t j = g->pred_off[dest]; j < g->pred_off[dest + 1]; ++j)
                pred += g->pred[j] == b;
            assert(succ == expected && pred == expected);
        }
    }
}
uint32_t random_word(uint32_t *state)
{
    *state = *state * UINT32_C(1664525) + UINT32_C(1013904223);
    return *state;
}
} // namespace
int test_main()
{
    EmFlowGraph graph = {.blocks=0};
    EmFlowLive live = {};
    /* Diamond with a loop, duplicate edge, disconnected self-loop and exit. */
    const std::array<EmFlowEdge, 7> edges = {{{.from=0,.to=1},{.from=0,.to=2},{.from=1,.to=3},{.from=2,.to=3},{.from=3,.to=1},{.from=4,.to=4},{.from=0,.to=1}}};
    const std::array<EmFlowTransfer, 6> transfers = {{
        {.use=1,.def=2,.exit=0}, {.use=2,.def=4,.exit=0}, {.use=4,.def=2,.exit=0}, {.use=8,.def=1,.exit=16}, {.use=32,.def=64,.exit=128}, {.use=256,.def=512,.exit=1024}
    }};
    assert(em_flow_build(&graph,6,edges.data(),7,true));
    adjacency(&graph,edges.data(),7);
    assert(em_flow_liveness(&graph,transfers.data(),&live,10000));
    compare(&live,6,edges.data(),7,transfers.data());
    assert(live.in[0]==29 && live.out[0]==30);
    assert(live.in[1]==26 && live.in[2]==28 && live.in[3]==26);
    assert(live.in[4]==160 && live.in[5]==1280);
    auto exact = static_cast<uint32_t>(live.work);
    assert(exact > 1);
    /* A truncated analysis cannot publish partial facts, even after success.
       Reusing the same storage must recover the complete answer afterward. */
    assert(!em_flow_liveness(&graph,transfers.data(),&live,0) && !live.valid && !live.work);
    assert(!em_flow_liveness(&graph,transfers.data(),&live,1) && !live.valid && live.work<=1);
    assert(!em_flow_liveness(&graph,transfers.data(),&live,exact-1) && !live.valid && live.work<=exact-1);
    assert(em_flow_liveness(&graph,transfers.data(),&live,exact) && live.work==exact);
    compare(&live,6,edges.data(),7,transfers.data());
    /* Invalid topology must invalidate a previous graph rather than expose
       its old adjacency to a new function. */
    const std::array<EmFlowEdge, 1> invalid = {{{.from=0,.to=6}}};
    assert(!em_flow_build(&graph,6,invalid.data(),1,true) && !graph.valid);
    assert(!em_flow_liveness(&graph,transfers.data(),&live,10000) && !live.valid);
    assert(!em_flow_build(&graph,1,nullptr,1,true) && !graph.valid);
    assert(!em_flow_build(&graph,0,nullptr,0,true) && !graph.valid);
    assert(!em_flow_build(&graph,UINT32_MAX,nullptr,0,true) && !graph.valid);
    assert(em_flow_build(&graph,6,edges.data(),7,false) && !graph.has_pred);
    assert(!em_flow_liveness(&graph,transfers.data(),&live,10000) && !live.valid);
    /* Single block, no edges: an exit value killed in the block is not live
       on entry, whereas an explicit use remains live even when also defined. */
    const std::array<EmFlowTransfer, 1> singleton = {{{.use=UINT64_C(1)<<63,.def=~UINT64_C(0),.exit=7}}};
    assert(em_flow_build(&graph,1,nullptr,0,true));
    assert(em_flow_liveness(&graph,singleton.data(),&live,10000));
    compare(&live,1,nullptr,0,singleton.data());
    assert(live.in[0]==(UINT64_C(1)<<63) && live.out[0]==7);
    /* Bounded deterministic coverage changes numbering, loops, duplicate
       edges and use/kill/exit combinations without copying solver logic. */
    uint32_t random = 1234567;
    for (unsigned trial = 0; trial < 24; ++trial) {
        std::array<EmFlowEdge, 40> generated = {};
        std::array<EmFlowTransfer, 8> t = {};
        uint32_t n = 1 + random_word(&random)%8, ne = random_word(&random)%40;
        for (uint32_t j=0;j<ne;++j) {
            generated[j].from=random_word(&random)%n;
            generated[j].to=random_word(&random)%n;
        }
        for (uint32_t b=0;b<n;++b) {
            t[b].use=(static_cast<uint64_t>(random_word(&random))<<32)|random_word(&random);
            t[b].def=(static_cast<uint64_t>(random_word(&random))<<32)|random_word(&random);
            t[b].exit=(static_cast<uint64_t>(random_word(&random))<<32)|random_word(&random);
        }
        assert(em_flow_build(&graph,n,generated.data(),ne,true));
        adjacency(&graph,generated.data(),ne);
        assert(em_flow_liveness(&graph,t.data(),&live,10000));
        compare(&live,n,generated.data(),ne,t.data());
    }
    em_flow_graph_free(&graph);
    em_flow_live_free(&live);
    assert(!graph.valid && !graph.storage.data() && !graph.storage.capacity());
    assert(!live.valid && !live.in.data() && !live.out.data() && !live.queue.data() && !live.queued.data());
    return 0;
}
} // namespace codegen

int main() { return codegen::test_main(); }
