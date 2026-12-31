/*
 * unit-emit.c: generate code for one translation unit (codegen_unit_emit): the emitter state, the work queue and
 * worker threads, and putting the chunks together.
 *
 * codegen_unit_emit is called by the front end (frontend/cplusplus/c/translation-unit.cpp) once the AST is complete.  It
 * runs codegen_unit_round_emit up to 8 rounds: a round that finds a function that must be inlined to fold an
 * error() call (need_fold) marks it and the unit is generated again, reusing the functions whose
 * inputs did not change (codegen_keep_make, reuse).  In a round the roots (non-static functions and objects)
 * are queued; workers (or vtask_parallel_for slots) take items, generate each into its own ecx
 * (buffers from pools: nothing is allocated per function), and note_ref queues what they reference.
 * At the end chunks are sorted by key so the output never depends on thread timing, and
 * either written as text or replayed into the object (replay, obj.c).  Diagnostics from workers are
 * serialised with E->emu.  Errors that cannot continue longjmp to the item's e->bail and fail that
 * function only.  Called per TU on the job's thread, which may itself be one of the shared pool's.
 * Environment: VCC_EMIT_REPEAT=N generates N times for profiling.
 */
module;

#include "common/hack-rank.h"
#include "common/hack-phase.h"
#include "port/jump.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "common/attributes.h"
#include "common/literal.h"
#include "port/job-regions.h"
#include "port/sync.h"

module codegen;

import :internal;

