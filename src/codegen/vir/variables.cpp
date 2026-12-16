/* The walker's registers across blocks.  A variable is a value per block; a read in a block that
   has not written it is a load from a slot of its own, and after the walk the nearest writing
   predecessors store into that slot.  `promote` makes the slots SSA again. */
#include "../walk/walk.h"
#include "../walk/proto.h"
#include "common/vector.h"
#include "preir.h"
#include "common/span.h"
namespace codegen
{

/* ---------------- variables ---------------- */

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
        uint32_t oc = V->variable_entry_capacity, nc = oc * 2, n = 0;
        if (!oc)
            nc = VIRBUILD_VARIABLE_TABLE_INITIAL;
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

/* the type a read of type ty is made with: the walker's writes of an int may be wider */
static vir::Type virbuild_join_type(vir::Type ty)
{
    if (ty == vir::Type::I32)
        return vir::Type::I64;
    return ty;
}

VPRIV uint32_t virbuild_type_bytes(vir::Type ty)
{
    if (ty == vir::Type::I64x4)
        return 32;
    if (ty == vir::Type::I64x8)
        return 64;
    if (vir::type_is_vector(ty))
        return 16;
    return vir::type_size(ty);
}

/* a slot access of type ty: a vector's width is its lanes' */
static uint32_t virbuild_slot_access(vir::Type ty)
{
    int width = 2;

    if (ty != vir::Type::I16x8)
        width = static_cast<int>(vir::type_size(vir::type_element(ty)));
    return virbuild_memory_flags_make(width, virbuild_type_bytes(ty), false);
}

VPRIV uint32_t virbuild_slot_load(CodegenContext *e, uint32_t b, uint32_t slot,
                                  vir::Type ty)
{
    uint32_t a = virbuild_constant_make(e, vir::Op::Slotaddr, vir::Type::Ptr,
                                        slot, 0, 0);
    uint32_t v = virbuild_block_insn_append(e, b, vir::Op::Load, ty,
                                            virbuild_slot_access(ty), a, 0, 0);

    e->vir_builder->insns[v].slot_plus_one = slot + 1;
    return v;
}

VPRIV void virbuild_slot_store(CodegenContext *e, uint32_t b, uint32_t slot,
                               uint32_t v)
{
    uint32_t flags = virbuild_slot_access(e->vir_builder->insns[v].insn.type);
    uint32_t a = virbuild_constant_make(e, vir::Op::Slotaddr, vir::Type::Ptr,
                                        slot, 0, 0);
    uint32_t s = virbuild_block_insn_append(e, b, vir::Op::Store,
                                            vir::Type::Void, flags, a, v, 0);

    e->vir_builder->insns[s].slot_plus_one = slot + 1;
}

VPRIV uint32_t virbuild_undefined_value(CodegenContext *e, vir::Type ty)
{
    if (ty == vir::Type::F32 || ty == vir::Type::F64)
        return virbuild_constant_make(e, vir::Op::Fconst, ty, 0, 0, 0);
    return virbuild_constant_integer(e, ty, 0);
}

/* var's value in block b at its end (during the walk: at the current point of the current block) */
VPRIV uint32_t virbuild_variable_read(CodegenContext *e, uint32_t var,
                                      uint32_t b, vir::Type ty)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t *d = virbuild_variable_slot(e, b, var, false);

    if (d)
        return *d;
    vir::Type type = virbuild_join_type(ty);
    uint32_t bytes = virbuild_type_bytes(type);
    uint32_t slot = virbuild_slot_private(e, bytes);
    uint32_t v = virbuild_slot_load(e, b, slot, type);

    V->joins = static_cast<VirbuildJoin *>(common::vector_reserve(
        V->joins, &V->join_capacity, V->join_count + 1, sizeof *V->joins));
    V->joins[V->join_count++] = {
        .block = b, .var = var, .slot = slot, .type = type};
    virbuild_variable_write(e, var, b, v);
    return v;
}

/* join's slot gets v at the end of block q, on the line of q's branch */
static void virbuild_join_store(CodegenContext *e, uint32_t q,
                                const VirbuildJoin &join, uint32_t v)
{
    VirbuildContext *V = e->vir_builder;
    uint32_t first = V->insn_count;

    virbuild_slot_store(e, q, join.slot,
                        virbuild_value_convert_in_block(e, q, v, join.type));
    for (uint32_t i = first; i < V->insn_count; i++)
        V->insns[i].location = V->insns[V->blocks[q].terminator].location;
}

/* each join's slot is stored at the end of the writing blocks that reach it first */
VPRIV void virbuild_joins_store(CodegenContext *e)
{
    VirbuildContext *V = e->vir_builder;
    size_t blocks = V->block_count;
    /* per block: the join (+1) that last visited it; and the blocks left to visit */
    auto *visited =
        static_cast<uint32_t *>(virbuild_pass_scratch_get(e, 8 * blocks));
    uint32_t *work = visited + blocks;

    memset(visited, 0, 4 * blocks);
    for (uint32_t i = 0; i < V->join_count; i++) {
        VirbuildJoin join = V->joins[i];
        uint32_t n = 0, b = join.block;

        for (;;) {
            const VirbuildPreirBlock &k = V->blocks[b];

            for (uint32_t j = 0; j < k.predecessor_count; j++) {
                uint32_t q = V->predecessors[k.predecessor_first + j];

                if (visited[q] != i + 1) {
                    visited[q] = i + 1;
                    work[n++] = q;
                }
            }
            /* store in the blocks that write var; go on up from one that does not */
            uint32_t *d = nullptr;

            b = VIRBUILD_BLOCK_NONE;
            while (n && b == VIRBUILD_BLOCK_NONE) {
                uint32_t q = work[--n];

                d = virbuild_variable_slot(e, q, join.var, false);
                if (d)
                    virbuild_join_store(e, q, join, *d);
                else
                    b = q;
            }
            if (b == VIRBUILD_BLOCK_NONE)
                break;
        }
    }
}
} // namespace codegen
