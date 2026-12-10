/* Variables as SSA in a large function: sealing places parameters only in the iterated dominance
 * frontier of a variable's definitions, instead of walking the CFG backwards (ssa-construction.cpp).
 *
 * Braun's construction visits every block between a read and the definition it reaches, once per
 * variable: blocks x variables for values that live long (hundreds of thousands of blocks and
 * variables in one function).  Here a read costs a binary search: the value at the end of b is
 * that of the nearest dominator of b (or b) in S = the variable's defining blocks and their
 * iterated dominance frontier.  S is found on the variable's first read. */
#include <array>
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "preir.h"
#include "common/span.h"

/* growable words; kept from one function to the next */
struct VirbuildWords {
    uint32_t *at;
    uint32_t count, capacity;
};

/* one variable: its definitions in definition_blocks, and (once read) the breakpoints of its
   answer over the dominator tree's preorder */
struct VirbuildDominatorVariable {
    uint32_t definition_first, definition_count;
    uint32_t break_first, break_count;
    bool built;
};

struct VirbuildDominatorSsa {
    /* per block */
    uint32_t *immediate_dominators, *first_child, *next_sibling,
        *reverse_postorder_index;
    uint32_t *preorder, *preorder_last, *block_at_preorder;
    uint32_t *frontier_first, *frontier_count, *mark;
    uint32_t block_capacity, mark_generation;
    VirbuildWords frontier, definition_blocks, set, break_position, break_block;
    VirbuildDominatorVariable *variables;
    uint32_t variable_count, variable_capacity;
};

static void virbuild_word_push(CodegenContext *e, VirbuildWords *w, uint32_t v)
{
    VIRBUILD_ARRAY_GROW(w->at, w->count, w->capacity, 1);
    w->at[w->count++] = v;
}

static void virbuild_dominator_blocks_reserve(CodegenContext *e,
                                              VirbuildDominatorSsa *D,
                                              uint32_t n)
{
    auto arrays = std::to_array<uint32_t **>(
        {&D->immediate_dominators, &D->first_child, &D->next_sibling,
         &D->reverse_postorder_index, &D->preorder, &D->preorder_last,
         &D->block_at_preorder, &D->frontier_first, &D->frontier_count,
         &D->mark});

    if (n <= D->block_capacity)
        return;
    D->block_capacity = 0;
    for (auto *array : arrays) {
        free(*array);
        *array = static_cast<uint32_t *>(calloc(n, sizeof **array));
        if (!*array)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    }
    D->block_capacity = n;
    D->mark_generation = 0;
}

/* number the dominator tree in preorder; a block's subtree is preorder..preorder_last */
static void virbuild_dominator_preorder(CodegenContext *e,
                                        VirbuildDominatorSsa *D)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t n = 0, root = V->block_order[0];

    for (uint32_t b = root; b != VIRBUILD_BLOCK_NONE;) {
        D->preorder[b] = n;
        D->block_at_preorder[n++] = b;
        if (D->first_child[b] != VIRBUILD_BLOCK_NONE) {
            b = D->first_child[b];
            continue;
        }
        /* up to the first ancestor (b included) with a sibling left */
        for (;;) {
            D->preorder_last[b] = n - 1;
            if (b == root) {
                b = VIRBUILD_BLOCK_NONE;
                break;
            }
            if (D->next_sibling[b] != VIRBUILD_BLOCK_NONE) {
                b = D->next_sibling[b];
                break;
            }
            b = D->immediate_dominators[b];
        }
    }
}

/* dominance frontiers (Cooper, Harvey, Kennedy): counted, then filled.  false: they are more
   than 16 entries per block (they can be quadratic: case labels falling through below a chain of
   compares), and Braun's construction stays */