extern "C++" {

namespace codegen
{

/* WebAssembly: what ends a unit, as clang: the features the code may use, in
   the target_features section the linker checks objects against */
static void wasm_unit_tail_append(cc::Unit *c, common::Buffer *tail)
{
    /* (of the target, not an option of the unit's) */
    const bool is_wide = c->o->target == pp::PpWasm64;
    uint32_t count = is_wide;

    for (const auto &feature : ::wasm::feature_names)
        if (c->o->wasm_features & feature.bit)
            count++;
    common::buffer_format_append(
        tail,
        "\t.section\t.custom_section.target_features,\"\",@\n\t.int8\t%u\n",
        count);
    for (const auto &feature : ::wasm::feature_names)
        if (c->o->wasm_features & feature.bit)
            common::buffer_format_append(
                tail, "\t.int8\t43\n\t.int8\t%u\n\t.ascii\t\"%s\"\n",
                static_cast<unsigned>(strlen(feature.name)), feature.name);
    if (is_wide)
        common::vtext_string_append(
            tail, "\t.int8\t43\n\t.int8\t8\n\t.ascii\t\"memory64\"\n");
}

void *codegen_memory_reserve(size_t n)
{
    return port::vreserve(n, "vcc: mmap");
}

VFORMAT(3, 4)
void codegen_diagnostic_report(CodegenContext *e, uint32_t loc, const char *fmt,
                               ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    VLOCK(e->unit->diagnostic_mutex);
    va_start(ap, fmt);
    diag::report_va(pp::diagnostics(e->compile_context->p), loc, "note", fmt,
                    ap);
    va_end(ap);
}

VFORMAT(3, 4)
void codegen_error_report(CodegenContext *e, uint32_t loc, const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    /* (the walk goes on, as clang's, to report the function's other errors;
       the unit's error count keeps its object from being written) */
    {
        VLOCK(e->unit->diagnostic_mutex);
        va_start(ap, fmt);
        diag::report_va(pp::diagnostics(e->compile_context->p), loc, "error",
                        fmt, ap);
        va_end(ap);
    }
    e->unit->errors++;
}

VFORMAT(3, 4)
VNORETURN void codegen_fatal_report(CodegenContext *e, uint32_t loc,
                                    const char *fmt, ...)
{
    diag::report_site_pc = port::return_address();
    va_list ap;

    if (e->vir_try &&
        !e->vir_failure_reason) /* the VIR walker: the function fails, reported here */
        e->vir_failure_reason = virbuild_failure(VirbuildFailureEmitterError);
    { /* (the lock is dropped before the longjmp: cleanups do not run on it) */
        VLOCK(e->unit->diagnostic_mutex);
        va_start(ap, fmt);
        diag::report_va(pp::diagnostics(e->compile_context->p), loc, "error",
                        fmt, ap);
        va_end(ap);
    }
    e->unit->errors++;
    VLONGJMP(e->bail_jump, 1);
}

/* ---------------- the work queue and threads ---------------- */

/* the context whose item this thread is at, when the object is written along */
static thread_local CodegenContext *hack_at_work;
void codegen_work_enqueue(CodegenUnit *unit, uint32_t item)
{
    if (hack_at_work && hack_at_work->unit == unit) {
        hack_at_work->hack_pending.push_back(item);
        return;
    }
    VLOCK(unit->queue_mutex);
    unit->queue[unit->queue_tail++] = item;
    port::cond_signal(&unit->queue_condition);
}

/* the regions of a ctx[i] (codegen_context_init takes a set, ecx_free gives it back) */
/* a quoted assembler string */
void codegen_string_quote_append(common::Buffer *b, const char *s)
{
    common::vtext_char_append(b, '"');
    for (; *s; s++) {
        if (*s == '"' || *s == '\\')
            common::vtext_char_append(b, '\\');
        common::vtext_char_append(b, *s);
    }
    common::vtext_char_append(b, '"');
}

static port::JobRegionPool codegen_context_pool = VJOB_REGION_POOL_INIT(17);

static void codegen_context_init(CodegenContext *e, CodegenUnit *unit,
                                 port::JobRegion *r)
{
    cc::Unit *c = unit->compile_context;

    memset(static_cast<void *>(e), 0, sizeof(*e));
    e->unit = unit;
    e->compile_context = c;
    e->record_capacity = record_capacity;
    e->records = static_cast<A64Record *>(port::job_region_acquire(
        &r[0], static_cast<size_t>(e->record_capacity) * sizeof(A64Record),
        "emit.in"));
    port::vtext_region_init(&e->raw, &r[1], static_cast<size_t>(1) << 28,
                            "emit.raw");
    port::vtext_region_init(&e->out, &r[2], static_cast<size_t>(1) << 31,
                            "emit.out");
    port::vtext_region_init(&e->data, &r[3], static_cast<size_t>(1) << 28,
                            "emit.data");
    e->relocations =
        static_cast<CodegenDataRelocation *>(port::job_region_acquire(
            &r[4], static_cast<size_t>(1) << 26, "emit.rel"));
    e->label_map = static_cast<CodegenLabel *>(port::job_region_acquire(
        &r[6],
        static_cast<size_t>(codegen_label_count(c)) * sizeof(CodegenLabel) +
            4096,
        "emit.lm"));
    e->case_labels = static_cast<uint32_t *>(port::job_region_acquire(
        &r[7], static_cast<size_t>(c->nnode) * sizeof(uint32_t) + 4096,
        "emit.caselbl"));
    e->label_capacity = label_capacity;
    e->label_reference_counts =
        static_cast<uint32_t *>(port::job_region_acquire(
            &r[8], static_cast<size_t>(e->label_capacity) * sizeof(uint32_t),
            "emit.lrefc"));
    e->label_states = static_cast<uint8_t *>(port::job_region_acquire(
        &r[9], static_cast<size_t>(e->label_capacity), "emit.lstate"));
    e->cases = static_cast<uint32_t *>(port::job_region_acquire(
        &r[11], static_cast<size_t>(1) << 24, "emit.cases"));
    e->weak_references = static_cast<uint32_t *>(port::job_region_acquire(
        &r[12],
        static_cast<size_t>(codegen_symbol_count(c)) * sizeof(uint32_t) + 4096,
        "emit.weakref"));
    e->round_log = static_cast<uint32_t *>(port::job_region_acquire(
        &r[13], log_capacity * sizeof(uint32_t), "emit.rlog"));
    e->slot_allocations =
        static_cast<CodegenSlotAllocation *>(port::job_region_acquire(
            &r[14],
            static_cast<size_t>(slot_allocation_capacity) *
                (sizeof(CodegenSlotAllocation) + sizeof(uint32_t)),
            "emit.sla"));
    e->live_slots = reinterpret_cast<uint32_t *>(e->slot_allocations +
                                                 slot_allocation_capacity);
    /* exceptions (arm64): call sites (at most one per two labels) and cleanup nodes (at most one
       per declaration of a cleanup variable: by node, as reached, so nsym) */
    e->eh_node_capacity = codegen_symbol_count(c) + 64;
    /* (VIR's lowering makes a node for each landing pad, at most one for each
       call site) */
    common::keep_max(e->eh_node_capacity, e->label_capacity / 2);
    e->eh_sites = static_cast<CodegenEhSite *>(port::job_region_acquire(
        &r[16],
        static_cast<size_t>(e->label_capacity / 2) * sizeof(CodegenEhSite) +
            static_cast<size_t>(e->eh_node_capacity) * sizeof(CodegenEhNode),
        "emit.eh"));
    e->eh_nodes =
        reinterpret_cast<CodegenEhNode *>(e->eh_sites + e->label_capacity / 2);
}

/* (after the stitch: the chunks point into e->out) */
static void ecx_free(CodegenContext *e, port::JobRegion *r)
{
    e->function_data.release();
    e->eh_lsda.release();
    e->jump_tables.release();
    e->jump_table_labels.release();
    cc::Unit *c = e->compile_context;

    /* written before read (put, newlabel, the case collection, ...): handed back as is */
    port::job_region_release(&r[0], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[1], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[2], e->out.n);
    port::job_region_release(&r[3], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[4], VJOB_REGION_SCRATCH);
    /* per sym / label, found zero */
    port::job_region_release(&r[6],
                             static_cast<size_t>(codegen_label_count(c)) *
                                     sizeof(CodegenLabel) +
                                 4096);
    port::job_region_release(&r[7], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[8], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[9], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[11], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[12], VJOB_REGION_SCRATCH);
    port::job_region_release(
        &r[13],
        VJOB_REGION_SCRATCH); /* (copied by codegen_keep_make before this) */
    port::job_region_release(&r[14], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[16], VJOB_REGION_SCRATCH);
    port::job_region_pool_give(&codegen_context_pool, r);
    virbuild_walk_context_free(e);
    codegen::x64_context_free(e);
    codegen_debug_context_free(e);
}

/* a function the previous round generated, if nothing it asked about has been marked since */
static bool codegen_round_chunk_reuse(CodegenContext *e, uint32_t s)
{
    const CodegenKeep *keep = e->unit->previous_keep;
    const CodegenKeepEntry *k = nullptr;
    common::Buffer *b = &e->out;
    size_t start = 0;

    if (!keep || s >= keep->index_count || !keep->indexes[s])
        return false;
    k = &keep->entries[keep->indexes[s] - 1];
    for (uint32_t j = 0; j < k->log_count; j++)
        if (k->log[2 * j] == CodegenLogDependency &&
            e->unit->inline_everywhere[k->log[2 * j + 1]])
            return false;
    for (uint32_t j = 0; j < k->log_count; j++) {
        uint32_t v = k->log[2 * j + 1];

        switch (k->log[2 * j]) {
        case CodegenLogReference:
            codegen_reference_claim(e, v);
            break;
        case CodegenLogDependency:
            codegen_log_append(e, CodegenLogDependency, v);
            break;
        case CodegenLogWalk:
            codegen_function_prepass_request(e, v);
            break;
        }
    }
    b->n = (b->n + 7) & ~static_cast<size_t>(7);
    start = b->n;
    memcpy(codegen_item_room_need(e, k->length), k->text, k->length);
    codegen_chunk_add(e, k->key, start);
    return true;
}

static void codegen_work_item_run(CodegenContext *e, uint32_t it)
{
    cc::Unit *c = e->compile_context;

    e->round_log_item_start = e->round_log_count;
    if (it & 0x80000000u) {
        codegen_string_literal_emit(e, it & 0x7fffffffu);
        return;
    }
    bool function =
        SymbolInfo::of(c, it, false).kind == cc::AstSymbolKind::Function;
    if (function && target_is_x64(c)) {
        codegen::virbuild_function_compile(e, it);
    } else if (function) {
        if (!codegen_round_chunk_reuse(e, it))
            codegen::virbuild_function_compile(e, it);
    } else {
        codegen_data_object_emit(e, it);
    }
}

static bool hack_is_function(const CodegenUnit *unit, uint32_t it)
{
    return !(it & 0x80000000u) &&
           SymbolInfo::of(unit->compile_context, it, false).kind ==
               cc::AstSymbolKind::Function;
}

static std::atomic<uint32_t> &hack_done(CodegenUnit *unit, uint32_t it)
{
    return it & 0x80000000u ? unit->hack_string_done[it & 0x7fffffffu]
                            : unit->hack_symbol_done[it];
}

/* takes the next item: the function met last, else data and strings in turn
   (the queue's lock is held) */
static bool hack_item_take(CodegenUnit *unit, uint32_t *it)
{
    if (unit->hack_stack_count)
        *it = unit->hack_stack[--unit->hack_stack_count];
    else if (unit->queue_head != unit->queue_tail)
        *it = unit->queue[unit->queue_head++];
    else
        return false;
    unit->busy_count++;
    return true;
}

/* generates it; called and left with the queue's lock held */
static void hack_item_run(CodegenContext *e, uint32_t it)
{
    CodegenUnit *unit = e->unit;
    port::mutex_unlock(&unit->queue_mutex);
    e->hack_first_chunk = e->hack_last_chunk = 0;
    hack_at_work = e;
    codegen_work_item_run(e, it);
    hack_at_work = nullptr;
    hack_done(unit, it).store(e->hack_first_chunk ? e->hack_first_chunk
                                                  : UINT32_MAX,
                              std::memory_order_release);
    port::mutex_lock(&unit->queue_mutex);
    const auto count = static_cast<uint32_t>(e->hack_pending.size());
    for (uint32_t i = 0; i < count; i++)
        if (!hack_is_function(unit, e->hack_pending[i]))
            unit->queue[unit->queue_tail++] = e->hack_pending[i];
    /* (its first on top: the writer goes depth first) */
    for (uint32_t i = count; i-- > 0;)
        if (hack_is_function(unit, e->hack_pending[i]))
            unit->hack_stack[unit->hack_stack_count++] = e->hack_pending[i];
    e->hack_pending.clear();
    unit->busy_count--;
    if (count || (unit->hack_wants && unit->hack_wanted == it) ||
        (!unit->busy_count && !unit->hack_stack_count &&
         unit->queue_head == unit->queue_tail))
        port::cond_broadcast(&unit->queue_condition);
}

static void hack_items_run(void *arg)
{
    auto *e = static_cast<CodegenContext *>(arg);
    CodegenUnit *unit = e->unit;
    port::mutex_lock(&unit->queue_mutex);
    for (;;) {
        uint32_t it = 0;
        if (unit->failed)
            break;
        if (hack_item_take(unit, &it))
            hack_item_run(e, it);
        else if (unit->busy_count)
            port::cond_wait(&unit->queue_condition, &unit->queue_mutex);
        else
            break;
    }
    port::cond_broadcast(&unit->queue_condition);
    port::mutex_unlock(&unit->queue_mutex);
}

static void codegen_items_run(void *arg)
{
    auto *e = static_cast<CodegenContext *>(arg);
    CodegenUnit *unit = e->unit;

    port::mutex_lock(&unit->queue_mutex);
    for (;;) {
        uint32_t it = 0;

        while (!unit->failed && unit->queue_head == unit->queue_tail &&
               unit->busy_count > 0)
            port::cond_wait(&unit->queue_condition, &unit->queue_mutex);
        if (unit->failed || unit->queue_head == unit->queue_tail)
            break;
        it = unit->queue[unit->queue_head++];
        unit->busy_count++;
        port::mutex_unlock(&unit->queue_mutex);
        codegen_work_item_run(e, it);
        port::mutex_lock(&unit->queue_mutex);
        unit->busy_count--;
        if (unit->busy_count == 0 && unit->queue_head == unit->queue_tail)
            port::cond_broadcast(&unit->queue_condition);
    }
    port::cond_broadcast(&unit->queue_condition);
    port::mutex_unlock(&unit->queue_mutex);
}

/* One slot's part of the unit's work.  When it fails, the slots that wait for
   it (it is still counted busy, a function it was walking stays at 1) are told
   before the failure goes on to the loop. */
static void codegen_slot_run(CodegenUnit *unit, common::JobPart *part,
                             void *arg)
{
    if (common::job_try(part, arg))
        return;
    port::mutex_lock(&unit->queue_mutex);
    std::atomic_store(&unit->failed, true);
    port::cond_broadcast(&unit->queue_condition);
    port::mutex_unlock(&unit->queue_mutex);
    common::job_leave();
}

/* one slot of the drain loop (vtask_parallel_for item) */
static void codegen_drain_slot_run(void *arg, size_t i)
{
    CodegenContext *e = &(static_cast<CodegenContext *>(arg))[i];

    codegen_slot_run(e->unit, codegen_items_run, e);
}

/* the functions whose size decides whether they are inlined, measured by the
   contexts' threads, each taking the next one */
struct CodegenMeasures {
    CodegenContext *contexts;
    std::atomic<uint32_t> next;
};

struct CodegenMeasureSlot {
    CodegenMeasures *measures;
    CodegenContext *context;
};

struct CodegenSaves {
    CodegenContext *context = nullptr;
    common::vector<uint8_t> *in_data = nullptr;
    bool all = false;
};

static void codegen_saves_run(void *arg)
{
    auto *saves = static_cast<CodegenSaves *>(arg);
    saves->all = codegen_functions_save(saves->context, saves->in_data);
}

static void codegen_measures_run(void *arg)
{
    auto *slot = static_cast<CodegenMeasureSlot *>(arg);
    CodegenMeasures *measures = slot->measures;
    CodegenContext *e = slot->context;
    const uint32_t span = e->compile_context->prebuilt_functions->symbol_span();

    for (uint32_t s = 0;
         (s = measures->next.fetch_add(1, std::memory_order_relaxed)) < span;)
        codegen::virbuild_inline_cost_measure(e, s);
}

static void codegen_measure_slot_run(void *arg, size_t i)
{
    auto *measures = static_cast<CodegenMeasures *>(arg);
    CodegenMeasureSlot slot = {.measures = measures,
                               .context = &measures->contexts[i]};

    codegen_slot_run(slot.context->unit, codegen_measures_run, &slot);
}

/* one step of the functions reduced (virbuild_reductions_order), by the
   contexts' threads, each taking the next one */
struct CodegenReductions {
    CodegenContext *contexts;
    const uint32_t *symbols;
    ReducedFunction *made;
    uint32_t count;
    std::atomic<uint32_t> next;
};

struct CodegenReductionSlot {
    CodegenReductions *step;
    CodegenContext *context;
};

static void codegen_reductions_run(void *arg)
{
    auto *slot = static_cast<CodegenReductionSlot *>(arg);
    CodegenReductions *step = slot->step;

    for (uint32_t i = 0; (i = step->next.fetch_add(
                              1, std::memory_order_relaxed)) < step->count;)
        codegen::virbuild_function_reduce(slot->context, step->symbols[i],
                                          &step->made[i]);
}

static void codegen_reduction_slot_run(void *arg, size_t i)
{
    auto *step = static_cast<CodegenReductions *>(arg);
    CodegenReductionSlot slot = {.step = step, .context = &step->contexts[i]};

    codegen_slot_run(slot.context->unit, codegen_reductions_run, &slot);
}

static HackPhase h_reduce{"reduce"};
static void codegen_functions_reduce(cc::Unit *c, CodegenContext *contexts,
                                     int threads, bool all)
{
    HackIn hack_in{h_reduce};
    common::Owned<common::vector<uint32_t>> order, ends;
    codegen::virbuild_reductions_order(&contexts[0], all, &order, &ends);
    uint32_t first = 0;
    for (const uint32_t end : ends) {
        const uint32_t count = end - first;
        common::AutoFree made = static_cast<ReducedFunction *>(
            calloc(size_t{count} + 1, sizeof(ReducedFunction)));
        if (!made)
            common::out_of_memory();
        CodegenReductions step = {.contexts = contexts,
                                  .symbols = &order[first],
                                  .made = made,
                                  .count = count,
                                  .next = 0};
        const int width = static_cast<int>(
            std::min(count, static_cast<uint32_t>(threads)));
        port::task_parallel_for(static_cast<size_t>(width), width,
                                codegen_reduction_slot_run, &step, 0);
        for (uint32_t i = 0; i < count; i++)
            codegen::virbuild_reduced_keep(c, &made[i]);
        first = end;
    }
}

/* The functions in the order clang emits them: a function that is emitted only because something
 * refers to it (an inline or template function, a static one: clang's deferred declarations)
 * follows the first function that refers to it, depth first, in the order of that function's
 * references (CodeGenModule::EmitDeferred emits a deferred function's own deferred ones right
 * after it); the others (the roots) keep their order.  A caller and its helpers are then
 * neighbours in .text, as clang's: nlohmann/json's vector<char>::emplace_back and its libc++
 * helpers were spread over 90 KB at -O0, twice clang's instruction cache misses.  Only the
 * function chunks move, among the places they had: data, strings and every key stay. */
static void function_chunks_order(CodegenUnit *unit, cc::Unit *c)
{
    uint32_t n = unit->chunk_count, symbols = codegen_symbol_count(c);
    auto is_function = [](const CodegenChunk &ch) {
        return !(ch.key & 1) && ch.key < (static_cast<uint64_t>(1) << 62);
    };
    auto *first =
        static_cast<uint32_t *>(calloc(symbols + 1, sizeof(uint32_t)));
    auto *placed =
        static_cast<CodegenChunk *>(malloc((n + 1) * sizeof(CodegenChunk)));
    auto *stack = static_cast<uint32_t *>(
        malloc((2 * static_cast<size_t>(n) + 2) * sizeof(uint32_t)));
    auto *seen = static_cast<uint8_t *>(calloc(symbols + 1, 1));
    if (!first || !placed || !stack || !seen)
        common::out_of_memory();
    /* each function's first chunk + 1 (a function's chunks are neighbours: same key) */
    for (uint32_t i = n; i-- > 0;)
        if (is_function(unit->chunks[i]) &&
            (unit->chunks[i].key >> 1) < symbols)
            first[unit->chunks[i].key >> 1] = i + 1;
    /* the constructors with an order of their own take each other's places: an entry of .init_array is
       written with its function */
    common::Owned<common::vector<uint32_t>> places, constructors;
    for (uint32_t i = 0; i < n; i++) {
        auto s = static_cast<uint32_t>(unit->chunks[i].key >> 1);
        if (is_function(unit->chunks[i]) && s < symbols && first[s] == i + 1 &&
            codegen_symbol_attributes(c, s)->start_order)
            places.push_back(s);
    }
    for (uint32_t s : places)
        constructors.push_back(s);
    std::sort(constructors.begin(), constructors.end(),
              [&](uint32_t x, uint32_t y) {
                  return codegen_symbol_attributes(c, x)->start_order <
                         codegen_symbol_attributes(c, y)->start_order;
              });
    uint32_t next_place = 0;
    uint32_t out = 0;
    auto place = [&](uint32_t s) {
        seen[s] = 1;
        for (uint32_t i = first[s] - 1;
             i < n && unit->chunks[i].key == static_cast<uint64_t>(s) << 1; i++)
            placed[out++] = unit->chunks[i];
    };
    /* the roots first, each with what it pulls in; then the functions nothing reached */
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t i = 0; i < n; i++) {
            if (!is_function(unit->chunks[i]))
                continue;
            auto root = static_cast<uint32_t>(unit->chunks[i].key >> 1);
            if (root >= symbols) {
                if (pass)
                    placed[out++] = unit->chunks[i];
                continue;
            }
            if (next_place < places.size() && root == places[next_place])
                root = constructors[next_place++];
            if (seen[root] || (!pass && !codegen_symbol_is_root(c, root)))
                continue;
            place(root);
            /* (function, next log entry) pairs: an explicit stack, as deep as the call chains */
            uint32_t depth = 0;
            stack[depth++] = root;
            stack[depth++] = 0;
            while (depth) {
                uint32_t f = stack[depth - 2], &at = stack[depth - 1];
                const CodegenChunk &ch = unit->chunks[first[f] - 1];
                uint32_t next = 0;
                while (at < ch.log_count && !next) {
                    uint32_t tag = ch.log[2 * at], ref = ch.log[2 * at + 1];
                    at++;
                    if (tag != CodegenLogReference ||
                        reference_kind(ref) != CodegenReferenceSymbol)
                        continue;
                    uint32_t t =
                        codegen_symbol_canonical(c, reference_index(ref));
                    if (t < symbols && first[t] && !seen[t] &&
                        !codegen_symbol_is_root(c, t))
                        next = t;
                }
                if (!next) {
                    depth -= 2;
                    continue;
                }
                place(next);
                stack[depth++] = next;
                stack[depth++] = 0;
            }
        }
    /* back into the places the function chunks had */
    uint32_t k = 0;
    for (uint32_t i = 0; i < n; i++)
        if (is_function(unit->chunks[i]))
            unit->chunks[i] = placed[k++];
    free(first);
    free(placed);
    free(stack);
    free(seen);
}

bool codegen_symbol_is_root(cc::Unit *c, uint32_t s)
{
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = y.attributes;

    if (y.local && !(y.kind == cc::AstSymbolKind::Variable &&
                     y.storage == cc::AstStorageClass::Static && a->used))
        return false;
    /* a static local is emitted with its function, referred to or not: a
       function that is no root (an inline or internal one nothing uses) has
       none of its own either */
    if (a->emit_owner && a->emit_owner != s)
        return false; /* claimed with its function (codegen_claim_owned) */
    if (a->alias)
        return false; /* .set in the tail; its target is a root (codegen_unit_emit) */
    if (y.kind == cc::AstSymbolKind::Function) {
        if (!(y.flags & cc::AstSymbolFlagDefined) || !y.has_body)
            return false;
        if ((y.flags & cc::AstSymbolFlagGnuInline) &&
            !(y.flags & cc::AstSymbolFlagInlineWithoutExtern))
            return false; /* GNU 'extern inline': clang's isInlineDefinitionExternallyVisible */
        if (y.storage == cc::AstStorageClass::Static ||
            (y.flags & cc::AstSymbolFlagLinkonce))
            return a->used || a->constructor || a->destructor;
        if ((y.flags & cc::AstSymbolFlagInline) &&
            !(y.flags & (cc::AstSymbolFlagGnuInline |
                         cc::AstSymbolFlagExternalDeclaration)) &&
            y.storage != cc::AstStorageClass::Extern)
            return false; /* C99 inline definition */
        return true;
    }
    if (y.kind == cc::AstSymbolKind::Variable) {
        if (!(y.flags &
              (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
            return false;
        if (!y.name || y.storage == cc::AstStorageClass::Register)
            return false; /* global register variables have no storage */
        if (y.storage == cc::AstStorageClass::Static ||
            (y.flags & cc::AstSymbolFlagLinkonce))
            return a->used;
        return true;
    }
    return false;
}

bool hack_symbol_runs_at_start(cc::Unit *c, uint32_t s)
{
    const Attrs *a = codegen_symbol_attributes(c, s);
    return a->constructor || a->destructor;
}
bool hack_symbol_is_root(cc::Unit *c, uint32_t s) { return codegen_symbol_is_root(c, s); }

VFORMAT(2, 3)
void codegen_assembler_error_report(cc::Unit *c, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    diag::report_placeless_va(pp::diagnostics(c->p), fmt, ap);
    va_end(ap);
}

/* the object's machine and format: x86-64 COFF for Windows (PLAN-win64.md WIN5), Mach-O, else ELF */
void codegen_object_target_set(cc::Unit *c, obj::ElfObj *obj)
{
    obj::elf_set_machine(obj, target_is_x64(c) ? obj::EmX8664 : obj::EmAarch64);
    if (target_is_windows(c))
        obj::set_format(obj, obj::ObjCoff);
    else if (target_is_darwin(c))
        obj::set_format(obj, obj::ObjMachO);
    else
        obj::set_format(obj, obj::ObjElf);
    obj::set_coff_msvc(obj, c->o->microsoft_abi);
}

/* the object backend: header text, chunks (items), tail text */
static port::JobRegionPool codegen_commit_pool = VJOB_REGION_POOL_INIT(3);

/* HACK: the thread that writes the object in its final order while the others
   generate, and generates too when what comes next is not there yet.  The
   order: each root with what it pulls in, depth first; then data and strings
   as met, each with the functions it names */
static uint32_t hack_left_over; /* chunks only the end found */
struct HackWriter {
    CodegenContext *context;
    std::atomic<uint32_t> generators = 0;
    const cc::Options *options;
    const char *header;
    size_t header_length;
    CodegenCommitContext commit;
    port::JobRegion *regions;
    size_t cache_bytes;
    common::vector<uint8_t> seen, string_seen;
    common::vector<uint32_t> roots, later, path;
    bool ran = false;
    bool bad = false;
};
static void hack_commit_begin(HackWriter *w);
static int hack_commit_end(HackWriter *w, const char *tail, size_t length);

/* the first chunk + 1 of an item, 0: none, or the unit failed */
static uint32_t hack_wait(HackWriter *w, uint32_t it)
{
    CodegenContext *e = w->context;
    CodegenUnit *unit = e->unit;
    uint32_t first = hack_done(unit, it).load(std::memory_order_acquire);
    if (!first) {
        port::mutex_lock(&unit->queue_mutex);
        for (;;) {
            first = hack_done(unit, it).load(std::memory_order_acquire);
            uint32_t other = 0;
            if (first || unit->failed)
                break;
            if (hack_item_take(unit, &other)) {
                hack_item_run(e, other);
                continue;
            }
            if (!unit->busy_count)
                break; /* (claimed, and never queued) */
            unit->hack_wants = true;
            unit->hack_wanted = it;
            port::cond_wait(&unit->queue_condition, &unit->queue_mutex);
            unit->hack_wants = false;
        }
        port::mutex_unlock(&unit->queue_mutex);
    }
    return first == UINT32_MAX ? 0 : first;
}

/* writes an item's chunks; the last one, which has the whole log */
static const CodegenChunk *hack_write(HackWriter *w, uint32_t it)
{
    CodegenUnit *unit = w->context->unit;
    CodegenChunk *last = nullptr;
    for (uint32_t i = hack_wait(w, it); i; i = last->hack_next) {
        last = &unit->chunks[i - 1];
        last->hack_committed = true;
        if (!w->bad && codegen_commit_chunk(&w->commit, last->text, last->length))
            w->bad = true;
    }
    return last;
}

/* what an item names: the next function to go into, or 0 with the rest kept */
static uint32_t hack_met(HackWriter *w, uint32_t tag, uint32_t reference)
{
    CodegenUnit *unit = w->context->unit;
    cc::Unit *c = unit->compile_context;
    if (tag != CodegenLogReference)
        return 0;
    const uint32_t i = reference_index(reference);
    if (reference_kind(reference) == CodegenReferenceString) {
        if (!w->string_seen[i]) {
            w->string_seen[i] = 1;
            w->later.push_back(0x80000000u | i);
        }
        return 0;
    }
    if (reference_kind(reference) != CodegenReferenceSymbol)
        return 0;
    const uint32_t s = codegen_symbol_canonical(c, i);
    if (w->seen[s] || !unit->claimed[s])
        return 0;
    w->seen[s] = 1;
    if (hack_is_function(unit, s))
        return s;
    w->later.push_back(s);
    return 0;
}

static void hack_owned_met(HackWriter *w, uint32_t s)
{
    CodegenUnit *unit = w->context->unit;
    for (uint32_t o = unit->owned_head[s]; o && o != UINT32_MAX;
         o = unit->owned_next[o])
        if (!w->seen[o] && unit->claimed[o]) {
            w->seen[o] = 1;
            w->later.push_back(o);
        }
}

static void hack_write_from(HackWriter *w, uint32_t from)
{
    CodegenUnit *unit = w->context->unit;
    /* (chunk + 1, next log entry) pairs */
    const auto enter = [&](uint32_t it) {
        const CodegenChunk *chunk = hack_write(w, it);
        if (!(it & 0x80000000u))
            hack_owned_met(w, it);
        if (chunk) {
            w->path.push_back(static_cast<uint32_t>(chunk - unit->chunks));
            w->path.push_back(0);
        }
    };
    enter(from);
    while (w->path.size() && !unit->failed) {
        const size_t top = w->path.size() - 2;
        const CodegenChunk &chunk = unit->chunks[w->path[top]];
        uint32_t next = 0;
        while (w->path[top + 1] < chunk.log_count && !next) {
            const uint32_t at = w->path[top + 1]++;
            next = hack_met(w, chunk.log[2 * at], chunk.log[2 * at + 1]);
        }
        if (next) {
            enter(next);
        } else {
            w->path.pop_back();
            w->path.pop_back();
        }
    }
}

static void hack_writer_run(void *arg)
{
    auto *w = static_cast<HackWriter *>(arg);
    CodegenUnit *unit = w->context->unit;
    w->ran = true;
    for (size_t i = 0; i < w->roots.size() && !unit->failed; i++)
        hack_write_from(w, w->roots[i]);
    for (size_t i = 0; i < w->later.size() && !unit->failed; i++)
        hack_write_from(w, w->later[i]);
    hack_items_run(w->context);
}

struct HackPipeline {
    CodegenContext *contexts;
    HackWriter *writer;
    uint32_t count;
};
static thread_local HackWriter *hack_writer_here;
static void hack_pipeline_slot(void *arg, size_t)
{
    auto *p = static_cast<HackPipeline *>(arg);
    if (hack_writer_here == p->writer) {
        if (!p->writer->ran)
            codegen_slot_run(p->contexts->unit, hack_writer_run, p->writer);
        return;
    }
    /* (context 0 is the writer's) */
    const uint32_t i = 1 + p->writer->generators.fetch_add(1);
    if (i < p->count)
        codegen_slot_run(p->contexts->unit, hack_items_run, &p->contexts[i]);
}

static void hack_pipeline_run(HackWriter *w, CodegenContext *contexts, int threads)
{
    HackPipeline p = {.contexts = contexts, .writer = w, .count = static_cast<uint32_t>(threads)};
    hack_writer_here = w;
    hack_commit_begin(w);
    port::task_parallel_for(static_cast<size_t>(threads), threads, hack_pipeline_slot, &p, 0);
    if (!w->ran)
        hack_pipeline_slot(&p, 0);
    hack_writer_here = nullptr;
}

static int codegen_chunks_commit(cc::Unit *c, const cc::Options *o,
                                 const char *hp, size_t hn, const char *tp,
                                 size_t tn,
                                 common::VspanRange<const CodegenChunk> ch)
{
    /* per function, written before read: reserved once per thread */
    static thread_local uint32_t *wb, *lsym, *lser, ser;
    static thread_local CodegenCommitLabel *lab;
    static thread_local CodegenCommitPendingBranch *pend;
    static thread_local CodegenCommitPatch *pt;
    size_t need = static_cast<size_t>(codegen_symbol_count(c)) + c->nstr +
                  codegen_label_count(c) + 192;
    CodegenCommitContext context = {
        .compile_context = c, .assembler = o->as, .object = o->obj};
    port::JobRegion *rr = port::job_region_pool_take(&codegen_commit_pool);
    uint32_t *cache = nullptr;
    int r = 0;

    context.label_word_offsets = static_cast<uint32_t *>(
        port::job_region_acquire(&rr[0], label_capacity * sizeof(uint32_t),
                                 "emit.loff")); /* labels of one function */
    port::vtext_region_init(&context.name_buffer, &rr[1], 1 << 20, "emit.nb");
    cache = static_cast<uint32_t *>(port::job_region_acquire(
        &rr[2], need * sizeof(uint32_t), "emit.rcache"));
    context.symbol_cache = cache;
    context.string_cache = cache + codegen_symbol_count(c) + 64;
    context.label_cache = context.string_cache + c->nstr + 64;
    if (!wb) {
        /* (a word more than six per record, one fixup, one branch) */
        constexpr size_t records = record_capacity;
        constexpr size_t labels = label_capacity;
        wb = static_cast<uint32_t *>(
            codegen_memory_reserve(8 * records * sizeof *wb));
        lsym = static_cast<uint32_t *>(
            codegen_memory_reserve(labels * sizeof *lsym));
        lser = static_cast<uint32_t *>(
            codegen_memory_reserve(labels * sizeof *lser));
        lab = static_cast<CodegenCommitLabel *>(
            codegen_memory_reserve(labels * sizeof *lab));
        pend = static_cast<CodegenCommitPendingBranch *>(
            codegen_memory_reserve(records * sizeof *pend));
        pt = static_cast<CodegenCommitPatch *>(
            codegen_memory_reserve(records * sizeof *pt));
    }
    context.word_buffer = wb;
    context.label_symbols = lsym;
    context.label_serials = lser;
    context.labels = lab;
    context.pending = pend;
    context.serial = ser;
    context.patches = pt;
    codegen_object_target_set(c, context.object);
    as::dwarf_version_set(context.assembler, o->dbg_version);
    as::debug_directory_set(
        context.assembler,
        nullptr); /* (the line table is the printer's .loc rows) */
    as::as_begin(context.assembler, context.object, "<vcc>");
    if (as::snippet_assemble(context.assembler, hp, hn))
        r = -1;
    for (uint32_t i = 0; !r && i < ch.size(); i++)
        r = codegen_commit_chunk(&context, ch[i].text, ch[i].length);
    ser = context.serial;
    if (!r && (as::snippet_assemble(context.assembler, tp, tn) ||
               as::as_end(context.assembler)))
        r = -1;
    port::job_region_release(&rr[0], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[1], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[2], need * sizeof(uint32_t));
    port::job_region_pool_give(&codegen_commit_pool, rr);
    if (r || context.object->has_err || as::is_failed(context.assembler)) {
        codegen_assembler_error_report(c, "assembler: %s",
                                       as::is_failed(context.assembler)
                                           ? as::message_get(context.assembler)
                                           : context.object->err);
        return -1;
    }
    return 0;
}

static thread_local uint32_t hack_serial;
static void hack_commit_begin(HackWriter *w)
{
    cc::Unit *c = w->context->unit->compile_context;
    const cc::Options *o = w->options;
    /* per function, written before read: reserved once per thread */
    static thread_local uint32_t *wb, *lsym, *lser;
    static thread_local CodegenCommitLabel *lab;
    static thread_local CodegenCommitPendingBranch *pend;
    static thread_local CodegenCommitPatch *pt;
    size_t need = static_cast<size_t>(codegen_symbol_count(c)) + c->nstr +
                  codegen_label_count(c) + 192;
    CodegenCommitContext &context = w->commit;
    context = {.compile_context = c, .assembler = o->as, .object = o->obj};
    port::JobRegion *rr = port::job_region_pool_take(&codegen_commit_pool);
    uint32_t *cache = nullptr;

    context.label_word_offsets = static_cast<uint32_t *>(
        port::job_region_acquire(&rr[0], label_capacity * sizeof(uint32_t),
                                 "emit.loff")); /* labels of one function */
    port::vtext_region_init(&context.name_buffer, &rr[1], 1 << 20, "emit.nb");
    cache = static_cast<uint32_t *>(port::job_region_acquire(
        &rr[2], need * sizeof(uint32_t), "emit.rcache"));
    context.symbol_cache = cache;
    context.string_cache = cache + codegen_symbol_count(c) + 64;
    context.label_cache = context.string_cache + c->nstr + 64;
    if (!wb) {
        /* (a word more than six per record, one fixup, one branch) */
        constexpr size_t records = record_capacity;
        constexpr size_t labels = label_capacity;
        wb = static_cast<uint32_t *>(
            codegen_memory_reserve(8 * records * sizeof *wb));
        lsym = static_cast<uint32_t *>(
            codegen_memory_reserve(labels * sizeof *lsym));
        lser = static_cast<uint32_t *>(
            codegen_memory_reserve(labels * sizeof *lser));
        lab = static_cast<CodegenCommitLabel *>(
            codegen_memory_reserve(labels * sizeof *lab));
        pend = static_cast<CodegenCommitPendingBranch *>(
            codegen_memory_reserve(records * sizeof *pend));
        pt = static_cast<CodegenCommitPatch *>(
            codegen_memory_reserve(records * sizeof *pt));
    }
    context.word_buffer = wb;
    context.label_symbols = lsym;
    context.label_serials = lser;
    context.labels = lab;
    context.pending = pend;
    context.serial = hack_serial;
    context.patches = pt;
    codegen_object_target_set(c, context.object);
    as::dwarf_version_set(context.assembler, o->dbg_version);
    as::debug_directory_set(
        context.assembler,
        nullptr); /* (the line table is the printer's .loc rows) */
    as::as_begin(context.assembler, context.object, "<vcc>");
    w->regions = rr;
    w->cache_bytes = need * sizeof(uint32_t);
    if (as::snippet_assemble(context.assembler, w->header, w->header_length))
        w->bad = true;
}

static int hack_commit_end(HackWriter *w, const char *tail, size_t length)
{
    CodegenUnit *unit = w->context->unit;
    cc::Unit *c = unit->compile_context;
    CodegenCommitContext &context = w->commit;
    port::JobRegion *rr = w->regions;
    /* what the walk did not come by */
    if (!unit->errors)
        for (uint32_t i = 0; !w->bad && i < unit->chunk_count; i++)
            if (!unit->chunks[i].hack_committed) {
                w->bad = codegen_commit_chunk(&context, unit->chunks[i].text,
                                              unit->chunks[i].length) != 0;
                hack_left_over++;
            }
    hack_serial = context.serial;
    if (!w->bad && !unit->errors &&
        (as::snippet_assemble(context.assembler, tail, length) ||
         as::as_end(context.assembler)))
        w->bad = true;
    port::job_region_release(&rr[0], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[1], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[2], w->cache_bytes);
    port::job_region_pool_give(&codegen_commit_pool, rr);
    if (!unit->errors && (w->bad || context.object->has_err || as::is_failed(context.assembler))) {
        codegen_assembler_error_report(c, "assembler: %s",
                                       as::is_failed(context.assembler)
                                           ? as::message_get(context.assembler)
                                           : context.object->err);
        return -1;
    }
    return 0;
}

/* what the next round may reuse: this round's functions (their chunks and logs, copied) */
static void codegen_keep_free(CodegenKeep *keep)
{
    if (keep->indexes) {
        port::memory_unmap(keep->indexes, keep->index_count * sizeof(uint32_t));
        port::memory_unmap(keep->entries,
                           keep->entry_count * sizeof(CodegenKeepEntry) + 64);
        port::memory_unmap(keep->bytes, keep->byte_count + 64);
        port::memory_unmap(keep->logs, keep->log_count * sizeof(uint32_t) + 64);
    }
    memset(keep, 0, sizeof(*keep));
}

static void codegen_keep_make(CodegenKeep *keep, cc::Unit *c,
                              const CodegenUnit *unit)
{
    size_t nb = 0, nl = 0, ob = 0, ol = 0;
    uint32_t ne = 0;

    memset(keep, 0, sizeof(*keep));
    for (const auto &chunk : unit->chunks_range()) {
        const CodegenChunk *ch = &chunk;

        if (ch->key >> 62 || (ch->key & 1))
            continue; /* strings, objects: generated again */
        nb += (ch->length + 7) & ~static_cast<size_t>(7);
        nl += 2 * static_cast<size_t>(ch->log_count);
        ne++;
    }
    keep->index_count = codegen_symbol_count(c);
    keep->indexes = static_cast<uint32_t *>(
        codegen_memory_reserve(keep->index_count * sizeof(uint32_t)));
    keep->entry_count = ne;
    keep->entries = static_cast<CodegenKeepEntry *>(
        codegen_memory_reserve(ne * sizeof(CodegenKeepEntry) + 64));
    keep->byte_count = nb;
    keep->bytes = static_cast<char *>(codegen_memory_reserve(nb + 64));
    keep->log_count = nl;
    keep->logs = static_cast<uint32_t *>(
        codegen_memory_reserve(nl * sizeof(uint32_t) + 64));
    ne = 0;
    for (const auto &chunk : unit->chunks_range()) {
        const CodegenChunk *ch = &chunk;
        CodegenKeepEntry *k = nullptr;

        if (ch->key >> 62 || (ch->key & 1))
            continue;
        k = &keep->entries[ne++];
        k->key = ch->key;
        k->text = keep->bytes + ob;
        k->length = ch->length;
        memcpy(keep->bytes + ob, ch->text, ch->length);
        ob += (ch->length + 7) & ~static_cast<size_t>(7);
        k->log = keep->logs + ol;
        k->log_count = ch->log_count;
        memcpy(keep->logs + ol, ch->log,
               2 * static_cast<size_t>(ch->log_count) * sizeof(uint32_t));
        ol += 2 * static_cast<size_t>(ch->log_count);
        keep->indexes[ch->key >> 1] = ne;
    }
}

/* codegen_unit_round_emit's per-TU tables (E.*) and text buffers */
static port::JobRegionPool codegen_round_pool = VJOB_REGION_POOL_INIT(20);

/*
 * Windows x64: the .refptr.NAME pointers the code read (sym_win64_indirect), in symbol order, each
 * in its own discard COMDAT as clang writes them (every TU that needs one has its copy; the linker
 * keeps one); the MinGW runtime's pseudo-relocations fix one up when NAME lives in a DLL.
 */
static void win64_tail(cc::Unit *c, common::Buffer *b,
                       std::atomic<uint8_t> *refptr, bool stack_guard)
{
    for (uint32_t s = 0; refptr && s < codegen_symbol_count(c); s++)
        if (std::atomic_load_explicit(&refptr[s], std::memory_order_relaxed)) {
            common::vtext_string_append(b, "\t.section\t");
            codegen_symbol_name_append(c, b, s, ".rdata$.refptr.");
            common::vtext_string_append(b, ",\"dr\",discard,");
            codegen_symbol_name_append(c, b, s, ".refptr.");
            common::vtext_string_append(b, "\n\t.p2align\t3\n\t.globl\t");
            codegen_symbol_name_append(c, b, s, ".refptr.");
            common::vtext_char_append(b, '\n');
            codegen_symbol_name_append(c, b, s, ".refptr.");
            common::vtext_string_append(b, ":\n\t.quad\t");
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
    uint32_t g = 0;
    if (stack_guard) {
        g = cc::symbol_global_find(c, "__stack_chk_guard");
    } else {
        g = 0;
    }

    if (stack_guard &&
        !(g && refptr &&
          std::atomic_load_explicit(
              &refptr[g],
              std::
                  memory_order_relaxed))) /* (-fstack-protector: libssp's variable, extern data as clang reaches it; once, if the TU names it too) */
        common::vtext_string_append(
            b, "\t.section\t.rdata$.refptr.__stack_chk_guard,"
               "\"dr\",discard,.refptr.__stack_chk_guard\n"
               "\t.p2align\t3\n\t.globl\t.refptr.__stack_chk_"
               "guard\n.refptr.__stack_chk_guard:\n"
               "\t.quad\t__stack_chk_guard\n");
}

static int codegen_unit_round_emit(cc::Unit *c, const cc::Options *o,
                                   bool write_out, uint8_t *mf, bool *again,
                                   bool last, const CodegenKeep *keep,
                                   CodegenKeep *next, bool only_reduces = false)
{
    CodegenUnit unit;
    int nthr = 0;
    if (o->nthreads > 0) {
        nthr = o->nthreads;
    } else {
        nthr = 1;
    }
    CodegenContext *ctx = nullptr;
    double t0 = port::clock_seconds(), t1 = 0.0, t2 = 0.0;
    common::Buffer hdr = {};
    int errors = 0;
    port::JobRegion *er = port::job_region_pool_take(&codegen_round_pool),
                    *xr[64];

    memset(static_cast<void *>(&unit), 0, sizeof(unit));
    static std::atomic<uint64_t> codegen_round_serial;
    unit.borrow_serial = std::atomic_fetch_add(&codegen_round_serial, 1) + 1;
    unit.compile_context = c;
    unit.options = o;
    unit.inline_everywhere = mf;
    unit.previous_keep = keep;
    unit.claimed = static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
        &er[0], codegen_symbol_count(c) + 64, "emit.claimed"));
    unit.owned_head = static_cast<uint32_t *>(
        calloc(codegen_symbol_count(c) + 64, sizeof(uint32_t)));
    unit.owned_next = static_cast<uint32_t *>(
        calloc(codegen_symbol_count(c) + 64, sizeof(uint32_t)));
    unit.symbol_referenced =
        static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
            &er[1], codegen_symbol_count(c) + 64, "emit.extref"));
    unit.refptr = target_is_windows(c)
                      ? static_cast<decltype(unit.refptr)>(
                            calloc(codegen_symbol_count(c) + 64, 1))
                      : nullptr; /* (Windows only: the .refptr. stubs) */
    unit.symbol_flags = static_cast<uint8_t *>(port::job_region_acquire(
        &er[2], codegen_symbol_count(c) + 64, "emit.sflags"));
    unit.float_facts = static_cast<uint8_t *>(port::job_region_acquire(
        &er[14], codegen_symbol_count(c) + 64, "emit.ffacts"));
    unit.strings_done = static_cast<std::atomic<uint8_t> *>(
        port::job_region_acquire(&er[3], c->nstr + 64, "emit.strdone"));
    unit.node_flags = static_cast<uint8_t *>(
        port::job_region_acquire(&er[4], c->nnode + 64, "emit.nflags"));
    unit.function_flags =
        static_cast<uint8_t *>(calloc(codegen_symbol_count(c) + 64, 1));
    if (!unit.function_flags)
        common::out_of_memory();
    unit.label_flags = static_cast<uint8_t *>(port::job_region_acquire(
        &er[5], codegen_label_count(c) + 64, "emit.lref"));
    unit.label_cleanup_depth = static_cast<uint16_t *>(port::job_region_acquire(
        &er[6], static_cast<size_t>(codegen_label_count(c)) * 2 + 64,
        "emit.lcdepth"));
    unit.queue = static_cast<uint32_t *>(port::job_region_acquire(
        &er[7],
        (static_cast<size_t>(codegen_symbol_count(c)) + c->nstr + 64) *
            sizeof(uint32_t),
        "emit.q"));
    unit.chunks = static_cast<CodegenChunk *>(
        port::job_region_acquire(&er[8],
                                 (static_cast<size_t>(codegen_symbol_count(c)) +
                                  c->nstr + c->ntlasm + 64) *
                                     sizeof(CodegenChunk),
                                 "emit.chunks"));
    port::mutex_init(&unit.queue_mutex);
    port::cond_init(&unit.queue_condition);
    port::mutex_init(&unit.chunk_mutex);
    port::mutex_init(&unit.diagnostic_mutex);
    port::mutex_init(&unit.debug_mutex);
    unit.walked = static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
        &er[9], codegen_symbol_count(c) + 64, "emit.walked"));
    unit.function_node_counts =
        static_cast<uint16_t *>(port::job_region_acquire(
            &er[10], (codegen_symbol_count(c) + 64) * sizeof(uint16_t),
            "emit.fnsize"));
    unit.constant_written_values = static_cast<I128 *>(port::job_region_acquire(
        &er[11], (codegen_symbol_count(c) + 64) * sizeof(I128), "emit.cwval"));
    unit.local_use_weights = static_cast<uint16_t *>(port::job_region_acquire(
        &er[15], (codegen_symbol_count(c) + 64) * sizeof(uint16_t),
        "emit.luse"));
    unit.local_needs_memory = static_cast<uint8_t *>(port::job_region_acquire(
        &er[16], codegen_symbol_count(c) + 64, "emit.lnoreg"));
    unit.function_local_span = static_cast<uint32_t *>(port::job_region_acquire(
        &er[17], (codegen_symbol_count(c) + 64) * 2 * sizeof(uint32_t),
        "emit.lspan"));
    unit.local_owner = static_cast<uint32_t *>(port::job_region_acquire(
        &er[19], (codegen_symbol_count(c) + 64) * sizeof(uint32_t),
        "emit.lowner"));
    if (o->debug) {
        unit.debug_frames = static_cast<CodegenDebugFrame **>(
            calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
                   sizeof *unit.debug_frames));
        if (!unit.debug_frames)
            common::out_of_memory();
    }
    if (o->debug) {
        unit.debug_inline_trees = static_cast<codegen::DebugInlineTree **>(
            calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
                   sizeof *unit.debug_inline_trees));
        if (!unit.debug_inline_trees)
            common::out_of_memory();
    }
    unit.stats = getenv("VCC_EMIT_STATS") != nullptr;
    unit.vir_statistics = o->vir_aid.stats;
    virbuild_pass_switch_read(&unit.vir_pass_switch, o->vir_aid.passes,
                              o->vir_aid.dump_after);
    unit.record_statistics = getenv("VCC_REC_STATS") != nullptr;
    unit.cleanups_disabled = getenv("VCC_NOOPT") != nullptr;
    unit.object_text = getenv("VCC_OBJ_TEXT") != nullptr;
    /* WebAssembly: the lowering writes text, arch/wasm/as assembles it */
    if (target_is_wasm(c))
        unit.object_text = true;
    /* -g: the line table is the assembler's, from the printer's .loc */
    if (o->debug && !target_is_x64(c))
        unit.object_text = true;
    /* unwind tables: .eh_frame is the assembler's, from the printer's .cfi_* */
    if (o->cfi && !target_is_x64(c))
        unit.object_text = true;
    /* arm64 Windows: .xdata too, from the printer's .seh_* */
    if (target_is_winarm64(c))
        unit.object_text = true;
    /* Lazy walks own only their function's automatic variables. Globals and
	   static objects can be modified by other functions (including ones not
	   emitted here); publish conservative immutable facts before workers start.
	   In particular, never infer a TU-wide constant from one function's writes. */
    for (uint32_t s = 1; s < codegen_symbol_count(c); s++)
        if (SymbolInfo::of(c, s, false).kind == cc::AstSymbolKind::Variable &&
            !codegen_symbol_is_local_variable(c, s)) {
            unit.symbol_flags[s] =
                CodegenSymbolWritten | CodegenSymbolArrayEscapes;
            unit.float_facts[s] = CodegenFloatFactBad;
        }
    /* VIR: the functions called once, which its walker inlines whatever their size */
    if (!hack_symbols_ranked || o->opt >= 1)
        unit.once = codegen_function_once_flags(c);
    if (o->opt >= 1)
        unit.unwritten_statics = codegen_unwritten_statics(c);
    if (unit.once)
        codegen_inline_sizes_init(
            &unit, c,
            port::job_region_acquire(&er[18],
                                     (static_cast<size_t>(c->nnode) + 64) *
                                         sizeof(CodegenCallEdge),
                                     "emit.calls"));
    /* roots */
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        uint32_t s = c->toplevel[i];
        uint32_t owner = codegen_symbol_attributes(c, s)->emit_owner;

        /* (a symbol listed twice is chained once; UINT32_MAX ends a chain) */
        if (owner && owner != s && !unit.owned_next[s]) {
            unit.owned_next[s] =
                unit.owned_head[owner] ? unit.owned_head[owner] : UINT32_MAX;
            unit.owned_head[owner] = s;
        }
    }
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        uint32_t s = c->toplevel[i];

        if (codegen_symbol_is_root(c, s) && !unit.claimed[s]) {
            unit.claimed[s] = 1;
            unit.queue[unit.queue_tail++] = s;
            for (uint32_t w = unit.owned_head[s]; w && w != UINT32_MAX;
                 w = unit.owned_next[w])
                if (!unit.claimed[w]) {
                    unit.claimed[w] = 1;
                    unit.queue[unit.queue_tail++] = w;
                }
        }
        if (codegen_symbol_attributes(c, s)->alias) [[unlikely]] {
            /* an alias keeps its target, static or not */
            uint32_t t = cc::symbol_global_find(
                c, c->strs[codegen_symbol_attributes(c, s)->alias - 1].s);

            SymbolInfo target = SymbolInfo::of(c, t, false);
            if (t && !unit.claimed[t] &&
                (target.flags &
                 (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)) &&
                (target.kind != cc::AstSymbolKind::Function ||
                 target.has_body)) {
                unit.claimed[t] = 1;
                unit.queue[unit.queue_tail++] = t;
            }
        }
    }
    t1 = port::clock_seconds();
    common::keep_min(nthr, 64);
    ctx = static_cast<CodegenContext *>(
        calloc(static_cast<size_t>(nthr), sizeof(CodegenContext)));
    for (int i = 0; i < nthr; i++)
        codegen_context_init(
            &ctx[i], &unit,
            xr[i] = port::job_region_pool_take(&codegen_context_pool));
    /* the drain loop on nthr slots, slot i with ctx[i], on the shared pool
	 * (port/task.cpp): helpers are idle pool threads only, under the process'
	 * budget, so inside a full v++ --batch the slots run here one after
	 * the other (a slot that starts late finds the queue empty and returns).
	 * Pool threads have one stack size (as main's), so
	 * a function nests as deep, and compiles the same, on any of them; their
	 * thread-local scratch (optimizer, VIR) lives as long as they do instead of
	 * being leaked by a thread per round. */
    /* C's functions, which its front end left as the AST: built once, and inlined as C++'s and Rust's are */
    common::Owned<common::vector<uint8_t>> in_data;
    bool all_saved = false;
    if (!c->from_ast_builder && o->opt >= 1 && o->optimize.inlining) {
        codegen::CodegenSaves saves = {.context = &ctx[0], .in_data = &in_data};
        codegen_slot_run(&unit, codegen_saves_run, &saves);
        all_saved = saves.all;
        c->has_all_functions = all_saved;
        if (c->prebuilt_functions)
            c->prebuilt_functions->reduce_note();
        free(unit.once);
        unit.once =
            codegen_function_once_flags(c, all_saved ? &in_data : nullptr);
    }
    common::Owned<common::vector<uint8_t>> circles;
    if (c->prebuilt_functions && o->opt >= 1 && o->optimize.inlining) {
        virbuild_circles_find(c, &circles);
        unit.circles = &circles;
    }
    if (c->prebuilt_functions && c->prebuilt_functions->reduces() &&
        o->opt >= 1 && o->optimize.inlining) {
        /* (C++'s small functions gain from the passes a second time) */
        codegen_functions_reduce(c, ctx, nthr,
                                 only_reduces || c->from_ast_builder);
        /* (a function called once may be called from the copies of its caller) */
        free(unit.once);
        unit.once =
            codegen_function_once_flags(c, all_saved ? &in_data : nullptr);
        /* (and a static that only what is dead now wrote is a constant) */
        if (unit.unwritten_statics && !only_reduces) {
            common::Owned<common::vector<uint8_t>> reached;
            codegen_symbols_reached(c, &reached);
            free(unit.unwritten_statics);
            unit.unwritten_statics =
                codegen_unwritten_statics(c, reached.data());
        }
    }
    if (c->prebuilt_functions && o->opt >= 1 && !only_reduces) {
        CodegenMeasures measures = {.contexts = ctx, .next = 0};
        port::task_parallel_for(static_cast<size_t>(nthr), nthr,
                                codegen_measure_slot_run, &measures, 0);
    }
    const bool dbg = o->debug && !only_reduces;
    const auto header_make = [&] {
    port::vtext_region_init(&hdr, &er[12], static_cast<size_t>(1) << 26,
                            "emit.hdr");
    if (target_is_x64(c) && (o->xcf & 1))
        /* -fcf-protection=branch: GNU_PROPERTY_X86_FEATURE_1_AND = IBT, as clang's start of file */
        common::vtext_string_append(
            &hdr, "\t.section\t.note.gnu.property,\"a\",@note\n\t.p2align\t3, "
                  "0x0\n\t.long\t4\n\t.long\t16\n"
                  "\t.long\t5\n\t.asciz\t\"GNU\"\n\t.long\t3221225474\n\t."
                  "long\t4\n\t.long\t1\n\t.p2align\t3, 0x0\n\t.text\n");
    else if (c->o->target == pp::PpWasm32)
        common::vtext_string_append(&hdr,
                                    "\t.globaltype\t__stack_pointer, i32\n");
    else if (target_is_wasm(c))
        common::vtext_string_append(&hdr,
                                    "\t.globaltype\t__stack_pointer, i64\n");
    else
        common::vtext_string_append(&hdr, "\t.text\n");
    if (dbg) {
        /* DWARF 5: the main file is .file 0; below 5 it is .file 1 and the others follow, each named
		   as clang does there: "compilation directory" "path relative to it" when it is under it */
        const char *dir = nullptr;
        if (o->dbg_dir) {
            dir = o->dbg_dir;
        } else {
            dir = ".";
        }
        bool v5 = dwarf_version(c) >= 5;
        size_t dl = strlen(dir);

        const char *selected = nullptr;
        if (v5) {
            selected = ".Ldbg_text0:\n\t.file\t0 ";
        } else {
            selected = ".Ldbg_text0:\n\t.file\t1 ";
        }
        common::vtext_string_append(&hdr, selected);
        codegen_string_quote_append(&hdr, dir);
        common::vtext_char_append(&hdr, ' ');
        const char *selected_2 = nullptr;
        if (o->dbg_name) {
            selected_2 = o->dbg_name;
        } else {
            selected_2 = "<stdin>";
        }
        codegen_string_quote_append(&hdr, selected_2);
        common::vtext_char_append(&hdr, '\n');
        for (uint32_t i = 0; i < unit.debug_files.size(); i++) {
            const char *f = unit.debug_files[i];

            common::buffer_format_append(&hdr, "\t.file\t%u ", i + 1 + !v5);
            if (!v5 && !port::path_is_absolute(f)) {
                codegen_string_quote_append(&hdr, dir);
                common::vtext_char_append(&hdr, ' ');
            } else if (!v5 && dl > 1 && !strncmp(f, dir, dl) && f[dl] == '/' &&
                       f[dl + 1]) {
                codegen_string_quote_append(&hdr, dir);
                common::vtext_char_append(&hdr, ' ');
                f += dl + 1;
            }
            codegen_string_quote_append(&hdr, f);
            common::vtext_char_append(&hdr, '\n');
            free(unit.debug_files[i]);
        }
        unit.debug_files.release();
    }
    for (uint32_t i = 0; i < c->ntlasm; i++) {
        const AstAsmStatement *a = &c->asms[ast_node(c, c->tlasm[i])->a];

        common::vtext_string_append(&hdr, c->strs[a->tmpl - 1].s);
        common::vtext_string_append(&hdr, "\n\t.text\n");
    }
    };
    HackWriter writer;
    if (hack_symbols_ranked && !only_reduces && write_out && o->emit == 2 &&
        !unit.object_text && !dbg && target_is_x64(c) && !target_is_windows(c) &&
        !target_is_darwin(c)) {
        const uint32_t symbols = codegen_symbol_count(c);
        unit.hack_pipeline = true;
        unit.hack_stack = static_cast<uint32_t *>(malloc((symbols + 64) * sizeof(uint32_t)));
        unit.hack_symbol_done = static_cast<std::atomic<uint32_t> *>(calloc(symbols + 64, sizeof(uint32_t)));
        unit.hack_string_done = static_cast<std::atomic<uint32_t> *>(calloc(c->nstr + 64, sizeof(uint32_t)));
        writer.seen.resize(symbols + 64);
        memset(writer.seen.data(), 0, symbols + 64);
        writer.string_seen.resize(c->nstr + 64);
        memset(writer.string_seen.data(), 0, c->nstr + 64);
        /* what is there now: functions on the stack, data in the queue */
        std::sort(unit.queue, unit.queue + unit.queue_tail, [](uint32_t x, uint32_t y) {
            return hack_rank_symbol(x) < hack_rank_symbol(y);
        });
        uint32_t data = 0;
        common::vector<uint32_t> places;
        for (uint32_t i = 0; i < unit.queue_tail; i++) {
            const uint32_t it = unit.queue[i];
            writer.seen[it] = 1;
            if (hack_is_function(&unit, it)) {
                writer.roots.push_back(it);
                if (codegen_symbol_attributes(c, it)->start_order)
                    places.push_back(static_cast<uint32_t>(writer.roots.size() - 1));
            } else {
                writer.later.push_back(it);
                unit.queue[data++] = it;
            }
        }
        unit.queue_tail = data;
        /* (the constructors with an order of their own, in each other's places) */
        common::vector<uint32_t> constructors;
        for (uint32_t at : places)
            constructors.push_back(writer.roots[at]);
        std::sort(constructors.begin(), constructors.end(), [&](uint32_t x, uint32_t y) {
            return codegen_symbol_attributes(c, x)->start_order < codegen_symbol_attributes(c, y)->start_order;
        });
        for (uint32_t i = 0; i < places.size(); i++)
            writer.roots[places[i]] = constructors[i];
        for (size_t i = writer.roots.size(); i-- > 0;)
            unit.hack_stack[unit.hack_stack_count++] = writer.roots[i];
        constructors.release();
        places.release();
        header_make();
        writer.context = &ctx[0];
        writer.options = o;
        writer.header = hdr.p;
        writer.header_length = hdr.n;
        hack_pipeline_run(&writer, ctx, nthr);
    } else if (!only_reduces)
        port::task_parallel_for(static_cast<size_t>(nthr), nthr,
                                codegen_drain_slot_run, ctx, 0);
    t2 = port::clock_seconds();
    if (unit.inline_sizes)
        port::job_region_release(
            &er[18],
            VJOB_REGION_SCRATCH); /* (the calls are written before they are read) */
    codegen_inline_sizes_free(&unit);
    free(unit.function_flags);
    free(unit.once);
    unit.once = nullptr;
    free(unit.unwritten_statics);
    unit.unwritten_statics = nullptr;
    /* stitch */
    if (!unit.hack_pipeline)
    std::sort(unit.chunks, unit.chunks + unit.chunk_count,
              [](const CodegenChunk &x, const CodegenChunk &y) {
                  return hack_rank_key(x.key) < hack_rank_key(y.key);
              });
    codegen_frame_sizes_round(&unit, c);
    if (!unit.hack_pipeline)
        codegen::function_chunks_order(&unit, c);
    if (!unit.hack_pipeline)
        header_make();
    {
        common::Buffer tail = {};
        auto *iov = static_cast<port::FileChunk *>(
            malloc((static_cast<size_t>(unit.chunk_count) + 2) *
                   sizeof(port::FileChunk)));
        int k = 0;

        port::vtext_region_init(&tail, &er[13], static_cast<size_t>(1) << 26,
                                "emit.tail");
        {
            /* .weak for weak undefined syms, .variant_pcs, .hidden/.protected for undefined ones with that
               visibility, in symbol order whatever the threads did */
            uint32_t nw = 0, *w = nullptr;

            for (const auto &context : common::vspan(ctx, nthr))
                nw += context.weak_reference_count;
            w = static_cast<uint32_t *>(malloc((nw + 1) * sizeof(uint32_t)));
            nw = 0;
            for (const auto &context : common::vspan(ctx, nthr))
                for (uint32_t j = 0; j < context.weak_reference_count; j++)
                    w[nw++] = context.weak_references[j];
            std::sort(w, w + nw, [](uint32_t x, uint32_t y) { return hack_rank_symbol(x) < hack_rank_symbol(y); });
            for (auto entry : common::vspan(w, nw)) {
                SymbolInfo weak = SymbolInfo::of(c, entry, false);
                if (!unit.claimed[entry] && weak.name &&
                    !codegen_symbol_attributes(c, entry)->alias) {
                    int visibility = codegen_symbol_visibility(c, entry);

                    if (weak.flags & cc::AstSymbolFlagWeak) {
                        common::vtext_string_append(&tail, "\t.weak\t");
                        codegen_symbol_name_append(c, &tail, entry);
                        common::vtext_char_append(&tail, '\n');
                    }
                    if (codegen_symbol_is_variant_pcs(c, entry)) {
                        common::vtext_string_append(&tail, "\t.variant_pcs\t");
                        codegen_symbol_name_append(c, &tail, entry);
                        common::vtext_char_append(&tail, '\n');
                    }
                    if (visibility != obj::StvDefault &&
                        !target_is_windows(c)) {
                        if (visibility == obj::StvHidden)
                            common::vtext_string_append(&tail, "\t.hidden\t");
                        else
                            common::vtext_string_append(&tail,
                                                        "\t.protected\t");
                        codegen_symbol_name_append(c, &tail, entry);
                        common::vtext_char_append(&tail, '\n');
                    }
                }
            }
            free(w);
        }
        for (uint32_t ti = 0; ti < c->ntoplevel; ti++) {
            uint32_t s = c->toplevel[ti];
            SymbolInfo y = SymbolInfo::of(c, s, false);

            /* aliases */
            if (!y.local && codegen_symbol_attributes(c, s)->alias && y.name) {
                const Attrs *a = codegen_symbol_attributes(c, s);

                /* Darwin: clang's (#pragma weak) aliases are local, .weak_reference on a definition */
                /* clang: an ifunc is global even when static */
                common::vtext_string_append(
                    &tail,
                    target_is_darwin(c)                 ? ""
                    : (y.flags & cc::AstSymbolFlagWeak) ? "\t.weak\t"
                    : y.storage == cc::AstStorageClass::Static && !a->ifunc
                        ? ""
                        : "\t.globl\t");
                if (!target_is_darwin(c) &&
                    (y.storage != cc::AstStorageClass::Static ||
                     (y.flags & cc::AstSymbolFlagWeak) || a->ifunc)) {
                    codegen_symbol_name_append(c, &tail, s);
                    common::vtext_char_append(&tail, '\n');
                }
                if (!target_is_windows(c)) { /* (COFF: no .type) */
                    common::vtext_string_append(&tail, "\t.type\t");
                    codegen_symbol_name_append(c, &tail, s);
                    const char *selected_3 = nullptr;
                    if (a->ifunc) {
                        selected_3 = ",@gnu_indirect_function\n";
                    } else if (y.kind == cc::AstSymbolKind::Function) {
                        selected_3 = ",@function\n";
                    } else {
                        selected_3 = ",@object\n";
                    }
                    common::vtext_string_append(&tail, selected_3);
                }
                /* (as clang: the alias's own visibility) */
                int visibility = codegen_symbol_visibility(c, s);
                if (visibility != obj::StvDefault && !target_is_darwin(c) &&
                    !target_is_windows(c)) {
                    if (visibility == obj::StvHidden)
                        common::vtext_string_append(&tail, "\t.hidden\t");
                    else
                        common::vtext_string_append(&tail, "\t.protected\t");
                    codegen_symbol_name_append(c, &tail, s);
                    common::vtext_char_append(&tail, '\n');
                }
                common::vtext_string_append(&tail, "\t.set\t");
                codegen_symbol_name_append(c, &tail, s);
                common::vtext_string_append(&tail, ", ");
                /* (an assembler name: Mach-O's prefix) */
                codegen_assembler_name_append(&tail, c->strs[a->alias - 1].s,
                                              target_is_darwin(c) ? "_" : "");
                common::vtext_char_append(&tail, '\n');
            }
        }
        if (dbg)
            codegen_debug_compile_unit_append(
                c, &tail, unit.chunks, unit.chunk_count, unit.debug_frames,
                unit.debug_inline_trees);
        for (uint32_t i = 0;
             unit.debug_inline_trees && i < codegen_symbol_count(c); i++) {
            if (!unit.debug_inline_trees[i])
                continue;
            free(unit.debug_inline_trees[i]->nodes);
            free(unit.debug_inline_trees[i]->ranges);
            free(unit.debug_inline_trees[i]);
        }
        free(unit.debug_inline_trees);
        for (uint32_t i = 0; unit.debug_frames && i < codegen_symbol_count(c);
             i++) {
            if (unit.debug_frames[i]) {
                free(unit.debug_frames[i]->scopes);
                free(unit.debug_frames[i]->ranges);
            }
            free(unit.debug_frames[i]);
        }
        free(unit.debug_frames);
        if (target_is_wasm(c))
            wasm_unit_tail_append(c, &tail);
        else if (target_is_windows(c))
            win64_tail(c, &tail, unit.refptr,
                       std::atomic_load_explicit(&unit.stack_guard_refptr,
                                                 std::memory_order_relaxed));
        else {
            /* exceptions: the word holding the personality routine's address, the operand of
               .cfi_personality 155 (arch/x64/codegen/print.cpp) */
            if (c->eh_personality && !target_is_darwin(c))
                common::buffer_format_append(
                    &tail,
                    "\t.section\t.data.rel.ro,\"aw\",@progbits\n"
                    "\t.p2align\t3\n.Lvcc_personality:\n"
                    "\t.quad\t%s\n",
                    c->eh_personality);
            common::vtext_string_append(
                &tail, "\t.section\t\".note.GNU-stack\",\"\",@progbits\n");
            if (target_is_darwin(c))
                a64_darwin_start_table_append(c, &tail, unit);
            /* the linker may move, drop and replace each symbol's part */
            if (target_is_darwin(c))
                common::vtext_string_append(&tail,
                                            "\t.subsections_via_symbols\n");
        }
        iov[k++] = VCC_LITERAL(port::FileChunk, hdr.p, hdr.n);
        for (uint32_t i = 0; i < unit.chunk_count; i++)
            iov[k++] = VCC_LITERAL(port::FileChunk, (void *)unit.chunks[i].text,
                                   unit.chunks[i].length);
        iov[k++] = VCC_LITERAL(port::FileChunk, tail.p, tail.n);
        *again = unit.newly_marked_count != 0 && !last;
        if (*again && next && !unit.errors)
            codegen_keep_make(next, c, &unit);
        if (!unit.errors && write_out && !*again && o->emit == 2) {
            if (unit.object_text) {
                /* the text, gathered once, through the assembler */
                static thread_local common::Buffer all;
                const char *msg = nullptr;

                if (!all.p)
                    port::vtext_init(&all, static_cast<size_t>(1) << 32);
                all.n = 0;
                for (const auto &entry : common::vspan(iov, k))
                    common::vtext_append(&all,
                                         static_cast<const char *>(entry.data),
                                         entry.length);
                if (target_is_wasm(c)) {
                    std::array<char, 256> error = {};
                    ::wasm::AssembleOptions options;
                    options.wasm32 = c->o->target == pp::PpWasm32;
                    options.emscripten = c->o->emscripten != 0;
                    options.mvp_call_indirect =
                        !(c->o->wasm_features &
                          (::wasm::FeatureReferenceTypes |
                           ::wasm::FeatureCallIndirectOverlong));
                    if (::wasm::assemble_with(
                            all.p, all.n, options, o->wasm_object,
                            o->wasm_object_size, error.data(), error.size())) {
                        codegen_assembler_error_report(c, "assembler: %s",
                                                       error.data());
                        unit.errors++;
                    }
                } else if (codegen_object_target_set(c, o->obj),
                           as::dwarf_version_set(o->as, o->dbg_version),
                           as::debug_directory_set(o->as, nullptr),
                           as::run(o->as, o->obj, all.p, all.n, "<vcc>",
                                   &msg)) {
                    codegen_assembler_error_report(c, "assembler: %s", msg);
                    unit.errors++;
                }
            } else if (unit.hack_pipeline) {
                if (hack_commit_end(&writer, tail.p, tail.n))
                    unit.errors++;
                if (getenv("HACK_ROUNDS"))
                    fprintf(stderr, "written at the end: %u of %u chunks\n", hack_left_over, unit.chunk_count);
            } else if (codegen_chunks_commit(c, o, hdr.p, hdr.n, tail.p, tail.n,
                                             unit.chunks_range())) {
                /* object: the items replayed into the TU's assembler and ElfObj */
                unit.errors++;
            }
        } else if (!unit.errors && write_out && !*again) {
            static thread_local common::Buffer all, mo;

            if (target_is_darwin(c)) {
                /* -S for Mach-O: the text in Apple's dialect (darwin.c) */
                if (!all.p) {
                    port::vtext_init(&all, static_cast<size_t>(1) << 32);
                    port::vtext_init(&mo, static_cast<size_t>(1) << 32);
                }
                all.n = mo.n = 0;
                for (const auto &entry : common::vspan(iov, k))
                    common::vtext_append(&all,
                                         static_cast<const char *>(entry.data),
                                         entry.length);
                a64_darwin_text_translate(&mo, all.p, all.n);
                iov[0] = VCC_LITERAL(port::FileChunk, mo.p, mo.n);
                k = 1;
            }
            for (int i = 0; i < k; i++)
                port::vaddress_touch(const_cast<void *>(iov[i].data),
                                     iov[i].length);
            if (!port::file_write_chunks(o->outfd, iov, k)) {
                perror("vcc: write");
                unit.errors++;
            }
        }
        free(iov);
        if (getenv("VCC_EMIT_STATS")) {
            size_t bytes = hdr.n + tail.n;

            for (const auto &chunk : unit.chunks_range())
                bytes += chunk.length;
            fprintf(stderr,
                    "vcc emit: %llu functions, %llu objects, %llu inlined, "
                    "%llu instructions (%.1f KB code); "
                    "setup %.2f ms, emit %.2f ms (%d threads; %.2f ms "
                    "printing, %.2f ms prepass over %llu functions), %.1f MB "
                    "text; %.0f MB/s machine code\n",
                    static_cast<unsigned long long>(unit.function_total),
                    static_cast<unsigned long long>(unit.object_total),
                    static_cast<unsigned long long>(unit.inline_total),
                    static_cast<unsigned long long>(unit.record_total),
                    unit.record_total * 4 / 1024.0, (t1 - t0) * 1e3,
                    (t2 - t1) * 1e3, nthr, unit.print_nanoseconds / 1e6,
                    unit.walk_nanoseconds / 1e6,
                    static_cast<unsigned long long>(unit.walk_total),
                    bytes / 1e6, unit.record_total * 4 / 1e6 / (t2 - t1));
        }
        if (unit.vir_statistics && write_out &&
            !*again) /* (the final round's: objects and text alike) */
            virbuild_statistics_print(&unit);
        port::job_region_release(&er[13], tail.n);
    }
    if (unit.hack_pipeline) {
        free(unit.hack_stack);
        free(static_cast<void *>(unit.hack_symbol_done));
        free(static_cast<void *>(unit.hack_string_done));
        writer.seen.release();
        writer.string_seen.release();
        writer.roots.release();
        writer.later.release();
        writer.path.release();
    }
    for (int i = 0; i < nthr; i++)
        ctx[i].hack_pending.release();
    if (unit.record_statistics)
        rp_print(&unit);
    port::job_region_release(&er[12], hdr.n);
    for (int i = 0; i < nthr; i++)
        ecx_free(&ctx[i], xr[i]);
    free(ctx);
    errors = unit.errors;
    if (unit.internal_error)
        common::job_internal_error = true;
    port::job_region_release(&er[0], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[1], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[2], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[3], c->nstr + 64);
    port::job_region_release(&er[4], c->nnode + 64);
    port::job_region_release(&er[5], codegen_label_count(c) + 64);
    port::job_region_release(
        &er[6], static_cast<size_t>(codegen_label_count(c)) * 2 + 64);
    port::job_region_release(
        &er[7],
        VJOB_REGION_SCRATCH); /* the queue and the chunks: written before read */
    port::job_region_release(&er[8], VJOB_REGION_SCRATCH);
    port::job_region_release(&er[9], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[10],
                             (codegen_symbol_count(c) + 64) * sizeof(uint16_t));
    port::job_region_release(&er[11],
                             (codegen_symbol_count(c) + 64) * sizeof(I128));
    port::job_region_release(&er[14], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[15],
                             (codegen_symbol_count(c) + 64) * sizeof(uint16_t));
    port::job_region_release(&er[16], codegen_symbol_count(c) + 64);
    port::job_region_release(&er[17], (codegen_symbol_count(c) + 64) * 2 *
                                          sizeof(uint32_t));
    port::job_region_release(&er[19],
                             (codegen_symbol_count(c) + 64) * sizeof(uint32_t));
    free(static_cast<void *>(unit.refptr));
    free(unit.owned_head);
    free(unit.owned_next);
    port::job_region_pool_give(&codegen_round_pool, er);
    return errors;
}

