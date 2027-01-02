/*
 * The VIR builder's pass table and -fvir-passes (builder.cppm).
 *
 * -fvir-passes=ITEM[,ITEM...], read once per TU (a test aid, not an optimization option):
 *   -NAME          leave pass NAME out (a required one: error)
 *   only=A+B+...   run exactly these, in table order, plus the required ones
 *   +NAME          run pass NAME, a row that is off unless asked for (PASS_OFF_BY_DEFAULT)
 *   verify         after every pass on VIR: vir_verify
 *                  (the first row is canon: VIR before it is not in the layout vir_verify
 *                  checks, SPEC-vir 2.3); a failure prints
 *                  "vcc vir-verify: pass=NAME function=F: MESSAGE" and the function
 *                  falls back (reason verifier_rejected)
 *   verify=A+B     ... after the passes named
 *   analyses       a VIR pass's `keeps` row is checked against a fresh computation
 *                  (vir_pass_context.check_analyses); verify asks for it too
 *   time           per pass: runs, runs that changed something, instructions (vperf,
 *                  read only when set); printed with -fvir-stats (virbuild_statistics_print):
 *                    vcc vir-pass: pass=NAME runs=N changed=N instructions=N [changes=N] [checked=N]
 *                  changes=N (rows of VIR
 *                  passes only) counts the instructions the pass rewrote or removed; the rows @build (the
 *                  walk and every pass) and @lower (the
 *                  target's lowering) are the totals a pass's share is taken of
 * A row with a `vir` entry runs that pass of the registry (vir/pass.h) on V->f.
 * An unknown pass or item fails the job with the list of passes.
 */
module;

#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/fail.h"
#include "common/literal.h"
#include "port/sync.h"

module codegen;

import :internal;
import :function;
import :builder;

