/*
 * unit-emit.c: generate code for one translation unit (codegen_unit_emit): the emitter state, the work queue and
 * worker threads, and putting the chunks together.
 *
 * codegen_unit_emit is called by the front end (frontend/c/translation-unit.cpp) once the AST is complete.  It
 * runs codegen_unit_round_emit up to 8 rounds: a round that finds a function that must be inlined to fold an
 * error() call (need_fold) marks it and the unit is generated again, reusing the functions whose
 * inputs did not change (codegen_keep_make, reuse).  In a round the roots (non-static functions and objects)
 * are queued; workers (or vtask_parallel_for slots) take items, generate each into its own ecx
 * (buffers from pools: nothing is allocated per function), and note_ref queues what they reference.
 * At the end chunks are sorted by key (codegen_chunk_compare) so the output never depends on thread timing, and
 * either written as text or replayed into the object (replay, obj.c).  Diagnostics from workers are
 * serialised with E->emu.  Errors that cannot continue longjmp to the item's e->bail and fail that
 * function only.  Called per TU on the job's thread, which may itself be one of the shared pool's.
 * Environment: VCC_EMIT_REPEAT=N generates N times for profiling.
 */
#include <array>
#include "common/literal.h"
#include "codegen-internal.h"
#include "common/buffer.h"
#include "common/scoped-cleanup.h"
#include "port/task.h"
#include "port/reserve.h"
#include "common/span.h"
#include "port/cpu.h"

VPRIV void *codegen_memory_reserve(size_t n)
{
    return port::vreserve(n, MAP_NORESERVE, "vcc: mmap");
}

VPRIV double codegen_clock_seconds()
{
    timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return ts.tv_sec + ts.tv_nsec * 1e-9;
}

const uint8_t codegen_temporary_registers[CODEGEN_TEMPORARY_COUNT] = {
    9, 10, 11, 12, 13, 14, 15, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28};

__attribute__((format(printf, 3, 4))) VPRIV void
codegen_diagnostic_report(CodegenContext *e, uint32_t loc, const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;

    VLOCK(e->unit->diagnostic_mutex);
    va_start(ap, fmt);
    pp::diag_report_va(e->compile_context->p, loc, "note", fmt, ap);
    va_end(ap);
}

__attribute__((format(printf, 3, 4))) VPRIV void
codegen_error_report(CodegenContext *e, uint32_t loc, const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;

    /* (the walk goes on, as clang's, to report the function's other errors;
       the unit's error count keeps its object from being written) */
    {
        VLOCK(e->unit->diagnostic_mutex);
        va_start(ap, fmt);
        pp::diag_report_va(e->compile_context->p, loc, "error", fmt, ap);
        va_end(ap);
    }
    e->unit->errors++;
}

__attribute__((format(printf, 3, 4), noreturn)) VPRIV void
codegen_fatal_report(CodegenContext *e, uint32_t loc, const char *fmt, ...)
{
    pp::diag_report_site_pc = port::return_address();
    va_list ap;

    if (e->vir_try &&
        !e->vir_failure_reason) /* the VIR walker: the function fails, reported here */
        e->vir_failure_reason = VIRBUILD_FAILURE(emitter_error);
    { /* (the lock is dropped before the longjmp: cleanups do not run on it) */
        VLOCK(e->unit->diagnostic_mutex);
        va_start(ap, fmt);
        pp::diag_report_va(e->compile_context->p, loc, "error", fmt, ap);
        va_end(ap);
    }
    e->unit->errors++;
    _longjmp(e->bail_jump, 1);
}

/* ---------------- the work queue and threads ---------------- */

VPRIV void codegen_work_enqueue(CodegenUnit *E, uint32_t item)
{
    VLOCK(E->queue_mutex);
    E->queue[E->queue_tail++] = item;
    pthread_cond_signal(&E->queue_condition);
}

/* the regions of a ctx[i] (codegen_context_init takes a set, ecx_free gives it back) */
/* a quoted assembler string */
VPRIV void codegen_string_quote_append(common::Tbuf *b, const char *s)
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

static void codegen_context_init(CodegenContext *e, CodegenUnit *E,
                                 port::JobRegion *r)
{
    cc::Context *c = E->compile_context;

    memset(e, 0, sizeof(*e));
    e->unit = E;
    e->compile_context = c;
    e->record_capacity = 1u << 24;
    e->records = static_cast<A64Record *>(port::job_region_acquire(
        &r[0], static_cast<size_t>(e->record_capacity) * sizeof(A64Record),
        "emit.in"));
    common::vtext_region_init(&e->raw, &r[1], static_cast<size_t>(1) << 28,
                              "emit.raw");
    common::vtext_region_init(&e->out, &r[2], static_cast<size_t>(1) << 32,
                              "emit.out");
    common::vtext_region_init(&e->data, &r[3], static_cast<size_t>(1) << 28,
                              "emit.data");
    e->relocations =
        static_cast<CodegenDataRelocation *>(port::job_region_acquire(
            &r[4], static_cast<size_t>(1) << 26, "emit.rel"));
    e->bindings = static_cast<CodegenBinding *>(port::job_region_acquire(
        &r[5],
        static_cast<size_t>(codegen_symbol_count(c)) * sizeof(CodegenBinding) +
            4096,
        "emit.b"));
    e->label_map = static_cast<CodegenLabel *>(port::job_region_acquire(
        &r[6],
        static_cast<size_t>(codegen_label_count(c)) * sizeof(CodegenLabel) +
            4096,
        "emit.lm"));
    e->case_labels = static_cast<uint32_t *>(port::job_region_acquire(
        &r[7], static_cast<size_t>(c->nnode) * sizeof(uint32_t) + 4096,
        "emit.caselbl"));
    e->label_capacity = 1u << 22;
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
        &r[13], CODEGEN_LOG_CAPACITY * sizeof(uint32_t), "emit.rlog"));
    e->slot_allocations =
        static_cast<CodegenSlotAllocation *>(port::job_region_acquire(
            &r[14],
            static_cast<size_t>(CODEGEN_SLOT_ALLOCATION_CAPACITY) *
                (sizeof(CodegenSlotAllocation) + sizeof(uint32_t)),
            "emit.sla"));
    e->live_slots = reinterpret_cast<uint32_t *>(
        e->slot_allocations + CODEGEN_SLOT_ALLOCATION_CAPACITY);
    /* nesting: reserved, touched only as deep as it goes (bounded by the parser's stack guard) */
    e->loops = static_cast<CodegenLoop *>(
        port::job_region_acquire(&r[15],
                                 static_cast<size_t>(CODEGEN_NESTING_CAPACITY) *
                                     (sizeof(CodegenLoop) + sizeof(uint32_t)),
                                 "emit.loops"));
    e->cleanups =
        reinterpret_cast<uint32_t *>(e->loops + CODEGEN_NESTING_CAPACITY);
    /* exceptions (arm64): call sites (at most one per two labels) and cleanup nodes (at most one
       per declaration of a cleanup variable: by node, as reached, so nsym) */
    e->eh_node_capacity = codegen_symbol_count(c) + 64;
    /* (VIR's lowering makes a node for each landing pad, at most one for each
       call site) */
    if (e->eh_node_capacity < e->label_capacity / 2)
        e->eh_node_capacity = e->label_capacity / 2;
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
    em_switch_values_reset(e);
    cc::Context *c = e->compile_context;

    /* written before read (put, newlabel, the case collection, ...): handed back as is */
    port::job_region_release(&r[0], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[1], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[2], e->out.n);
    port::job_region_release(&r[3], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[4], VJOB_REGION_SCRATCH);
    /* per sym / label, found zero */
    port::job_region_release(&r[5],
                             static_cast<size_t>(codegen_symbol_count(c)) *
                                     sizeof(CodegenBinding) +
                                 4096);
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
    port::job_region_release(&r[15], VJOB_REGION_SCRATCH);
    port::job_region_release(&r[16], VJOB_REGION_SCRATCH);
    port::job_region_pool_give(&codegen_context_pool, r);
    virbuild_walk_context_free(e);
    codegen_debug_context_free(e);
}

