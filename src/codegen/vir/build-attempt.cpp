/*
 * A function through VIR: the VIR walker builds it
 * (codegen/vir/builder.cppm) and a lowering emits it; what VIR cannot compile is an error
 * (virbuild_function_compile).
 *
 * The developer's aids, cc_options.vir_aid (doc/OPTIMIZATION.md):
 *   -fvir-verify           run the verifier on it (failures to stderr)
 *   -fvir-dump             print it to stderr
 *   -fvir-report           one line per function to stderr: built, lowered, or why not
 *   -fvir-check            run the allocation checker after the allocator on every
 *                          function (virbuild_allocation_check); the default in CI
 *   -fvir-stats            per TU, on stderr, how many functions went through VIR
 *                          and why the others did not (reasons: failure.h); see
 *                          virbuild_statistics_print
 *   -fvir-passes=ITEMS     time, leave out or check the builder's passes by name
 *                          (pass-table.c); its lines are printed with -fvir-stats's
 */
module;

#include "port/jump.h"
#include <algorithm>
#include <array>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string_view>
#include "common/literal.h"

module codegen;

import :internal;
import :walk;
import :builder;

extern "C++" {

namespace codegen
{

/* the reason whose message `why` is; none: the walker's own diagnostic, or what `other` says */
static int virbuild_failure_find(const char *why)
{
    for (int k = 0; k < VirbuildFailureCount; k++)
        if (virbuild_failure_table[k].message == why)
            return k;
    return -1;
}

/* -fvir-stats: count one failed function; the first of each reason is kept as its example */
static void virbuild_failure_note(CodegenContext *e, uint32_t s,
                                  const char *why, VirbuildFailure other,
                                  const char *detail)
{
    CodegenUnit *unit = e->unit;
    int k = 0;

    if (!unit->vir_statistics)
        return;
    k = virbuild_failure_find(why);
    if (k <
        0) { /* a diagnostic of the shared walker or emitter: its format (a literal) is the detail */
        k = other;
        if (e->vir_failure_message[0]) {
            detail = e->vir_failure_message;
        } else if (why) {
            detail = why;
        } else {
            detail = "";
        }
    }
    port::mutex_lock(&unit->diagnostic_mutex);
    if (!unit->vir_failures[k].count++) {
        unit->vir_failures[k].sym = s;
        const char *selected = nullptr;
        if (detail) {
            selected = detail;
        } else {
            selected = "";
        }
        snprintf(unit->vir_failures[k].detail,
                 sizeof unit->vir_failures[k].detail, "%s", selected);
    }
    port::mutex_unlock(&unit->diagnostic_mutex);
}

/*
 * -fvir-stats, after a TU's code is generated (stderr, parsed by src/scripts/vir-failures.py):
 *   vcc vir: attempted=N lowered=N failed=N
 *   vcc vir-failure: reason=NAME count=N example=FUNCTION detail=TEXT-TO-END-OF-LINE
 * attempted: functions the VIR builder was started on; lowered: emitted from
 * VIR; failed: errors, one reason each.  Reasons are listed most frequent
 * first.
 */
void virbuild_statistics_print(CodegenUnit *unit)
{
    uint64_t fell = 0;
    std::array<int, VirbuildFailureCount> ord;
    int n = 0;

    for (int k = 0; k < VirbuildFailureCount; k++)
        if (unit->vir_failures[k].count) {
            int j = n++;

            fell += unit->vir_failures[k].count;
            while (j > 0 &&
                   unit->vir_failures[ord[static_cast<size_t>(j - 1)]].count <
                       unit->vir_failures[k].count)
                ord[static_cast<size_t>(j)] = ord[static_cast<size_t>(j - 1)],
                j--;
            ord[static_cast<size_t>(j)] = k;
        }
    fprintf(stderr, "vcc vir: attempted=%llu lowered=%llu failed=%llu\n",
            static_cast<unsigned long long>(unit->vir_attempted),
            static_cast<unsigned long long>(unit->vir_lowered),
            static_cast<unsigned long long>(fell));
    fprintf(stderr,
            "vcc vir-cost: build_ok=%llu lower_ok=%llu build_failed=%llu "
            "lower_failed=%llu\n",
            static_cast<unsigned long long>(unit->vir_cost_build_ok),
            static_cast<unsigned long long>(unit->vir_cost_lower_ok),
            static_cast<unsigned long long>(unit->vir_cost_build_failed),
            static_cast<unsigned long long>(unit->vir_cost_lower_failed));
    for (auto entry : common::vspan(ord.data(), n)) {
        int k = entry;
        const port::Vident *id =
            &port::intern_ents[SymbolInfo::of(unit->compile_context,
                                              unit->vir_failures[k].sym, false)
                                   .name_id];

        fprintf(stderr,
                "vcc vir-failure: reason=%s count=%u example=%.*s detail=%s\n",
                virbuild_failure_table[k].name,
                static_cast<unsigned>(unit->vir_failures[k].count),
                static_cast<int>(id->len), id->s, unit->vir_failures[k].detail);
    }
    virbuild_pass_stats_print(unit);
}

/* what virbuild_function_try does with a function besides compiling it */
static constexpr int VirbuildModeVerify = 2, VirbuildModeDump = 4,
                     VirbuildModeReport = 8;

static int virbuild_mode_get(const cc::Options *o)
{
    const cc::VirAids *v = &o->vir_aid;
    int m = 0;

    if (v->verify)
        m |= VirbuildModeVerify;
    if (v->dump)
        m |= VirbuildModeDump;
    if (v->report)
        m |= VirbuildModeReport;
    return m;
}

static void virbuild_function_name_get(CodegenContext *e, uint32_t s, char *o,
                                       size_t n)
{
    const port::Vident *id =
        &port::intern_ents[SymbolInfo::of(e->compile_context, s, false)
                               .name_id];

    snprintf(o, n, "%.*s", static_cast<int>(id->len), id->s);
}

/*
 * A function a front end built as VIR in place of the walk of its body: the
 * state the walker would set for the lowering, the function into the
 * builder's, then the pass table, from `canon` on.  False: s has none, and is walked.
 */
/* the largest callee inlined into a directly built function
   (vir::inline_cost): any, one written `inline` (virbuild_inline_hinted),
   a static one called once; the same for one measured once it is optimized
   (virbuild_inline_cost_measure), as clang's 225 and 325 of 5 an
   instruction, and the largest that is; and where a caller stops growing */
static constexpr uint32_t INLINE_COST_MAX = 30;
static constexpr uint32_t INLINE_COST_DECLARED_MAX = 80;
static constexpr uint32_t INLINE_COST_ONCE_MAX = 2000;
static constexpr uint32_t INLINE_COST_OPTIMIZED_MAX = 45;
static constexpr uint32_t INLINE_COST_OPTIMIZED_DECLARED_MAX = 65;
/* ... at -O3, as clang's 250, and its 525 for a call that a loop of a loop has */
static constexpr uint32_t INLINE_COST_AGGRESSIVE_MAX = 50;
static constexpr uint32_t INLINE_COST_HOT_MAX = 105;
/* ... and for a call that takes this many percent of the time that its caller and its callee take together: a wrapper's, whose
   callee does little on its usual way (gcc's inline-min-speedup, 15 at -O3) */
static constexpr uint64_t INLINE_SPEEDUP_MIN = 15;
/* what a call saves of its callee is asked up to this many times the largest */
static constexpr uint32_t INLINE_SITE_FACTOR = 4;
/* ... of a call in a cold block, where only size counts: about what the call takes (clang's
   inlinecold-threshold is a fifth of its other) */
static constexpr uint32_t INLINE_COST_COLD_MAX = 9;
/* ... and a caller up to this is one that may be inlined itself */
static constexpr uint32_t INLINE_COST_CALLEE_MAX = 200;
static constexpr uint32_t INLINE_COST_MEASURED_MAX = 1000;
static constexpr uint32_t INLINE_CALLER_MAX = 40000;
/* ... for always_inline calls */
static constexpr uint32_t INLINE_CALLER_ALWAYS_MAX = 1000000;
static constexpr uint32_t INLINE_ROUNDS = 64;

static bool virbuild_inline_always(void *context, uint32_t s)
{
    auto *e = static_cast<CodegenContext *>(context);
    SymbolInfo y = SymbolInfo::of(e->compile_context, s, false);
    return (y.flags & cc::AstSymbolFlagAlwaysInline) != 0;
}

/* s is written `inline`, for which more is inlined, as clang's inlinehint: not a member function defined in its
   class, a constexpr one or a template's instance that are not.  V8's evacuator had the bodies of 30 descriptors
   three times over */
static bool virbuild_inline_hinted(const cc::Unit *c, uint32_t s,
                                   const SymbolInfo &y)
{
    return (y.flags & cc::AstSymbolFlagInline) ||
           c->prebuilt_functions->inline_written(s);
}

/* s's cost is above what is inlined as the front end built it, but may be
   less once it is optimized */
static bool virbuild_inline_unsure(const CodegenUnit *unit, const cc::Unit *c,
                                   uint32_t s)
{
    const uint32_t cost = c->prebuilt_functions->inline_cost(s);
    SymbolInfo y = SymbolInfo::of(c, s, false);
    uint32_t max = INLINE_COST_MAX;
    if (codegen_symbol_is_replaceable(const_cast<cc::Unit *>(c), y))
        return false;
    if (virbuild_inline_hinted(c, s, y))
        max = INLINE_COST_DECLARED_MAX;
    return cost > max && cost <= INLINE_COST_MEASURED_MAX &&
           !(y.flags & cc::AstSymbolFlagAlwaysInline) &&
           !codegen_is_noinline(unit, y.flags);
}

/* s, a static function, is called in one place and named in no other */
static bool virbuild_inline_only_call(void *context, uint32_t s)
{
    const auto *e = static_cast<const CodegenContext *>(context);
    const SymbolInfo y = SymbolInfo::of(e->compile_context, s, false);
    return e->unit->once && (e->unit->once[s] & 1) &&
           y.storage == cc::AstStorageClass::Static && !y.attributes->used;
}

/* without the call at site, of s, its caller is faster by INLINE_SPEEDUP_MIN */
static bool virbuild_inline_speeds_up(const cc::Unit *c, uint32_t s,
                                      const vir::CallSite &site)
{
    const uint32_t callee_time = c->prebuilt_functions->optimized_time(s);
    if (!site.frequency || callee_time == UINT32_MAX)
        return false;
    const uint64_t caller_time =
        site.caller_time * vir::BLOCK_FREQUENCY_ENTRY / site.frequency;
    return vir::CALL_TIME * 100 >=
           INLINE_SPEEDUP_MIN * (caller_time + callee_time);
}

static const vir::Function *virbuild_inline_callee(void *context, uint32_t s,
                                                   const vir::CallSite *site)
{
    auto *e = static_cast<CodegenContext *>(context);
    cc::Unit *c = e->compile_context;
    uint32_t caller = e->walk_state->function_symbol;

    if (s >= codegen_symbol_count(c) || s == caller)
        return nullptr;
    const vir::Function *g = c->prebuilt_functions->find(s);
    if (!g)
        return nullptr;
    SymbolInfo y = SymbolInfo::of(c, s, false);
    /* (always_inline, noted by the front end: whatever its size and the
       level, a weak one too) */
    bool always = c->prebuilt_functions->has_always_inline() &&
                  (y.flags & cc::AstSymbolFlagAlwaysInline);
    if (!always && (e->unit->options->opt < 1 || e->vir_local_variable_max))
        return nullptr;
    if (codegen_is_noinline(e->unit, y.flags) ||
        (!always && codegen_symbol_is_replaceable(c, y)))
        return nullptr;
    if (y.attributes->alias || c->prebuilt_functions->stays(s))
        return nullptr;
    const common::vector<uint8_t> *circles = e->unit->circles;
    if (!always && circles && s < circles->size() && (*circles)[s])
        return nullptr;
    /* an always_inline function is in all its callers, and what it calls is asked about there, where it is known how
       often that is: as LLVM, which inlines all of those first.  V8's Visit has one for each kind of object */
    if (!always && e->reduces_functions && virbuild_inline_always(e, caller))
        return nullptr;
    if (target_is_x64(c) &&
        !x86_features_subset(cc::x86_features_get(c, s),
                             cc::x86_features_get(c, caller)))
        return nullptr;
    uint32_t max = INLINE_COST_MAX, optimized_max = INLINE_COST_OPTIMIZED_MAX;
    if (virbuild_inline_hinted(c, s, y)) {
        max = INLINE_COST_DECLARED_MAX;
        optimized_max = INLINE_COST_OPTIMIZED_DECLARED_MAX;
    }
    if (e->unit->options->opt >= 3) {
        common::keep_max(optimized_max, INLINE_COST_AGGRESSIVE_MAX);
        if (site && (site->hot || virbuild_inline_speeds_up(c, s, *site)))
            optimized_max = INLINE_COST_HOT_MAX;
    }
    /* (a rare path stays out of a caller that may be inlined itself, which its only copy would make too large;
       LLVM drops the bonus of a last call at every cold one) */
    const bool cold = site && site->cold;
    if (virbuild_inline_only_call(e, s) &&
        !(cold &&
          c->prebuilt_functions->inline_cost(caller) <= INLINE_COST_CALLEE_MAX))
        max = INLINE_COST_ONCE_MAX;
    else if (cold)
        max = optimized_max = INLINE_COST_COLD_MAX;
    /* (while one is measured no other's measure is asked for, so that it does
       not depend on which was first) */
    if (!always && c->prebuilt_functions->inline_cost(s) > max) {
        if (e->measures_inline_cost && !e->reduces_functions)
            return nullptr;
        const uint32_t cost = c->prebuilt_functions->optimized_cost(s);
        /* (a call does not save the most of a large one: not asked) */
        if (cost > optimized_max &&
            (!site || cost > INLINE_SITE_FACTOR * optimized_max ||
             vir::inline_optimized_cost(g, site) > optimized_max))
            return nullptr;
    }
    /* a callee that calls setjmp is not inlined, as the walker's rule and
       LLVM's: in the caller, promotion would keep in registers what a
       longjmp to the copy's setjmp finds in memory */
    uint8_t twice = c->prebuilt_functions->returns_twice_state(s);
    if (!twice) {
        bool yes = false;
        for (uint32_t i = g->constant_count; i < g->insn_count && !yes; i++)
            yes = vir::op_is_call(g->insns[i].op) &&
                  virbuild_call_returns_twice(e, &g->insns[g->insns[i].a]);
        twice = 1;
        if (yes)
            twice = 2;
        c->prebuilt_functions->returns_twice_set(s, twice);
    }
    if (twice == 2)
        return nullptr;
    return g;
}

/* no call of s returns: this unit's own function, not one of several copies of which another
   may be linked, has no way to a `ret` */
static bool virbuild_never_returns(void *context, uint32_t s)
{
    const auto *e = static_cast<const CodegenContext *>(context);
    cc::Unit *c = e->compile_context;

    if (s >= codegen_symbol_count(c) || e->unit->options->opt < 1)
        return false;
    const vir::Function *g = c->prebuilt_functions->find(s);
    /* (a naked function's assembly returns; what is behind it does not) */
    if (!g || !vir::never_returns(g) || codegen_function_is_naked(c, s))
        return false;
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    return !(y.flags & (cc::AstSymbolFlagWeak | cc::AstSymbolFlagLinkonce)) &&
           (y.flags & cc::AstSymbolFlagDefined) && !y.attributes->alias;
}

/* the type_info symbols of a landingpad's clauses: referred to by the
   exception table alone */
static void virbuild_clause_references_note(CodegenContext *e,
                                            const uint32_t *clauses)
{
    for (uint32_t k = 0; k < clauses[1]; k++) {
        uint32_t word = clauses[2 + k];
        if (word && !(word & vir::LANDINGPAD_FILTER))
            codegen_reference_note(e, word - 1);
    }
}

/* a C++ function compiled from the C AST: named by -fvir-report, and an
   error (false): C++ is built straight to VIR */
static bool virbuild_walk_allowed(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    if (!c->from_ast_builder && !c->has_no_bodies)
        return true;
    if (virbuild_mode_get(e->unit->options) & VirbuildModeReport) {
        std::array<char, 128> name;
        virbuild_function_name_get(e, s, name.data(), name.size());
        fprintf(stderr, "vir: %s: walked from the C AST\n", name.data());
    }
    virbuild_context_get(e);
    e->vir_failure_reason = "a C++ function of the C lowering";
    if (c->has_no_bodies)
        e->vir_failure_reason = "a function that its object has no VIR of";
    return false;
}

/* a thread-local of the image being linked (codegen_symbol_is_in_image) is at an offset from the thread
   pointer that the link knows, whatever the unit was compiled for: the initial-exec and general-dynamic
   models become local-exec */
static void thread_locals_locate(cc::Unit *c, vir::Function *f)
{
    const auto is_located = [c](const vir::Insn &in, uint32_t kind) {
        return in.op == vir::Op::Symaddr && reference_kind(in.a) == kind &&
               codegen_symbol_is_in_image(
                   c, codegen_symbol_canonical(c, reference_index(in.a)));
    };

    for (uint32_t i = f->constant_count; i < f->insn_count; i++) {
        vir::Insn &in = f->insns[i];
        if (in.op == vir::Op::Call &&
            is_located(f->insns[in.a], CodegenReferenceTlsGd))
            in = {.op = vir::Op::P2i, .type = vir::Type::I64, .a = in.a};
    }
    for (uint32_t i = 0; i < f->constant_count; i++) {
        vir::Insn &in = f->insns[i];
        if (is_located(in, CodegenReferenceTlsIe) ||
            is_located(in, CodegenReferenceTlsGd))
            in.a = reference_make(CodegenReferenceTlsLe, reference_index(in.a));
    }
}

/* the state that the walker would set, for s's function made without it, which is in the context; the labels it
   names, which the lowerings define, are the caller's to set (the block of indirect_dispatch only has to differ
   from none) */
static void virbuild_made_begin(CodegenContext *e, uint32_t s,
                                bool is_unprotected)
{
    cc::Unit *c = e->compile_context;
    VirbuildContext *context = e->vir_builder;
    WalkState *state = codegen::virbuild_walk_state(e);
    state->function_symbol = s;
    state->canary = e->unit->options->sprot && !is_unprotected;
    e->top_symbol = s;
    e->is_reachable = true;
    e->callee_found = false;
    e->indirect_calls = 0;
    e->has_calls = false;
    e->current_location = SymbolInfo::of(c, s, false).location;
    e->debug_rows.clear();
    /* (location 0: the function's own, the prologue's) */
    for (auto &l :
         common::vspan(context->f.locations, context->f.location_count))
        if (!l.source_location)
            l.source_location = SymbolInfo::of(c, s, false).location;
    context->failure_reason = nullptr;
    context->failure_detail[0] = 0;
    context->slots.clear();
    context->active_slots.clear();
    context->is_walked = false;
    context->editor = nullptr;
}

/* s's function as the front end built it, and the state the walker would set;
   false: it built none */
static bool virbuild_prebuilt_load(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    if (!c->prebuilt_functions)
        return false;
    VirbuildContext *context = virbuild_context_get(e);
    if (!c->prebuilt_functions->load(s, &context->f))
        return false;
    if (!c->in_image.empty())
        thread_locals_locate(c, &context->f);
    context->indirect_dispatch = VIRBUILD_BLOCK_NONE;
    if (c->prebuilt_functions->dispatches(s))
        context->indirect_dispatch = 0;
    context->indirect_targets.clear();
    for (uint32_t k = 0; k < c->prebuilt_functions->label_count(s); k++)
        indirect_target_add(e, c->prebuilt_functions->label_reference(s, k), 0);
    virbuild_made_begin(e, s, c->prebuilt_functions->unprotected(s));
    if (!debug_function_load(e, s))
        codegen::debug_prebuilt_locals(e, s);
    return true;
}

static bool virbuild_calls_inline(CodegenContext *e, uint32_t s,
                                  uint32_t *made);

/* the calls inlined in the function loaded, which is compiled next or kept to be inlined itself,
   and how many; false: a limit was reached */
static bool virbuild_prebuilt_inline(CodegenContext *e, uint32_t s,
                                     uint32_t *made)
{
    const bool done = virbuild_calls_inline(e, s, made);
    if (done && !e->reduces_functions)
        vir::unwinds_resume(&e->vir_builder->f);
    return done;
}

/* the calls whose callee is not known by name */
static uint32_t indirect_calls_count(const vir::Function &f)
{
    uint32_t count = 0;
    for (const vir::Block &block : f.blocks_range())
        for (uint32_t i = block.first; i < block.first + block.insn_count; i++)
            if (vir::op_is_call(f.insns[i].op) &&
                f.insns[f.insns[i].a].op != vir::Op::Symaddr)
                count++;
    return count;
}

static bool virbuild_calls_inline(CodegenContext *e, uint32_t s, uint32_t *made)
{
    *made = 0;
    cc::Unit *c = e->compile_context;
    VirbuildContext *context = e->vir_builder;
    if ((e->unit->options->opt >= 1 && !e->vir_local_variable_max) ||
        c->prebuilt_functions->has_always_inline()) {
        vir::InlineHost host = {.context = e,
                                .callee = virbuild_inline_callee,
                                .always = virbuild_inline_always,
                                .only_call = virbuild_inline_only_call,
                                .symbol = s,
                                .never_returns = virbuild_never_returns,
                                .caller_max = INLINE_CALLER_MAX,
                                .caller_always_max = INLINE_CALLER_ALWAYS_MAX,
                                .rounds = INLINE_ROUNDS};
        DebugCopy copy(e);
        if (e->unit->debug_inline_trees)
            host.locations = &copy;
        uint32_t inlined = vir::inline_calls(&context->f, host);
        if (vir::is_failed()) {
            e->vir_failure_reason =
                virbuild_failure(VirbuildFailureBuildFailed);
            return false;
        }
        *made = inlined;
        bool join = inlined != 0;
        uint32_t rows = 0;
        const VirbuildPass *table = virbuild_pass_list(&rows);
        for (uint32_t i = 0; i < rows; i++)
            if (!strcmp(table[i].name, "join-blocks") &&
                (e->unit->vir_pass_switch.skip.has(i)))
                join = false;
        if (join) {
            /* the chains of blocks inlining leaves are joined before the
               pass table: `unroll` takes a loop of one block, and the
               arrays it indexes then become values at `promote-again` */
            vir::PassContext joining = {};
            vir::join_blocks_run(&context->f, &joining);
        }
        if (inlined && !e->measures_inline_cost &&
            (virbuild_mode_get(e->unit->options) & VirbuildModeReport)) {
            std::array<char, 128> name;
            virbuild_function_name_get(e, s, name.data(), name.size());
            fprintf(stderr, "vir: %s: inlined %u calls\n", name.data(),
                    inlined);
        }
        e->indirect_calls = indirect_calls_count(context->f);
    }
    return true;
}

/* the row of the pass table by this name */
uint32_t virbuild_pass_row(const char *name)
{
    uint32_t n = 0, row = 0;
    const VirbuildPass *t = virbuild_pass_list(&n);
    while (row < n && strcmp(t[row].name, name) != 0)
        row++;
    return row;
}

struct OptimizedCost {
    uint32_t size =
        UINT32_MAX; /* vir::inline_optimized_cost; UINT32_MAX: it could not be compiled */
    uint32_t time = UINT32_MAX; /* vir::expected_time */
};

/* the instructions left of s when what it calls is inlined and it is
   optimized, up to the passes that make values of its slots and simplify
   them, and selects of its diamonds (a minimum is one instruction): a small
   vector or iterator class's functions are ten times that as the front end
   builds them */
static OptimizedCost virbuild_optimized_cost(CodegenContext *e, uint32_t s)
{
    uint32_t made = 0;
    if (VSETJMP(e->bail_jump) || !virbuild_prebuilt_load(e, s) ||
        !virbuild_prebuilt_inline(e, s, &made) ||
        !virbuild_function_emit(e, virbuild_pass_row("canon"),
                                virbuild_pass_row("if-conversion") + 1))
        return {};
    vir::Function *f = &e->vir_builder->f;
    OptimizedCost cost = {
        .size = std::min(vir::inline_optimized_cost(f), UINT32_MAX - 1)};
    common::Owned<common::vector<uint64_t>> frequency;
    frequency.resize(f->block_count);
    if (vir::block_frequencies(f, frequency.data()))
        cost.time = static_cast<uint32_t>(std::min(
            vir::expected_time(f, frequency.data()), uint64_t{UINT32_MAX - 1}));
    return cost;
}

void virbuild_inline_cost_measure(CodegenContext *e, uint32_t s)
{
    cc::Unit *c = e->compile_context;
    if (!c->prebuilt_functions->find(s) ||
        !virbuild_inline_unsure(e->unit, c, s))
        return;
    /* (once: a unit is emitted in several rounds, and a function stays as it is) */
    if (c->prebuilt_functions->optimized_cost(s) != UINT32_MAX)
        return;
    e->vir_try = true;
    e->measures_inline_cost = true;
    e->vir_failure_reason = nullptr;
    const OptimizedCost cost = virbuild_optimized_cost(e, s);
    c->prebuilt_functions->optimized_cost_set(
        s, std::min(cost.size, UINT32_MAX - 1));
    c->prebuilt_functions->optimized_time_set(s, cost.time);
    e->vir_failure_reason = nullptr;
    e->measures_inline_cost = false;
    e->vir_try = false;
}

/* s's function with what it calls inlined, optimized and kept in its place;
   as it was where that fails */
static void virbuild_function_reduce(CodegenContext *e, uint32_t s)
{
    auto *c = e->compile_context;
    const OptimizedCost cost = virbuild_optimized_cost(e, s);
    if (cost.size == UINT32_MAX || e->vir_failure_reason || vir::is_failed()) {
        c->prebuilt_functions->optimized_cost_set(s, UINT32_MAX - 1);
        return;
    }
    vir::slot_places_pack(&e->vir_builder->f);
    c->prebuilt_functions->reduced_set(s, &e->vir_builder->f, cost.size);
    c->prebuilt_functions->optimized_time_set(s, cost.time);
    debug_function_save(e, s);
}

/* whether a call of C's function s may be inlined at all, whatever the site: else it is optimized once, when it is
   compiled.  (Optimized, one far above the limits does not come below them) */
static bool virbuild_may_be_copied(const CodegenContext *e, uint32_t s)
{
    const cc::Unit *c = e->compile_context;
    const gen::PrebuiltFunctions &functions = *c->prebuilt_functions;
    const SymbolInfo y = SymbolInfo::of(c, s, false);
    if (y.flags & cc::AstSymbolFlagAlwaysInline)
        return true;
    const common::vector<uint8_t> *circles = e->unit->circles;
    if (codegen_is_noinline(e->unit, y.flags) || functions.stays(s) ||
        (circles && s < circles->size() && (*circles)[s]) ||
        codegen_symbol_is_replaceable(e->compile_context, y))
        return false;
    const bool once = e->unit->once && (e->unit->once[s] & 1) &&
                      y.storage == cc::AstStorageClass::Static;
    uint32_t most = INLINE_COST_MEASURED_MAX;
    if (once)
        most = 2 * INLINE_COST_ONCE_MAX;
    return functions.inline_cost(s) <= most;
}

/* by symbol, whether a function of the unit names it, and may have a copy of it */
static void virbuild_copied_find(const CodegenContext *e,
                                 common::vector<uint8_t> *copied)
{
    const gen::PrebuiltFunctions &functions =
        *e->compile_context->prebuilt_functions;
    copied->resize(functions.symbol_span());
    for (uint32_t s = 0; s < functions.symbol_span(); s++) {
        const vir::Function *f = functions.find(s);
        for (uint32_t k = 1; f && k < f->constant_count; k++) {
            const vir::Insn &in = f->insns[k];
            if (in.op == vir::Op::Symaddr && in.a < copied->size() &&
                in.a != s && functions.find(in.a) && !(*copied)[in.a])
                (*copied)[in.a] = virbuild_may_be_copied(e, in.a);
        }
    }
}

void virbuild_functions_reduce(CodegenContext *e, bool all)
{
    const codegen::gen::PrebuiltFunctions &functions =
        *e->compile_context->prebuilt_functions;
    const uint32_t span = functions.symbol_span();
    /* the calls are followed depth first: a function is reduced behind all
       that it calls, but one of those that is on the way to it */
    struct Visit {
        uint32_t symbol, next;
    };
    common::AutoFree way =
        static_cast<Visit *>(malloc((size_t{span} + 1) * sizeof(Visit)));
    common::AutoFree seen = static_cast<uint8_t *>(calloc(size_t{span} + 1, 1));
    if (!way || !seen)
        common::out_of_memory();
    common::Owned<common::vector<uint8_t>> copied;
    if (!all)
        virbuild_copied_find(e, &copied);
    e->vir_try = e->measures_inline_cost = e->reduces_functions = true;
    for (uint32_t root = 0; root < span; root++) {
        uint32_t depth = 0;
        if (functions.find(root) && !seen[root]) {
            seen[root] = 1;
            way[depth++] = {.symbol = root, .next = 1};
        }
        while (depth) {
            Visit &at = way[depth - 1];
            const vir::Function *f = functions.find(at.symbol);
            uint32_t callee = span;
            while (callee == span && at.next < f->constant_count) {
                const vir::Insn &in = f->insns[at.next++];
                if (in.op == vir::Op::Symaddr && in.a < span && !seen[in.a] &&
                    functions.find(in.a))
                    callee = in.a;
            }
            if (callee != span) {
                seen[callee] = 1;
                way[depth++] = {.symbol = callee, .next = 1};
                continue;
            }
            /* (once: a unit is emitted in several rounds) */
            e->vir_failure_reason = nullptr;
            if ((all || copied[at.symbol]) &&
                functions.optimized_cost(at.symbol) == UINT32_MAX)
                virbuild_function_reduce(e, at.symbol);
            depth--;
        }
    }
    e->vir_failure_reason = nullptr;
    e->vir_try = e->measures_inline_cost = e->reduces_functions = false;
}

/* the symbols the function refers to are emitted, as the walker notes each one
   it builds an address of (an x86-64 lowering does not again) */
static void virbuild_references_note(CodegenContext *e)
{
    const VirbuildContext *context = e->vir_builder;
    for (uint32_t i = 0; i < context->f.insn_count; i++) {
        const auto &in = context->f.insns[i];
        if (in.op == vir::Op::Symaddr)
            codegen_reference_note(e, in.a);
        /* a thread-local's address names its symbol too (an inline
           variable is emitted only if something does) */
        uint32_t kind = reference_kind(in.a);
        if (in.op == vir::Op::Tlsaddr ||
            (in.op == vir::Op::Symaddr &&
             (kind == CodegenReferenceTlsLe || kind == CodegenReferenceTlsIe ||
              kind == CodegenReferenceTlsGd)))
            codegen_reference_note(e, reference_make(CodegenReferenceSymbol,
                                                     reference_index(in.a)));
        if (in.op == vir::Op::Landingpad)
            virbuild_clause_references_note(e, &context->f.extra[in.a]);
    }
}

/* the calls whose callee turned out to be a known function are inlined like the ones that named it from the
   start: a load of a virtual table was one, or a function's address went through a parameter of an inlined
   function, whose slot is a value only now (CPython's releases of a reference take the destructor so) */
bool virbuild_pass_inline_found(CodegenContext *e)
{
    const bool found =
        e->callee_found ||
        (e->indirect_calls &&
         indirect_calls_count(e->vir_builder->f) < e->indirect_calls);

    e->callee_found = false;
    if (!found || !e->compile_context->prebuilt_functions)
        return false;
    vir::Function *f = &e->vir_builder->f;
    bool any = false;
    for (uint32_t i = f->constant_count; i < f->insn_count && !any; i++) {
        const vir::CallSite site = {.f = f, .insn = i};
        any = vir::op_is_call(f->insns[i].op) &&
              !(f->insns[i].flags & vir::VirInsnFlagCallNoreturn) &&
              f->insns[f->insns[i].a].op == vir::Op::Symaddr &&
              virbuild_inline_callee(e, f->insns[f->insns[i].a].a, &site);
    }
    if (!any)
        return false;
    uint32_t made = 0;
    if (!virbuild_prebuilt_inline(e, e->walk_state->function_symbol, &made))
        virbuild_fail(e, virbuild_failure(VirbuildFailureBuildFailed));
    if (made && !e->measures_inline_cost)
        virbuild_references_note(e);
    return made != 0;
}

/* whether f calls a function whose copy is the walker's to make: one that asks what its parameters are
   (__builtin_constant_p, an immediate operand of asm) */
static bool calls_walker_copies(CodegenContext *e, const vir::Function &f)
{
    if (!e->unit->options->opt)
        return false;
    for (uint32_t i = 0; i < f.constant_count; i++) {
        const vir::Insn &in = f.insns[i];
        if (in.op != vir::Op::Symaddr ||
            reference_kind(in.a) != CodegenReferenceSymbol)
            continue;
        const SymbolInfo y =
            SymbolInfo::of(e->compile_context, reference_index(in.a), false);
        if (y.kind == cc::AstSymbolKind::Function && y.has_body &&
            codegen_inline_needs_source(e->unit, e->compile_context,
                                        reference_index(in.a)))
            return true;
    }
    return false;
}

/* s's function made by C's own lowering, in the context; false: it has none of it, or is not asked */
static bool virbuild_lowering_build(CodegenContext *e, uint32_t s,
                                    gen::NamedBlocks &named)
{
    cc::Unit *c = e->compile_context;
    const cc::FunctionMaker maker = e->unit->options->vir_aid.c_functions;
    /* (a symbol's number, so that a function is the same way in each run) */
    if (!c->build_function || maker == cc::FunctionMaker::Walker ||
        (maker == cc::FunctionMaker::Alternate && s % 2))
        return false;
    VirbuildContext *context = virbuild_context_get(e);
    vir::Target target = vir::Target::A64Linux;
    if (target_is_x64(c) && !target_is_win64(c))
        target = vir::Target::X8664linux;
    else if (target_is_x64(c) || target_is_darwin(c) || target_is_winarm64(c) ||
             target_is_wasm(c))
        return false;
    if (e->unit->options->fail_walk) [[unlikely]]
        codegen_walk_fail_named(e->unit, c, s);
    std::string_view declined =
        c->build_function(c, s, target, &context->f, &named);
    if (declined.empty() && calls_walker_copies(e, context->f))
        declined = "a callee that the walker copies";
    if (virbuild_mode_get(e->unit->options) & VirbuildModeReport) {
        std::array<char, 128> name;
        virbuild_function_name_get(e, s, name.data(), name.size());
        fprintf(stderr, "vir: %s: C's lowering: %.*s\n", name.data(),
                declined.empty() ? 4 : static_cast<int>(declined.size()),
                declined.empty() ? "made" : declined.data());
    }
    return declined.empty();
}

/* the walker ends the block of a call of a function declared noreturn with a trap: such a call is not inlined */
static void noreturn_calls_mark(cc::Unit *c, vir::Function *f)
{
    for (const vir::Block &block : f->blocks_range()) {
        if (block.insn_count < 2)
            continue;
        const uint32_t last = block.first + block.insn_count - 1;
        vir::Insn &call = f->insns[last - 1];
        if (f->insns[last].op != vir::Op::Trap || call.op != vir::Op::Call)
            continue;
        const vir::Insn &callee = f->insns[call.a];
        if (callee.op == vir::Op::Symaddr &&
            reference_kind(callee.a) == CodegenReferenceSymbol &&
            (SymbolInfo::of(c, reference_index(callee.a), false).flags &
             cc::AstSymbolFlagNoreturn))
            call.flags |= vir::VirInsnFlagCallNoreturn;
    }
}

/* s's function, in the context, kept for its callers and to be compiled */
static void virbuild_made_keep(CodegenContext *e, uint32_t s,
                               gen::NamedBlocks &named)
{
    cc::Unit *c = e->compile_context;
    vir::Function *f = &e->vir_builder->f;
    auto *functions = codegen_prebuilt_functions(c, f->target);
    named.stays = codegen_function_stays(e->unit, c, s);
    noreturn_calls_mark(c, f);
    functions->add(s, f, named);
    if (SymbolInfo::of(c, s, false).flags & cc::AstSymbolFlagAlwaysInline)
        functions->always_inline_note();
}

/* the function the walker left: canonical, what a copy is made of, and what the state says of it that VIR does not */
static void virbuild_walked_keep(CodegenContext *e, uint32_t s)
{
    VirbuildContext *context = e->vir_builder;
    gen::NamedBlocks named;
    for (const auto &label : context->indirect_targets)
        named.references.push_back(label.reference);
    named.dispatches = context->indirect_dispatch != VIRBUILD_BLOCK_NONE;
    named.unprotected = codegen_function_is_naked(e->compile_context, s);
    vir::slot_places_share(&context->f);
    gen::cold_blocks_mark(&context->f);
    virbuild_made_keep(e, s, named);
    debug_function_save(e, s);
}

bool virbuild_function_save(CodegenContext *e, uint32_t s)
{
    gen::NamedBlocks named;
    if (virbuild_lowering_build(e, s, named)) {
        virbuild_made_keep(e, s, named);
        return true;
    }
    const int untag_depth = e->volatile_untag_depth;

    e->vir_try = e->saves_functions = true;
    e->vir_failure_reason = nullptr;
    virbuild_eh_function_begin(e);
    virbuild_walk_function_emit(e, s);
    const bool built =
        !e->vir_failure_reason && !vir::is_failed() && !e->unit->errors;
    if (built)
        virbuild_walked_keep(e, s);
    e->volatile_untag_depth = untag_depth;
    e->copy_reads_volatile = false;
    e->copy_writes_volatile = false;
    e->vir_failure_reason = nullptr;
    e->vir_try = e->saves_functions = false;
    return built;
}

/* the passes, for the function in the context that the walker did not make */
static void virbuild_made_emit(CodegenContext *e)
{
    /* a failure in the passes or the lowering (virbuild_fail) comes back
       here, as to the walker's, and virbuild_function_try reports it */
    if (VSETJMP(e->bail_jump))
        return;
    if (!virbuild_function_emit(e, virbuild_pass_row("canon"), UINT32_MAX) &&
        !e->vir_failure_reason)
        e->vir_failure_reason = virbuild_failure(VirbuildFailureBuildFailed);
}

static bool virbuild_prebuilt_function(CodegenContext *e, uint32_t s)
{
    /* (C's function that failed is walked again, with most of its locals in their slots) */
    if (e->vir_local_variable_max && !e->compile_context->from_ast_builder &&
        !e->compile_context->has_no_bodies)
        return false;
    if (!virbuild_prebuilt_load(e, s))
        return false;
    uint32_t made = 0;
    if (!virbuild_prebuilt_inline(e, s, &made))
        return true;
    virbuild_references_note(e);
    if (virbuild_mode_get(e->unit->options) & VirbuildModeReport) {
        std::array<char, 128> name;
        virbuild_function_name_get(e, s, name.data(), name.size());
        fprintf(stderr, "vir: %s: prebuilt by the front end\n", name.data());
    }
    virbuild_made_emit(e);
    return true;
}

/* -O0: made by C's lowering when it is compiled, and kept by nobody */
static bool virbuild_lowered_function(CodegenContext *e, uint32_t s)
{
    gen::NamedBlocks named;
    if (!virbuild_lowering_build(e, s, named))
        return false;
    VirbuildContext *context = e->vir_builder;
    context->indirect_dispatch = VIRBUILD_BLOCK_NONE;
    context->indirect_targets.clear();
    virbuild_made_begin(e, s, named.unprotected);
    codegen::debug_prebuilt_locals(e, s);
    virbuild_references_note(e);
    virbuild_made_emit(e);
    return true;
}

/* s's VIR as the target's records; false: why.  Whatever fails in a lowering, from its first instruction, comes
   back here: the build's own frame, where a failure jumped until now, has returned */
static bool virbuild_function_lower(CodegenContext *e, uint32_t s,
                                    const char **why)
{
    const bool is_x64 = target_is_x64(e->compile_context);

    e->vir_failure_reason = nullptr;
    e->vir_try = true;
    if (VSETJMP(e->bail_jump)) {
        *why = e->vir_failure_reason;
        if (!*why && is_x64)
            *why = virbuild_failure(VirbuildFailureX64LoweringFailed);
        else if (!*why)
            *why = virbuild_failure(VirbuildFailureLoweringFailed);
        e->vir_try = false;
        return false;
    }
    /* -fstack-protector*: the lowerings guard a function that needs it (a naked one's
       assembly makes its own frame) */
    e->walk_state->stack_pointer_needed =
        e->walk_state->canary &&
        !codegen_function_is_naked(e->compile_context, s) &&
        vir::needs_canary(&e->vir_builder->f, static_cast<vir::StackProtector>(
                                                  e->unit->options->sprot));
    bool ok = false;
    if (target_is_wasm(e->compile_context))
        ok = wasm_vir_function_lower(e, s, why);
    else if (is_x64)
        ok = x64_vir_function_lower(e, s, why);
    else
        ok = a64_vir_function_lower(e, s, why);
    e->vir_try = false;
    return ok;
}

bool virbuild_function_try(CodegenContext *e, uint32_t s)
{
    int m = virbuild_mode_get(e->unit->options);
    char nm[128] = "";
    bool timed =
        false; /* -fvir-passes=time: the build and the lowering are rows of its statistic */
    uint32_t npass = 0;
    port::Perf t0 = {.ins = 0, .cyc = 0};

    e->vir_try = true;
    e->vir_failure_reason = nullptr;
    e->vir_failure_message[0] = 0;
    if (e->vir_builder)
        e->vir_builder->failure_detail[0] = 0;
    if (e->unit->vir_statistics)
        e->unit->vir_attempted++;
    timed = e->unit->vir_statistics && e->unit->vir_pass_switch.time;
    virbuild_pass_list(&npass);
    port::Perf c0 = e->unit->vir_statistics ? port::performance_now()
                                            : VCC_LITERAL(port::Perf, 0, 0),
               c1;
    if (timed)
        t0 = port::performance_now();
    {
        int novtag =
            e->volatile_untag_depth; /* (a bail out of a volatile access leaves it raised) */

        virbuild_eh_function_begin(e);
        if (!codegen::virbuild_prebuilt_function(e, s) &&
            !codegen::virbuild_lowered_function(e, s)) {
            if (codegen::virbuild_walk_allowed(e, s))
                virbuild_walk_function_emit(e, s);
        }
        e->volatile_untag_depth = novtag;
        e->copy_reads_volatile = false;
        e->copy_writes_volatile = false;
    }
    if (timed)
        virbuild_pass_note(
            e->unit, virbuild_pass_row_build(npass),
            port::performance_subtract(port::performance_now(), t0).ins);
    e->vir_try = false;
    if (m & (VirbuildModeReport | VirbuildModeDump))
        virbuild_function_name_get(e, s, nm, sizeof nm);
    c1 = e->unit->vir_statistics ? port::performance_now()
                                 : VCC_LITERAL(port::Perf, 0, 0);
    if (e->vir_failure_reason) {
        if (e->unit->vir_statistics)
            e->unit->vir_cost_build_failed += c1.ins - c0.ins;
        virbuild_failure_note(e, s, e->vir_failure_reason,
                              VirbuildFailureEmitterError,
                              e->vir_builder->failure_detail);
        const char *separator = "";

        if (e->vir_builder->failure_detail[0])
            separator = ": ";
        if (m & VirbuildModeReport)
            fprintf(stderr, "vir: %s: no: %s%s%s (%llu instructions)\n", nm,
                    e->vir_failure_reason, separator,
                    e->vir_builder->failure_detail,
                    static_cast<unsigned long long>(
                        e->unit->vir_statistics ? c1.ins - c0.ins : 0));
        return false;
    }
    {
        VirbuildContext *context = e->vir_builder;
        common::Buffer b = {.p = nullptr};
        uint32_t nerr = 0;

        if (m & VirbuildModeVerify) {
            nerr = vir::verify(&context->f, nullptr, &b, 10);
            if (nerr)
                fprintf(stderr, "vir: %s: %u verifier failures:\n%.*s",
                        nm[0] ? nm : "?", nerr, static_cast<int>(b.n),
                        b.p ? b.p : "");
            b.n = 0;
        }
        if (m & VirbuildModeDump) {
            vir::print_function(&b, nullptr, &context->f);
            const char *selected = nullptr;
            if (nm[0]) {
                selected = nm;
            } else {
                selected = "?";
            }
            const char *selected_2 = nullptr;
            if (b.p) {
                selected_2 = b.p;
            } else {
                selected_2 = "";
            }
            fprintf(stderr, "; %s\n%.*s", selected, static_cast<int>(b.n),
                    selected_2);
        }
        if (m & VirbuildModeReport)
            fprintf(stderr, "vir: %s: built, %u instructions, %u blocks%s\n",
                    nm, context->f.insn_count, context->f.block_count,
                    nerr ? ", INVALID" : "");
        free(b.p);
        if (nerr) {
            char n[16];

            snprintf(n, sizeof n, "%u", nerr);
            e->vir_failure_reason =
                virbuild_failure(VirbuildFailureVerifierRejected);
            snprintf(context->failure_detail, sizeof context->failure_detail,
                     "%u failures", nerr);
            virbuild_failure_note(
                e, s, virbuild_failure(VirbuildFailureVerifierRejected),
                VirbuildFailureVerifierRejected, n);
        }
        if (!nerr && e->compile_context->o->vir_aid.dump_only)
            return true; /* (-fvir-dump-only: no lowering) */
        if (!nerr) {
            const char *why = nullptr;

            context->failure_detail[0] = 0;
            if (timed)
                t0 = port::performance_now();
            const bool ok = virbuild_function_lower(e, s, &why);
            if (timed)
                virbuild_pass_note(
                    e->unit, virbuild_pass_row_lower(npass),
                    port::performance_subtract(port::performance_now(), t0)
                        .ins);
            if (e->unit->vir_statistics) {
                port::Perf c2 = port::performance_now();

                if (ok)
                    e->unit->vir_cost_build_ok += c1.ins - c0.ins,
                        e->unit->vir_cost_lower_ok += c2.ins - c1.ins;
                else
                    e->unit->vir_cost_lower_failed += c2.ins - c0.ins;
            }
            if (ok) {
                if (e->unit->vir_statistics)
                    e->unit->vir_lowered++;
                if (m & VirbuildModeReport)
                    fprintf(stderr, "vir: %s: lowered, %u spills\n", nm,
                            context->allocation.statistics.spills);
                return true;
            }
            e->vir_failure_reason = why;
            virbuild_failure_note(e, s, why, VirbuildFailureLoweringFailed,
                                  context->failure_detail);
            if (m & VirbuildModeReport)
                fprintf(stderr, "vir: %s: not lowered: %s%s%s\n", nm, why,
                        context->failure_detail[0] ? ": " : "",
                        context->failure_detail);
        }
    }
    return false;
}

/* The allocation of f checked, on both targets and at every level, where -fvir-check
 * or the build asks for it: a wrong one must not become a wrong program.  False: the failures are in the builder's
 * failure_detail, the first one, and all on stderr. */
bool virbuild_allocation_check(CodegenContext *e, vir::Function *f,
                               const vir::TargetRegisters *registers,
                               bool returns_twice)
{
    VirbuildContext *context = e->vir_builder;

    if (!e->unit->options->vir_aid.check_allocation)
        return true;
    common::Buffer message = {.p = nullptr};
    uint32_t failures = vir::alloc_check(f, registers, &context->allocation,
                                         &message, returns_twice);
    if (!failures && e->unit->options->vir_aid.refuse_allocation) {
        /* (what a failure does, for a test) */
        common::buffer_format_append(&message, "-fvir-check-fails\n");
        failures = 1;
    }
    if (failures) {
        size_t line = 0;

        while (line < message.n && message.p[line] != '\n')
            line++;
        snprintf(context->failure_detail, sizeof context->failure_detail,
                 "%.*s", static_cast<int>(line), message.p);
        fprintf(stderr, "vir: allocation check: %u failures\n%.*s", failures,
                static_cast<int>(message.n), message.p);
    }
    free(message.p);
    return failures == 0;
}

/* the function VIR built or its allocation is wrong: vcc's bug, which building the
   function another way would only hide */
static bool virbuild_failure_is_internal(const char *why)
{
    return why == virbuild_failure(VirbuildFailureAllocationCheckFailed) ||
           why == virbuild_failure(VirbuildFailureX64AllocationCheckFailed) ||
           why == virbuild_failure(VirbuildFailureVerifierRejected);
}

/* a function through VIR; what VIR cannot compile is an error naming the function and the reason */
void virbuild_function_compile(CodegenContext *e, uint32_t s)
{
    e->vir_local_variable_max = 0;
    if (virbuild_function_try(e, s))
        return;
    const char *why = e->vir_failure_reason;
    /* (reported where it was found; if nothing was, the function would be
       missing from an object that is written) */
    if (why == virbuild_failure(VirbuildFailureEmitterError) && e->unit->errors)
        return;
    /* a function past a limit of VIR (a block's parameters, an instruction's
       operands for the allocator) built again with most of its locals in
       their slots; one directly built also without inlining, which can leave
       the allocator a value it cannot move on an unwind edge */
    if (!virbuild_failure_is_internal(why)) {
        e->vir_local_variable_max = VIRBUILD_LOCAL_VARIABLE_RETRY_MAX;
        bool built = virbuild_function_try(e, s);
        e->vir_local_variable_max = 0;
        if (built)
            return;
    }
    why = e->vir_failure_reason;
    if (why == virbuild_failure(VirbuildFailureEmitterError) && e->unit->errors)
        return;
    if (!why)
        why = virbuild_failure(VirbuildFailureBuildFailed);
    const char *detail = "";
    const char *separator = "";
    if (e->vir_builder && e->vir_builder->failure_detail[0]) {
        detail = e->vir_builder->failure_detail;
        separator = ": ";
    }
    const port::Vident *id =
        &port::intern_ents[SymbolInfo::of(e->compile_context, s, false)
                               .name_id];
    if (virbuild_failure_is_internal(why)) {
        e->unit->internal_error = true;
        codegen_error_report(
            e, SymbolInfo::of(e->compile_context, s, false).location,
            "internal error in function '%.*s': %s%s%s (this is a bug in vcc, "
            "not in the program)",
            static_cast<int>(id->len), id->s, why, separator, detail);
        return;
    }
    /* (a mangled name of thousands of characters would leave no room for the
       reason) */
    constexpr uint32_t shown = 200;
    const char *rest = "";
    if (id->len > shown)
        rest = "...";
    codegen_error_report(e,
                         SymbolInfo::of(e->compile_context, s, false).location,
                         "cannot compile function '%.*s%s': %s%s%s",
                         static_cast<int>(std::min<uint32_t>(id->len, shown)),
                         id->s, rest, why, separator, detail);
}
} // namespace codegen

} // extern "C++"