extern "C++" {

namespace codegen
{

/* the passes without a "changed" result, and the ones on VIR (failure: virbuild_fail, as virbuild_finish did) */
static bool virbuild_pass_x86_operators(CodegenContext *e)
{
    uint64_t changes = 0;
    const bool sse41 = x86_feature_has(
        cc::x86_features_get(e->compile_context,
                             e->function_state->function_symbol),
        X86_FEATURE_SSE4_1);
    bool changed = codegen::x64_vir_operators_combine(
        e->compile_context, &e->vir_builder->f, sse41, &changes);

    /* (a rebuild that failed leaves f partly rebuilt: no later row may see it) */
    if (vir::is_failed())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    return changed;
}

static bool virbuild_pass_wasm_operators(CodegenContext *e)
{
    uint64_t changes = 0;

    const bool changed =
        codegen::wasm_vir_operators_combine(&e->vir_builder->f, &changes);
    if (vir::is_failed())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    return changed;
}

static bool virbuild_pass_x86_population(CodegenContext *e)
{
    if (x86_feature_has(
            cc::x86_features_get(e->compile_context,
                                 e->function_state->function_symbol),
            X86_FEATURE_POPCNT))
        return false;
    const bool changed = codegen::x64_vir_population_expand(&e->vir_builder->f);
    if (vir::is_failed())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    return changed;
}

static bool virbuild_pass_x86_vector_elements(CodegenContext *e)
{
    return codegen::x64_vir_vector_elements_build(&e->vir_builder->f) != 0;
}

/* the type of a 32- or 64-byte value the function being built may hold in one
 * register (AVX2, AVX-512BW), else Type::Void */
static vir::Type virbuild_wide_type(CodegenContext *e, uint64_t bytes)
{
    cc::Unit *c = e->compile_context;

    if (!target_is_x64(c) || (bytes != 32 && bytes != 64))
        return vir::Type::Void;
    unsigned feature = X86_FEATURE_AVX2;
    vir::Type type = vir::Type::I64x4;

    if (bytes == 64) {
        feature = X86_FEATURE_AVX512BW;
        type = vir::Type::I64x8;
    }
    if (!x86_feature_has(
            cc::x86_features_get(c, e->function_state->function_symbol),
            feature))
        return vir::Type::Void;
    return type;
}

/* after a VIR promotion: the VIR slots no slotaddr names any more go, the others are numbered
   again (a slot promoted on VIR has no VIR slot) */
static bool virbuild_pass_slots_drop_unused(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;
    vir::Function *f = &context->f;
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
    /* the constant table hashes slotaddr's slot; the renumbering is one to one, so the
       constants stay distinct and the function canonical */
    vir::constants_rehash(f);
    return true;
}

static bool virbuild_pass_canon(CodegenContext *e)
{
    VirbuildContext *context = e->vir_builder;

    if (!vir::canon(&context->f, false))
        virbuild_fail(e, context->failure_reason
                             ? context->failure_reason
                             : virbuild_failure(VirbuildFailureBuildFailed));
    return true;
}

static bool virbuild_pass_shift_counts(CodegenContext *e)
{
    if (!codegen::virbuild_shift_counts_narrow(e))
        return false;
    virbuild_pass_canon(e);
    return true;
}

/* one row per step of the pipeline, in its order; the file is the pass's.
   Not constexpr: the rows on VIR look their pass up (pass_find) at start-up. */
static const VirbuildPass virbuild_passes[] = {
    /* name                 run                    flags, vir (the registry entry of a VIR pass's row: none yet) */
    {.name = "canon",
     .run = virbuild_pass_canon,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagPassesLast,
     .vir = nullptr}, /* vir/vir.cpp */
    /* a count of bits where there is no POPCNT, behind the inliner: whose function it is in is
       known now */
    {.name = "x86-population",
     .run = virbuild_pass_x86_population,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagTargetX64,
     .vir = nullptr}, /* arch/x64/vir/population.cpp */
    /* an asm statement that is one vector instruction, an intrinsic of <arm_neon.h>, is that
       instruction, which the passes know computes only */
    {.name = "arm64-asm",
     .run = codegen::a64_vir_assembly_instructions,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = nullptr}, /* arch/a64/vir/assembly-instructions.cpp */
    /* a call of the function to itself, returned as it is, becomes a jump to its start
       (vir/pass/tail-recursion.cpp), as clang's tail recursion elimination */
    {.name = "tail-recursion",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("tail-recursion", 14)},
    /* a switch over the sizes with a memcpy in each case is one memcpy, of the size
       (vir/pass/default-cases.cpp) */
    {.name = "default-cases",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("default-cases", 13)},
    /* the C library's memcpy, memmove and memset of a few bytes in place: no slot's address goes to
       a call (vir/pass/memory-calls.cpp) */
    {.name = "memory-calls",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("memory-calls", 12)},
    /* a slot whose address does not escape becomes SSA values, then a block parameter whose
       operands are all one value is that value (vir/pass/slot-promotion.cpp) */
    {.name = "promote",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("promote", 7)}, /* vir/pass/slot-promotion.cpp */
    {.name = "trivial-promoted",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)}, /* vir/pass/trivial-parameters.cpp */
    /* sqrt, fmin, fmax and fabs computed in place (vir/pass/math-calls.cpp) */
    {.name = "math-calls",
     .run = nullptr,
     .flags = VirbuildPassFlagEveryLevel,
     .vir = vir::pass_find("math-calls", 10)},
    /* required: a load of a slot's bytes the last store wrote is that store's value
       (vir/alias.cpp's rules; the builder's store table answered them during the walk) */
    {.name = "slot-forwarding",
     .run = nullptr,
     .flags = VirbuildPassFlagRequired,
     .vir = vir::pass_find("slot-forwarding",
                           15)}, /* vir/pass/slot-forwarding.cpp */
    /* required: a store to a slot nothing reads goes (vir/alias.cpp's rules), and the slot with it
       (required at every level: lowerings rely on no such store being left) */
    {.name = "dead-stores",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagPassesLast,
     .vir = vir::pass_find("dead-stores", 11)}, /* vir/pass/dead-stores.cpp */
    /* -O0, -O1: an instruction whose operands are all constants is its constant, as clang's IR
       builder folds at every level (-O2's simplify below does this and more) */
    {.name = "fold-constants",
     .run = nullptr,
     .flags = VirbuildPassFlagBelowO2,
     .vir = vir::pass_find("fold-constants", 14)}, /* vir/pass/simplify.cpp */
    /* -O0, -O1, x86-64: an access's address computation moved to right before it (computed
       again for each access of the block that shares it), so the lowering makes one operand */
    {.name = "address-sink",
     .run = nullptr,
     .flags = VirbuildPassFlagBelowO2 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("address-sink", 12)}, /* vir/pass/address-sink.cpp */
    /* memory only written and freed goes, before the loop that did no more
       (vir/pass/unused-allocations.cpp) */
    {.name = "unused-allocations",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("unused-allocations", 18)},
    /* a loop that ends, has no effect and computes nothing read after it goes
       (vir/pass/delete-loops.cpp); before the loop passes, which would work on it */
    {.name = "delete-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("delete-loops", 12)}, /* vir/pass/delete-loops.cpp */
    /* a straight-line loop of a constant trip count unrolled in full, for the simplifier after
       it to fold the counter (vir/pass/unroll.cpp) */
    {.name = "unroll",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    /* a loop that branches or calls inside, bounded by a counter's test to a few rounds,
       unrolled in full (vir/pass/unroll-branches.cpp); its values read after it go through
       slots that promote-again makes values again */
    {.name = "unroll-branches",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("unroll-branches",
                           15)}, /* vir/pass/unroll-branches.cpp */
    {.name = "simplify-peeled",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a loop peeled in front, whose copy ran it to its end: the entry leaves it (vir/pass/unroll-branches.cpp) */
    {.name = "loop-entry-fold",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("loop-entry-fold", 15)},
    /* an address computed as an integer is a pointer and what is added to it, which the simplifier
       puts in front of each access (vir/pass/integer-addresses.cpp) */
    {.name = "integer-addresses",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("integer-addresses", 17)},
    /* the simplifier (vir/pass/simplify.cpp): algebraic rules, value numbering, loads forwarded,
       dead code removed */
    {.name = "simplify",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* `4 * k < 128` as k < 32, which the loop passes read (vir/pass/scaled-tests.cpp) */
    {.name = "scaled-tests",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("scaled-tests", 12)},
    /* a number behind `n == 5` is 5: behind the simplifier, which folded the 5, and in front of
       unroll-branches-again, whose loops then have a known count (vir/pass/tested-values.cpp) */
    {.name = "tested-values",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("tested-values", 13)},
    /* a loop with branches whose counter the simplifier cleaned (a char, extended each round)
       is unrolled now (vir/pass/unroll-branches.cpp), and what it folds goes */
    {.name = "unroll-branches-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("unroll-branches", 15)},
    {.name = "simplify-branches",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* the simplifier has read what the program promises; from here on the branches that say it are in
       the way (vir/pass/assumptions.cpp) */
    {.name = "assumptions",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("assumptions", 11)},
    /* ... of lengths that the simplifier made constants */
    {.name = "memory-calls-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("memory-calls", 12)},
    /* inlined bodies are chains of blocks until now, and what follows a slot's bytes
       (overwritten-stores) follows them in one block */
    {.name = "join-blocks-inlined",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("join-blocks", 11)},
    /* a variable whose address only seldom made calls have, a std::vector and the element that is pushed on it,
       is a slot of its own between them, which the next row promotes (vir/pass/slots-around-calls.cpp) */
    {.name = "slots-around-calls",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("slots-around-calls", 18)},
    /* (the rows from here to promote-again keep its answer for simplify-again: what it forwarded of
       C's inlined functions is simplified there) */
    {.name = "promote-simplified",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("promote", 7)},
    /* records copied no further than needed (a temporary's stores retargeted to the copy's
       destination, a callee's memory result written in place, a zeroed record's fields
       stored at the copy's destination): more slots promotable.  A temporary it empties is
       dropped */
    {.name = "aggregate-copy",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagOwnForm | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("aggregate-copy",
                           14)}, /* vir/pass/aggregate-copy.cpp */
    /* ... from constants: loaded from read-only data (vir/pass/vector-constants.cpp) */
    {.name = "vector-constants",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagTargetWasmSimd |
              VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("vector-constants", 16)},
    /* a vector loaded from a slot its element stores have just filled is built from the values
       (the set intrinsics): the slot is then only stored to, for promote-again */
    {.name = "vector-elements",
     .run = nullptr,
     .flags = VirbuildPassFlagOwnForm | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("vector-elements",
                           15)}, /* vir/pass/vector-elements.cpp */
    /* -O0, -O1, x86-64: the same pass on the unoptimized VIR, where the lanes of a set intrinsic
       are separate loads (nothing proves them equal): a 256-bit vector read back whole from
       narrower element stores is built in registers, not stalled on (store forwarding does
       not join stores) */
    {.name = "x86-vector-elements-below-o2",
     .run = virbuild_pass_x86_vector_elements,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagBelowO2,
     .vir = nullptr}, /* arch/x64/vir/vector-elements.cpp */
    /* vector-elements' 256- and 512-bit vectors, x86-64's own */
    {.name = "x86-vector-elements",
     .run = virbuild_pass_x86_vector_elements,
     .flags = VirbuildPassFlagTargetX64,
     .vir = nullptr}, /* arch/x64/vir/vector-elements.cpp */
    /* a load through a select or block parameter of slot addresses loads each slot and chooses
       the value: the addresses then go no further, for promote-again */
    {.name = "slot-address-loads",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("slot-address-loads",
                           18)}, /* vir/pass/slot-address-loads.cpp */
    /* a constructor's stores that the copy assigned over the object overwrites: the slot has
       one width then (vir/pass/overwritten-stores.cpp) */
    {.name = "overwritten-stores-early",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("overwritten-stores", 18)},
    /* a slot filled in pieces and read whole (vir/pass/merge-stores.cpp) */
    {.name = "merge-slot-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious |
              VirbuildPassFlagOwnForm,
     .vir = vir::pass_find("merge-slot-stores", 17)},
    /* a call whose virtual table the simplifier found, or whose callee an inlined function had as a
       parameter, is a call of a known function: inlined, the
       table runs again on what it brought (build-attempt.cpp) */
    {.name = "inline-found",
     .run = virbuild_pass_inline_found,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagPassesLast |
              VirbuildPassFlagRestart,
     .vir = nullptr},
    /* a vector put together of others' lanes is a shuffle of them (vir/pass/lane-moves.cpp) */
    {.name = "lane-moves",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagTargetWasmSimd |
              VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("lane-moves", 10)},

    /* simplifying can free a slot's address (an inlined call's pointer argument parked as an
       integer comes back as i2p(p2i $slot)), and aggregate-copy, vector-elements and
       slot-address-loads make slots promotable: promote again, on VIR; its row then drops the slots it emptied */
    {.name = "promote-again",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("promote", 7)}, /* vir/pass/slot-promotion.cpp */
    /* a parameter that carries a double's bits, as a copied record's slot leaves it */
    {.name = "float-parameters",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious |
              VirbuildPassFlagOwnForm,
     .vir = vir::pass_find("float-parameters", 16)},
    /* after promote-again changed something (the last row before this that is not one of the
       mechanical ones): a block parameter whose operands are all one value is that value,
       then the simplifier on what promotion forwarded */
    {.name = "trivial-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)}, /* vir/pass/trivial-parameters.cpp */
    /* floor(x) and what else depends on its arguments alone is called once (vir/pass/const-calls.cpp) */
    {.name = "const-calls",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("const-calls", 11)},
    {.name = "simplify-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a number put together from the bytes of another, or of one byte: from here on, where the
       members of a struct that is read whole are values (vir/pass/byte-order.cpp) */
    {.name = "byte-order",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("byte-order", 10)},
    /* `return x + f(y)`, whose addition is of values now (vir/pass/tail-recursion.cpp) */
    {.name = "tail-recursion-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("tail-recursion", 14)},
    /* the way out that is left passes the constant that joined the call's result (Shootout/fib2) */
    {.name = "trivial-recursion",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)},
    /* what __builtin_constant_p and __builtin_object_size ask, now that the calls are inlined and what they pass
       is simplified; then the ways that the answers close (not of a function that is optimized to be inlined, whose
       caller may know more; vir/pass/constant-questions.cpp) */
    {.name = "constant-questions",
     .run = nullptr,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOwnForm,
     .vir = vir::pass_find("constant-questions", 18)},
    {.name = "simplify-answered",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    {.name = "promote-answered",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("promote", 7)},
    /* ... the calls of _FORTIFY_SOURCE, whose sizes are known or never will be */
    {.name = "memory-calls-answered",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("memory-calls", 12)},
    /* what nothing reads once the calls are inlined, simplified and their objects are values: a
       branch that only chose such a value, then a loop (a std::vector destroying its ints), then
       the memory that it alone read (Misc/lowercase) */
    {.name = "dead-branches",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("dead-branches", 13)},
    /* (before the loop is turned, unrolled or vectorized; delete-loops takes what is left) */
    {.name = "fill-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("fill-loops", 10)},
    {.name = "delete-loops-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("delete-loops", 12)},
    /* (the first round's test and the count of rounds, often constants) */
    {.name = "simplify-emptied",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    {.name = "unused-allocations-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("unused-allocations", 18)},
    /* (the lanes that promotion and the copies above made constants) */
    {.name = "vector-constants-again",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagTargetWasmSimd |
              VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("vector-constants", 16)},
    /* a copy into a slot that the folds above left unread goes, and the slot with it
       (a string a loop read by constants; a vector lane-moves read out of its stores, which no
       promotion took: a store of one lane overlaps the whole) */
    {.name = "dead-stores-again",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("dead-stores", 11)}, /* vir/pass/dead-stores.cpp */
    /* a compare with null of a pointer that was accessed, now that the pointers are values */
    {.name = "null-checks",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("null-checks", 11),
     .option = &cc::Optimizations::
                   delete_null_pointer_checks}, /* vir/pass/null-checks.cpp */
    /* a 64-bit parameter of which only the low half is read is a 32-bit one (a counter made
       wide and narrow again each round), then the simplifier on what that leaves */
    {.name = "narrow-parameters",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("narrow-parameters", 17)},
    {.name = "simplify-narrowed",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* a switch that only chooses values computes them, before condition-merge threads its cases' jumps
       and if-conversion makes selects of the range check */
    {.name = "switch-values",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir =
         vir::pass_find("switch-values", 13)}, /* vir/pass/switch-values.cpp */
    /* the passes on VIR (vir/pass.h, doc/PLAN-vir-passes.md P0), between canon and the lowering;
       compact is off unless asked for (+compact): the bridge's own test */
    /* a loop that keeps a flag of two numbers is a loop for each, before its branches are selects */
    {.name = "loop-states",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("loop-states", 11)}, /* vir/pass/loop-states.cpp */
    {.name = "simplify-states",
     .run = nullptr,
     .flags = VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a branch that an earlier one on the same condition, or a constant, decides goes its way without the
       test: in front of condition-merge, which joins what is left */
    {.name = "thread-branches",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("thread-branches", 15)},
    /* two branches to a common destination become one */
    {.name = "condition-merge",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("condition-merge",
                           15)}, /* vir/pass/condition-merge.cpp */
    /* behind a threaded branch a path knows whether a slot's value is there: a store to the slot
       that no path reads goes (vir/pass/unread-stores.cpp), and with one width left the slot is
       a value from `promote-sunk` on (an empty std::optional's byte) */
    {.name = "unread-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("unread-stores", 13)},
    /* the extensions of a narrow variable that fits already (`set |= (uint16_t)(1u << v)`), which if-conversion
       would count as work of an arm: its limit is of instructions that stay */
    {.name = "redundant-extensions-early",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("redundant-extensions", 20),
     .option = &cc::Optimizations::redundant_extensions},
    /* diamonds and triangles into selects, then the trivial parameters that leaves */
    {.name = "if-conversion",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir =
         vir::pass_find("if-conversion", 13)}, /* vir/pass/if-conversion.cpp */
    /* a loop whose branches if-conversion made selects is straight-line now: unrolled as the
       others (clang unrolls before simplifying its control flow; a selection loop over a
       3-entry cluster) */
    {.name = "unroll-converted",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    /* the simplifier again, when if-conversion made selects (std::min's of two references, then
       a load: the choice of the two values) or unroll-converted unrolled */
    {.name = "simplify-unrolled",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* the loop that unrolled had a bound the loops before it kept from being constant */
    {.name = "unroll-folded",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("unroll", 6)}, /* vir/pass/unroll.cpp */
    {.name = "simplify-folded",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)}, /* vir/pass/simplify.cpp */
    /* a division by a constant is a product, behind the simplifiers, whose rules are for the
       division, and in front of what hoists a loop's constants */
    {.name = "constant-division",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagPassesLast,
     .vir = vir::pass_find("constant-division",
                           17)}, /* vir/pass/constant-division.cpp */
    /* a loop over a sorted constant table: a binary search without branches
       (vir/pass/sorted-table.cpp) */
    {.name = "sorted-table",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("sorted-table", 12),
     .option = &cc::Optimizations::sorted_tables},
    /* the sum of a short or a char is one of int, extended where it is read behind the loop */
    {.name = "demanded-bytes-summed",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("demanded-bytes", 14)},
    /* a record of two fields that is copied in one go, for the vectorizer: field by field */
    {.name = "copied-fields",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate,
     .vir =
         vir::pass_find("copied-fields", 13)}, /* vir/pass/copied-fields.cpp */
    /* the loop vectorizer and the loop constants (one pass: the constants go in front of the
       vector loop when there is one) */
    {.name = "vectorize",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("vectorize", 9)}, /* vir/pass/vectorize.cpp */
    /* the bytes it left, four a time */
    {.name = "vectorize-rest",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("vectorize-rest", 14)},
    /* of a loop with a constant count: how often the vector loop runs, and no rest where it left none */
    {.name = "simplify-vectorized",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* a loop that looks for the first element equal to a key: two aligned vectors a round
       (vir/pass/search-loops.cpp) */
    {.name = "search-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("search-loops", 12)},
    /* the short scalar loops that the vectorizer was left and did not take */
    {.name = "unroll-left",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("unroll-left", 11),
     .option = &cc::Optimizations::unroll_loops}, /* vir/pass/unroll.cpp */
    {.name = "simplify-left",
     .run = nullptr,
     .flags = VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* an innermost scalar loop's constants made once in front of it (vir/pass/hoist-loop-constants.cpp;
       the vectorizer makes its own loops' */
    {.name = "hoist-loop-constants",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("hoist-loop-constants", 20),
     .option = &cc::Optimizations::hoist_loop_constants},
    {.name = "dead-params",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("dead-params", 11)}, /* vir/pass/dead-params.cpp */
    {.name = "join-blocks",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("join-blocks", 11)}, /* vir/pass/join-blocks.cpp */
    /* the same once the lengths of the copies are known (an initializer list's memcpy) and the
       function is in few blocks */
    {.name = "lane-moves-late",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagTargetWasmSimd |
              VirbuildPassFlagTargetAsked | VirbuildPassFlagFromO1 |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("lane-moves", 10)},
    {.name = "simplify-moved",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    {.name = "dead-stores-moved",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("dead-stores", 11)},
    /* a number that goes from memory to a vector, or back, is a float, and a vector of two lanes
       is made of those alone (vir/pass/vector-scalars.cpp) */
    {.name = "vector-scalars",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("vector-scalars", 14)},
    /* a float compare and the select of its operands: one minss or maxss (x86-64); behind the
       vectorizer and if-conversion, which know the select, and in front of slp, as an x
       and a y are often the smaller and the larger of some */
    {.name = "float-extremes",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("float-extremes", 14)},
    /* a number put together from bytes loaded side by side is one load (vir/pass/byte-loads.cpp) */
    {.name = "byte-loads",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("byte-loads", 10)},
    /* bytes side by side that are the and, or or xor of two others are done at once (vir/pass/wide-logic.cpp) */
    {.name = "wide-logic",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("wide-logic", 10)},
    /* constants, or one value, stored side by side are stored at once (vir/pass/merge-stores.cpp) */
    {.name = "merge-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("merge-stores", 12)},
    /* a store that a later one to the same address overwrites, nothing reading between, goes */
    {.name = "overwritten-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("overwritten-stores", 18)},
    /* a sum of products by one constant is the product of the sum (vir/pass/factor-sums.cpp),
       then the simplifier on what that leaves */
    {.name = "factor-sums",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("factor-sums", 11)},
    {.name = "simplify-factored",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* doubles, floats and integers that straight code computes alike are lanes (vir/pass/slp.cpp);
       pair-stores then stores two pairs of floats at once */
    {.name = "slp",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("slp", 3),
     .option = &cc::Optimizations::slp_vectorize},
    /* a vector stored by its two lanes is stored at once (vir/pass/pair-stores.cpp) */
    {.name = "pair-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("pair-stores", 11)},
    /* x86-64's rules on its vector operators (pmaxsw from a compare and select, a reassociated
       difference, pand with all ones, a shift by an immediate), once the blocks are joined (a sum
       and the difference it reads in one block) */
    {.name = "x86-operators",
     .run = virbuild_pass_x86_operators,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagTargetAsked,
     .vir = nullptr}, /* arch/x64/vir/operators.cpp */
    /* WebAssembly's rules on its own (extmul from two extensions, andnot, a splat of bytes) */
    {.name = "wasm-operators",
     .run = virbuild_pass_wasm_operators,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetWasmSimd |
              VirbuildPassFlagWithPrevious,
     .vir = nullptr}, /* arch/wasm/vir/operators.cpp */
    /* what the joins of floats that row made are made of (vir/pass/lane-moves.cpp) */
    {.name = "lane-moves-joined",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagIfPreviousChanged | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("lane-moves", 10)},
    /* a division of 16-bit lanes, whose divisor is a constant now if it ever is, is a product
       (vir/pass/lane-division.cpp); the lowering has no other */
    {.name = "lane-division",
     .run = nullptr,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagFromO1 |
              VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("lane-division", 13)},
    {.name = "address-clone",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagFixedPoint,
     .vir = vir::pass_find("address-clone", 13),
     .option =
         &cc::Optimizations::address_clone}, /* vir/pass/address-clone.cpp */
    /* ... and the constant of a row, an array inside an object (vir/pass/row-offsets.cpp) */
    {.name = "row-offsets",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagFromO1,
     .vir = vir::pass_find("row-offsets", 11),
     .option = &cc::Optimizations::address_clone},
    /* the constant of an index is the displacement (vir/pass/address-offsets.cpp) */
    {.name = "address-offsets",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("address-offsets", 15)},
    {.name = "carry-placement",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("carry-placement", 15),
     .option =
         &cc::Optimizations::carry_flags}, /* vir/pass/carry-placement.cpp */
    /* the loop passes below take a loop of one back edge (vir/pass/separate-loops.cpp) */
    {.name = "separate-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("separate-loops", 14)},
    /* a load behind the loop's test may go in front of the loop when the test is there too */
    {.name = "guard-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("guard-loops", 11),
     .option =
         &cc::Optimizations::rotate_loops}, /* vir/pass/rotate-loops.cpp */
    /* a bound that the header loads (`i < s->n`) is one from outside the loop for the next two */
    {.name = "hoist-loop-loads-early",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("hoist-loop-loads", 16),
     .option = &cc::Optimizations::
                   hoist_loop_loads}, /* vir/pass/hoist-loop-loads.cpp */
    /* the terms of a sum that the loop does not change are one, for the next one to take */
    {.name = "group-invariants",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("group-invariants", 16)},
    /* what a loop computes from values it does not change, made once in front of it */
    {.name = "hoist-loop-values",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("hoist-loop-values", 17),
     .option = &cc::Optimizations::
                   hoist_loop_values}, /* vir/pass/hoist-loop-values.cpp */
    /* a variable in memory that every round stores becomes a slot for the loop, then a value */
    {.name = "sink-loop-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("sink-loop-stores", 16)},
    {.name = "promote-sunk",
     .run = virbuild_pass_slots_drop_unused,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged |
              VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("promote", 7)},
    {.name = "trivial-sunk",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)},
    /* branches on the variable that only wait for a value now (`if (j == 1) j = 2; else j = 3;`
       of a global: Misc/whetstone) */
    {.name = "if-conversion-sunk",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged |
              VirbuildPassFlagWithPrevious,
     .vir = vir::pass_find("if-conversion", 13)},
    {.name = "simplify-sunk",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* variables that keep their first value (vir/pass/steady-parameters.cpp), and what is then
       constant */
    {.name = "steady-parameters",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("steady-parameters", 17)},
    {.name = "simplify-steady",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* a loop whose work was hoisted in front of it or put behind it whole */
    {.name = "delete-loops-hoisted",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("delete-loops", 12)},
    {.name = "simplify-hoisted",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* one vector from in front of a loop stored twice side by side is a store of 32 bytes, with
       AVX (vir/pass/wide-stores.cpp) */
    {.name = "wide-stores",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagFromO1,
     .vir = vir::pass_find("wide-stores", 11)},
    /* the pointers a loop advances by a constant made from its counter (vir/pass/pointer-inductions.cpp) */
    {.name = "pointer-inductions",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("pointer-inductions", 18)},
    /* what a loop does not change of an index goes to the address's base, so that the counter alone
       is left for the next row (vir/pass/loop-bases.cpp) */
    {.name = "loop-bases",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("loop-bases", 10)},
    /* a loop counter's scaled value (an array walk's byte offset) a counter of its own, as
       clang's loop strength reduction does (vir/pass/induction-offsets.cpp) */
    {.name = "induction-offsets",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("induction-offsets", 17)},
    /* the parameters pointer-inductions left unread, and the advances that fed them */
    {.name = "dead-params-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("dead-params", 11)},
    /* the counters that are left and still extended each round (vir/pass/widen-counters.cpp) */
    {.name = "widen-counters",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("widen-counters", 14)},
    /* the parts of addresses that the rows above made more than once (vir/pass/common-values.cpp) */
    {.name = "common-values",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("common-values", 13)},
    /* a small vector loop of an even constant trip count runs its body twice a round, as
       clang's partial unrolling does (vir/pass/unroll-two.cpp) */
    {.name = "unroll-two",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("unroll-two", 10)},
    /* several rounds at a time of a small loop whose count is known when it starts */
    {.name = "unroll-counted",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("unroll-counted", 14),
     .option =
         &cc::Optimizations::unroll_loops}, /* vir/pass/unroll-counted.cpp */
    /* the rounds of a constant count, a constant; in front of the hoister, whose pinned
       addresses the simplifier folds back into their uses */
    {.name = "simplify-counted",
     .run = nullptr,
     .flags = VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("simplify", 8)},
    /* the copies' `i + 1` (vir/pass/address-offsets.cpp) */
    {.name = "address-offsets-unrolled",
     .run = nullptr,
     .flags = VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("address-offsets", 15)},
    /* the symbols the byte offsets read, made once in front of the loop */
    {.name = "hoist-loop-constants-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagVectorGate,
     .vir = vir::pass_find("hoist-loop-constants", 20),
     .option = &cc::Optimizations::hoist_loop_constants},
    {.name = "hoist-loop-addresses",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("hoist-loop-addresses", 20),
     .option =
         &cc::Optimizations::
             hoist_loop_addresses}, /* vir/pass/hoist-loop-addresses.cpp */
    {.name = "hoist-loop-loads",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("hoist-loop-loads", 16),
     .option = &cc::Optimizations::
                   hoist_loop_loads}, /* vir/pass/hoist-loop-loads.cpp */
    /* the test at the end, so that what the body loads may move in front of the loop */
    {.name = "rotate-loops",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("rotate-loops", 12),
     .option =
         &cc::Optimizations::rotate_loops}, /* vir/pass/rotate-loops.cpp */
    {.name = "hoist-loop-loads-rotated",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("hoist-loop-loads", 16),
     .option = &cc::Optimizations::
                   hoist_loop_loads}, /* vir/pass/hoist-loop-loads.cpp */
    /* ... and from what the loads read that have left it since */
    {.name = "hoist-loop-values-again",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("hoist-loop-values", 17),
     .option = &cc::Optimizations::
                   hoist_loop_values}, /* vir/pass/hoist-loop-values.cpp */
    /* (the subtrahend's own instruction has left the loop: vir/pass/falling-indexes.cpp) */
    {.name = "falling-indexes",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("falling-indexes", 15)},
    /* `sum[x] += ...` round by round without waiting for its own store */
    {.name = "loop-carried-loads",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("loop-carried-loads", 18),
     .option = &cc::Optimizations::
                   hoist_loop_loads}, /* vir/pass/loop-carried-loads.cpp */
    /* the simplifier behind the unrollers has made one address of `a[i] += x`'s two again, which
       none of the accesses then takes as its operand; behind the hoisters, which take a load whose
       address is made in front of the loop (vir/pass/address-clone.cpp) */
    {.name = "address-clone-unrolled",
     .run = nullptr,
     .flags = VirbuildPassFlagTargetX64 | VirbuildPassFlagFixedPoint,
     .vir = vir::pass_find("address-clone", 13),
     .option = &cc::Optimizations::address_clone},
    /* the rounds of an unrolled loop, whose indexes the simplifier has made additions to one (arm64) */
    {.name = "shared-bases",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("shared-bases", 12)},
    /* a counter that is left for its loop's test alone: behind the passes that unroll loops and make
       pointers of indices */
    /* what each way to a load has in a register already (vir/pass/joined-loads.cpp) */
    {.name = "joined-loads",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("joined-loads", 12)},
    {.name = "trivial-joined",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagIfPreviousChanged,
     .vir = vir::pass_find("trivial", 7)},
    /* a loop's counter times a number from in front of it, which the hoisters above have moved there
       (vir/pass/strided-indexes.cpp); the counter is often left to the loop's test, for the next row */
    {.name = "strided-indexes",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("strided-indexes", 15)},
    {.name = "count-down",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("count-down", 10)}, /* vir/pass/count-down.cpp */
    /* -O1, x86-64, again (-O0 runs no simplifier): what the simplifier shared (a scaled index two accesses read)
       is computed at each access, so each folds into its addressing mode */
    {.name = "address-sink-late",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagBelowO2 |
              VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("address-sink", 12)}, /* vir/pass/address-sink.cpp */
    /* arm64, from -O1: an address is one sum, made at each access from its base and index, by 1 or by
       the access's size; not one that a displacement would be added to */
    {.name = "address-sink-indexes",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("address-sink", 12)}, /* vir/pass/address-sink.cpp */
    /* `n-- > 0`: the compare behind the step, of the stepped value */
    {.name = "step-compare",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("step-compare", 12)}, /* vir/pass/step-compare.cpp */
    {.name = "increment-sink",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("increment-sink", 14),
     .option =
         &cc::Optimizations::sink_increments}, /* vir/pass/increment-sink.cpp */
    /* (the levels without slp) */
    {.name = "float-extremes-below",
     .run = nullptr,
     .flags = VirbuildPassFlagEveryLevel | VirbuildPassFlagBelowO2 |
              VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("float-extremes",
                           14)}, /* vir/pass/float-extremes.cpp */
    /* a value that only one way out of a branch reads: made there.  Behind the passes that turn
       branches into choices, which want short ways, those that move values up,
       and slp, which looks for both ways' values in front of the branch */
    {.name = "branch-sink",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("branch-sink", 11)}, /* vir/pass/branch-sink.cpp */
    /* a load next to its one reader, which reads the memory itself: after the passes that move or
       share addresses and loads */
    {.name = "load-sink",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("load-sink", 9)}, /* vir/pass/load-sink.cpp */
    /* two shifts of a value and their or: one rotate (x86-64; arm64's lowering has none yet) */
    {.name = "rotate-form",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("rotate-form", 11)}, /* vir/pass/rotate-form.cpp */
    /* a sum that a loop carries is no fma where an addition is faster (x86_tuning) */
    {.name = "fused-chains",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("fused-chains", 12)}, /* vir/pass/fused-chains.cpp */
    /* a product by a constant as two of lea, shl, add and sub; before the rows that put a shift
       into the address behind it */
    {.name = "multiply-steps",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("multiply-steps",
                           14)}, /* vir/pass/multiply-steps.cpp */
    /* behind the rows that share values and move accesses, and behind multiply-steps: the shift of
       x * 24 = (x * 3) << 3 goes into the addresses too */
    {.name = "scaled-indexes",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir = vir::pass_find("scaled-indexes",
                           14)}, /* vir/pass/scaled-indexes.cpp */
    /* both halves of a 128-bit product: one mul (x86-64; arm64 has an instruction for each) */
    {.name = "wide-products",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64,
     .vir =
         vir::pass_find("wide-products", 13)}, /* vir/pass/wide-products.cpp */
    /* after every rewrite of the simplifier, which expects a count of the shifted value's type
       and makes one again (shift-counts.cpp); then canon for the conversions left unused */
    {.name = "shift-counts",
     .run = virbuild_pass_shift_counts,
     .flags = VirbuildPassFlagFromO1,
     .vir = nullptr}, /* shift-counts.cpp */
    /* behind the simplifier, and behind if-conversion, which knows `x & (1 << k)` as a bit */
    {.name = "bit-tests",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("bit-tests", 9)}, /* vir/pass/bit-tests.cpp */
    /* in front of sum-order, which then orders the sum */
    {.name = "chosen-operands",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("chosen-operands",
                           15)}, /* vir/pass/chosen-operands.cpp */
    /* behind every pass that knows a sum by its shape */
    {.name = "sum-order",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("sum-order", 9)}, /* vir/pass/sum-order.cpp */
    /* sums of more than one word: behind every pass that could part a carry from its sum */
    {.name = "carry-chains",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagTargetX64 |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("carry-chains", 12),
     .option = &cc::Optimizations::carry_flags}, /* vir/pass/carry-chains.cpp */
    /* ... and the small ones, where each read of them is an instruction (arm64): behind the passes that
       look for a constant as an operand */
    {.name = "hoist-small-constants",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1 | VirbuildPassFlagVectorGate |
              VirbuildPassFlagTargetArm64,
     .vir = vir::pass_find("hoist-small-constants", 21),
     .option = &cc::Optimizations::hoist_loop_constants},
    /* behind the simplifier, which would read the constant itself again, and the passes that look
       for one as an operand */
    {.name = "shared-constants",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("shared-constants",
                           16)}, /* vir/pass/shared-constants.cpp */
    /* behind all that could find a call dead or an operand constant */
    {.name = "late-errors",
     .run = virbuild_pass_late_errors,
     .flags = VirbuildPassFlagRequired | VirbuildPassFlagOwnForm},
    {.name = "compact",
     .run = nullptr,
     .flags = PassOffByDefault,
     .vir = vir::pass_find("compact", 7)},
    {.name = "redundant-extensions",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("redundant-extensions", 20),
     .option =
         &cc::Optimizations::
             redundant_extensions}, /* vir/pass/redundant-extensions.cpp */
    /* behind it: a value without its extension holds more */
    {.name = "demanded-bytes",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("demanded-bytes",
                           14)}, /* vir/pass/demanded-bytes.cpp */
    /* what the rows above left unread, which the lowering would make: the compare of a loop's entry
       that rotate-loops decided, an advance whose parameter went (vir/dead-values.cpp) */
    {.name = "dead-values",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("dead-values", 11)},
    /* the lowerings know a table and a row of compares, no more: behind all that reads a switch */
    {.name = "switch-tree",
     .run = nullptr,
     .flags = VirbuildPassFlagEveryLevel,
     .vir = vir::pass_find("switch-tree", 11)}, /* vir/pass/switch-tree.cpp */
    /* the reports of a library's checks, one of each.  Behind all else: in front of the inliner's
       measurements each callee would seem cheaper, and more of them would be copied */
    {.name = "merge-blocks",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("merge-blocks", 12)}, /* vir/pass/merge-blocks.cpp */
    /* behind the row that makes equal ways one (vir/pass/early-returns.cpp) */
    {.name = "early-returns",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("early-returns", 13)},
    /* behind the rows that make one of equal blocks, and all that reads where ways join */
    {.name = "dispatch-copies",
     .run = nullptr,
     .flags = 0,
     .vir = vir::pass_find("dispatch-copies",
                           15)}, /* vir/pass/dispatch-copies.cpp */
    /* the allocator goes through the blocks in order: behind the rows that make some */
    {.name = "place-blocks",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("place-blocks", 12)}, /* vir/pass/place-blocks.cpp */
    /* last, for the allocator and the layout: no block is made behind it */
    {.name = "cold-blocks",
     .run = nullptr,
     .flags = VirbuildPassFlagFromO1,
     .vir = vir::pass_find("cold-blocks", 11)}, /* vir/pass/cold-blocks.cpp */
};
#define VIRBUILD_PASS_COUNT                                                    \
    ((uint32_t)(sizeof virbuild_passes / sizeof *virbuild_passes))
static_assert(sizeof virbuild_passes / sizeof *virbuild_passes <
                  VirbuildRowSet::ROWS,
              "VirbuildRowSet keeps a bit per row");

const VirbuildPass *virbuild_pass_list(uint32_t *n)
{
    *n = VIRBUILD_PASS_COUNT;
    return virbuild_passes;
}

void vir_passes_in_order(common::vector<const vir::PassInfo *> *order)
{
    for (const VirbuildPass &row : virbuild_passes)
        if (row.vir)
            order->push_back(row.vir);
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

void virbuild_pass_switch_read(VirbuildPassSwitch *w, const char *s,
                               const char *dump_after)
{
    VirbuildRowSet req = {}, only = {}, plus = {}, off = {};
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
    /* (the rows off by default alone do not take the instrumented path: virbuild_function_emit skips them) */
    w->active = static_cast<bool>(w->skip & ~(off & ~plus)) ||
                static_cast<bool>(w->verify) || w->time;
    if (dump_after)
        codegen::virbuild_dump_after_read(w, dump_after);
    if (w->time)
        port::once(&virbuild_pass_read_cost_once,
                   virbuild_pass_read_cost_measure);
}

/* ---------------- running a row ---------------- */

/* the function's name, for the messages of the check */
static const char *virbuild_function_name(CodegenContext *e, char *buf,
                                          size_t n);

/* per TU counters, see below: the instructions a VIR pass rewrote or removed */
static void vir_count_changes(CodegenUnit *unit, uint32_t row,
                              uint64_t changes);

/* vir::PassContext::symbol_owns_storage: a variable defined in this unit (or tentatively), not weak and
 * not an alias, so no other symbol names its bytes */
static bool virbuild_symbol_owns_storage(const void *data, uint32_t ref)
{
    const auto *c = static_cast<const cc::Unit *>(data);

    if (reference_kind(ref) != CodegenReferenceSymbol)
        return false;
    SymbolInfo y = SymbolInfo::of(c, reference_index(ref), false);
    if (y.kind != cc::AstSymbolKind::Variable ||
        (y.flags & cc::AstSymbolFlagWeak) ||
        !(y.flags & (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
        return false;
    return !y.attributes->alias;
}

/* vir::PassContext::called_body: where the inliner may take a copy too */
static const vir::Function *virbuild_called_body(const void *data, uint32_t ref)
{
    auto *c = static_cast<cc::Unit *>(const_cast<void *>(data));

    if (reference_kind(ref) != CodegenReferenceSymbol || !c->prebuilt_functions)
        return nullptr;
    const uint32_t s = reference_index(ref);
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    if (y.attributes->alias || codegen_symbol_is_replaceable(c, y) ||
        codegen_function_is_naked(c, s))
        return nullptr;
    return c->prebuilt_functions->find(s);
}

/* The adapter: a VIR pass's row runs its registry entry on V->f.  A pass cannot fail the function, but
 * a limit reached while it appends is the build's failure (the function is an error), and so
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
    ctx.no_vectors = e->unit->options->general_regs_only;
    ctx.shuffles_any_bytes = target_is_wasm(e->compile_context) ||
                             pp::target_is_arm64(e->compile_context->o->target);
    if (target_is_wasm(e->compile_context))
        ctx.table_cases_min = 4;
    ctx.no_jump_tables = e->unit->options->no_jump_tables != 0;
    ctx.no_math_errno = e->unit->options->no_math_errno;
    ctx.no_bit_tests = !e->unit->options->opt;
    ctx.calls_sqrt = !e->unit->options->opt && !ctx.no_math_errno;
    ctx.aligned_accesses = e->unit->options->strict_align;
    ctx.ccmp = static_cast<uint8_t>(e->unit->options->vir_aid.ccmp);
    ctx.symbol_owns_storage = virbuild_symbol_owns_storage;
    ctx.symbol_size = virbuild_symbol_size;
    ctx.symbol_data = e->compile_context;
    ctx.called_body = virbuild_called_body;
    ctx.pointers_wrap = e->unit->options->pointers_wrap;
    ctx.minimum_size = e->unit->options->minimum_size != 0;
    ctx.for_size = e->unit->options->for_size;
    if (e->vir_builder->f.target == vir::Target::X8664linux) {
        ctx.x86_operator_code = x64_x86_operator_code;
        ctx.sum_accumulators = static_cast<uint32_t>(
            e->unit->options->x86_tuning.sum_accumulators);
        ctx.fused_addend_waits =
            e->unit->options->x86_tuning.fused_addend_waits != 0;
        if (x86_feature_has(
                cc::x86_features_get(e->compile_context,
                                     e->function_state->function_symbol),
                X86_FEATURE_AVX))
            ctx.vector_bytes = 32;
        ctx.compares_long_lanes = x86_feature_has(
            cc::x86_features_get(e->compile_context,
                                 e->function_state->function_symbol),
            X86_FEATURE_SSE4_2);
        const auto wanted = static_cast<uint32_t>(
            e->unit->options->x86_tuning.loop_vector_bytes);
        ctx.wide_operation = x64_wide_operation;
        for (const uint32_t bytes : {uint32_t{32}, uint32_t{64}})
            if (bytes <= wanted &&
                virbuild_wide_type(e, bytes) != vir::Type::Void)
                ctx.loop_vector_bytes = bytes;
    } else if (pp::target_is_arm64(e->compile_context->o->target)) {
        ctx.sum_accumulators =
            4; /* (two to four additions start each cycle, done two later) */
    }
    /* -fvectorize, -fhoist-loop-constants; neither with -mgeneral-regs-only */
    if (p->flags & VirbuildPassFlagVectorGate) {
        if (e->unit->options->general_regs_only)
            return false;
        ctx.no_vectorize = !on->vectorize;
        ctx.no_hoist_loop_constants = !on->hoist_loop_constants;
        if (on->vectorize && e->unit->options->vir_aid.vectorize_report)
            ctx.vectorize_report =
                virbuild_function_name(e, name.data(), sizeof name);
    }
    std::array<char, 160> err;
    bool changed =
        vir::pass_run(&e->vir_builder->f, p->vir, &ctx, err.data(), sizeof err);

    if (vir::is_failed())
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    if (err[0]) {
        std::array<char, 130> nm;

        fprintf(stderr, "vcc vir-verify: pass=%s function=%s: %s\n", p->name,
                virbuild_function_name(e, nm.data(), sizeof nm), err.data());
        virbuild_fail(e, virbuild_failure(VirbuildFailureVerifierRejected));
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
bool virbuild_pass_step(CodegenContext *e, const VirbuildPass *p)
{
    bool changed = virbuild_pass_call(e, p);

    if (changed && (p->flags & VirbuildPassFlagFixedPoint))
        while (virbuild_pass_call(e, p))
            ;
    return changed;
}

/* per TU (keyed by its emitter, so internal.cppm gains no field): counters per row, plus @build and @lower */
struct VirbuildPassCount {
    uint64_t runs, changed, instructions, checked, changes;
};
struct VirbuildPassTu {
    CodegenUnit *unit;
    std::array<VirbuildPassCount, VIRBUILD_PASS_COUNT + 2> c;
};

static port::Mutex virbuild_pass_count_mutex = PORT_MUTEX_INIT;
static common::vector<VirbuildPassTu> virbuild_pass_count_units;

/* the TU's counters (made on first use); call with virbuild_pass_count_mutex held */
static VirbuildPassTu *virbuild_pass_counts_find(CodegenUnit *unit)
{
    for (VirbuildPassTu &counts : virbuild_pass_count_units)
        if (counts.unit == unit)
            return &counts;
    virbuild_pass_count_units.push_back(
        VCC_LITERAL(VirbuildPassTu, .unit = unit));
    return &virbuild_pass_count_units.back();
}

static void virbuild_pass_count_add(CodegenUnit *unit, uint32_t row, bool ran,
                                    bool changed, uint64_t ins, bool checked)
{
    VirbuildPassTu *t = nullptr;

    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(unit);
    if (t) {
        t->c[row].runs += ran;
        t->c[row].changed += changed;
        t->c[row].instructions += ins;
        t->c[row].checked += checked;
    }
    port::mutex_unlock(&virbuild_pass_count_mutex);
}

static void vir_count_changes(CodegenUnit *unit, uint32_t row, uint64_t changes)
{
    VirbuildPassTu *t = nullptr;

    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(unit);
    if (t)
        t->c[row].changes += changes;
    port::mutex_unlock(&virbuild_pass_count_mutex);
}

/* row @build or @lower ran `instructions`, of which the timing of the passes inside it is taken off */
void virbuild_pass_note(CodegenUnit *unit, uint32_t row, uint64_t instructions)
{
    uint64_t o = virbuild_pass_overhead + virbuild_pass_read_cost;

    virbuild_pass_overhead = 0;
    uint64_t selected = 0;
    if (instructions > o) {
        selected = instructions - o;
    } else {
        selected = 0;
    }
    virbuild_pass_count_add(unit, row, true, false, selected, false);
}

static const char *virbuild_function_name(CodegenContext *e, char *buf,
                                          size_t n)
{
    const port::Vident *id =
        &port::intern_ents[SymbolInfo::of(e->compile_context,
                                          e->function_state->function_symbol,
                                          false)
                               .name_id];

    snprintf(buf, n, "%.*s", static_cast<int>(id->len), id->s);
    return buf;
}

/* the name of a symbol reference of the builder's VIR (reference_make): the assembler's,
   kind.N for the TLS forms */
static void virbuild_reference_name(void *context, uint32_t reference,
                                    char *buffer, size_t n)
{
    static const std::array<const char *, 9> kinds = {
        "", "", "", "", "", "tlsle", "", "tlsie", "tlsgd"};
    auto *e = static_cast<CodegenContext *>(context);
    uint32_t k = reference_kind(reference), i = reference_index(reference);
    std::array<char, 4096> text;
    common::Buffer t = {};
    common::buffer_fixed(&t, text.data(), text.size());
    /* (a name too long for it is left out, not the end of the dump) */
    t.flags |= common::VbufferSticky;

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
    const cc::Unit *c = e->compile_context;
    if (id & VIR_ASM_STENCIL) { /* a builtin's code, not an asm statement */
        static constexpr std::array<const char *, 1> none = {nullptr};
        out->asm_template = "builtin stencil";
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
        return static_cast<const char **>(
            u->memory.allocate((static_cast<size_t>(n) + 1) * sizeof(char *)));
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
static constexpr uint32_t DUMP_SLOT_SHIFT = 8;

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

/* the simplifier folds loads of reference: a dump does not have its data */
static bool virbuild_reference_is_constant(void *context, uint32_t reference)
{
    return virbuild_has_known_data(static_cast<CodegenContext *>(context),
                                   reference);
}

void virbuild_dump_slots_unnumber(CodegenContext *e)
{
    vir::Function *f = &e->vir_builder->f;

    for (auto &slot : common::vspan(f->slot, f->slot_count))
        slot.flags &= (1u << DUMP_SLOT_SHIFT) - 1;
}

/* -fvir-dump-after: the function after row i, as a unit of its own, on stderr */
void virbuild_function_dump_after(CodegenContext *e, uint32_t i)
{
    const VirbuildPassSwitch *w = &e->unit->vir_pass_switch;
    std::array<char, 130> nm;
    common::Buffer b = {.p = nullptr};

    virbuild_function_name(e, nm.data(), nm.size());
    if (w->dump_function) { /* the whole identifier, not nm's shortened copy */
        const port::Vident *id =
            &port::intern_ents[SymbolInfo::of(
                                   e->compile_context,
                                   e->function_state->function_symbol, false)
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

    if (w->dump_after_all) {
        codegen::virbuild_dump_slots_number(f, &slots);
        namer.is_constant = virbuild_reference_is_constant;
    }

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

/* row i with what the switch asks for around it: timing, the check after it */
bool virbuild_pass_step_instrumented(CodegenContext *e, uint32_t i)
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
        virbuild_pass_count_add(e->unit, i, true, changed, selected, check);
    } else if (check && e->unit->vir_statistics)
        virbuild_pass_count_add(e->unit, i, false, false, 0, true);
    if (check) {
        char msg[200], nm[130];
        const char *bad = nullptr;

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
        snprintf(msg, sizeof msg, "%u verifier failures, the first: %.*s", nerr,
                 static_cast<int>(k), selected_2);
        free(b.p);
        if (nerr) {
            bad = msg;
        } else {
            bad = nullptr;
        }
        if (bad) {
            fprintf(stderr, "vcc vir-verify: pass=%s function=%s: %s\n",
                    p->name, virbuild_function_name(e, nm, sizeof nm), bad);
            virbuild_fail(e, virbuild_failure(VirbuildFailureVerifierRejected));
        }
    }
    if (count) /* (the counting and the check are not the build's) */
        virbuild_pass_overhead +=
            port::performance_subtract(port::performance_now(), t1).ins +
            virbuild_pass_read_cost;
    return changed;
}

/* -fvir-passes=time or verify with -fvir-stats: the TU's lines (virbuild_statistics_print), then its counters go */
void virbuild_pass_stats_print(CodegenUnit *unit)
{
    const VirbuildPassSwitch *w = &unit->vir_pass_switch;
    VirbuildPassTu *t = nullptr;

    if (!w->time && !w->verify)
        return;
    port::mutex_lock(&virbuild_pass_count_mutex);
    t = virbuild_pass_counts_find(unit);
    if (t) {
        for (uint32_t i = 0; i < VIRBUILD_PASS_COUNT + 2; i++) {
            const VirbuildPassCount *c = &t->c[i];
            const char *name = nullptr;
            if (i < VIRBUILD_PASS_COUNT) {
                name = virbuild_passes[i].name;
            } else if (i == virbuild_pass_row_build(VIRBUILD_PASS_COUNT)) {
                name = "@build";
            } else {
                name = "@lower";
            }
            std::array<char, 24> ch;

            if (i < VIRBUILD_PASS_COUNT && (w->skip.has(i)))
                continue;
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
        *t = virbuild_pass_count_units.back();
        virbuild_pass_count_units.pop_back();
    }
    port::mutex_unlock(&virbuild_pass_count_mutex);
}
} // namespace codegen

} // extern "C++"