static bool virbuild_dominance_frontiers(CodegenContext *e,
                                         VirbuildDominatorSsa *D)
{
    VirbuildContext *V = e->vir_builder;
    uint64_t entries = 0, most = 16 * static_cast<uint64_t>(V->block_count);

    for (uint32_t b = 0; b < V->block_count; b++)
        D->frontier_count[b] = 0;
    for (int fill = 0; fill < 2; fill++) {
        for (uint32_t b = 0; b < V->block_count; b++)
            D->mark[b] = VIRBUILD_BLOCK_NONE; /* the last join added to b's */
        for (auto b : V->block_order_range()) {
            const VirbuildPreirBlock *k = &V->blocks[b];

            if (k->predecessor_count < 2)
                continue;
            for (uint32_t j = 0; j < k->predecessor_count; j++) {
                uint32_t r = V->predecessors[k->predecessor_first + j];

                while (r != D->immediate_dominators[b] && D->mark[r] != b) {
                    D->mark[r] = b;
                    if (fill)
                        D->frontier
                            .at[D->frontier_first[r] + D->frontier_count[r]] =
                            b;
                    D->frontier_count[r]++;
                    if (!fill && ++entries > most)
                        return false;
                    r = D->immediate_dominators[r];
                }
            }
        }
        if (!fill) {
            uint32_t total = 0;

            for (uint32_t b = 0; b < V->block_count; b++) {
                D->frontier_first[b] = total;
                total += D->frontier_count[b];
                D->frontier_count[b] = 0;
            }
            D->frontier.count = 0;
            VIRBUILD_ARRAY_GROW(D->frontier.at, 0, D->frontier.capacity,
                                total + 1);
        }
    }
    for (uint32_t b = 0; b < V->block_count; b++)
        D->mark[b] = 0;
    D->mark_generation = 0;
    return true;
}

/* the block and variable of a table entry that is a definition: not a promotion mark, and not
   the placeholder parameter a read left in a block without one */
static bool virbuild_entry_is_definition(const VirbuildContext *V,
                                         const VirbuildVariableEntry *entry,
                                         uint32_t *block, uint32_t *var)
{
    if (entry->generation != V->variable_generation)
        return false;

    uint64_t key = entry->key - 1;
    const VirbuildPreirInsn *x = &V->insns[entry->value];

    *block = static_cast<uint32_t>(key >> 32);
    *var = static_cast<uint32_t>(key);
    if (*var & 0xc0000000u)
        return false;
    if (!V->blocks[*block].is_reachable)
        return false;
    return !(x->insn.op == vir::Op::Bparam && x->block == *block &&
             x->insn.a == *var);
}

/* every variable's defining blocks, from the (block, variable) table: one scan of it into
   pairs, then a counting sort by variable */
static void virbuild_dominator_definitions(CodegenContext *e,
                                           VirbuildDominatorSsa *D)
{
    VirbuildContext *V = e->vir_builder;
    VirbuildWords *pairs = &D->set; /* block, variable, block, ... */
    uint32_t b, var, count = 0, total = 0;

    pairs->count = 0;
    for (const auto &entry :
         common::vspan(V->variable_entries, V->variable_entry_capacity))
        if (virbuild_entry_is_definition(V, &entry, &b, &var)) {
            virbuild_word_push(e, pairs, b);
            virbuild_word_push(e, pairs, var);
            if (var >= count)
                count = var + 1;
        }
    VIRBUILD_ARRAY_GROW(D->variables, 0, D->variable_capacity, count + 1);
    memset(D->variables, 0, static_cast<size_t>(count) * sizeof *D->variables);
    D->variable_count = count;
    for (uint32_t i = 0; i < pairs->count; i += 2)
        D->variables[pairs->at[i + 1]].definition_count++;
    for (auto &variable : common::vspan(D->variables, count)) {
        variable.definition_first = total;
        total += variable.definition_count;
        variable.definition_count = 0;
    }
    VIRBUILD_ARRAY_GROW(D->definition_blocks.at, 0,
                        D->definition_blocks.capacity, total + 1);
    for (uint32_t i = 0; i < pairs->count; i += 2) {
        VirbuildDominatorVariable *v = &D->variables[pairs->at[i + 1]];

        D->definition_blocks.at[v->definition_first + v->definition_count++] =
            pairs->at[i];
    }
}

static int virbuild_word_compare(const void *a, const void *b)
{
    uint32_t x = *static_cast<const uint32_t *>(a),
             y = *static_cast<const uint32_t *>(b);

    return (x > y) - (x < y);
}

