/*
 * The VIR builder's pass table and -fvir-passes (pass-table.h).
 *
 * -fvir-passes=ITEM[,ITEM...], read once per TU (a test aid, not an optimization option):
 *   -NAME          leave pass NAME out (a required one: error)
 *   only=A+B+...   run exactly these, in table order, plus the required ones
 *   +NAME          run pass NAME, a row that is off unless asked for (PASS_OFF_BY_DEFAULT)
 *   verify         after every pass: the pre-IR check (preir-check.c), or vir_verify
 *                  after canon (VIR before canon is not in the layout vir_verify checks,
 *                  SPEC-vir 2.3, so to-vir's output is checked after canon: verify=to-vir
 *                  checks there); a failure prints
 *                  "vcc vir-verify: pass=NAME function=F: MESSAGE" and the function
 *                  falls back (reason verifier_rejected)
 *   verify=A+B     ... after the passes named
 *   analyses       a VIR pass's `keeps` row is checked against a fresh computation
 *                  (vir_pass_context.check_analyses); verify asks for it too
 *   time           per pass: runs, runs that changed something, instructions (vperf,
 *                  read only when set); printed with -fvir-stats (virbuild_statistics_print):
 *                    vcc vir-pass: pass=NAME runs=N changed=N instructions=N [changes=N] [checked=N]
 *                  changed is `-` for a pass that does not say; changes=N (rows of VIR
 *                  passes only) counts the instructions the pass rewrote or removed; the rows @build (the
 *                  walk and every pass, to-vir and canon included) and @lower (the
 *                  target's lowering) are the totals a pass's share is taken of
 * A row with a `vir` entry runs that pass of the registry (vir/pass.h) on V->f.
 * An unknown pass or item fails the job with the list of passes.
 */
