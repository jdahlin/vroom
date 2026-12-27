/*
 * The registry of VIR's passes (include/vir/pass.h): one const row per pass,
 * no order (the -O2 order is the builder's table, codegen/vir/pass-table.cpp;
 * virtest runs the order a test names), and vir_pass_run, which runs a pass
 * and, when asked, checks the claim of its `keeps` row against a fresh
 * computation (vir_pass_context.check_analyses).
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
    {.name = "slot-halves",
     .run = vir::slot_halves_run,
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
     .flags = 0},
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
     .flags = 0},
    {.name = "group-invariants",
     .run = vir::group_invariants_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "vector-scalars",
     .run = vir::vector_scalars_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "loop-bases",
     .run = vir::loop_bases_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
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
     .flags = 0},
    {.name = "hoist-loop-addresses",
     .run = vir::hoist_loop_addresses_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "loop-carried-loads",
     .run = vir::loop_carried_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "separate-loops",
     .run = vir::separate_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "guard-loops",
     .run = vir::guard_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "float-parameters",
     .run = vir::float_parameters_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "sink-loop-stores",
     .run = vir::sink_loop_stores_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "rotate-loops",
     .run = vir::rotate_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "hoist-loop-loads",
     .run = vir::hoist_loop_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "hoist-loop-values",
     .run = vir::hoist_loop_values_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unroll-counted",
     .run = vir::unroll_counted_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "if-conversion",
     .run = vir::if_conversion_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "pointer-inductions",
     .run = vir::pointer_inductions_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "induction-offsets",
     .run = vir::induction_offsets_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "tail-recursion",
     .run = vir::tail_recursion_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unroll-two",
     .run = vir::unroll_two_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "count-down",
     .run = vir::count_down_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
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
     .flags = 0},
    {.name = "delete-loops",
     .run = vir::delete_loops_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "join-blocks",
     .run = vir::join_blocks_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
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
    {.name = "pair-loads",
     .run = vir::pair_loads_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "unused-allocations",
     .run = vir::unused_allocations_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "math-calls",
     .run = vir::math_calls_run,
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
    {.name = "slot-copies",
     .run = vir::slot_copies_run,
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
    {.name = "loop-pairs",
     .run = vir::loop_pairs_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "float-pairs",
     .run = vir::float_pairs_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "pair-compares",
     .run = vir::pair_compares_run,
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
    {.name = "step-compare",
     .run = vir::step_compare_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "byte-swap",
     .run = vir::byte_swap_run,
     .needs = 0,
     .keeps = 0,
     .flags = 0},
    {.name = "rotate-form",
     .run = vir::rotate_form_run,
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
     .flags = 0},
    {.name = "unroll-branches",
     .run = vir::unroll_branches_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "loop-entry-fold",
     .run = vir::loop_entry_fold_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "vectorize",
     .run = vir::vectorize_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
    {.name = "vectorize-rest",
     .run = vir::vectorize_rest_run,
     .needs = vir::VirValidCfg,
     .keeps = 0,
     .flags = 0},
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

/* ---------------- the check of `keeps` ---------------- */

/* The analyses of `keeps` still marked valid in f are computed again and compared.  Debug runs only: it
 * copies what it compares (malloc), puts f back as it found it, and returns the name of the first stale
 * analysis or NULL. */
static const char *analyses_check(vir::Function *f, uint8_t keeps)
{
    vir::Context *x = vir::context_get();
    uint32_t was = f->valid, vir_alloc_checker = was & keeps,
             nextra = f->extra_count, mark = x->cfg_mark, end = x->cfg_end,
             nb = f->block_count;
    vir::Block *snap = nullptr;
    uint32_t *lists = nullptr, nl = 0;
    const char *vir_alloc_check_failure_add = nullptr;

    if (!vir_alloc_checker || !nb)
        return nullptr;
    snap = static_cast<vir::Block *>(
        malloc(static_cast<size_t>(nb) * sizeof *snap));
    if (!snap)
        return nullptr;
    memcpy(snap, f->blocks, static_cast<size_t>(nb) * sizeof *snap);
    if ((vir_alloc_checker & vir::VirValidCfg) && end >= mark &&
        end <= f->extra_count) {
        nl = end - mark;
        size_t selected = 0;
        if (nl) {
            selected = nl;
        } else {
            selected = 1;
        }
        lists = static_cast<uint32_t *>(malloc(selected * 4));
        if (!lists) {
            free(snap);
            return nullptr;
        }
        memcpy(lists, f->extra + mark, static_cast<size_t>(nl) * 4);
    }
    f->valid = 0;
    if (!vir::cfg_build(f)) {
        vir_alloc_check_failure_add = "cfg";
    } else {
        if (vir_alloc_checker & vir::VirValidCfg) {
            for (uint32_t b = 0; b < nb && !vir_alloc_check_failure_add; b++) {
                if (f->blocks[b].predecessor_count !=
                        snap[b].predecessor_count ||
                    f->blocks[b].predecessor_first != snap[b].predecessor_first)
                    vir_alloc_check_failure_add = "cfg";
                else
                    for (uint32_t j = 0; j < snap[b].predecessor_count; j++)
                        if (f->extra[snap[b].predecessor_first + j] !=
                            lists[snap[b].predecessor_first + j - mark])
                            vir_alloc_check_failure_add = "cfg";
            }
        }
        if (!vir_alloc_check_failure_add &&
            (vir_alloc_checker & vir::VirValidDom)) {
            if (!vir::dominators_build(f))
                vir_alloc_check_failure_add = "dom";
            for (uint32_t b = 0; b < nb && !vir_alloc_check_failure_add; b++)
                if (f->blocks[b].immediate_dominator !=
                        snap[b].immediate_dominator ||
                    f->blocks[b].preorder != snap[b].preorder ||
                    f->blocks[b].preorder_last != snap[b].preorder_last)
                    vir_alloc_check_failure_add = "dom";
        }
    }
    memcpy(f->blocks, snap, static_cast<size_t>(nb) * sizeof *snap);
    if (lists)
        memcpy(f->extra + mark, lists, static_cast<size_t>(nl) * 4);
    f->extra_count = nextra;
    x->cfg_mark = mark;
    x->cfg_end = end;
    f->valid = was;
    free(lists);
    free(snap);
    return vir_alloc_check_failure_add;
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
    uint32_t *variables = nullptr, variable_count = 0;

    if (n && ctx->checked && f->debug_value_count)
        variables = vir::debug_variables(f, &variable_count);
    bool changed = p->run(f, ctx);

    if (n)
        *err = 0;
    if (variables) {
        vir::debug_variables_check(f, variables, variable_count, p->name, err,
                                   n);
        free(variables);
    }
    if (n && (ctx->checked || ctx->check_analyses)) {
        const char *vir_alloc_check_failure_add =
            vir::analyses_check(f, p->keeps);

        if (vir_alloc_check_failure_add && !*err)
            snprintf(err, n,
                     "its `keeps` names the %s analysis, which a fresh "
                     "computation does not reproduce",
                     vir_alloc_check_failure_add);
    }
    return changed;
}

} // namespace vir
