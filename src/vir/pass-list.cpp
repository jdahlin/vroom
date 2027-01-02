/*
 * The registry of VIR's passes (include/vir/pass.h): one const row per pass,
 * no order (the -O2 order is the builder's table, codegen/vir/pass-table.cpp;
 * virtest runs the order a test names), and vir_pass_run, which runs a pass
 * and, when asked, compares the analyses it leaves valid, and those each edit
 * in it keeps, with fresh ones (vir_pass_context.check_analyses).
 *
 * `compact` is the registry's first row: vir_function_compact as a pass, so
 * that virtest can run, verify and print a pass end to end.  It is not a row
 * of the compiler's table.
 */

#include <algorithm>
#include <array>
#include "vir-internal.h"
#include "vir/pass.h"

namespace vir
{

static bool compact_run(vir::Function *f, vir::PassContext *ctx)
{
    uint32_t n = vir::function_compact(f);

    ctx->changes += n;
    return n != 0;
}

static constexpr vir::PassInfo passes[] = {
    /* name       run              needs  keeps                              flags */
    {.name = "compact",
     .run = vir::compact_run,
     .needs = 0,
     .keeps = vir::VirValidCfg | vir::VirValidDom,
     .flags = 0},
    {.name = "integer-addresses",
     .run = vir::integer_addresses_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "address-offsets",
     .run = vir::address_offsets_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "row-offsets",
     .run = vir::row_offsets_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "address-clone",
     .run = vir::address_clone_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "address-sink",
     .run = vir::address_sink_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "load-sink",
     .run = vir::load_sink_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "carry-placement",
     .run = vir::carry_placement_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "condition-merge",
     .run = vir::condition_merge_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "dead-values",
     .run = vir::dead_values_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "widen-counters",
     .run = vir::widen_counters_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "dead-params",
     .run = vir::dead_params_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "constant-division",
     .run = vir::constant_division_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "lane-division",
     .run = vir::lane_division_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "factor-sums",
     .run = vir::factor_sums_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "const-calls",
     .run = vir::const_calls_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "joined-loads",
     .run = vir::joined_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "falling-indexes",
     .run = vir::falling_indexes_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "group-invariants",
     .run = vir::group_invariants_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "vector-scalars",
     .run = vir::vector_scalars_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "strided-indexes",
     .run = vir::strided_indexes_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "loop-bases",
     .run = vir::loop_bases_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "thread-branches",
     .run = vir::thread_branches_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "switch-values",
     .run = vir::switch_values_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "wide-products",
     .run = vir::wide_products_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "overwritten-stores",
     .run = vir::overwritten_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "narrow-parameters",
     .run = vir::narrow_parameters_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "hoist-loop-constants",
     .run = vir::hoist_loop_constants_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "hoist-small-constants",
     .run = vir::hoist_small_constants_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "shared-bases",
     .run = vir::shared_bases_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "hoist-loop-addresses",
     .run = vir::hoist_loop_addresses_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "loop-carried-loads",
     .run = vir::loop_carried_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "slots-around-calls",
     .run = vir::slots_around_calls_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "loop-states",
     .run = vir::loop_states_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "separate-loops",
     .run = vir::separate_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "guard-loops",
     .run = vir::guard_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "float-parameters",
     .run = vir::float_parameters_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "sink-loop-stores",
     .run = vir::sink_loop_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "rotate-loops",
     .run = vir::rotate_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "hoist-loop-loads",
     .run = vir::hoist_loop_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "hoist-loop-values",
     .run = vir::hoist_loop_values_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "unroll-counted",
     .run = vir::unroll_counted_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "if-conversion",
     .run = vir::if_conversion_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "pointer-inductions",
     .run = vir::pointer_inductions_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "induction-offsets",
     .run = vir::induction_offsets_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "tail-recursion",
     .run = vir::tail_recursion_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unroll-two",
     .run = vir::unroll_two_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "sorted-table",
     .run = vir::sorted_table_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "search-loops",
     .run = vir::search_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "count-down",
     .run = vir::count_down_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "branch-sink",
     .run = vir::branch_sink_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "increment-sink",
     .run = vir::increment_sink_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "slot-forwarding",
     .run = vir::slot_forwarding_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "dead-stores",
     .run = vir::dead_stores_run,
     .needs = 0,
     .keeps = vir::VirValidCfg |
              vir::VirValidDom, /* (nops, then function_compact) */
     .flags = 0},
    {.name = "common-values",
     .run = vir::common_values_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "dead-branches",
     .run = vir::dead_branches_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "fill-loops",
     .run = vir::fill_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "delete-loops",
     .run = vir::delete_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "assumptions",
     .run = vir::assumptions_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "merge-blocks",
     .run = vir::merge_blocks_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "join-blocks",
     .run = vir::join_blocks_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "steady-parameters",
     .run = vir::steady_parameters_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "trivial",
     .run = vir::parameters_trivial_remove,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "vector-constants",
     .run = vir::vector_constants_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "lane-moves",
     .run = vir::lane_moves_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unused-allocations",
     .run = vir::unused_allocations_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "switch-tree",
     .run = vir::switch_tree_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "default-cases",
     .run = vir::default_cases_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "memory-calls",
     .run = vir::memory_calls_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "math-calls",
     .run = vir::math_calls_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "copied-fields",
     .run = vir::copied_fields_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "shared-constants",
     .run = vir::shared_constants_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "bit-tests",
     .run = vir::bit_tests_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "sum-order",
     .run = vir::sum_order_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "carry-chains",
     .run = vir::carry_chains_run,
     .needs = 0,
     .keeps = 0,
     .flags = vir::VirPassLate},
    {.name = "byte-loads",
     .run = vir::byte_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "wide-logic",
     .run = vir::wide_logic_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "merge-stores",
     .run = vir::merge_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "wide-stores",
     .run = vir::wide_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "merge-slot-stores",
     .run = vir::merge_slot_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "pair-stores",
     .run = vir::pair_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "aggregate-copy",
     .run = vir::aggregate_copy_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "vector-elements",
     .run = vir::vector_elements_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "slot-address-loads",
     .run = vir::slot_address_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "promote",
     .run = vir::slot_promotion_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "demanded-bytes",
     .run = vir::demanded_bytes_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "redundant-extensions",
     .run = vir::redundant_extensions_run,
     .needs = vir::VirValidCfg,
     .keeps = vir::VirValidCfg | vir::VirValidDom,
     .flags = 0},
    {.name = "early-returns",
     .run = vir::early_returns_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "dispatch-copies",
     .run = vir::dispatch_copies_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "place-blocks",
     .run = vir::place_blocks_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = 0,
     .flags = 0},
    {.name = "cold-blocks",
     .run = vir::cold_blocks_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = vir::VirValidCfg | vir::VirValidDom,
     .flags = 0},
    {.name = "float-extremes",
     .run = vir::float_extremes_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unread-stores",
     .run = vir::unread_stores_run,
     .needs = vir::VirValidCfg,
     .keeps = vir::VirValidCfg | vir::VirValidDom,
     .flags = 0},
    {.name = "slp",
     .run = vir::slp_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "tested-values",
     .run = vir::tested_values_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = 0,
     .flags = 0},
    {.name = "null-checks",
     .run = vir::null_checks_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = 0,
     .flags = 0},
    {.name = "scaled-tests",
     .run = vir::scaled_tests_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "step-compare",
     .run = vir::step_compare_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "constant-questions",
     .run = vir::constant_questions_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "byte-order",
     .run = vir::byte_order_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "rotate-form",
     .run = vir::rotate_form_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "fused-chains",
     .run = vir::fused_chains_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "multiply-steps",
     .run = vir::multiply_steps_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "scaled-indexes",
     .run = vir::scaled_indexes_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "simplify",
     .run = vir::simplify_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = 0,
     .flags = 0},
    {.name = "fold-constants",
     .run = vir::fold_constants_run,
     .needs = vir::VirValidCfg | vir::VirValidDom,
     .keeps = 0,
     .flags = 0},
    {.name = "unroll",
     .run = vir::unroll_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "unroll-left",
     .run = vir::unroll_left_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "unroll-branches",
     .run = vir::unroll_branches_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "loop-entry-fold",
     .run = vir::loop_entry_fold_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "vectorize",
     .run = vir::vectorize_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
    {.name = "vectorize-rest",
     .run = vir::vectorize_rest_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = vir::VirPassLoops},
};
#define VIR_NPASS ((uint32_t)(sizeof vir::passes / sizeof *vir::passes))

const vir::PassInfo *pass_list(uint32_t *n)
{
    *n = VIR_NPASS;
    return vir::passes;
}

const vir::PassInfo *pass_find(const char *name, size_t n)
{
    for (const auto &pass : vir::passes)
        if (strlen(pass.name) == n && !memcmp(pass.name, name, n))
            return &pass;
    return nullptr;
}

/* the distinct variables of f's debug values, sorted, in a malloc'ed array (D5a') */
static uint32_t *debug_variables(const vir::Function *f, uint32_t *count)
{
    auto *v = static_cast<uint32_t *>(
        malloc((static_cast<size_t>(f->debug_value_count) + 1) * 4));
    uint32_t k = 0;

    if (!v)
        common::out_of_memory();
    for (const auto &d : common::vspan(f->debug_values, f->debug_value_count))
        v[k++] = d.variable;
    std::sort(v, v + k, [](uint32_t x, uint32_t y) { return x < y; });
    *count = static_cast<uint32_t>(std::unique(v, v + k) - v);
    return v;
}

/* PLAN-debuginfo D5a': a pass may say a variable has no value (a `none` record), never lose
   every record of it, which would leave the debugger the value it had before */
static void debug_variables_check(const vir::Function *f,
                                  const uint32_t *before, uint32_t count,
                                  const char *pass, char *err, size_t n)
{
    uint32_t after_count = 0, *after = vir::debug_variables(f, &after_count);

    for (uint32_t i = 0; i < count && !*err; i++)
        if (!std::binary_search(after, after + after_count, before[i],
                                [](uint32_t x, uint32_t y) { return x < y; }))
            snprintf(err, n, "%s lost every debug value of variable %u", pass,
                     before[i]);
    free(after);
}

bool bisect_item(const vir::PassContext *ctx, const char *pass,
                 const char *what, uint32_t id)
{
    static thread_local std::array<char, 160> last;
    static thread_local uint32_t count;
    const char *name = ctx->function_name;

    if (!ctx->bisect || !name)
        return true;
    if (ctx->bisect_function && strcmp(ctx->bisect_function, name))
        return true;
    if (strcmp(last.data(), name)) {
        snprintf(last.data(), last.size(), "%s", name);
        count = 0;
    }
    count++;
    bool run = count <= ctx->bisect_limit;
    if (ctx->bisect_print) {
        const char *verdict = "NOT running";

        if (run)
            verdict = "running";
        fprintf(stderr, "BISECT: %s #%u pass=%s %s %u function=%s\n", verdict,
                count, pass, what, id, name);
    }
    return run;
}

bool pass_run(vir::Function *f, const vir::PassInfo *p, vir::PassContext *ctx,
              char *err, size_t n)
{
    if (n)
        *err = 0;
    uint32_t *variables = nullptr, variable_count = 0;

    if (n && ctx->checked && f->debug_value_count)
        variables = vir::debug_variables(f, &variable_count);
    vir::Context *x = vir::context_get();
    const bool check = n && (ctx->checked || ctx->check_analyses);
    x->check_analyses = check;
    x->stale_analysis = nullptr;
    const bool passes_by =
        (p->flags & vir::VirPassLoops) && vir::cfg_build(f) && !f->has_loops;
    if (passes_by && !check)
        return false;
    bool changed = p->run(f, ctx);
    x->check_analyses = false;

    if (passes_by && changed)
        snprintf(err, n, "it changed a function without loops");
    if (variables) {
        vir::debug_variables_check(f, variables, variable_count, p->name, err,
                                   n);
        free(variables);
    }
    if (check) {
        const char *edited = x->stale_analysis;
        const char *stale = vir::analyses_stale(f, f->valid);

        if (edited && !*err)
            snprintf(err, n,
                     "an edit changed an edge and kept the %s analysis, which "
                     "a fresh computation does not reproduce",
                     edited);
        else if (stale && !*err)
            snprintf(err, n,
                     "it leaves the %s analysis, which a fresh computation "
                     "does not reproduce",
                     stale);
    }
    return changed;
}

} // namespace vir