#include "common/attributes.h"
#include "port/sync.h"
#include <algorithm>
#include "common/keep-extremum.h"
#include <array>
#include "common/literal.h"
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "simplify.h"
#include "pass-table.h"
#include "port/performance-counters.h"
namespace codegen
{

/* the passes without a "changed" result, and the ones on VIR (failure: virbuild_fail, as virbuild_finish did) */
static bool virbuild_pass_thread(CodegenContext *e)
{
    virbuild_empty_blocks_thread(e);
    return false;
}
static bool virbuild_pass_rpo(CodegenContext *e)
{
    virbuild_block_order_compute(e);
    return false;
}
static bool virbuild_pass_preds(CodegenContext *e)
{
    virbuild_block_predecessors_compute(e);
    return false;
}
static bool virbuild_pass_seal(CodegenContext *e)
{
    virbuild_blocks_seal(e);
    return false;
}

static bool virbuild_pass_x86_operators(CodegenContext *e)
{
    uint64_t changes = 0;
    bool changed =
        codegen::x64_vir_operators_combine(&e->vir_builder->f, &changes);

    /* (a rebuild that failed leaves f partly rebuilt: no later row may see it) */
    if (vir::is_failed())
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    return changed;
}

static bool virbuild_pass_x86_vector_elements(CodegenContext *e)
{
    return codegen::x64_vir_vector_elements_build(&e->vir_builder->f) != 0;
}

static bool virbuild_pass_to_vir(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    /* VIR's block parameters take no critical edges: an edge into a block with parameters
       from a block that does not end in br gets a block of its own */
    virbuild_critical_edges_split(e);
    if (!virbuild_function_to_vir(e))
        virbuild_fail(e, V->failure_reason ? V->failure_reason
                                           : VIRBUILD_FAILURE(build_failed));
    return true;
}

/* after a VIR promotion: the VIR slots no slotaddr names any more go, the others are numbered
   again (a slot promoted on VIR has no VIR slot) */
static bool virbuild_pass_slots_drop_unused(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    vir::Function *f = &V->f;
    uint32_t n = 0;

    if (!f->slot_count)
        return false;
    uint32_t old_slot_count = f->slot_count;
    auto *to = static_cast<uint32_t *>(
        virbuild_pass_scratch_get(e, f->slot_count * sizeof(uint32_t)));
    for (uint32_t s = 0; s < f->slot_count; s++)
        to[s] = VIRBUILD_BLOCK_NONE;
    for (uint32_t i = 0; i < f->constant_count; i++)
        if (f->insns[i].op == vir::Op::Slotaddr)
            to[f->insns[i].a] = 0;
    for (uint32_t s = 0; s < f->slot_count; s++)
        if (to[s] == 0) {
            to[s] = n;
            f->slot[n++] = f->slot[s];
        }
    if (n == f->slot_count)
        return false;
    f->slot_count = n;
    for (uint32_t i = 0; i < f->constant_count; i++)
        if (f->insns[i].op == vir::Op::Slotaddr)
            f->insns[i].a = to[f->insns[i].a];
    /* (a debug value's slot too; one of a slot that went has no value: D5b) */
    for (auto &d : common::vspan(f->debug_values, f->debug_value_count))
        if (!d.value && d.constant.op == vir::Op::Slotaddr) {
            if (d.constant.a < old_slot_count &&
                to[d.constant.a] != VIRBUILD_BLOCK_NONE) {
                d.constant.a = to[d.constant.a];
            } else {
                d.constant = vir::Insn{};
            }
        }
    for (uint32_t s = 0; s < V->slot_count; s++)
        if (V->slots[s].final_slot != VIRBUILD_BLOCK_NONE)
            V->slots[s].final_slot = to[V->slots[s].final_slot];
    /* the constant table hashes slotaddr's slot; the renumbering is one to one, so the
       constants stay distinct and the function canonical */
    vir::constants_rehash(f);
    return true;
}

static bool virbuild_pass_canon(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;

    if (!vir::canon(&V->f))
        virbuild_fail(e, V->failure_reason ? V->failure_reason
                                           : VIRBUILD_FAILURE(build_failed));
    return true;
}

static bool virbuild_pass_shift_counts(CodegenContext *e)
{
    if (!codegen::virbuild_shift_counts_narrow(e))
        return false;
    virbuild_pass_canon(e);
    return true;
}

#define O VirbuildFactOrder
#define P VirbuildFactPreds
#define D VirbuildFactDoms
#define U VirbuildPassFlagChangeUnknown

/* one row per step of the pipeline, in its order (quality-vir-build.md 3.1); the file is the pass's.
   Not constexpr: the rows on VIR look their pass up (pass_find) at start-up. */
static const VirbuildPass virbuild_passes[] = {
    /* name                 run                    needs   makes  keeps      flags, vir (the registry entry of a VIR pass's row: none yet) */
    {.name = "thread",
     .run = virbuild_pass_thread,
     .needs = 0,
     .makes = 0,
     .keeps = 0,
     .flags = U,
     .vir = nullptr}, /* cfg.c */
    {.name = "rpo",
     .run = virbuild_pass_rpo,
     .needs = 0,
     .makes = O,
     .keeps = O,
     .flags = U | VirbuildPassFlagRequired,
     .vir = nullptr}, /* cfg.c */
    {.name = "preds",
     .run = virbuild_pass_preds,
     .needs = O,
     .makes = P,
     .keeps = O | P,
     .flags = U | VirbuildPassFlagRequired,
     .vir = nullptr}, /* cfg.c */
    {.name = "seal",
     .run = virbuild_pass_seal,
     .needs = O | P,
     .makes = 0,
     .keeps = O | P | D,
     .flags = U | VirbuildPassFlagRequired,
     .vir = nullptr}, /* pipeline.c */
    {.name = "trivial",
     .run = virbuild_parameters_trivial_remove,
     .needs = P,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFixedPoint | VirbuildPassFlagFromO1,
     .vir = nullptr}, /* block-parameters.c */
    {.name = "to-vir",
     .run = virbuild_pass_to_vir,
     .needs = O | P,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOnVir |
              VirbuildPassFlagPassesLast,
     .vir = nullptr}, /* pipeline.c, to-vir.c */
    {.name = "canon",
     .run = virbuild_pass_canon,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOnVir |
              VirbuildPassFlagPassesLast,
     .vir = nullptr}, /* vir/vir.cpp */
    /* a call of the function to itself, returned as it is, becomes a jump to its start
       (vir/pass/tail-recursion.cpp), as clang's tail recursion elimination */
    {.name = "tail-recursion",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("tail-recursion", 14)},
    /* a slot whose address does not escape becomes SSA values, then a block parameter whose
       operands are all one value is that value (vir/pass/slot-promotion.cpp) */
    {.name = "promote",
     .run = virbuild_pass_slots_drop_unused,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("promote", 7)}, /* vir/pass/slot-promotion.cpp */
    {.name = "trivial-promoted",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)}, /* vir/pass/trivial-parameters.cpp */
    /* required: a load of a slot's bytes the last store wrote is that store's value
       (vir/alias.cpp's rules; the builder's store table answered them during the walk) */
    {.name = "slot-forwarding",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("slot-forwarding",
                           15)}, /* vir/pass/slot-forwarding.cpp */
    /* required: a store to a slot nothing reads goes (vir/alias.cpp's rules), and the slot with it
       (to-vir left such stores out as it emitted, at every level) */
    {.name = "dead-stores",
     .run = virbuild_pass_slots_drop_unused,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOnVir |
              VirbuildPassFlagPassesLast,
     .vir = vir::pass_find("dead-stores", 11)}, /* vir/pass/dead-stores.cpp */
    /* -O0, -O1: an instruction whose operands are all constants is its constant, as clang's IR
       builder folds at every level (-O2's simplify below does this and more) */
    {.name = "fold-constants",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagBelowO2,
     .vir = vir::pass_find("fold-constants", 14)}, /* vir/pass/simplify.cpp */
    /* -O0, -O1, x86-64: an access's address computation moved to right before it (computed
       again for each access of the block that shares it), so the lowering makes one operand */
    {.name = "address-sink",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagBelowO2 |
              VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("address-sink", 12)}, /* vir/pass/address-sink.cpp */
    /* a loop that ends, has no effect and computes nothing read after it goes
       (vir/pass/delete-loops.cpp); before the loop passes, which would work on it */
    {.name = "delete-loops",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("delete-loops", 12)}, /* vir/pass/delete-loops.cpp */
    /* a straight-line loop of a constant trip count unrolled in full, for the simplifier after
       it to fold the counter (vir/pass/unroll.cpp) */
    {.name = "unroll",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    /* a loop that branches or calls inside, bounded by a counter's test to a few rounds,
       unrolled in full (vir/pass/unroll-branches.cpp); its values read after it go through
       slots that promote-again makes values again */
    {.name = "unroll-branches",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("unroll-branches",
                           15)}, /* vir/pass/unroll-branches.cpp */
    {.name = "simplify-peeled",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a loop peeled in front, whose copy ran it to its end: the entry leaves it (vir/pass/unroll-branches.cpp) */
    {.name = "loop-entry-fold",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("loop-entry-fold", 15)},
    /* the simplifier (vir/pass/simplify.cpp): algebraic rules, value numbering, loads forwarded,
       dead code removed */
    {.name = "simplify",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a loop with branches whose counter the simplifier cleaned (a char, extended each round)
       is unrolled now (vir/pass/unroll-branches.cpp), and what it folds goes */
    {.name = "unroll-branches-again",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("unroll-branches", 15)},
    {.name = "simplify-branches",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* records copied no further than needed (a temporary's stores retargeted to the copy's
       destination, a callee's memory result written in place, a zeroed record's fields
       stored at the copy's destination): more slots promotable.  A temporary it empties is
       dropped (on the pre-IR it never became a VIR slot) */
    {.name = "aggregate-copy",
     .run = virbuild_pass_slots_drop_unused,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir,
     .vir = vir::pass_find("aggregate-copy",
                           14)}, /* vir/pass/aggregate-copy.cpp */
    /* a vector loaded from a slot its element stores have just filled is built from the values
       (the set intrinsics): the slot is then only stored to, for promote-again */
    {.name = "vector-elements",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir,
     .vir = vir::pass_find("vector-elements",
                           15)}, /* vir/pass/vector-elements.cpp */
    /* a load through a select or block parameter of slot addresses loads each slot and chooses
       the value: the addresses then go no further, for promote-again */
    /* -O0, -O1, x86-64: the same pass on the unoptimized VIR, where the lanes of a set intrinsic
       are separate loads (nothing proves them equal): a 256-bit vector read back whole from
       narrower element stores is built in registers, not stalled on (store forwarding does
       not join stores) */
    {.name = "x86-vector-elements-below-o2",
     .run = virbuild_pass_x86_vector_elements,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagBelowO2,
     .vir = nullptr}, /* arch/x64/vir/vector-elements.cpp */
    /* vector-elements' 256- and 512-bit vectors, x86-64's own */
    {.name = "x86-vector-elements",
     .run = virbuild_pass_x86_vector_elements,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagTargetX64,
     .vir = nullptr}, /* arch/x64/vir/vector-elements.cpp */
    {.name = "slot-address-loads",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("slot-address-loads",
                           18)}, /* vir/pass/slot-address-loads.cpp */
    /* simplifying can free a slot's address (an inlined call's pointer argument parked as an
       integer comes back as i2p(p2i $slot)), and aggregate-copy, vector-elements and
       slot-address-loads make slots promotable: promote again, on VIR; its row then drops the slots it emptied */
    {.name = "promote-again",
     .run = virbuild_pass_slots_drop_unused,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("promote", 7)}, /* vir/pass/slot-promotion.cpp */
    /* after promote-again changed something (the last row before this that is not one of the
       mechanical ones): a block parameter whose operands are all one value is that value,
       then the simplifier on what promotion forwarded */
    {.name = "trivial-again",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)}, /* vir/pass/trivial-parameters.cpp */
    {.name = "simplify-again",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a copy into a slot that the folds above left unread goes, and the slot with it
       (a string a loop read by constants) */
    {.name = "dead-stores-again",
     .run = virbuild_pass_slots_drop_unused,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("dead-stores", 11)}, /* vir/pass/dead-stores.cpp */
    /* a 64-bit parameter of which only the low half is read is a 32-bit one (a counter made
       wide and narrow again each round), then the simplifier on what that leaves */
    {.name = "narrow-parameters",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("narrow-parameters", 17)},
    {.name = "simplify-narrowed",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* the passes on VIR (vir/pass.h, doc/PLAN-vir-passes.md P0), between canon and the lowering;
       compact is off unless asked for (+compact): the bridge's own test */
    /* two branches to a common destination become one (and before that, brifs on constants and
       jumps through a block that only tests its parameter) */
    {.name = "condition-merge",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("condition-merge",
                           15)}, /* vir/pass/condition-merge.cpp */
    /* a merged or threaded condition can leave constants for the simplifier (xor $1 of a
       known flag, a branch on a constant) */
    {.name = "simplify-merged",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* diamonds and triangles into selects, then the trivial parameters that leaves */
    {.name = "if-conversion",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir =
         vir::pass_find("if-conversion", 13)}, /* vir/pass/if-conversion.cpp */
    /* a loop whose branches if-conversion made selects is straight-line now: unrolled as the
       others (clang unrolls before simplifying its control flow; a selection loop over a
       3-entry cluster) */
    {.name = "unroll-converted",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    /* the simplifier again, when unroll-converted unrolled */
    {.name = "simplify-unrolled",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* the loop that unrolled had a bound the loops before it kept from being constant */
    {.name = "unroll-folded",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    {.name = "simplify-folded",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* the loop vectorizer and the loop constants (one pass: the constants go in front of the
       vector loop when there is one) */
    {.name = "vectorize",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("vectorize", 9)}, /* vir/pass/vectorize.cpp */
    /* an innermost scalar loop's constants made once in front of it (vir/pass/hoist-loop-constants.cpp;
       the vectorizer makes its own loops' */
    {.name = "hoist-loop-constants",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("hoist-loop-constants", 20),
     .option = &cc::Optimizations::hoist_loop_constants},
    {.name = "dead-params",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("dead-params", 11)}, /* vir/pass/dead-params.cpp */
    {.name = "join-blocks",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("join-blocks", 11)}, /* vir/pass/join-blocks.cpp */
    /* a store that a later one to the same address overwrites, nothing reading between, goes */
    {.name = "overwritten-stores",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("overwritten-stores", 18)},
    /* a sum of products by one constant is the product of the sum (vir/pass/factor-sums.cpp),
       then the simplifier on what that leaves */
    {.name = "factor-sums",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("factor-sums", 11)},
    {.name = "simplify-factored",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* x86-64's rules on its vector operators (pmaxsw from a compare and select, a reassociated
       difference, pand with all ones, a shift by an immediate), once the blocks are joined (a sum
       and the difference it reads in one block) */
    {.name = "x86-operators",
     .run = virbuild_pass_x86_operators,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagTargetX64,
     .vir = nullptr}, /* arch/x64/vir/operators.cpp */
    {.name = "address-clone",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("address-clone", 13),
     .option =
         &cc::Optimizations::address_clone}, /* vir/pass/address-clone.cpp */
    /* the constant of an index is the displacement (vir/pass/address-offsets.cpp) */
    {.name = "address-offsets",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("address-offsets", 15)},
    {.name = "carry-placement",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("carry-placement", 15),
     .option =
         &cc::Optimizations::carry_flags}, /* vir/pass/carry-placement.cpp */
    /* the pointers a loop advances by a constant made from its counter (vir/pass/pointer-inductions.cpp) */
    {.name = "pointer-inductions",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("pointer-inductions", 18)},
    /* a loop counter's scaled value (an array walk's byte offset) a counter of its own, as
       clang's loop strength reduction does (vir/pass/induction-offsets.cpp) */
    {.name = "induction-offsets",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("induction-offsets", 17)},
    /* the parameters pointer-inductions left unread, and the advances that fed them */
    {.name = "dead-params-again",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("dead-params", 11)},
    /* the symbols the byte offsets read, made once in front of the loop */
    {.name = "hoist-loop-constants-again",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("hoist-loop-constants", 20),
     .option = &cc::Optimizations::hoist_loop_constants},
    /* a small vector loop of an even constant trip count runs its body twice a round, as
       clang's partial unrolling does (vir/pass/unroll-two.cpp) */
    {.name = "unroll-two",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir,
     .vir = vir::pass_find("unroll-two", 10)},
    {.name = "hoist-loop-addresses",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("hoist-loop-addresses", 20),
     .option =
         &cc::Optimizations::
             hoist_loop_addresses}, /* vir/pass/hoist-loop-addresses.cpp */
    {.name = "hoist-loop-loads",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("hoist-loop-loads", 16),
     .option = &cc::Optimizations::
                   hoist_loop_loads}, /* vir/pass/hoist-loop-loads.cpp */
    /* -O1, x86-64, again (-O0 runs no simplifier): what the simplifier shared (a scaled index two accesses read)
       is computed at each access, so each folds into its addressing mode */
    {.name = "address-sink-late",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | VirbuildPassFlagFromO1 |
              VirbuildPassFlagBelowO2 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("address-sink", 12)}, /* vir/pass/address-sink.cpp */
    {.name = "increment-sink",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("increment-sink", 14),
     .option =
         &cc::Optimizations::sink_increments}, /* vir/pass/increment-sink.cpp */
    /* two shifts of a value and their or: one rotate (x86-64; arm64's lowering has none yet) */
    {.name = "rotate-form",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir |
              VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("rotate-form", 11)}, /* vir/pass/rotate-form.cpp */
    /* after every rewrite of the simplifier, which expects a count of the shifted value's type
       and makes one again (shift-counts.cpp); then canon for the conversions left unused */
    {.name = "shift-counts",
     .run = virbuild_pass_shift_counts,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = nullptr}, /* shift-counts.cpp */
    {.name = "compact",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagOnVir | PassOffByDefault,
     .vir = vir::pass_find("compact", 7)},
    {.name = "redundant-extensions",
     .run = nullptr,
     .needs = 0,
     .makes = 0,
     .keeps = O | P | D,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagOnVir,
     .vir = vir::pass_find("redundant-extensions", 20),
     .option =
         &cc::Optimizations::
             redundant_extensions}, /* vir/pass/redundant-extensions.cpp */
};
#define VIRBUILD_PASS_COUNT                                                    \
    ((uint32_t)(sizeof virbuild_passes / sizeof *virbuild_passes))
static_assert(sizeof virbuild_passes / sizeof *virbuild_passes < 128,
              "VirbuildRowSet keeps a bit per row");

#undef O
#undef P
#undef D
#undef U

VPRIV const VirbuildPass *virbuild_pass_list(uint32_t *n)
{
    *n = VIRBUILD_PASS_COUNT;
    return virbuild_passes;
}

/* ---------------- the switch ---------------- */

static uint64_t
    virbuild_pass_read_cost; /* instructions of a vperformance_now pair (time) */
static thread_local uint64_t
    virbuild_pass_overhead; /* instructions this thread spent timing passes, not yet taken */
static port::Once virbuild_pass_read_cost_once = PORT_ONCE_INIT;

/* the job ends: a message and, where it helps, the passes there are */
static VNORETURN void virbuild_pass_switch_error(const char *what,
                                                 const char *s, size_t n)
{
    char msg[1024];
    auto k = static_cast<size_t>(
        snprintf(msg, sizeof msg, "-fvir-passes: %s %.*s (passes:", what,
                 static_cast<int>(n), s));

    for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT && k < sizeof msg; i++)
        k += static_cast<size_t>(snprintf(
            msg + k, sizeof msg - k, " %s%s", virbuild_passes[i].name,
            virbuild_passes[i].flags & VirbuildPassFlagRequired ? "*" : ""));
    if (k < sizeof msg)
        snprintf(msg + k, sizeof msg - k, "; * required)");
    common::job_fail(msg);
}

static uint32_t virbuild_pass_switch_find(const char *s, size_t n)
{
    for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT; i++)
        if (strlen(virbuild_passes[i].name) == n &&
            !memcmp(virbuild_passes[i].name, s, n))
            return i;
    virbuild_pass_switch_error("unknown pass", s, n);
}

/* A+B+C (to `end`) as row bits */
static VirbuildRowSet virbuild_pass_switch_names_parse(const char *s,
                                                       const char *end)
{
    VirbuildRowSet m = {};

    while (s < end) {
        const char *q = static_cast<const char *>(
            memchr(s, '+', static_cast<size_t>(end - s)));

        if (!q)
            q = end;
        m |= VirbuildRowSet::row(
            virbuild_pass_switch_find(s, static_cast<size_t>(q - s)));
        s = q + 1;
    }
    return m;
}

static const char *virbuild_fact_name(uint32_t f)
{
    if (f & VirbuildFactOrder) {
        return "the block order";
    }
    if (f & VirbuildFactPreds) {
        return "the predecessor lists";
    }
    return "the dominators";
}

/* what two reads of the counters cost, taken off every pass's count */
static void virbuild_pass_read_cost_measure()
{
    uint64_t best = UINT64_MAX;

    for (int r = 0; r < 8; r++) {
        port::Perf a = port::performance_now(), b = port::performance_now();

        common::keep_min(best, port::performance_subtract(b, a).ins);
    }
    virbuild_pass_read_cost = best;
}

/* -fvir-dump-after=PASS[@FUNCTION], PASS `all` (each) or a row: a row from canon on (VIR before canon is not in the layout the
   parser reads, SPEC-vir 2.3) */
static void virbuild_dump_after_read(VirbuildPassSwitch *w, const char *s)
{
    const char *at = strchr(s, '@');
    size_t n = strlen(s);
    uint32_t canon = virbuild_pass_switch_find("canon", 5), i = 0;

    if (at) {
        n = static_cast<size_t>(at - s);
        w->dump_function = at + 1;
    }
    if (n == 3 && !memcmp(s, "all", 3)) {
        w->dump_after_all = true;
        i = canon;
    } else {
        i = virbuild_pass_switch_find(s, n);
    }
    if (i < canon)
        virbuild_pass_switch_error(
            "-fvir-dump-after: VIR is printed from canon on, not after", s, n);
    w->dump_after = i + 1;
}

VPRIV void virbuild_pass_switch_read(VirbuildPassSwitch *w, const char *s,
                                     const char *dump_after)
{
    VirbuildRowSet req = {}, only = {}, plus = {}, off = {};
    uint32_t valid = 0;
    char msg[200];

    *w = VCC_LITERAL(VirbuildPassSwitch, 0);

    for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT; i++)
        if (virbuild_passes[i].flags & VirbuildPassFlagRequired)
            req |= VirbuildRowSet::row(i);
        else if (virbuild_passes[i].flags & PassOffByDefault)
            off |= VirbuildRowSet::row(i);
    while (s && *s) {
        const char *e = strchr(s, ',');
        size_t n = 0;

        if (!e)
            e = s + strlen(s);
        n = static_cast<size_t>(e - s);
        if (n == 4 && !memcmp(s, "time", 4))
            w->time = true;
        else if (n == 6 && !memcmp(s, "verify", 6))
            w->verify = VirbuildRowSet::all();
        else if (n == 8 && !memcmp(s, "analyses", 8))
            w->analyses = true;
        else if (n > 7 && !memcmp(s, "verify=", 7))
            w->verify |= virbuild_pass_switch_names_parse(s + 7, e);
        else if (n > 1 && s[0] == '+')
            plus |=
                VirbuildRowSet::row(virbuild_pass_switch_find(s + 1, n - 1));
        else if (n > 5 && !memcmp(s, "only=", 5))
            only |= virbuild_pass_switch_names_parse(s + 5, e);
        else if (n > 1 && s[0] == '-') {
            uint32_t i = virbuild_pass_switch_find(s + 1, n - 1);

            if (virbuild_passes[i].flags & VirbuildPassFlagRequired)
                virbuild_pass_switch_error("cannot leave out the required pass",
                                           s + 1, n - 1);
            w->skip |= VirbuildRowSet::row(i);
        } else if (n)
            virbuild_pass_switch_error("unknown item", s, n);
        if (*e) {
            s = e + 1;
        } else {
            s = e;
        }
    }
    if (only)
        w->skip |= ~(only | req);
    else
        w->skip |=
            off & ~plus; /* the rows that are off unless asked for (+NAME) */
    /* a VIR row carries its registry entry's name, or that name and a suffix (simplify-unrolled:
       a pass that runs at several places) */
    for (const auto &pass : virbuild_passes) {
        if (!pass.vir)
            continue;
        size_t n = strlen(pass.vir->name);
        if (strncmp(pass.vir->name, pass.name, n) ||
            (pass.name[n] && pass.name[n] != '-')) {
            snprintf(msg, sizeof msg,
                     "the VIR builder's row %s runs the VIR pass %s", pass.name,
                     pass.vir->name);
            VBUG(msg);
        }
    }
    /* to-vir: checked after canon, the next row (VIR before canon is not in the verifier's layout);
       a row that runs a VIR pass, or any other row, keeps its own check */
    for (uint32_t i = 0; i + 1 < VIRBUILD_PASS_COUNT; i++)
        if (w->verify.has(i) && virbuild_passes[i].run == virbuild_pass_to_vir)
            w->verify = (w->verify & ~VirbuildRowSet::row(i)) |
                        VirbuildRowSet::row(i + 1);
    /* (the rows off by default alone do not take the instrumented path: virbuild_function_emit skips them) */
    w->active = static_cast<bool>(w->skip & ~(off & ~plus)) ||
                static_cast<bool>(w->verify) || w->time;
    if (dump_after)
        codegen::virbuild_dump_after_read(w, dump_after);
    if (w->time)
        port::once(&virbuild_pass_read_cost_once,
                   virbuild_pass_read_cost_measure);
    /* every pass that runs finds the facts it needs, whichever conditional rows run */
    for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT; i++) {
        const VirbuildPass *p = &virbuild_passes[i];
        uint32_t after = 0;

        if (w->skip.has(i))
            continue;
        if (p->needs & ~valid) {
            snprintf(msg, sizeof msg,
                     "-fvir-passes: pass %s needs %s, which no pass before it "
                     "leaves valid",
                     p->name, virbuild_fact_name(p->needs & ~valid));
            common::job_fail(msg);
        }
        after = (valid & p->keeps) | p->makes;
        if (p->flags & VirbuildPassFlagIfPreviousChanged) {
            valid = valid & after;
        } else {
            valid = after;
        }
    }
}

/* ---------------- running a row ---------------- */

/* the function's name, for the messages of the check */
static const char *virbuild_function_name(CodegenContext *e, char *buf,
                                          size_t n);

/* per TU counters, see below: the instructions a VIR pass rewrote or removed */
static void vir_count_changes(CodegenUnit *E, uint32_t row, uint64_t changes);

/* vir::PassContext::symbol_owns_storage: a variable defined in this unit (or tentatively), not weak and
 * not an alias, so no other symbol names its bytes */
static bool virbuild_symbol_owns_storage(const void *data, uint32_t ref)
{
    const auto *c = static_cast<const cc::Context *>(data);

    if (CODEGEN_REFERENCE_KIND(ref) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y = SymbolInfo::of(c, CODEGEN_REFERENCE_INDEX(ref), false);
    if (y.kind != cc::AstSymbolVariable || (y.flags & cc::AstSymbolFlagWeak) ||
        !(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    return !y.attributes->alias;
}

/* The adapter: a VIR pass's row runs its registry entry on V->f.  A pass cannot fail the function, but
 * a limit reached while it appends is the build's failure (the function goes to the direct emitter), and so
 * is a stale analysis its `keeps` claims (checked with -fvir-passes=verify or =analyses). */
static bool virbuild_pass_vir_run(CodegenContext *e, const VirbuildPass *p)
{
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;

    const cc::Optimizations *on = &e->unit->options->optimize;

    if (p->option && !(on->*(p->option)))
        return false;
    vir::PassContext ctx = {.budget = vir::VirPassBudget,
                            .checked = static_cast<bool>(w->verify),
                            .check_analyses = w->analyses};
    vir::SimplifyHost host = codegen::virbuild_simplify_host(e);

    ctx.simplify_host = &host;
    ctx.simplifies_after = e->unit->options->opt >= 2;
    std::array<char, 130> name;
    const cc::VirAids &aid = e->unit->options->vir_aid;
    if (aid.bisect) {
        ctx.bisect = true;
        ctx.bisect_limit = aid.bisect_limit;
        ctx.bisect_print = aid.bisect_print;
        ctx.bisect_function = aid.bisect_function;
        ctx.function_name = virbuild_function_name(e, name.data(), name.size());
    }
    ctx.no_vectorize = !on->vectorize; /* (unroll asks too) */
    ctx.ccmp = static_cast<uint8_t>(e->unit->options->vir_aid.ccmp);
    /* -fvectorize, -fhoist-loop-constants; neither with -mgeneral-regs-only */
    if (p->flags & VirbuildPassFlagVectorGate) {
        if (e->unit->options->general_regs_only)
            return false;
        ctx.no_vectorize = !on->vectorize;
        ctx.no_hoist_loop_constants = !on->hoist_loop_constants;
        ctx.symbol_owns_storage = virbuild_symbol_owns_storage;
        ctx.symbol_data = e->compile_context;
        if (e->vir_builder->f.target == vir::Target::X8664linux)
            ctx.x86_operator_code = x64_x86_operator_code;
        if (on->vectorize && e->unit->options->vir_aid.vectorize_report)
            ctx.vectorize_report =
                virbuild_function_name(e, name.data(), sizeof name);
    }
    std::array<char, 160> err;
    bool changed =
        vir::pass_run(&e->vir_builder->f, p->vir, &ctx, err.data(), sizeof err);

    if (vir::is_failed())
        virbuild_fail(e, VIRBUILD_FAILURE(build_failed));
    if (err[0]) {
        std::array<char, 130> nm;

        fprintf(stderr, "vcc vir-verify: pass=%s function=%s: %s\n", p->name,
                virbuild_function_name(e, nm.data(), sizeof nm), err.data());
        virbuild_fail(e, VIRBUILD_FAILURE(verifier_rejected));
    }
    if (ctx.changes && e->unit->vir_statistics)
        vir_count_changes(e->unit, static_cast<uint32_t>(p - virbuild_passes),
                          ctx.changes);
    return changed;
}

/* one call of a row's pass */
static bool virbuild_pass_call(CodegenContext *e, const VirbuildPass *p)
{
    if (p->vir) {
        bool changed = virbuild_pass_vir_run(e, p);

        /* (a VIR row's run, if any: what the builder does after the pass) */
        if (changed && p->run)
            p->run(e);
        return changed;
    }
    return p->run(e);
}

/* one row: its pass, to a fixed point if it says so; whether it changed anything */
VPRIV bool virbuild_pass_step(CodegenContext *e, const VirbuildPass *p)
{
    bool changed = virbuild_pass_call(e, p);

    if (changed && (p->flags & VirbuildPassFlagFixedPoint))
        while (virbuild_pass_call(e, p))
            ;
    return changed;
}

/* per TU (keyed by its emitter, so codegen-internal.h gains no field): counters per row, plus @build and @lower */
struct VirbuildPassCount {
    uint64_t runs, changed, instructions, checked, changes;
};
struct VirbuildPassTu {
    CodegenUnit *E;
    std::array<VirbuildPassCount, VIRBUILD_PASS_COUNT + 2> c;
};

static port::Mutex virbuild_pass_count_mutex = PORT_MUTEX_INIT;
static VirbuildPassTu *virbuild_pass_count_units;
static uint32_t vir_count_n, virbuild_pass_count_capacity;

/* the TU's counters (made on first use); call with virbuild_pass_count_mutex held; NULL: out of memory */
static VirbuildPassTu *virbuild_pass_counts_find(CodegenUnit *E)
{
    for (uint32_t i = 0; i < vir_count_n; i++)
        if (virbuild_pass_count_units[i].E == E)
            return &virbuild_pass_count_units[i];
    if (vir_count_n == virbuild_pass_count_capacity) {
        uint32_t nc = 0;
        if (virbuild_pass_count_capacity) {
            nc = 2 * virbuild_pass_count_capacity;
        } else {
            nc = 8;
        }
        auto *t = static_cast<VirbuildPassTu *>(
            realloc(virbuild_pass_count_units, nc * sizeof(VirbuildPassTu)));

        if (!t)
            return nullptr;
        virbuild_pass_count_units = t, virbuild_pass_count_capacity = nc;
    }
    virbuild_pass_count_units[vir_count_n] =
        VCC_LITERAL(VirbuildPassTu, .E = E);
    return &virbuild_pass_count_units[vir_count_n++];
}

static void virbuild_pass_count_add(CodegenUnit *E, uint32_t row, bool ran,
                                    bool changed, uint64_t ins, bool checked)
{
    VirbuildPassTu *t = nullptr;

    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(E);
    if (t) {
        t->c[row].runs += ran;
        t->c[row].changed += changed;
        t->c[row].instructions += ins;
        t->c[row].checked += checked;
    }
    port::mutex_unlock(&virbuild_pass_count_mutex);
}

static void vir_count_changes(CodegenUnit *E, uint32_t row, uint64_t changes)
{
    VirbuildPassTu *t = nullptr;

    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(E);
    if (t)
        t->c[row].changes += changes;
    port::mutex_unlock(&virbuild_pass_count_mutex);
}

/* row @build or @lower ran `instructions`, of which the timing of the passes inside it is taken off */
VPRIV void virbuild_pass_note(CodegenUnit *E, uint32_t row,
                              uint64_t instructions)
{
    uint64_t o = virbuild_pass_overhead + virbuild_pass_read_cost;

    virbuild_pass_overhead = 0;
    uint64_t selected = 0;
    if (instructions > o) {
        selected = instructions - o;
    } else {
        selected = 0;
    }
    virbuild_pass_count_add(E, row, true, false, selected, false);
}

static const char *virbuild_function_name(CodegenContext *e, char *buf,
                                          size_t n)
{
    const common::Vident *id =
        &common::intern_ents[SymbolInfo::of(e->compile_context,
                                            e->walk_state->function_symbol,
                                            false)
                                 .name_id];

    snprintf(buf, n, "%.*s", static_cast<int>(id->len), id->s);
    return buf;
}

/* the name of a symbol reference of the builder's VIR (CODEGEN_REFERENCE_MAKE): the assembler's,
   kind.N for the TLS forms */
static void virbuild_reference_name(void *context, uint32_t reference,
                                    char *buffer, size_t n)
{
    static const std::array<const char *, 9> kinds = {
        "", "", "", "", "", "tlsle", "tlsbase", "tlsoffset", "tlsgd"};
    auto *e = static_cast<CodegenContext *>(context);
    uint32_t k = CODEGEN_REFERENCE_KIND(reference),
             i = CODEGEN_REFERENCE_INDEX(reference);
    std::array<char, 4096> text;
    common::Tbuf t = {.p = text.data(), .n = 0, .cap = text.size() - 1};

    if (k >= kinds.size()) {
        snprintf(buffer, n, "ref.%u", reference);
    } else if (kinds[k][0]) {
        snprintf(buffer, n, "%s.%u", kinds[k], i);
    } else {
        codegen_reference_name_append(e->compile_context, &t, reference);
        snprintf(buffer, n, "%.*s", static_cast<int>(t.n), t.p);
    }
}

/* the asm statement of template id (c->asms) as a unit's asm */
static void virbuild_asm_template(void *context, uint32_t id, vir::Unit *u,
                                  vir::UnitAsm *out)
{
    auto *e = static_cast<CodegenContext *>(context);
    const cc::Context *c = e->compile_context;
    if (id &
        VIR_ASM_STENCIL) { /* an x86 builtin's stencil, not an asm statement */
        static constexpr std::array<const char *, 1> none = {nullptr};
        out->asm_template = "x86 stencil";
        out->output_count = out->input_count = out->clobber_count = 0;
        out->labels = 0;
        out->outputs = out->inputs = out->clobbers =
            const_cast<const char **>(none.data()); // const_cast: read only
        return;
    }
    const AstAsmStatement *a = &c->asms[id];
    auto string = [&](uint32_t s) {
        if (s)
            return c->strs[s - 1].s;
        return "";
    };
    auto strings = [&](uint32_t n) {
        return static_cast<const char **>(vir::unit_allocate(
            u, (static_cast<size_t>(n) + 1) * sizeof(char *)));
    };

    out->asm_template = string(a->tmpl);
    out->output_count = a->nout;
    out->input_count = a->nin;
    out->clobber_count = a->nclob;
    out->labels = a->nlabel;
    out->outputs = strings(a->nout);
    out->inputs = strings(a->nin);
    out->clobbers = strings(a->nclob);
    for (uint32_t k = 0; k < a->nout; k++)
        out->outputs[k] = string(a->ops[k].constraint);
    for (uint32_t k = 0; k < a->nin; k++)
        out->inputs[k] = string(a->ops[a->nout + k].constraint);
    for (uint32_t k = 0; k < a->nclob; k++)
        out->clobbers[k] = string(a->clob[k]);
}

/* -fvir-dump-after=all: a slot keeps its number from one dump to the next, in the upper bits of its flags
   (the passes drop slots, which renumbers the others); the new ones are numbered here */
constexpr uint32_t DUMP_SLOT_SHIFT = 8;

static void virbuild_dump_slots_number(vir::Function *f, common::Buffer *line)
{
    uint32_t next = 0;

    for (const auto &slot : common::vspan(f->slot, f->slot_count))
        next = std::max(next, slot.flags >> DUMP_SLOT_SHIFT);
    common::buffer_string_append(line, "; slots");
    for (auto &slot : common::vspan(f->slot, f->slot_count)) {
        if (!(slot.flags >> DUMP_SLOT_SHIFT))
            slot.flags |= ++next << DUMP_SLOT_SHIFT;
        common::buffer_format_append(line, " %u",
                                     slot.flags >> DUMP_SLOT_SHIFT);
    }
    common::buffer_string_append(line, "\n");
}

VPRIV void virbuild_dump_slots_unnumber(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;

    for (auto &slot : common::vspan(f->slot, f->slot_count))
        slot.flags &= (1u << DUMP_SLOT_SHIFT) - 1;
}

/* -fvir-dump-after: the function after row i, as a unit of its own, on stderr */
VPRIV void virbuild_function_dump_after(CodegenContext *e, uint32_t i)
{
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;
    std::array<char, 130> nm;
    common::Buffer b = {.p = nullptr};

    virbuild_function_name(e, nm.data(), nm.size());
    if (w->dump_function) { /* the whole identifier, not nm's shortened copy */
        const common::Vident *id =
            &common::intern_ents[SymbolInfo::of(e->compile_context,
                                                e->walk_state->function_symbol,
                                                false)
                                     .name_id];
        if (strlen(w->dump_function) != id->len ||
            memcmp(w->dump_function, id->s, id->len))
            return;
    }
    vir::UnitNamer namer = {.context = e,
                            .symbol = virbuild_reference_name,
                            .asm_template = virbuild_asm_template};

    vir::Function *f = &e->vir_builder->f;
    bool has_asm = false;
    common::Buffer slots = {.p = nullptr};

    if (w->dump_after_all)
        codegen::virbuild_dump_slots_number(f, &slots);

    for (const auto &in : common::vspan(f->insns, f->insn_count))
        has_asm = has_asm || in.op == vir::Op::Asm || in.op == vir::Op::Asmgoto;
    vir::print_function_unit(&b, f->target, f, &namer);
    /* (the compiler's asm descriptors, SPEC-vir 8.6's second paragraph, are not the unit's: rule A4
       reads the unit's form) */
    const char *verify = "";
    if (has_asm)
        verify = "; VERIFY: no\n";
    int fd = e->compile_context->o->vir_aid.dump_fd - 1;
    if (fd < 0)
        fd = 2; /* (no dump descriptor: standard error) */
    common::buffer_append(&slots, "", 1);
    /* (one unit at a time: the threads of a compile share the descriptor) */
    static port::Mutex dump_mutex = PORT_MUTEX_INIT;
    port::mutex_lock(&dump_mutex);
    dprintf(fd, "; function %s after %s\n%s%s%.*s", nm.data(),
            virbuild_passes[i].name, slots.p, verify, static_cast<int>(b.n),
            static_cast<const char *>(b.p));
    port::mutex_unlock(&dump_mutex);
    free(slots.p);
    free(b.p);
}

/* row i with what the switch asks for around it: timing, the check after it; valid: the facts (updated) */
VPRIV bool virbuild_pass_step_instrumented(CodegenContext *e, uint32_t i,
                                           uint32_t *valid)
{
    const VirbuildPass *p = &virbuild_passes[i];
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;
    bool count = w->time && e->unit->vir_statistics, check = w->verify.has(i),
         changed = false;
    port::Perf t0 = {.ins = 0, .cyc = 0}, t1 = {.ins = 0, .cyc = 0};

    if (count)
        t0 = port::performance_now();
    changed = virbuild_pass_step(e, p);
    if (count) {
        uint64_t ins = 0;

        t1 = port::performance_now();
        ins = port::performance_subtract(t1, t0).ins;
        uint64_t selected = 0;
        if (ins > virbuild_pass_read_cost) {
            selected = ins - virbuild_pass_read_cost;
        } else {
            selected = 0;
        }
        virbuild_pass_count_add(e->unit, i, true,
                                changed &&
                                    !(p->flags & VirbuildPassFlagChangeUnknown),
                                selected, check);
    } else if (check && e->unit->vir_statistics)
        virbuild_pass_count_add(e->unit, i, false, false, 0, true);
    *valid = (*valid & p->keeps) | p->makes;
    if (check) {
        char msg[200], nm[130];
        const char *bad = nullptr;

        if (p->flags & VirbuildPassFlagOnVir) {
            common::Buffer b = {.p = nullptr};
            uint32_t nerr = vir::verify(&e->vir_builder->f, nullptr, &b, 1);
            size_t k = 0;

            while (k < b.n && b.p[k] != '\n')
                k++;
            const char *selected_2 = nullptr;
            if (b.p) {
                selected_2 = b.p;
            } else {
                selected_2 = "";
            }
            snprintf(msg, sizeof msg, "%u verifier failures, the first: %.*s",
                     nerr, static_cast<int>(k), selected_2);
            free(b.p);
            if (nerr) {
                bad = msg;
            } else {
                bad = nullptr;
            }
        } else
            bad = virbuild_preir_check(e, *valid, msg, sizeof msg);
        if (bad) {
            fprintf(stderr, "vcc vir-verify: pass=%s function=%s: %s\n",
                    p->name, virbuild_function_name(e, nm, sizeof nm), bad);
            virbuild_fail(e, VIRBUILD_FAILURE(verifier_rejected));
        }
    }
    if (count) /* (the counting and the check are not the build's) */
        virbuild_pass_overhead +=
            port::performance_subtract(port::performance_now(), t1).ins +
            virbuild_pass_read_cost;
    return changed;
}

/* -fvir-passes=time or verify with -fvir-stats: the TU's lines (virbuild_statistics_print), then its counters go */
VPRIV void virbuild_pass_stats_print(CodegenUnit *E)
{
    const VirbuildPassSwitch *w = &E->vir_pass_switch;
    VirbuildPassTu *t = nullptr;

    if (!w->time && !w->verify)
        return;
    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(E);
    if (t) {
        for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT + 2; i++) {
            const VirbuildPassCount *c = &t->c[i];
            const char *name = nullptr;
            if (i < VIRBUILD_PASS_COUNT) {
                name = virbuild_passes[i].name;
            } else if (i == VIRBUILD_PASS_ROW_BUILD(VIRBUILD_PASS_COUNT)) {
                name = "@build";
            } else {
                name = "@lower";
            }
            std::array<char, 24> ch;

            if (i < VIRBUILD_PASS_COUNT && (w->skip.has(i)))
                continue;
            if (i < VIRBUILD_PASS_COUNT &&
                (virbuild_passes[i].flags & VirbuildPassFlagChangeUnknown))
                snprintf(ch.data(), sizeof ch, "-");
            else
                snprintf(ch.data(), sizeof ch, "%llu",
                         static_cast<unsigned long long>(c->changed));
            fprintf(
                stderr,
                "vcc vir-pass: pass=%s runs=%llu changed=%s instructions=%llu",
                name, static_cast<unsigned long long>(c->runs), ch.data(),
                static_cast<unsigned long long>(c->instructions));
            if (i < VIRBUILD_PASS_COUNT &&
                virbuild_passes[i]
                    .vir) /* the instructions it rewrote or removed (changed counts runs) */
                fprintf(stderr, " changes=%llu",
                        static_cast<unsigned long long>(c->changes));
            if (w->verify)
                fprintf(stderr, " checked=%llu",
                        static_cast<unsigned long long>(c->checked));
            fputc('\n', stderr);
        }
        *t = virbuild_pass_count_units[--vir_count_n];
    }
    port::mutex_unlock(&virbuild_pass_count_mutex);
}
} // namespace codegen