/* a function the previous round generated, if nothing it asked about has been marked since */
static bool codegen_round_chunk_reuse(CodegenContext *e, uint32_t s)
{
    const CodegenKeep *K = e->unit->previous_keep;
    const CodegenKeepEntry *k;
    common::Tbuf *b = &e->out;
    size_t start;

    if (!K || s >= K->index_count || !K->indexes[s])
        return false;
    k = &K->entries[K->indexes[s] - 1];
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
    cc::Context *c = e->compile_context;

    e->round_log_item_start = e->round_log_count;
    if (it & 0x80000000u) {
        codegen_string_literal_emit(e, it & 0x7fffffffu);
        return;
    }
    bool function = SymbolInfo::of(c, it, false).kind == cc::AstSymbolFunction;
    if (function && CODEGEN_IS_X64(c)) {
        codegen::virbuild_function_compile(e, it);
    } else if (function) {
        if (!codegen_round_chunk_reuse(e, it))
            codegen::virbuild_function_compile(e, it);
    } else {
        codegen_data_object_emit(e, it);
    }
}

static void *codegen_worker_run(void *arg)
{
    auto *e = static_cast<CodegenContext *>(arg);
    CodegenUnit *E = e->unit;

    pthread_mutex_lock(&E->queue_mutex);
    for (;;) {
        uint32_t it;

        while (E->queue_head == E->queue_tail && E->busy_count > 0)
            pthread_cond_wait(&E->queue_condition, &E->queue_mutex);
        if (E->queue_head == E->queue_tail)
            break;
        it = E->queue[E->queue_head++];
        E->busy_count++;
        pthread_mutex_unlock(&E->queue_mutex);
        codegen_work_item_run(e, it);
        pthread_mutex_lock(&E->queue_mutex);
        E->busy_count--;
        if (E->busy_count == 0 && E->queue_head == E->queue_tail)
            pthread_cond_broadcast(&E->queue_condition);
    }
    pthread_cond_broadcast(&E->queue_condition);
    pthread_mutex_unlock(&E->queue_mutex);
    return nullptr;
}

/* one slot of the drain loop (vtask_parallel_for item) */
static void codegen_drain_slot_run(void *arg, size_t i)
{
    codegen_worker_run(&(static_cast<CodegenContext *>(arg))[i]);
}

