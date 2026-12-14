/* Variables as SSA: Braun et al.'s construction on the pre-IR (placeholder parameters, reads and writes). */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "port/stack-guard.h"
#include "preir.h"
#include "common/span.h"
namespace codegen
{

/* ---------------- variables (Braun) ---------------- */

static uint64_t virbuild_variable_key(uint32_t b, uint32_t var)
{
    return static_cast<uint64_t>(b) << 32 | var;
}

/* every entry of the table empty */
VPRIV void virbuild_variable_table_clear(VirbuildContext *V)
{
    if (!++V->variable_generation) { /* (the generations wrapped) */
        if (V->variable_entry_allocated)
            memset(V->variable_entries, 0,
                   V->variable_entry_allocated * sizeof *V->variable_entries);
        V->variable_generation = 1;
    }
}

VPRIV uint32_t *virbuild_variable_slot(CodegenContext *e, uint32_t b,
                                       uint32_t var, bool add)
{
    VirbuildContext *V = e->vir_builder;
    uint64_t key = virbuild_variable_key(b, var) + 1;

    if (add && (V->variable_entry_count + 1) * 2 > V->variable_entry_capacity) {
        /* the next size, inside the allocation when a larger function left one: the table a
		 * function probes is as large as it needs, not as the largest one seen needed */
        uint32_t oc = V->variable_entry_capacity,
                 nc = oc ? oc * 2 : VIRBUILD_VARIABLE_TABLE_INITIAL, n = 0;
        auto *live = static_cast<VirbuildVariableEntry *>(
            malloc((static_cast<size_t>(V->variable_entry_count) + 1) *
                   sizeof(VirbuildVariableEntry)));

        if (!live)
            virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
        for (const auto &variable_entry :
             common::vspan(V->variable_entries, oc))
            if (variable_entry.generation == V->variable_generation)
                live[n++] = variable_entry;
        if (nc > V->variable_entry_allocated) {
            free(V->variable_entries);
            V->variable_entries = static_cast<VirbuildVariableEntry *>(
                calloc(nc, sizeof *V->variable_entries));
            if (!V->variable_entries) {
                V->variable_entry_capacity = V->variable_entry_allocated = 0;
                free(live);
                virbuild_fail(e, VIRBUILD_FAILURE(out_of_memory));
            }
            V->variable_entry_allocated = nc;
            V->variable_generation = 1;
        } else {
            virbuild_variable_table_clear(V);
        }
        V->variable_entry_capacity = nc;
        for (const auto &entry : common::vspan(live, n)) {
            uint32_t j =
                static_cast<uint32_t>(entry.key * 0x9e3779b97f4a7c15ull >> 40) &
                (nc - 1);

            while (V->variable_entries[j].generation == V->variable_generation)
                j = (j + 1) & (nc - 1);
            V->variable_entries[j] = entry;
            V->variable_entries[j].generation = V->variable_generation;
        }
        free(live);
    }
    if (!V->variable_entry_capacity)
        return nullptr;
    for (uint32_t j = static_cast<uint32_t>(key * 0x9e3779b97f4a7c15ull >> 40) &
                      (V->variable_entry_capacity - 1);
         ; j = (j + 1) & (V->variable_entry_capacity - 1)) {
        if (V->variable_entries[j].generation != V->variable_generation) {
            if (!add)
                return nullptr;
            V->variable_entries[j].key = key;
            V->variable_entries[j].generation = V->variable_generation;
            V->variable_entry_count++;
            return &V->variable_entries[j].value;
        }
        if (V->variable_entries[j].key == key)
            return &V->variable_entries[j].value;
    }
}

VPRIV void virbuild_variable_write(CodegenContext *e, uint32_t var, uint32_t b,
                                   uint32_t v)
{
    *virbuild_variable_slot(e, b, var, true) = v;
    e->vir_builder->blocks[b].has_definition = 1;
}

/* the type a parameter of var gets when its value has type ty */
static vir::Type virbuild_parameter_type(CodegenContext *e, uint32_t var,
                                         vir::Type ty)
{
    if (var >= VIRBUILD_LOCAL_VARIABLE_FIRST)
        return e->vir_builder
            ->variable_types[var - VIRBUILD_LOCAL_VARIABLE_FIRST];
    if (ty == vir::Type::I32)
        return vir::Type::I64;
    return ty;
}

VPRIV uint32_t virbuild_parameter_new(CodegenContext *e, uint32_t b,
                                      uint32_t var, vir::Type ty)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t i = virbuild_preir_insn_add(e, vir::Op::Bparam, ty, 0, var,
                                         VIRBUILD_BLOCK_NONE, 0, b);
    VirbuildPreirBlock *k = &V->blocks[b];