static void virbuild_break_add(CodegenContext *e, VirbuildDominatorSsa *D,
                               uint32_t position, uint32_t block)
{
    virbuild_word_push(e, &D->break_position, position);
    virbuild_word_push(e, &D->break_block, block);
}

/* var's set S and the breakpoints: from preorder break_position[i] on, the answer is
   break_block[i] */
static void virbuild_dominator_variable_build(CodegenContext *e,
                                              VirbuildDominatorSsa *D,
                                              VirbuildDominatorVariable *v)
{
    uint32_t generation = ++D->mark_generation;
    VirbuildWords *set = &D->set;

    set->count = 0;
    for (uint32_t i = 0; i < v->definition_count; i++) {
        uint32_t b = D->definition_blocks.at[v->definition_first + i];

        D->mark[b] = generation;
        virbuild_word_push(e, set, b);
    }
    for (uint32_t i = 0; i < set->count; i++) { /* (set grows: the closure) */
        uint32_t x = set->at[i];

        for (uint32_t j = 0; j < D->frontier_count[x]; j++) {
            uint32_t y = D->frontier.at[D->frontier_first[x] + j];

            if (D->mark[y] != generation) {
                D->mark[y] = generation;
                virbuild_word_push(e, set, y);
            }
        }
    }
    for (uint32_t i = 0; i < set->count; i++)
        set->at[i] = D->preorder[set->at[i]];
    if (set->count > 1)
        qsort(set->at, set->count, sizeof *set->at, virbuild_word_compare);

    /* a sweep over the preorder; the open subtrees are a stack, kept past the set's end */
    uint32_t n = set->count, base = set->count;

    v->break_first = D->break_position.count;
    for (uint32_t i = 0; i <= n; i++) {
        uint32_t position = UINT32_MAX;

        if (i < n)
            position = set->at[i];
        while (set->count > base) {
            uint32_t last = D->preorder_last[set->at[set->count - 1]];
            uint32_t outer = VIRBUILD_BLOCK_NONE;

            if (last >= position)
                break;
            set->count--;
            if (set->count > base)
                outer = set->at[set->count - 1];
            virbuild_break_add(e, D, last + 1, outer);
        }
        if (i < n) {
            uint32_t b = D->block_at_preorder[position];

            virbuild_word_push(e, set, b);
            virbuild_break_add(e, D, position, b);
        }
    }
    v->break_count = D->break_position.count - v->break_first;
    v->built = true;
}

/* the nearest dominator of b, or b, in var's set; VIRBUILD_BLOCK_NONE: no definition reaches b */
static uint32_t virbuild_dominator_lookup(CodegenContext *e, uint32_t var,
                                          uint32_t b)
{
    VirbuildDominatorSsa *D = e->vir_builder->dominator_ssa;

    if (var >= D->variable_count || !D->variables[var].definition_count)
        return VIRBUILD_BLOCK_NONE;

    VirbuildDominatorVariable *v = &D->variables[var];

    if (!v->built)
        virbuild_dominator_variable_build(e, D, v);

    uint32_t position = D->preorder[b];
    uint32_t low = v->break_first, high = v->break_first + v->break_count;

    while (low < high) {
        uint32_t middle = low + (high - low) / 2;

        if (D->break_position.at[middle] <= position)
            low = middle + 1;
        else
            high = middle;
    }
    if (low == v->break_first)
        return VIRBUILD_BLOCK_NONE;
    return D->break_block.at[low - 1];
}

namespace
{

/* immediate dominators (Cooper, Harvey, Kennedy) and the tree's children, in reverse postorder */
void virbuild_block_dominators_compute(CodegenContext *e,
                                       const VirbuildDominatorSsa *D)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t n = V->block_order_count, *ri = D->reverse_postorder_index;
    bool changed = true;