static int codegen_chunk_compare(const void *a, const void *b)
{
    const auto *x = static_cast<const CodegenChunk *>(a),
               *y = static_cast<const CodegenChunk *>(b);

    if (x->key < y->key) {
        return -1;
    } else {
        return static_cast<int>(x->key > y->key);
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
namespace codegen
{
static void function_chunks_order(CodegenUnit *E, cc::Context *c)
{
    uint32_t n = E->chunk_count, symbols = codegen_symbol_count(c);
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
        if (is_function(E->chunks[i]) && (E->chunks[i].key >> 1) < symbols)
            first[E->chunks[i].key >> 1] = i + 1;
    uint32_t out = 0;
    auto place = [&](uint32_t s) {
        seen[s] = 1;
        for (uint32_t i = first[s] - 1;
             i < n && E->chunks[i].key == static_cast<uint64_t>(s) << 1; i++)
            placed[out++] = E->chunks[i];
    };
    /* the roots first, each with what it pulls in; then the functions nothing reached */
    for (int pass = 0; pass < 2; pass++)
        for (uint32_t i = 0; i < n; i++) {
            if (!is_function(E->chunks[i]))
                continue;
            auto root = static_cast<uint32_t>(E->chunks[i].key >> 1);
            if (root >= symbols) {
                if (pass)
                    placed[out++] = E->chunks[i];
                continue;
            }
            if (seen[root] || (!pass && !codegen_symbol_is_root(c, root)))
                continue;
            place(root);
            /* (function, next log entry) pairs: an explicit stack, as deep as the call chains */
            uint32_t depth = 0;
            stack[depth++] = root;
            stack[depth++] = 0;
            while (depth) {
                uint32_t f = stack[depth - 2], &at = stack[depth - 1];
                const CodegenChunk &ch = E->chunks[first[f] - 1];
                uint32_t next = 0;
                while (at < ch.log_count && !next) {
                    uint32_t tag = ch.log[2 * at], ref = ch.log[2 * at + 1];
                    at++;
                    if (tag != CodegenLogReference ||
                        CODEGEN_REFERENCE_KIND(ref) != CodegenReferenceSymbol)
                        continue;
                    uint32_t t = codegen_symbol_canonical(
                        c, CODEGEN_REFERENCE_INDEX(ref));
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
        if (is_function(E->chunks[i]))
            E->chunks[i] = placed[k++];
    free(first);
    free(placed);
    free(stack);
    free(seen);
}
} // namespace codegen

VPRIV bool codegen_symbol_is_root(cc::Context *c, uint32_t s)
{
    SymbolInfo y = SymbolInfo::of(c, s, false);
    const Attrs *a = y.attributes;

    if (y.local && !(y.kind == cc::AstSymbolVariable &&
                     y.storage == cc::AstStorageStatic && a->used))
        return false;
    if (a->alias)
        return false; /* .set in the tail; its target is a root (codegen_unit_emit) */
    if (y.kind == cc::AstSymbolFunction) {
        if (!(y.flags & cc::AstSymbolFlagDefined) || !y.has_body)
            return false;
        if ((y.flags & cc::AstSymbolFlagGnuInline) &&
            !(y.flags & cc::AstSymbolFlagInlineWithoutExtern))
            return false; /* GNU 'extern inline': clang's isInlineDefinitionExternallyVisible */
        if (y.storage == cc::AstStorageStatic ||
            (y.flags & cc::AstSymbolFlagLinkonce))
            return a->used || a->constructor || a->destructor;
        if ((y.flags & cc::AstSymbolFlagInline) &&
            !(y.flags & (cc::AstSymbolFlagGnuInline |
                         cc::AstSymbolFlagExternalDeclaration)) &&
            y.storage != cc::AstStorageExtern)
            return false; /* C99 inline definition */
        return true;
    }
    if (y.kind == cc::AstSymbolVariable) {
        if (!(y.flags &
              (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)))
            return false;
        if (!y.name || y.storage == cc::AstStorageRegister)
            return false; /* global register variables have no storage */
        if (y.storage == cc::AstStorageStatic ||
            (y.flags & cc::AstSymbolFlagLinkonce))
            return a->used;
        return true;
    }
    return false;
}

__attribute__((format(printf, 2, 3))) static void
codegen_assembler_error_report(cc::Context *c, const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    pp::diag_report_va(c->p, 0, "error", fmt, ap);
    va_end(ap);
}

/* the object's machine and format: x86-64 COFF for Windows (PLAN-win64.md WIN5), else ELF */
static void codegen_object_target_set(cc::Context *c, obj::ElfObj *obj)
{
    obj::elf_set_machine(obj,
                         CODEGEN_IS_X64(c) ? obj::EmX8664 : obj::EmAarch64);
    obj::set_format(obj, CODEGEN_IS_WIN64(c) ? obj::ObjCoff : obj::ObjElf);
}

/* the object backend: header text, chunks (items), tail text */
static port::JobRegionPool codegen_commit_pool = VJOB_REGION_POOL_INIT(3);

static int codegen_chunks_commit(cc::Context *c, const cc::Options *o,
                                 const char *hp, size_t hn, const char *tp,
                                 size_t tn,
                                 common::VspanRange<const CodegenChunk> ch)
{
    /* per function, written before read: reserved once per thread */
    static _Thread_local uint32_t *wb, *lsym, *lser, ser;
    static _Thread_local CodegenCommitLabel *lab;
    static _Thread_local CodegenCommitPendingBranch *pend;
    static _Thread_local CodegenCommitPatch *pt;
    size_t need = static_cast<size_t>(codegen_symbol_count(c)) + c->nstr +
                  codegen_label_count(c) + 192;
    CodegenCommitContext R = {
        .compile_context = c, .assembler = o->as, .object = o->obj};
    port::JobRegion *rr = port::job_region_pool_take(&codegen_commit_pool);
    uint32_t *cache;
    int r = 0;

    R.label_word_offsets = static_cast<uint32_t *>(
        port::job_region_acquire(&rr[0], static_cast<size_t>(1) << 32,
                                 "emit.loff")); /* labels of one function */
    common::vtext_region_init(&R.name_buffer, &rr[1], 1 << 20, "emit.nb");
    cache = static_cast<uint32_t *>(port::job_region_acquire(
        &rr[2], need * sizeof(uint32_t), "emit.rcache"));
    R.symbol_cache = cache;
    R.string_cache = cache + codegen_symbol_count(c) + 64;
    R.label_cache = R.string_cache + c->nstr + 64;
    if (!wb) {
        wb = static_cast<uint32_t *>(codegen_memory_reserve(
            static_cast<size_t>(1)
            << 32)); /* words of one function (<= 6 per record) */
        lsym = static_cast<uint32_t *>(
            codegen_memory_reserve(static_cast<size_t>(1) << 32));
        lser = static_cast<uint32_t *>(
            codegen_memory_reserve(static_cast<size_t>(1) << 32));
        lab = static_cast<CodegenCommitLabel *>(codegen_memory_reserve(
            static_cast<size_t>(1) << 34)); /* per label */
        pend = static_cast<CodegenCommitPendingBranch *>(codegen_memory_reserve(
            static_cast<size_t>(1) << 34)); /* per branch record */
        pt = static_cast<CodegenCommitPatch *>(codegen_memory_reserve(
            static_cast<size_t>(1)
            << 34)); /* fixups of one function (<= 1 per record) */
    }
    R.word_buffer = wb;
    R.label_symbols = lsym;
    R.label_serials = lser;
    R.labels = lab;
    R.pending = pend;
    R.serial = ser;
    R.patches = pt;
    codegen_object_target_set(c, R.object);
    as::dwarf_version_set(R.assembler, o->dbg_version);
    as::debug_directory_set(
        R.assembler, nullptr); /* (the line table is the printer's .loc rows) */
    as::as_begin(R.assembler, R.object, "<vcc>");
    if (as::snippet_assemble(R.assembler, hp, hn))
        r = -1;
    for (uint32_t i = 0; !r && i < ch.size(); i++)
        r = codegen_commit_chunk(&R, ch[i].text, ch[i].length);
    ser = R.serial;
    if (!r &&
        (as::snippet_assemble(R.assembler, tp, tn) || as::as_end(R.assembler)))
        r = -1;
    port::job_region_release(&rr[0], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[1], VJOB_REGION_SCRATCH);
    port::job_region_release(&rr[2], need * sizeof(uint32_t));
    port::job_region_pool_give(&codegen_commit_pool, rr);
    if (r || R.object->has_err || as::is_failed(R.assembler)) {
        codegen_assembler_error_report(c, "assembler: %s",
                                       as::is_failed(R.assembler)
                                           ? as::message_get(R.assembler)
                                           : R.object->err);
        return -1;
    }
    return 0;
}

/* what the next round may reuse: this round's functions (their chunks and logs, copied) */
static void codegen_keep_free(CodegenKeep *K)
{
    if (K->indexes) {
        munmap(K->indexes, K->index_count * sizeof(uint32_t));
        munmap(K->entries, K->entry_count * sizeof(CodegenKeepEntry) + 64);
        munmap(K->bytes, K->byte_count + 64);
        munmap(K->logs, K->log_count * sizeof(uint32_t) + 64);
    }
    memset(K, 0, sizeof(*K));
}

static void codegen_keep_make(CodegenKeep *K, cc::Context *c,
                              const CodegenUnit *E)
{
    size_t nb = 0, nl = 0, ob = 0, ol = 0;
    uint32_t ne = 0;

    memset(K, 0, sizeof(*K));
    for (const auto &chunk : E->chunks_range()) {
        const CodegenChunk *ch = &chunk;

        if (ch->key >> 62 || (ch->key & 1))
            continue; /* strings, objects: generated again */
        nb += (ch->length + 7) & ~static_cast<size_t>(7);
        nl += 2 * static_cast<size_t>(ch->log_count);
        ne++;
    }
    K->index_count = codegen_symbol_count(c);
    K->indexes = static_cast<uint32_t *>(
        codegen_memory_reserve(K->index_count * sizeof(uint32_t)));
    K->entry_count = ne;
    K->entries = static_cast<CodegenKeepEntry *>(
        codegen_memory_reserve(ne * sizeof(CodegenKeepEntry) + 64));
    K->byte_count = nb;
    K->bytes = static_cast<char *>(codegen_memory_reserve(nb + 64));
    K->log_count = nl;
    K->logs = static_cast<uint32_t *>(
        codegen_memory_reserve(nl * sizeof(uint32_t) + 64));
    ne = 0;
    for (const auto &chunk : E->chunks_range()) {
        const CodegenChunk *ch = &chunk;
        CodegenKeepEntry *k;

        if (ch->key >> 62 || (ch->key & 1))
            continue;
        k = &K->entries[ne++];
        k->key = ch->key;
        k->text = K->bytes + ob;
        k->length = ch->length;
        memcpy(K->bytes + ob, ch->text, ch->length);
        ob += (ch->length + 7) & ~static_cast<size_t>(7);
        k->log = K->logs + ol;
        k->log_count = ch->log_count;
        memcpy(K->logs + ol, ch->log,
               2 * static_cast<size_t>(ch->log_count) * sizeof(uint32_t));
        ol += 2 * static_cast<size_t>(ch->log_count);
        K->indexes[ch->key >> 1] = ne;
    }
}

/* codegen_unit_round_emit's per-TU tables (E.*) and text buffers */
static port::JobRegionPool codegen_round_pool = VJOB_REGION_POOL_INIT(20);

/*
 * Windows x64: the .refptr.NAME pointers the code read (sym_win64_indirect), in symbol order, each
 * in its own discard COMDAT as clang writes them (every TU that needs one has its copy; the linker
 * keeps one); the MinGW runtime's pseudo-relocations fix one up when NAME lives in a DLL.
 */
static void win64_tail(cc::Context *c, common::Tbuf *b,
                       std::atomic<uint8_t> *refptr, bool stack_guard)
{
    for (uint32_t s = 0; refptr && s < codegen_symbol_count(c); s++)
        if (std::atomic_load_explicit(&refptr[s], std::memory_order_relaxed)) {
            common::vtext_string_append(b, "\t.section\t.rdata$.refptr.");
            codegen_symbol_name_append(c, b, s);
            common::vtext_string_append(b, ",\"dr\",discard,.refptr.");
            codegen_symbol_name_append(c, b, s);
            common::vtext_string_append(b,
                                        "\n\t.p2align\t3\n\t.globl\t.refptr.");
            codegen_symbol_name_append(c, b, s);
            common::vtext_string_append(b, "\n.refptr.");
            codegen_symbol_name_append(c, b, s);
            common::vtext_string_append(b, ":\n\t.quad\t");
            codegen_symbol_name_append(c, b, s);
            common::vtext_char_append(b, '\n');
        }
    uint32_t g;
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

static int codegen_unit_round_emit(cc::Context *c, const cc::Options *o,
                                   bool write_out, uint8_t *mf, bool *again,
                                   bool last, const CodegenKeep *K,
                                   CodegenKeep *next)
{
    CodegenUnit E;
    int nthr;
    if (o->nthreads > 0) {
        nthr = o->nthreads;
    } else {
        nthr = 1;
    }
    CodegenContext *ctx;
    double t0 = codegen_clock_seconds(), t1, t2;
    common::Tbuf hdr;
    int errors;
    port::JobRegion *er = port::job_region_pool_take(&codegen_round_pool),
                    *xr[64];

    memset(&E, 0, sizeof(E));
    static std::atomic<uint64_t> codegen_round_serial;
    E.borrow_serial = std::atomic_fetch_add(&codegen_round_serial, 1) + 1;
    E.compile_context = c;
    E.options = o;
    E.inline_everywhere = mf;
    E.previous_keep = K;
    E.claimed = static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
        &er[0], codegen_symbol_count(c) + 64, "emit.claimed"));
    E.symbol_referenced =
        static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
            &er[1], codegen_symbol_count(c) + 64, "emit.extref"));
    E.refptr = CODEGEN_IS_WIN64(c)
                   ? static_cast<__typeof__(E.refptr)>(
                         calloc(codegen_symbol_count(c) + 64, 1))
                   : nullptr; /* (Windows only: the .refptr. stubs) */
    E.symbol_flags = static_cast<uint8_t *>(port::job_region_acquire(
        &er[2], codegen_symbol_count(c) + 64, "emit.sflags"));
    E.float_facts = static_cast<uint8_t *>(port::job_region_acquire(
        &er[14], codegen_symbol_count(c) + 64, "emit.ffacts"));
    E.strings_done = static_cast<std::atomic<uint8_t> *>(
        port::job_region_acquire(&er[3], c->nstr + 64, "emit.strdone"));
    E.node_flags = static_cast<uint8_t *>(
        port::job_region_acquire(&er[4], c->nnode + 64, "emit.nflags"));
    E.label_flags = static_cast<uint8_t *>(port::job_region_acquire(
        &er[5], codegen_label_count(c) + 64, "emit.lref"));
    E.label_cleanup_depth = static_cast<uint16_t *>(port::job_region_acquire(
        &er[6], static_cast<size_t>(codegen_label_count(c)) * 2 + 64,
        "emit.lcdepth"));
    E.queue = static_cast<uint32_t *>(port::job_region_acquire(
        &er[7],
        (static_cast<size_t>(codegen_symbol_count(c)) + c->nstr + 64) *
            sizeof(uint32_t),
        "emit.q"));
    E.chunks = static_cast<CodegenChunk *>(
        port::job_region_acquire(&er[8],
                                 (static_cast<size_t>(codegen_symbol_count(c)) +
                                  c->nstr + c->ntlasm + 64) *
                                     sizeof(CodegenChunk),
                                 "emit.chunks"));
    pthread_mutex_init(&E.queue_mutex, nullptr);
    pthread_cond_init(&E.queue_condition, nullptr);
    pthread_mutex_init(&E.chunk_mutex, nullptr);
    pthread_mutex_init(&E.diagnostic_mutex, nullptr);
    pthread_mutex_init(&E.debug_mutex, nullptr);
    E.walked = static_cast<std::atomic<uint8_t> *>(port::job_region_acquire(
        &er[9], codegen_symbol_count(c) + 64, "emit.walked"));
    E.function_node_counts = static_cast<uint16_t *>(port::job_region_acquire(
        &er[10], (codegen_symbol_count(c) + 64) * sizeof(uint16_t),
        "emit.fnsize"));
    E.constant_written_values = static_cast<I128 *>(port::job_region_acquire(
        &er[11], (codegen_symbol_count(c) + 64) * sizeof(I128), "emit.cwval"));
    E.local_use_weights = static_cast<uint16_t *>(port::job_region_acquire(
        &er[15], (codegen_symbol_count(c) + 64) * sizeof(uint16_t),
        "emit.luse"));
    E.local_needs_memory = static_cast<uint8_t *>(port::job_region_acquire(
        &er[16], codegen_symbol_count(c) + 64, "emit.lnoreg"));
    E.function_local_span = static_cast<uint32_t *>(port::job_region_acquire(
        &er[17], (codegen_symbol_count(c) + 64) * 2 * sizeof(uint32_t),
        "emit.lspan"));
    E.local_owner = static_cast<uint32_t *>(port::job_region_acquire(
        &er[19], (codegen_symbol_count(c) + 64) * sizeof(uint32_t),
        "emit.lowner"));
    {
        const char *k = getenv("VCC_LREGS");

        E.local_register_count = k ? atoi(k) : CODEGEN_LOCAL_REGISTERS_DEFAULT;
        if (E.local_register_count < 0 ||
            E.local_register_count > CODEGEN_LOCAL_REGISTER_MAX)
            E.local_register_count = CODEGEN_LOCAL_REGISTER_MAX;
    }
    if (o->debug) {
        E.debug_frames = static_cast<CodegenDebugFrame **>(
            calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
                   sizeof *E.debug_frames));
        if (!E.debug_frames)
            common::out_of_memory();
    }
    if (o->debug) {
        E.debug_inline_trees = static_cast<codegen::DebugInlineTree **>(
            calloc(static_cast<size_t>(codegen_symbol_count(c)) + 64,
                   sizeof *E.debug_inline_trees));
        if (!E.debug_inline_trees)
            common::out_of_memory();
    }
    E.stats = getenv("VCC_EMIT_STATS") != nullptr;
    E.vir_statistics = o->vir_aid.stats;
    virbuild_pass_switch_read(&E.vir_pass_switch, o->vir_aid.passes,
                              o->vir_aid.dump_after);
    E.record_statistics = getenv("VCC_REC_STATS") != nullptr;
    E.cleanups_disabled = getenv("VCC_NOOPT") != nullptr;
    E.object_text = getenv("VCC_OBJ_TEXT") != nullptr;
    /* -g: the line table is the assembler's, from the printer's .loc */
    if (o->debug && !CODEGEN_IS_DARWIN(c) && !CODEGEN_IS_X64(c))
        E.object_text = true;
    /* unwind tables: .eh_frame is the assembler's, from the printer's .cfi_* */
    if (o->cfi && !CODEGEN_IS_DARWIN(c) && !CODEGEN_IS_X64(c))
        E.object_text = true;
    /* Lazy walks own only their function's automatic variables. Globals and
	   static objects can be modified by other functions (including ones not
	   emitted here); publish conservative immutable facts before workers start.
	   In particular, never infer a TU-wide constant from one function's writes. */
    for (uint32_t s = 1; s < codegen_symbol_count(c); s++)
        if (SymbolInfo::of(c, s, false).kind == cc::AstSymbolVariable &&
            !codegen_symbol_is_local_variable(c, s)) {
            E.symbol_flags[s] =
                CodegenSymbolWritten | CodegenSymbolArrayEscapes;
            E.float_facts[s] = CodegenFloatFactBad;
        }
    /* VIR: the functions called once, which its walker inlines whatever their size */
    E.once = codegen_function_once_flags(c);
    if (E.once)
        codegen_inline_sizes_init(
            &E, c,
            port::job_region_acquire(&er[18],
                                     (static_cast<size_t>(c->nnode) + 64) *
                                         sizeof(CodegenCallEdge),
                                     "emit.calls"));
    /* roots */
    for (uint32_t i = 0; i < c->ntoplevel; i++) {
        uint32_t s = c->toplevel[i];

        if (codegen_symbol_is_root(c, s) && !E.claimed[s]) {
            E.claimed[s] = 1;
            E.queue[E.queue_tail++] = s;
        }
        if (codegen_symbol_attributes(c, s)->alias) [[unlikely]] {
            /* an alias keeps its target, static or not */
            uint32_t t = cc::symbol_global_find(
                c, c->strs[codegen_symbol_attributes(c, s)->alias - 1].s);

            SymbolInfo target = SymbolInfo::of(c, t, false);
            if (t && !E.claimed[t] &&
                (target.flags &
                 (cc::AstSymbolFlagDefined | cc::AstSymbolFlagTentative)) &&
                (target.kind != cc::AstSymbolFunction || target.has_body)) {
                E.claimed[t] = 1;
                E.queue[E.queue_tail++] = t;
            }
        }
    }
    t1 = codegen_clock_seconds();
    if (nthr > 64)
        nthr = 64;
    ctx = static_cast<CodegenContext *>(
        calloc(static_cast<size_t>(nthr), sizeof(CodegenContext)));
    for (int i = 0; i < nthr; i++)
        codegen_context_init(
            &ctx[i], &E,
            xr[i] = port::job_region_pool_take(&codegen_context_pool));
    /* the drain loop on nthr slots, slot i with ctx[i], on the shared pool
	 * (port/task.cpp): helpers are idle pool threads only, under the process'
	 * budget, so inside a full vpp --batch or vccd the slots run here one after
	 * the other (a slot that starts late finds the queue empty and returns).
	 * Pool threads have one stack size (as main's, or vccd's worker stack), so
	 * a function nests as deep, and compiles the same, on any of them; their
	 * thread-local scratch (optimizer, VIR) lives as long as they do instead of
	 * being leaked by a thread per round. */
    port::task_parallel_for(static_cast<size_t>(nthr), nthr,
                            codegen_drain_slot_run, ctx, 0);
    t2 = codegen_clock_seconds();
    if (E.inline_sizes)
        port::job_region_release(
            &er[18],
            VJOB_REGION_SCRATCH); /* (the calls are written before they are read) */
    codegen_inline_sizes_free(&E);
    free(E.once);
    E.once = nullptr;
    /* stitch */
    qsort(E.chunks, E.chunk_count, sizeof(CodegenChunk), codegen_chunk_compare);
    codegen::function_chunks_order(&E, c);
    common::vtext_region_init(&hdr, &er[12], static_cast<size_t>(1) << 26,
                              "emit.hdr");
    if (CODEGEN_IS_X64(c) && (o->xcf & 1))
        /* -fcf-protection=branch: GNU_PROPERTY_X86_FEATURE_1_AND = IBT, as clang's start of file */
        common::vtext_string_append(
            &hdr, "\t.section\t.note.gnu.property,\"a\",@note\n\t.p2align\t3, "
                  "0x0\n\t.long\t4\n\t.long\t16\n"
                  "\t.long\t5\n\t.asciz\t\"GNU\"\n\t.long\t3221225474\n\t."
                  "long\t4\n\t.long\t1\n\t.p2align\t3, 0x0\n\t.text\n");
    else
        common::vtext_string_append(&hdr, "\t.text\n");
    bool dbg = o->debug && !CODEGEN_IS_DARWIN(c);
    if (dbg) {
        /* DWARF 5: the main file is .file 0; below 5 it is .file 1 and the others follow, each named
		   as clang does there: "compilation directory" "path relative to it" when it is under it */
        const char *dir;
        if (o->dbg_dir) {
            dir = o->dbg_dir;
        } else {
            dir = ".";
        }
        bool v5 = CODEGEN_DWARF_VERSION(c) >= 5;
        size_t dl = strlen(dir);

        const char *selected;
        if (v5) {
            selected = ".Ldbg_text0:\n\t.file\t0 ";
        } else {
            selected = ".Ldbg_text0:\n\t.file\t1 ";
        }
        common::vtext_string_append(&hdr, selected);
        codegen_string_quote_append(&hdr, dir);
        common::vtext_char_append(&hdr, ' ');
        const char *selected_2;
        if (o->dbg_name) {
            selected_2 = o->dbg_name;
        } else {
            selected_2 = "<stdin>";
        }
        codegen_string_quote_append(&hdr, selected_2);
        common::vtext_char_append(&hdr, '\n');
        for (uint32_t i = 0; i < E.debug_file_count; i++) {
            const char *f = E.debug_files[i];

            common::vtext_format_append(&hdr, "\t.file\t%u ", i + 1 + !v5);
            if (!v5 && f[0] != '/') {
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
            free(E.debug_files[i]);
        }
        free(E.debug_files);
    }
    for (uint32_t i = 0; i < c->ntlasm; i++) {
        const AstAsmStatement *a = &c->asms[N(c->tlasm[i])->a];

        common::vtext_string_append(&hdr, c->strs[a->tmpl - 1].s);
        common::vtext_string_append(&hdr, "\n\t.text\n");
    }
    {
        common::Tbuf tail;
        auto *iov = static_cast<iovec *>(
            malloc((static_cast<size_t>(E.chunk_count) + 2) * sizeof(iovec)));
        int k = 0;

        common::vtext_region_init(&tail, &er[13], static_cast<size_t>(1) << 26,
                                  "emit.tail");
        {
            /* .weak for weak undefined syms, .hidden/.protected for undefined ones with that
               visibility, in symbol order whatever the threads did */
            uint32_t nw = 0, *w;

            for (const auto &context : common::vspan(ctx, nthr))
                nw += context.weak_reference_count;
            w = static_cast<uint32_t *>(malloc((nw + 1) * sizeof(uint32_t)));
            nw = 0;
            for (const auto &context : common::vspan(ctx, nthr))
                for (uint32_t j = 0; j < context.weak_reference_count; j++)
                    w[nw++] = context.weak_references[j];
            qsort(w, nw, sizeof(uint32_t), codegen_u32_compare);
            for (auto entry : common::vspan(w, nw)) {
                SymbolInfo weak = SymbolInfo::of(c, entry, false);
                if (!E.claimed[entry] && weak.name &&
                    !codegen_symbol_attributes(c, entry)->alias) {
                    int visibility = codegen_symbol_visibility(c, entry);

                    if (weak.flags & cc::AstSymbolFlagWeak) {
                        common::vtext_string_append(&tail, "\t.weak\t");
                        codegen_symbol_name_append(c, &tail, entry);
                        common::vtext_char_append(&tail, '\n');
                    }
                    if (visibility != obj::StvDefault && !CODEGEN_IS_WIN64(c)) {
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
                    &tail, CODEGEN_IS_DARWIN(c)                ? ""
                           : (y.flags & cc::AstSymbolFlagWeak) ? "\t.weak\t"
                           : y.storage == cc::AstStorageStatic && !a->ifunc
                               ? ""
                               : "\t.globl\t");
                if (!CODEGEN_IS_DARWIN(c) &&
                    (y.storage != cc::AstStorageStatic ||
                     (y.flags & cc::AstSymbolFlagWeak) || a->ifunc)) {
                    codegen_symbol_name_append(c, &tail, s);
                    common::vtext_char_append(&tail, '\n');
                }
                if (!CODEGEN_IS_WIN64(c)) { /* (COFF: no .type) */
                    common::vtext_string_append(&tail, "\t.type\t");
                    codegen_symbol_name_append(c, &tail, s);
                    const char *selected_3;
                    if (a->ifunc) {
                        selected_3 = ",@gnu_indirect_function\n";
                    } else if (y.kind == cc::AstSymbolFunction) {
                        selected_3 = ",@function\n";
                    } else {
                        selected_3 = ",@object\n";
                    }
                    common::vtext_string_append(&tail, selected_3);
                }
                /* (as clang: the alias's own visibility) */
                int visibility = codegen_symbol_visibility(c, s);
                if (visibility != obj::StvDefault && !CODEGEN_IS_DARWIN(c) &&
                    !CODEGEN_IS_WIN64(c)) {
                    if (visibility == obj::StvHidden)
                        common::vtext_string_append(&tail, "\t.hidden\t");
                    else
                        common::vtext_string_append(&tail, "\t.protected\t");
                    codegen_symbol_name_append(c, &tail, s);
                    common::vtext_char_append(&tail, '\n');
                }
                common::vtext_string_append(&tail, "\t.set\t");
                codegen_symbol_name_append(c, &tail, s);
                common::vtext_string_append(
                    &tail,
                    CODEGEN_IS_DARWIN(c)
                        ? ", _"
                        : ", "); /* (an assembler name: Mach-O's prefix) */
                common::vtext_string_append(&tail, c->strs[a->alias - 1].s);
                common::vtext_char_append(&tail, '\n');
            }
        }
        if (dbg)
            codegen_debug_unit_append(c, &tail, E.chunks, E.chunk_count,
                                      E.debug_frames, E.debug_inline_trees);
        for (uint32_t i = 0;
             E.debug_inline_trees && i < codegen_symbol_count(c); i++) {
            if (!E.debug_inline_trees[i])
                continue;
            free(E.debug_inline_trees[i]->nodes);
            free(E.debug_inline_trees[i]->ranges);
            free(E.debug_inline_trees[i]);
        }
        free(E.debug_inline_trees);
        for (uint32_t i = 0; E.debug_frames && i < codegen_symbol_count(c);
             i++) {
            if (E.debug_frames[i]) {
                free(E.debug_frames[i]->scopes);
                free(E.debug_frames[i]->ranges);
            }
            free(E.debug_frames[i]);
        }
        free(E.debug_frames);
        if (CODEGEN_IS_WIN64(c))
            win64_tail(c, &tail, E.refptr,
                       std::atomic_load_explicit(&E.stack_guard_refptr,
                                                 std::memory_order_relaxed));
        else {
            /* exceptions: the word holding the personality routine's address, the operand of
               .cfi_personality 155 (arch/x64/codegen/print.cpp) */
            if (c->eh_personality)
                common::vtext_format_append(
                    &tail,
                    "\t.section\t.data.rel.ro,\"aw\",@progbits\n"
                    "\t.p2align\t3\n.Lvcc_personality:\n"
                    "\t.quad\t%s\n",
                    c->eh_personality);
            common::vtext_string_append(
                &tail, "\t.section\t\".note.GNU-stack\",\"\",@progbits\n");
        }
        iov[k++] = VCC_LITERAL(struct iovec, hdr.p, hdr.n);
        for (uint32_t i = 0; i < E.chunk_count; i++)
            iov[k++] = VCC_LITERAL(struct iovec, (void *)E.chunks[i].text,
                                   E.chunks[i].length);
        iov[k++] = VCC_LITERAL(struct iovec, tail.p, tail.n);
        *again = E.newly_marked_count != 0 && !last;
        if (*again && next && !E.errors)
            codegen_keep_make(next, c, &E);
        if (!E.errors && write_out && !*again && o->emit == 2) {
            if (E.object_text) {
                /* the text, gathered once, through the assembler */
                static _Thread_local common::Tbuf all;
                const char *msg;

                if (!all.p)
                    common::vtext_init(&all, static_cast<size_t>(1) << 32);
                all.n = 0;
                for (const auto &entry : common::vspan(iov, k))
                    common::vtext_append(
                        &all, static_cast<const char *>(entry.iov_base),
                        entry.iov_len);
                if (codegen_object_target_set(c, o->obj),
                    as::dwarf_version_set(o->as, o->dbg_version),
                    as::debug_directory_set(o->as, nullptr),
                    as::run(o->as, o->obj, all.p, all.n, "<vcc>", &msg)) {
                    codegen_assembler_error_report(c, "assembler: %s", msg);
                    E.errors++;
                }
            } else if (codegen_chunks_commit(c, o, hdr.p, hdr.n, tail.p, tail.n,
                                             E.chunks_range())) {
                /* object: the items replayed into the TU's assembler and ElfObj */
                E.errors++;
            }
        } else if (!E.errors && write_out && !*again) {
            static _Thread_local common::Tbuf all, mo;

            if (CODEGEN_IS_DARWIN(c)) {
                /* -S for Mach-O: the text in Apple's dialect (darwin.c) */
                if (!all.p) {
                    common::vtext_init(&all, static_cast<size_t>(1) << 32);
                    common::vtext_init(&mo, static_cast<size_t>(1) << 32);
                }
                all.n = mo.n = 0;
                for (const auto &entry : common::vspan(iov, k))
                    common::vtext_append(
                        &all, static_cast<const char *>(entry.iov_base),
                        entry.iov_len);
                a64_darwin_text_translate(&mo, all.p, all.n);
                iov[0] = VCC_LITERAL(struct iovec, mo.p, mo.n);
                k = 1;
            }
            for (int i = 0; i < k; i++)
                port::vaddress_touch(iov[i].iov_base, iov[i].iov_len);
            for (int i = 0; i < k;) {
                int m;
                if (k - i > 1024) {
                    m = 1024;
                } else {
                    m = k - i;
                }
                ssize_t w = writev(o->outfd, iov + i, m);

                if (w < 0) {
                    perror("vcc: write");
                    E.errors++;
                    break;
                }
                /* partial writes: finish the rest one by one */
                {
                    size_t want = 0;

                    for (int j = i; j < i + m; j++)
                        want += iov[j].iov_len;
                    if (static_cast<size_t>(w) < want) {
                        auto done = static_cast<size_t>(w);

                        for (int j = i; j < i + m; j++) {
                            size_t l = iov[j].iov_len;

                            if (done >= l) {
                                done -= l;
                                continue;
                            }
                            if (write(o->outfd,
                                      static_cast<char *>(iov[j].iov_base) +
                                          done,
                                      l - done) < 0)
                                break;
                            done = 0;
                        }
                    }
                }
                i += m;
            }
        }
        free(iov);
        if (getenv("VCC_EMIT_STATS")) {
            size_t bytes = hdr.n + tail.n;

            for (const auto &chunk : E.chunks_range())
                bytes += chunk.length;
            fprintf(stderr,
                    "vcc emit: %llu functions, %llu objects, %llu inlined, "
                    "%llu instructions (%.1f KB code); "
                    "setup %.2f ms, emit %.2f ms (%d threads; %.2f ms "
                    "printing, %.2f ms prepass over %llu functions), %.1f MB "
                    "text; %.0f MB/s machine code\n",
                    (unsigned long long)E.function_total,
                    (unsigned long long)E.object_total,
                    (unsigned long long)E.inline_total,
                    (unsigned long long)E.record_total,
                    E.record_total * 4 / 1024.0, (t1 - t0) * 1e3,
                    (t2 - t1) * 1e3, nthr, E.print_nanoseconds / 1e6,
                    E.walk_nanoseconds / 1e6, (unsigned long long)E.walk_total,
                    bytes / 1e6, E.record_total * 4 / 1e6 / (t2 - t1));
        }
        if (E.vir_statistics && write_out &&
            !*again) /* (the final round's: objects and text alike) */
            virbuild_statistics_print(&E);
        port::job_region_release(&er[13], tail.n);
    }
    if (E.record_statistics)
        rp_print(&E);
    port::job_region_release(&er[12], hdr.n);
    for (int i = 0; i < nthr; i++)
        ecx_free(&ctx[i], xr[i]);
    free(ctx);
    errors = E.errors;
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
    free(static_cast<void *>(E.refptr));
    port::job_region_pool_give(&codegen_round_pool, er);
    return errors;
}

/*
 * VCC_EMIT_REPEAT=N: generate N times over the same AST (profiling), write once.
 * A round that marks functions for inlining (need_fold) is generated again.
 */
extern std::atomic<unsigned long long> driver_emit_nanoseconds;

int codegen_unit_emit(cc::Context *c, const cc::Options *o)
{
    if (!codegen_target_supports_sve(c) || !codegen_target_supports_bitint(c))
        return 1;
    int psabi_errors = codegen_psabi_warn(c);

    if (psabi_errors)
        return psabi_errors;

    double t0 = codegen_clock_seconds();
    port::Perf v0 = port::performance_now();
    const char *r = getenv("VCC_EMIT_REPEAT");
    int n = r ? atoi(r) : 1, err = 0;
    static port::JobRegionPool mfpool = VJOB_REGION_POOL_INIT(1);
    port::JobRegion *mfr = port::job_region_pool_take(&mfpool);
    auto *mf = static_cast<uint8_t *>(
        port::job_region_acquire(mfr, codegen_symbol_count(c) + 64, "emit.mf"));
    bool again = false;
    std::array<CodegenKeep, 2> K;

    memset(K.data(), 0, sizeof(K));
    for (int i = 1; i < n; i++)
        if (codegen_unit_round_emit(c, o, false, mf, &again, false, nullptr,
                                    nullptr))
            break;
    for (int round = 0; round < 8; round++) {
        CodegenKeep *prev = &K[round & 1], *next = &K[(round + 1) & 1];

        codegen_keep_free(next);
        CodegenKeep *selected;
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
    codegen_keep_free(&K[0]);
    codegen_keep_free(&K[1]);
    port::job_region_release(mfr, codegen_symbol_count(c) + 64);
    port::job_region_pool_give(&mfpool, mfr);
    driver::emit_nanoseconds +=
        static_cast<unsigned long long>((codegen_clock_seconds() - t0) * 1e9);
    driver::phase_add(driver::DriverPhaseEmit, v0);
    return err;
}