    if (k->last_parameter)
        V->insns[k->last_parameter].next = i;
    else
        k->first_parameter = i;
    k->last_parameter = i;
    /* (D5b: a local's parameter is its value from the block's top; a trivial one is forwarded
       to its value, which the record then names) */
    if (var >= VIRBUILD_LOCAL_VARIABLE_FIRST)
        codegen::debug_value_note(e, var, i, b, 0);
    return i;
}

/* the operands of parameter p (block b) from b's predecessors, converted to its type */
VPRIV void virbuild_parameter_operands_fill(CodegenContext *e, uint32_t p,
                                            uint32_t b)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t var = V->insns[p].insn.a, np = V->blocks[b].predecessor_count;
    vir::Type ty = V->insns[p].insn.type;
    uint32_t o = virbuild_extra_append(e, nullptr, 0);

    VIRBUILD_ARRAY_GROW(V->extra, V->extra_count, V->extra_capacity,
                        np ? np : 1);
    V->extra_count += np;
    V->insns[p].insn.b = o; /* (set first: a cycle back here reads p itself) */
    for (uint32_t k = 0; k < np; k++) {
        uint32_t q = V->predecessors[V->blocks[b].predecessor_first + k];
        uint32_t v = virbuild_variable_read(e, var, q, ty);

        V->extra[o + k] = virbuild_value_convert_in_block(e, q, v, ty);
    }
}

VPRIV uint32_t virbuild_undefined_value(CodegenContext *e, vir::Type ty)
{
    if (ty == vir::Type::F32 || ty == vir::Type::F64)
        return virbuild_constant_make(e, vir::Op::Fconst, ty, 0, 0, 0);
    return virbuild_constant_integer(e, ty, 0);
}

/* var's value at the end of block b (during the walk: at the current point of the current block) */
VPRIV uint32_t virbuild_variable_read(CodegenContext *e, uint32_t var,
                                      uint32_t b, vir::Type ty)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *d = virbuild_variable_slot(e, b, var, false), v = 0;

    if (d) {
        if (V->sealing) {
            return virbuild_value_resolve(V, *d);
        }
        return *d;
    }
    if (!V->sealing) { /* during the walk every block is open: a placeholder */
        v = virbuild_parameter_new(e, b, var,
                                   virbuild_parameter_type(e, var, ty));
        virbuild_variable_write(e, var, b, v);
        return v;
    }
    if (V->dominator_ssa_active)
        return virbuild_dominator_ssa_read(e, var, b, ty,
                                           virbuild_parameter_type(e, var, ty));
    /* one level per block between a read and the definition it reaches (through virbuild_parameter_operands_fill
	 * at a join): a function of tens of thousands of blocks in a row goes the ordinary way */
    if (port::stack_guard_low())
        virbuild_fail(e, VIRBUILD_FAILURE(variable_read_distance));
    if (!V->blocks[b].predecessor_count) {
        v = virbuild_undefined_value(e, virbuild_parameter_type(e, var, ty));
    } else if (V->blocks[b].predecessor_count == 1) {
        v = virbuild_variable_read(
            e, var, V->predecessors[V->blocks[b].predecessor_first], ty);
    } else {
        v = virbuild_parameter_new(e, b, var,
                                   virbuild_parameter_type(e, var, ty));
        virbuild_variable_write(e, var, b, v);
        virbuild_parameter_operands_fill(e, v, b);
        return virbuild_value_resolve(V, v);
    }
    virbuild_variable_write(e, var, b, v);
    return v;
}
} // namespace codegen