    for (uint32_t b = 0; b < V->block_count; b++)
        ri[b] = VIRBUILD_BLOCK_NONE,
        D->immediate_dominators[b] = VIRBUILD_BLOCK_NONE,
        D->first_child[b] = VIRBUILD_BLOCK_NONE,
        D->next_sibling[b] = VIRBUILD_BLOCK_NONE;
    for (uint32_t i = 0; i < n; i++)
        ri[V->block_order[i]] = i;
    D->immediate_dominators[V->block_order[0]] = V->block_order[0];
    while (changed) {
        changed = false;
        for (uint32_t i = 1; i < n; i++) {
            uint32_t b = V->block_order[i], d = VIRBUILD_BLOCK_NONE;

            for (uint32_t j = 0; j < V->blocks[b].predecessor_count; j++) {
                uint32_t p =
                    V->predecessors[V->blocks[b].predecessor_first + j];

                if (ri[p] == VIRBUILD_BLOCK_NONE ||
                    D->immediate_dominators[p] == VIRBUILD_BLOCK_NONE)
                    continue;
                if (d == VIRBUILD_BLOCK_NONE) {
                    d = p;
                    continue;
                }
                while (p != d) {
                    while (ri[p] > ri[d])
                        p = D->immediate_dominators[p];
                    while (ri[d] > ri[p])
                        d = D->immediate_dominators[d];
                }
            }
            if (d != D->immediate_dominators[b]) {
                D->immediate_dominators[b] = d;
                changed = true;
            }
        }
    }
    for (uint32_t i = n; i-- > 1;) { /* (pushed in reverse: kept in order) */
        uint32_t b = V->block_order[i], d = D->immediate_dominators[b];

        D->next_sibling[b] = D->first_child[d];
        D->first_child[d] = b;
    }
}

} // namespace

/* from here to virbuild_dominator_ssa_end, reads of a variable with no entry in their block go
   by the dominators; the definitions are those in the table now */
VPRIV void virbuild_dominator_ssa_begin(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t least = VIRBUILD_DOMINATOR_SSA_BLOCKS;

    if (e->unit->options->vir_aid.ssa_dominators)
        least = 0;
    if (V->block_order_count < least)
        return;
    if (!V->dominator_ssa) {
        V->dominator_ssa = static_cast<VirbuildDominatorSsa *>(
            calloc(1, sizeof *V->dominator_ssa));
        if (!V->dominator_ssa)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
    }

    VirbuildDominatorSsa *D = V->dominator_ssa;
    virbuild_dominator_blocks_reserve(e, D, V->block_count);
    virbuild_block_dominators_compute(e, D);
    virbuild_dominator_preorder(e, D);
    if (!virbuild_dominance_frontiers(e, D))
        return;
    D->break_position.count = D->break_block.count = 0;
    virbuild_dominator_definitions(e, D);
    V->dominator_ssa_active = true;
}

VPRIV void virbuild_dominator_ssa_end(CodegenContext *e)
{
    e->vir_builder->dominator_ssa_active = false;
}

/* var's value at the end of b, which has no entry for it */
VPRIV uint32_t virbuild_dominator_ssa_read(CodegenContext *e, uint32_t var,
                                           uint32_t b, vir::Type ty,
                                           vir::Type parameter_type)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t a = virbuild_dominator_lookup(e, var, b);

    if (a == VIRBUILD_BLOCK_NONE)
        return virbuild_undefined_value(e, parameter_type);

    uint32_t *d = virbuild_variable_slot(e, a, var, false);

    if (d)
        return virbuild_value_resolve(V, *d);

    /* a is in the frontier: its parameter */
    uint32_t p = virbuild_parameter_new(e, a, var, parameter_type);

    virbuild_variable_write(e, var, a, p);
    virbuild_parameter_operands_fill(e, p, a);
    return virbuild_value_resolve(V, p);
}

VPRIV void virbuild_dominator_ssa_free(VirbuildContext *V)
{
    VirbuildDominatorSsa *D = V->dominator_ssa;

    if (!D)
        return;
    free(D->immediate_dominators), free(D->first_child), free(D->next_sibling),
        free(D->reverse_postorder_index), free(D->preorder),
        free(D->preorder_last), free(D->block_at_preorder),
        free(D->frontier_first), free(D->frontier_count), free(D->mark);
    free(D->frontier.at), free(D->definition_blocks.at), free(D->set.at),
        free(D->break_position.at), free(D->break_block.at), free(D->variables);
    free(D);
    V->dominator_ssa = nullptr;
}