/*
 * VCC_EMIT_REPEAT=N: generate N times over the same AST (profiling), write once.
 * A round that marks functions for inlining (need_fold) is generated again.
 */
int codegen_unit_emit(cc::Unit *c, const cc::Options *o);
int codegen_unit_emit(cc::Unit *c, const cc::Options *o)
{
    if (!codegen_target_supports_sve(c) || !codegen_target_supports_bitint(c))
        return 1;
    /* (C's, whose front end comes here; where a function cannot be saved the object has the unit's code) */
    if (o->link_job && o->opt >= 1 && o->optimize.inlining) {
        const int link_errors = codegen_unit_reduce(c);
        if (link_errors || c->has_all_functions)
            return link_errors ? link_errors : link_unit_write(c);
    }
    int psabi_errors = codegen_psabi_warn(c);

    if (psabi_errors)
        return psabi_errors;

    double t0 = port::clock_seconds();
    port::Perf v0 = port::performance_now();
    const char *r = getenv("VCC_EMIT_REPEAT");
    int n = r ? atoi(r) : 1, err = 0;
    static port::JobRegionPool mfpool = VJOB_REGION_POOL_INIT(1);
    port::JobRegion *mfr = port::job_region_pool_take(&mfpool);
    auto *mf = static_cast<uint8_t *>(
        port::job_region_acquire(mfr, codegen_symbol_count(c) + 64, "emit.mf"));
    bool again = false;
    std::array<CodegenKeep, 2> keep;

    memset(keep.data(), 0, sizeof(keep));
    codegen_frame_sizes_begin(c);
    for (int i = 1; i < n; i++)
        if (codegen_unit_round_emit(c, o, false, mf, &again, false, nullptr,
                                    nullptr))
            break;
    for (int round = 0; round < 8; round++) {
        CodegenKeep *prev = &keep[round & 1], *next = &keep[(round + 1) & 1];

        codegen_keep_free(next);
        CodegenKeep *selected = nullptr;
        if (round) {
            selected = prev;
        } else {
            selected = nullptr;
        }
        err = codegen_unit_round_emit(c, o, true, mf, &again, round == 7,
                                      selected, next);
        if (err || !again)
            break;
    }
    codegen_keep_free(keep.data());
    codegen_keep_free(&keep[1]);
    err += codegen_frame_sizes_warn(c);
    /* (C's, made here; another front end's are its unit's: codegen_built_unit_close) */
    if (!c->from_ast_builder) {
        gen::PrebuiltFunctions::destroy(c->prebuilt_functions);
        c->prebuilt_functions = nullptr;
    }
    port::job_region_release(mfr, codegen_symbol_count(c) + 64);
    port::job_region_pool_give(&mfpool, mfr);
    port::emit_nanoseconds +=
        static_cast<unsigned long long>((port::clock_seconds() - t0) * 1e9);
    port::phase_add(port::Phase::Emit, v0);
    return err;
}

int codegen_unit_reduce(cc::Unit *c)
{
    const cc::Options *o = c->o;
    const bool is_reduced =
        c->prebuilt_functions && c->prebuilt_functions->reduces();
    if ((c->from_ast_builder && !is_reduced) || o->opt < 1 ||
        !o->optimize.inlining)
        return 0;
    common::Owned<common::vector<uint8_t>> marked;
    marked.resize(codegen_symbol_count(c) + 64);
    bool again = false;
    return codegen_unit_round_emit(c, o, false, marked.data(), &again, true,
                                   nullptr, nullptr, true);
}
} // namespace codegen

/* the front end's entry (include/codegen/emit.h) */
int codegen_unit_emit(cc::Unit *c, const cc::Options *o)
{
    return codegen::codegen_unit_emit(c, o);
}

} // extern "C++"
